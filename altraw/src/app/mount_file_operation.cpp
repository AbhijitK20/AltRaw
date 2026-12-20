//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "app/mount_file_operation.hpp"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "app/mount_change_apply.hpp"
#include "app/mount_scan_change_list.hpp"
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
 */
auto ReadRequest(MountStore& mounts, const MountRootRecord& mount,
                 std::span<const sl_element_id_t> element_ids) -> std::vector<RequestedPhoto> {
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
  auto                     photos = ReadRequest(mounts_, mount_, element_ids);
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

}  // namespace altraw
