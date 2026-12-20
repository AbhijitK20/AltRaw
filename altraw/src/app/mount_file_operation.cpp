//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "app/mount_file_operation.hpp"

#include <algorithm>
#include <format>
#include <memory>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "app/mount_change_apply.hpp"
#include "app/mount_scan_change_list.hpp"
#include "sleeve/sleeve_element/sleeve_element.hpp"
#include "sleeve/sleeve_element/sleeve_folder.hpp"
#include "type/source_file_record.hpp"
#include "utils/file/mount_directory_listing.hpp"
#include "utils/file/source_file_fingerprint.hpp"

namespace altraw {
namespace {

namespace stdfs = std::filesystem;

/// One photo of a request, from the read of the request to its result.
struct RequestedPhoto {
  sl_element_id_t                       element_id = 0;
  image_id_t                            image_id   = 0;
  /// `Image.image_path`: the file on the disk in its stored spelling.
  stdfs::path                           path;
  /// The path below the root in the form of a listing.
  std::wstring                          relative_path;
  /// Empty when the file has no source record: a scan batch stopped before it was written.
  std::optional<SourceFileRecord>       source;
  /// Set when the photo keeps its state.
  std::optional<MountFileFailureReason> failure;
  /// The photo passed the check. Its record is an input of the comparison.
  bool                                  compared  = false;
  /// A command ran for the file.
  bool                                  commanded = false;
  /// Move only: the path that the file gets, and the answer of the command.
  stdfs::path                           destination_path;
  std::wstring                          destination_relative_path;
  SourceFileMoveStatus                  move_status = SourceFileMoveStatus::kFailed;
};

/// What the check found at the recorded path of a photo.
enum class RecordedFileState : std::uint8_t {
  /// A listed file with the byte size and the modification time of the source record.
  kEqualToRecord,
  /// A listed file with other values, or a file whose photo has no source record.
  kDifferent,
  /// No listed file.
  kAbsent,
};

auto ReadRecordedFileState(const stdfs::path& root, const RequestedPhoto& photo)
    -> RecordedFileState {
  const auto entry = ReadMountDirectoryFile(root, photo.path);
  if (!entry.has_value()) {
    return RecordedFileState::kAbsent;
  }
  return photo.source.has_value() && entry->byte_size == photo.source->byte_size &&
                 entry->modified_ns == photo.source->modified_ns
             ? RecordedFileState::kEqualToRecord
             : RecordedFileState::kDifferent;
}

/**
 * @brief The photos of a request: each id one time, in the order of the request, with its
 *        location and its source record, or with the failure kNotInMount.
 *
 * A mounted file whose `Image.image_path` is not below the root directory gets kFileChanged: no
 * command runs for a file outside the root, and the scan places the photo.
 *
 * @param other_recorded_paths When not null, receives the relative path of each mounted file of
 *        the mount that the request does not name.
 */
auto ReadRequest(MountStore& mounts, const MountRootRecord& mount,
                 std::span<const sl_element_id_t>  element_ids,
                 std::unordered_set<std::wstring>* other_recorded_paths)
    -> std::vector<RequestedPhoto> {
  std::unordered_map<sl_element_id_t, std::size_t> index_of;
  std::vector<RequestedPhoto>                      photos;
  for (const auto element_id : element_ids) {
    if (index_of.emplace(element_id, photos.size()).second) {
      photos.push_back(
          RequestedPhoto{.element_id = element_id, .failure = MountFileFailureReason::kNotInMount});
    }
  }
  for (auto& location : mounts.ReadFileLocationsOfMount(mount.id)) {
    auto       relative_path = MountRelativePathOf(mount.root_path, location.image_path);
    const auto requested     = index_of.find(location.element_id);
    if (requested == index_of.end()) {
      if (other_recorded_paths != nullptr && relative_path.has_value()) {
        other_recorded_paths->insert(std::move(*relative_path));
      }
      continue;
    }
    auto& photo    = photos[requested->second];
    photo.image_id = location.image_id;
    photo.path     = std::move(location.image_path);
    if (relative_path.has_value()) {
      photo.relative_path = std::move(*relative_path);
      photo.failure.reset();
    } else {
      photo.failure = MountFileFailureReason::kFileChanged;
    }
  }
  for (auto& source : mounts.ReadSourceFilesOfMount(mount.id)) {
    if (const auto requested = index_of.find(source.element_id); requested != index_of.end()) {
      photos[requested->second].source = std::move(source);
    }
  }
  return photos;
}

/// The comparison of the scan for the photos that passed the check: their records, and the
/// listing entries that @p read_paths have on the disk now.
auto CompareWithDisk(const MountRootRecord& mount, const std::vector<RequestedPhoto>& photos,
                     const std::vector<stdfs::path>& read_paths) -> MountScanChangeList {
  MountScanRecords records;
  for (const auto& photo : photos) {
    if (photo.compared) {
      records.files.push_back(
          MountScanFileRecord{photo.element_id, photo.relative_path, *photo.source});
    }
  }
  MountDirectoryListing listing;
  for (const auto& path : read_paths) {
    if (auto entry = ReadMountDirectoryFile(mount.root_path, path)) {
      listing.files.push_back(std::move(*entry));
    }
  }
  const auto by_path = [](const MountDirectoryFile& a, const MountDirectoryFile& b) {
    return a.relative_path < b.relative_path;
  };
  std::sort(listing.files.begin(), listing.files.end(), by_path);
  listing.files.erase(std::unique(listing.files.begin(), listing.files.end(),
                                  [](const MountDirectoryFile& a, const MountDirectoryFile& b) {
                                    return a.relative_path == b.relative_path;
                                  }),
                      listing.files.end());
  return BuildMountScanChangeList(records, listing, [&mount](const MountDirectoryFile& file) {
    return ComputeSourceFileFingerprint(MountPathBelowRoot(mount.root_path, file.relative_path));
  });
}

/// The stored values of the compared photos for the apply step.
auto ApplyRecordsOf(const std::vector<RequestedPhoto>& photos) -> MountApplyRecords {
  MountApplyRecords records;
  for (const auto& photo : photos) {
    if (photo.compared) {
      records.files.emplace(photo.element_id, MountAppliedFile{photo.image_id, *photo.source});
    }
  }
  return records;
}

/// True when the relative path @p path names an entry below the directory @p directory. The
/// names compare exactly, as the relative paths of the tree do.
auto IsBelowDirectory(const std::wstring& path, const std::wstring& directory) -> bool {
  return path.size() > directory.size() + 1 && path.starts_with(directory) &&
         path[directory.size()] == L'/';
}

/// The type of the entry at @p path itself: a link is a link. A path that cannot be read gives
/// `none`, so it is neither a directory nor absent.
auto EntryTypeAt(const stdfs::path& path) -> stdfs::file_type {
  std::error_code ec;
  return stdfs::symlink_status(path, ec).type();
}

auto FailuresOf(const std::vector<RequestedPhoto>& photos) -> std::vector<MountFileFailure> {
  std::vector<MountFileFailure> failures;
  for (const auto& photo : photos) {
    if (photo.failure.has_value()) {
      failures.push_back(MountFileFailure{photo.element_id, *photo.failure});
    }
  }
  return failures;
}

}  // namespace

MountFileOperationRun::MountFileOperationRun(Storage& storage, SleeveServiceImpl& sleeve_service,
                                             ImagePoolService&        image_pool_service,
                                             const MountFileCommands& commands,
                                             const MountRootRecord&   mount)
    : mounts_(storage.GetMountStore()),
      sleeve_service_(sleeve_service),
      image_pool_service_(image_pool_service),
      commands_(commands),
      mount_(mount) {}

auto MountFileOperationRun::Delete(std::span<const sl_element_id_t> element_ids,
                                   MountFileDisposal                disposal) -> MountFileDeletion {
  auto                     photos = ReadRequest(mounts_, mount_, element_ids, nullptr);
  MountFileDeletion        deletion;

  // Check, then command. A photo with no file at its path passes the check and gets no command:
  // the read below gives the same answer.
  std::vector<stdfs::path> read_paths;
  for (auto& photo : photos) {
    if (photo.failure.has_value()) {
      continue;
    }
    const auto state = ReadRecordedFileState(mount_.root_path, photo);
    if (photo.source.has_value() && photo.source->state == SourceFileState::kMissing) {
      // The file of a missing photo is gone already. A file at the path came back after the last
      // scan: the library did not see it, so it stays for the scan.
      if (state == RecordedFileState::kAbsent) {
        deletion.missing_element_ids.push_back(photo.element_id);
      } else {
        photo.failure = MountFileFailureReason::kFileChanged;
      }
      continue;
    }
    if (state == RecordedFileState::kDifferent || !photo.source.has_value()) {
      photo.failure = MountFileFailureReason::kFileChanged;
      continue;
    }
    photo.compared = true;
    read_paths.push_back(photo.path);
    if (state == RecordedFileState::kEqualToRecord) {
      photo.commanded = true;
      // The answer of the command changes no library data; the command writes a failure to the
      // log.
      (void)(disposal == MountFileDisposal::kPermanent ? commands_.delete_permanently(photo.path)
                                                       : commands_.move_to_trash(photo.path));
    }
  }

  // Read of the disk, comparison, and apply of the missing list only. The ordinary scan that
  // follows the operation applies each other change.
  const auto          changes = CompareWithDisk(mount_, photos, read_paths);
  MountScanChangeList missing_only;
  missing_only.missing = changes.missing;
  ApplyMountChanges(mounts_, sleeve_service_, image_pool_service_, mount_, missing_only,
                    ApplyRecordsOf(photos));

  std::unordered_set<sl_element_id_t> gone;
  for (const auto& missing : changes.missing) {
    gone.insert(missing.element_id);
    deletion.missing_element_ids.push_back(missing.element_id);
  }
  for (auto& photo : photos) {
    if (photo.compared && !gone.contains(photo.element_id)) {
      photo.failure = MountFileFailureReason::kFileStays;
    }
  }
  deletion.failures = FailuresOf(photos);
  return deletion;
}

auto MountFileOperationRun::Move(std::span<const sl_element_id_t> element_ids,
                                 const std::wstring&              destination_directory)
    -> MountFileOperationResult {
  std::unordered_set<std::wstring> other_recorded_paths;
  auto       photos           = ReadRequest(mounts_, mount_, element_ids, &other_recorded_paths);
  const auto destination_root = MountPathBelowRoot(mount_.root_path, destination_directory);

  std::vector<stdfs::path> read_paths;
  for (auto& photo : photos) {
    if (photo.failure.has_value()) {
      continue;
    }
    if (photo.source.has_value() && photo.source->state == SourceFileState::kMissing) {
      photo.failure = MountFileFailureReason::kPhotoIsMissing;
      continue;
    }
    if (MountParentDirectory(photo.relative_path) == destination_directory) {
      photo.failure = MountFileFailureReason::kAlreadyInFolder;
      continue;
    }
    // The file keeps its name in its stored spelling.
    photo.destination_path = destination_root / photo.path.filename();
    photo.destination_relative_path =
        destination_directory.empty()
            ? MountLastName(photo.relative_path)
            : destination_directory + L"/" + MountLastName(photo.relative_path);
    // A path that another photo of the mount has as its recorded path is taken, also when that
    // file is gone: a scan would give the moved file to the other photo, and the moved photo
    // would become missing.
    if (other_recorded_paths.contains(photo.destination_relative_path)) {
      photo.failure = MountFileFailureReason::kNameTaken;
      continue;
    }
    // A record of another fingerprint version pairs with no path in the comparison, so its file
    // stays where the record is.
    if (ReadRecordedFileState(mount_.root_path, photo) != RecordedFileState::kEqualToRecord ||
        photo.source->fingerprint_version != kSourceFileFingerprintVersion) {
      photo.failure = MountFileFailureReason::kFileChanged;
      continue;
    }
    photo.compared    = true;
    photo.commanded   = true;
    photo.move_status = commands_.move_exclusive(photo.path, photo.destination_path);
    read_paths.push_back(photo.path);
    read_paths.push_back(photo.destination_path);
  }

  // Read of the disk, comparison, and apply of the moved list only. A move that the comparison
  // pairs with another path than the path of its command is left to the scan.
  const auto changes = CompareWithDisk(mount_, photos, read_paths);
  std::unordered_map<sl_element_id_t, const RequestedPhoto*> photo_of;
  for (const auto& photo : photos) {
    photo_of.emplace(photo.element_id, &photo);
  }
  MountScanChangeList moved_only;
  for (const auto& move : changes.moved) {
    if (move.relative_path == photo_of.at(move.element_id)->destination_relative_path) {
      moved_only.moved.push_back(move);
    }
  }
  ApplyMountChanges(mounts_, sleeve_service_, image_pool_service_, mount_, moved_only,
                    ApplyRecordsOf(photos));

  MountFileOperationResult            result;
  std::unordered_set<sl_element_id_t> moved;
  for (const auto& move : moved_only.moved) {
    moved.insert(move.element_id);
    result.element_ids.push_back(move.element_id);
    result.image_ids.push_back(photo_of.at(move.element_id)->image_id);
  }
  for (auto& photo : photos) {
    if (!photo.commanded || moved.contains(photo.element_id)) {
      continue;
    }
    switch (photo.move_status) {
      case SourceFileMoveStatus::kNameTaken:
        photo.failure = MountFileFailureReason::kNameTaken;
        break;
      case SourceFileMoveStatus::kOtherVolume:
        photo.failure = MountFileFailureReason::kOtherVolume;
        break;
      case SourceFileMoveStatus::kMoved:
      case SourceFileMoveStatus::kFailed:
        photo.failure = MountFileFailureReason::kFileStays;
        break;
    }
  }
  result.failures = FailuresOf(photos);
  return result;
}

auto MountFolderMoveRefusal(const std::wstring& directory,
                            const std::wstring& destination_directory)
    -> std::optional<MountFolderMoveStatus> {
  if (destination_directory == directory || IsBelowDirectory(destination_directory, directory)) {
    return MountFolderMoveStatus::kIntoOwnSubtree;
  }
  if (MountParentDirectory(directory) == destination_directory) {
    return MountFolderMoveStatus::kAlreadyInFolder;
  }
  return std::nullopt;
}

auto MountFileOperationRun::MoveFolder(const std::wstring& directory,
                                       const std::wstring& destination_directory,
                                       sl_element_id_t     destination_folder_id)
    -> MountFolderMoveResult {
  using Status         = MountFolderMoveStatus;
  const auto name      = MountLastName(directory);
  // The name comparison of the tree: a folder with only missing photos has no directory, so the
  // exclusive rename would not refuse its name (FP20).
  const bool name_held = sleeve_service_.Read<bool>([destination_folder_id, &name](FileSystem& fs) {
    const auto destination = fs.Get(destination_folder_id);
    if (!destination || destination->type_ != ElementType::FOLDER) {
      throw std::runtime_error(
          std::format("MountService: the element {} is not a folder", destination_folder_id));
    }
    return std::static_pointer_cast<SleeveFolder>(destination)->Contains(name);
  });
  if (name_held) {
    return {Status::kNameTaken, 0};
  }

  const auto old_path = MountPathBelowRoot(mount_.root_path, directory);
  const auto new_path = MountPathBelowRoot(mount_.root_path, destination_directory) / name;
  if (EntryTypeAt(old_path) != stdfs::file_type::directory) {
    return {Status::kFolderChanged, 0};
  }

  const auto answer = commands_.move_directory_exclusive(old_path, new_path);

  // The read of the two paths. The answer alone changes no library data, and a move that the
  // answer does not report is left to the scan.
  if (answer != SourceFileMoveStatus::kMoved ||
      EntryTypeAt(old_path) != stdfs::file_type::not_found ||
      EntryTypeAt(new_path) != stdfs::file_type::directory) {
    switch (answer) {
      case SourceFileMoveStatus::kNameTaken:
        return {Status::kNameTaken, 0};
      case SourceFileMoveStatus::kOtherVolume:
        return {Status::kOtherVolume, 0};
      case SourceFileMoveStatus::kMoved:
      case SourceFileMoveStatus::kFailed:
        return {Status::kFolderStays, 0};
    }
  }

  // Apply: the tree first, `Image.image_path` second, the order of the scan. The exclusive
  // rename proves that the new name was free, so each entry below the new path came with the
  // directory: no file is read, and the source records stay.
  RequireMountTreeSynced(sleeve_service_.MoveMountFolder(mount_.root_folder_id, mount_.id,
                                                         directory, destination_directory));
  const auto new_directory =
      destination_directory.empty() ? name : destination_directory + L"/" + name;
  std::vector<std::pair<image_id_t, std::wstring>> locations;
  for (const auto& location : mounts_.ReadFileLocationsOfMount(mount_.id)) {
    const auto relative_path = MountRelativePathOf(mount_.root_path, location.image_path);
    if (relative_path.has_value() && IsBelowDirectory(*relative_path, directory)) {
      locations.emplace_back(location.image_id,
                             new_directory + relative_path->substr(directory.size()));
    }
  }
  WriteMountImageLocations(image_pool_service_, mount_.root_path, locations);
  return {Status::kMoved, locations.size()};
}

}  // namespace altraw
