//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "app/image_pool_service.hpp"
#include "app/sleeve_service.hpp"
#include "sleeve/storage.hpp"
#include "type/mount_records.hpp"
#include "type/type.hpp"
#include "utils/file/source_file_commands.hpp"

/**
 * @file
 * @brief The delete and the move of the files of mounted photos (Mounted File Operations Plan).
 *
 * @details The disk is the only source of truth. An operation gives a command to the operating
 * system, reads the disk again, and compares that read with the records of its photos through
 * BuildMountScanChangeList, the comparison of the scan. The library changes only from that
 * comparison: the return value of a command changes no library data.
 */

namespace altraw {

/**
 * @brief The file commands of MountService: a port, so a test can make a command fail or leave
 *        the file in place.
 *
 * An empty member takes the command of `utils/file/source_file_commands.hpp`. The port holds no
 * state. A command blocks until the platform call returns, and it throws no exception.
 */
struct MountFileCommands {
  /// MoveSourceFileExclusive.
  std::function<SourceFileMoveStatus(const std::filesystem::path& source,
                                     const std::filesystem::path& destination)>
                                                         move_exclusive;
  /// MoveSourceFileToTrash.
  std::function<bool(const std::filesystem::path& path)> move_to_trash;
  /// DeleteSourceFilePermanently.
  std::function<bool(const std::filesystem::path& path)> delete_permanently;
  /// MoveSourceDirectoryExclusive.
  std::function<SourceFileMoveStatus(const std::filesystem::path& source,
                                     const std::filesystem::path& destination)>
      move_directory_exclusive;
};

/// The way a delete removes the file of a mounted photo.
enum class MountFileDisposal : std::uint8_t {
  /// The file moves to the trash of the operating system. A file that the trash does not take
  /// stays; the operation never deletes it permanently in place of the trash.
  kTrash,
  /// The file is deleted from the disk and cannot be restored.
  kPermanent,
};

/// Why one photo of a file operation kept its state.
enum class MountFileFailureReason : std::uint8_t {
  /// The file at the recorded path does not have the byte size and the modification time of its
  /// source record, the record is missing and a file is at the path, or (move) no file is at the
  /// path. No command ran for the photo; the next scan reads the file.
  kFileChanged,
  /// A command ran, and the read of the disk found the file unchanged at its path.
  kFileStays,
  /// The destination directory has an entry with the file name, or another mounted photo has
  /// the destination path as its recorded path (move).
  kNameTaken,
  /// The destination directory is on another volume (move).
  kOtherVolume,
  /// The id is not a mounted file of the mount of the request.
  kNotInMount,
  /// The source record of the photo is missing (move).
  kPhotoIsMissing,
  /// The file is in the destination directory already (move).
  kAlreadyInFolder,
};

/// One photo of a request that kept its state, with the reason.
struct MountFileFailure {
  sl_element_id_t        element_id = 0;
  MountFileFailureReason reason     = MountFileFailureReason::kFileStays;

  auto                   operator==(const MountFileFailure&) const -> bool = default;
};

/**
 * @brief The result of one delete or move request. Each id of the request is in @ref element_ids
 *        or in @ref failures, one time.
 *
 * A result object of one call: the caller reports it and drops it.
 */
struct MountFileOperationResult {
  /// The photos that the operation removed from the project (delete) or moved to the destination
  /// folder (move).
  std::vector<sl_element_id_t>  element_ids;
  /// The image of each element of @ref element_ids, at the same index; 0 when it had none.
  std::vector<image_id_t>       image_ids;
  /// The photos that kept their state, in the order of the request.
  std::vector<MountFileFailure> failures;
};

/// What the delete run found: the photos to remove from the project, and the failures.
struct MountFileDeletion {
  /// The photos of the request whose source record is missing after the apply step: the photos
  /// whose file the read of the disk did not find, and the photos that were missing before.
  std::vector<sl_element_id_t>  missing_element_ids;
  std::vector<MountFileFailure> failures;
};

/// The result of the move of one mounted folder. A file failure reason belongs to one photo; a
/// folder move has one result for the folder.
enum class MountFolderMoveStatus : std::uint8_t {
  /// The directory is at the new path, the folder element is below the destination folder, and
  /// each recorded path below the old directory has the new directory.
  kMoved,
  /// The destination folder is the parent of the folder. No command ran.
  kAlreadyInFolder,
  /// The destination is the folder or a folder below it. No command ran.
  kIntoOwnSubtree,
  /// The destination folder of the library has a child folder with the name (no command ran), or
  /// the destination directory has an entry with the name. Nothing changed.
  kNameTaken,
  /// The destination directory is on another volume. Nothing changed.
  kOtherVolume,
  /// The path of the folder has no entry, an entry that is no directory, or a link. No command
  /// ran; the next scan reads the directory.
  kFolderChanged,
  /// The command failed, or it reported success and the read of the two paths does not show
  /// the move. The library is unchanged.
  kFolderStays,
};

/// The result of one folder move request. A result object of one call: the caller reports it
/// and drops it.
struct MountFolderMoveResult {
  MountFolderMoveStatus status      = MountFolderMoveStatus::kFolderStays;
  /// The count of the mounted files, present and missing, whose recorded path changed. Zero
  /// for each status other than kMoved.
  std::size_t           photo_count = 0;

  auto                  operator==(const MountFolderMoveResult&) const -> bool = default;
};

/**
 * @brief The refusal of a folder move that the two relative paths give, with no read of the tree
 *        and no read of the disk.
 *
 * @param directory The relative path of the folder; not empty.
 * @param destination_directory The relative path of the destination folder; empty for the mount
 *        root.
 * @return kIntoOwnSubtree when the destination is the folder or a folder below it,
 *         kAlreadyInFolder when the destination is the parent of the folder, else std::nullopt.
 */
[[nodiscard]] auto MountFolderMoveRefusal(const std::wstring& directory,
                                          const std::wstring& destination_directory)
    -> std::optional<MountFolderMoveStatus>;

/**
 * @brief One file operation on the photos of one mount: the read of the request, the check, the
 *        commands, the read of the disk, the comparison, and the apply step.
 *
 * MountService creates a run inside DeleteFiles, MoveFiles, or MoveFolder, with its operation
 * lock held and after the volume check of the root directory. The run holds references only; it
 * lives for one call.
 *
 * Order for each file: check, command, read of the disk, comparison, apply. The check compares
 * the file at the recorded path with the byte size and the modification time of its source
 * record; a file that fails it gets no command (Mounted File Operations Plan, FP4).
 *
 * A storage failure leaves the method as a std::exception. The files that the commands changed
 * stay changed on the disk, and the next scan reads them.
 */
class MountFileOperationRun {
 public:
  MountFileOperationRun(Storage& storage, SleeveServiceImpl& sleeve_service,
                        ImagePoolService& image_pool_service, const MountFileCommands& commands,
                        const MountRootRecord& mount);

  /**
   * @brief Give each present photo of @p element_ids to the command of @p disposal, read the
   *        disk, and write the source record of each photo whose file is gone as missing.
   *
   * A photo that was missing before the call gets no command; it is in the result when no file
   * is at its recorded path. The run removes no photo from the project: the caller removes the
   * photos of MountFileDeletion::missing_element_ids.
   */
  [[nodiscard]] auto Delete(std::span<const sl_element_id_t> element_ids,
                            MountFileDisposal                disposal) -> MountFileDeletion;

  /**
   * @brief Move the file of each present photo of @p element_ids to the directory
   *        @p destination_directory, read the disk, and apply each move that the comparison
   *        found: the home link, the element name, `Image.image_path`, and the source record.
   *
   * @param destination_directory The relative path of a mounted folder of the mount; empty for
   *        the mount root. The directory exists (the caller checked it).
   */
  [[nodiscard]] auto Move(std::span<const sl_element_id_t> element_ids,
                          const std::wstring& destination_directory) -> MountFileOperationResult;

  /**
   * @brief Move the directory of the mounted folder @p directory below the directory
   *        @p destination_directory with one directory command, read the two paths, and apply
   *        the move: the folder element, then `Image.image_path` of each mounted file whose
   *        recorded path is below the old directory (Mounted File Operations Plan, FP20 to FP23).
   *
   * Order: the name check in the destination folder of the library (kNameTaken, no command); the
   * path of the folder is a directory and no link (else kFolderChanged, no command); the
   * command; the read of the two paths. The apply step runs only when the command answered
   * kMoved, the old path has no entry, and the new path is a directory. It reads no file and no
   * listing, and it writes no source record: the exclusive rename took each entry of the
   * directory, and no file changed.
   *
   * The folder, its child folders, and its photos keep their elements. The directory gets the
   * name of the folder element below the destination directory. A mounted file whose recorded
   * path is not below the root directory keeps its path; the scan places it.
   *
   * @param directory The relative path of a mounted folder of the mount; not empty. The caller
   *        ran MountFolderMoveRefusal for the two paths.
   * @param destination_directory The relative path of the destination folder; empty for the
   *        mount root. Its directory exists (the caller checked it).
   * @param destination_folder_id The folder element of @p destination_directory.
   */
  [[nodiscard]] auto MoveFolder(const std::wstring& directory,
                                const std::wstring& destination_directory,
                                sl_element_id_t     destination_folder_id) -> MountFolderMoveResult;

 private:
  MountStore&              mounts_;
  SleeveServiceImpl&       sleeve_service_;
  ImagePoolService&        image_pool_service_;
  const MountFileCommands& commands_;
  const MountRootRecord&   mount_;
};

}  // namespace altraw
