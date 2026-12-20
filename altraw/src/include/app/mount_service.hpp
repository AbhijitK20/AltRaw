//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "app/image_pool_service.hpp"
#include "app/mount_file_importer.hpp"
#include "app/mount_file_operation.hpp"
#include "app/sleeve_service.hpp"
#include "sleeve/storage.hpp"
#include "type/mount_records.hpp"
#include "type/type.hpp"
#include "utils/file/mount_directory_listing.hpp"
#include "utils/file/volume_identity.hpp"

namespace altraw {

/// Why a mount operation was refused or failed (Mounted Folder Plan, section 6.2).
enum class MountError : std::uint8_t {
  /// The directory is inside a mounted directory, or contains one (D12).
  kNestedMount,
  /// The directory does not exist, or is not a directory.
  kDirectoryUnreachable,
  /// No mount has the id.
  kUnknownMount,
  /// A storage write failed.
  kStorageFailure,
  /// The element is not a mounted photo whose file is missing (Locate).
  kPhotoIsNotMissing,
  /// The file is not below the root directory of the mount of the photo (Locate).
  kFileOutsideMount,
  /// The file is below the root directory, but a scan does not list it: an unsupported type, a
  /// name or a directory that starts with a period, or a link on the way (Locate).
  kFileIsNotListed,
  /// Another photo of the mount has the file as its present source (Locate).
  kFileHasPhoto,
  /// The file could not be read (Locate).
  kFileUnreadable,
  /// The folder is not a mounted folder of the mount of the request (MoveFiles, MoveFolder,
  /// ReadFileIdsBelowFolder), or it is the root folder as the source of MoveFolder.
  kFolderNotInMount,
};

/// The error of a refused or failed mount operation.
class MountOperationError : public std::runtime_error {
 public:
  MountOperationError(MountError code, const std::string& message)
      : std::runtime_error(message), code_(code) {}

  [[nodiscard]] auto Code() const -> MountError { return code_; }

 private:
  MountError code_;
};

/// Whether the root directory of a mount was reachable at its last scan of this session.
enum class MountReachability : std::uint8_t {
  /// No scan of the mount ran since the project opened.
  kNotScanned,
  kOnline,
  /// The last scan found the root directory unreachable (D5).
  kOffline,
};

/// One mount as ListMounts reads it. The Disk section of the Collections panel groups the
/// mounts by `record.volume_identity`, and a mount with an empty identity by
/// @ref volume_mount_point (#1076).
struct MountSummary {
  /// The stored mount. `record.volume_name` is the last read name of the volume; it stays while
  /// the volume is offline.
  MountRootRecord       record;
  MountReachability     reachability = MountReachability::kNotScanned;
  /// The mount point of the volume (a drive such as `E:\` on Windows, the mount path on macOS
  /// and Linux), as the last scan of this session read it. Empty while @ref reachability is not
  /// kOnline.
  std::filesystem::path volume_mount_point;
  /// Mounted files whose source record is present.
  std::size_t       present_count = 0;
  /// Mounted files whose source record is missing.
  std::size_t       missing_count = 0;
  /// The mounted files whose source record is present, in ascending element id order. The
  /// Library disables Remove from Library for them (Mounted Folder Plan, section 2.3).
  std::vector<sl_element_id_t> present_element_ids = {};
  /// The mounted files whose source record is missing, in ascending element id order. Their
  /// tiles show the missing state.
  std::vector<sl_element_id_t> missing_element_ids = {};
};

/// How a scan ended.
enum class MountScanStatus : std::uint8_t {
  /// Each change of the listing is stored.
  kComplete,
  /// The root directory is unreachable. Nothing changed (D5).
  kOffline,
  /// The stop request ended the scan. The completed batches stay; the next scan finds the rest.
  kCanceled,
  /// A storage write failed in the batch MountScanResult::failed_batch. The completed batches
  /// stay; the next scan computes the remaining changes again.
  kStorageFailure,
};

/// The result of one scan. The counts are those of the stored batches.
struct MountScanResult {
  MountScanStatus status                 = MountScanStatus::kComplete;
  std::size_t     imported_count         = 0;
  std::size_t     import_failed_count    = 0;
  std::size_t     moved_count            = 0;
  std::size_t     changed_in_place_count = 0;
  std::size_t     missing_count          = 0;
  std::size_t     returned_count         = 0;
  std::size_t     adopted_count          = 0;
  std::size_t     folders_added_count    = 0;
  std::size_t     folders_removed_count  = 0;
  std::size_t     unchanged_count        = 0;
  std::size_t     still_missing_count    = 0;
  /// Listed files whose fingerprint could not be read, in the comparison (see
  /// MountScanChangeList) or in a new file batch. They stay as they are for the next scan.
  std::size_t     unreadable_count       = 0;
  std::size_t     unverified_count       = 0;
  std::size_t     deferred_count         = 0;
  /// Files of the directory whose first and last blocks the scan read.
  std::size_t     fingerprint_read_count = 0;
  /// 1 for the batch of folder and record changes, 2 and up for the batches of new files; 0 when
  /// no batch failed.
  std::size_t     failed_batch           = 0;
  /// The error text of a failed batch.
  std::string     error;
  /// Each directory below the root directory that the listing of this scan found, as a relative
  /// path, without the root itself. Empty for kOffline and for a listing that the stop request
  /// ended. The directory watcher of the scan triggers registers these (Mounted Folder Plan,
  /// MF7).
  std::vector<std::wstring> listed_directories;
  /// The new root directory when the scan found the recorded volume under a new mount point
  /// (MountScanRequest::find_moved_volume) and relocated the root before the listing.
  std::optional<std::filesystem::path> relocated_root;
  /// True when the scan reached the volume and stored its new display name (#1088).
  bool                                 volume_name_updated = false;
};

/// The progress of the new file batches of one scan.
struct MountScanProgress {
  std::size_t new_files_total = 0;
  std::size_t new_files_done  = 0;
};

/// New files in one batch of a scan (Mounted Folder Plan, section 14).
inline constexpr std::size_t kMountScanNewFileBatchSize = 500;

/// One scan of one mount.
struct MountScanRequest {
  mount_id_t                                    mount_id       = 0;
  /// Imports the new files; required.
  MountFileImporter*                            importer       = nullptr;
  /// Optional. The scan reads it for each directory of the listing, before each fingerprint
  /// read, and before each new file batch. A batch that started its import completes, so a stop
  /// leaves each batch stored in full or not started.
  const std::atomic<bool>*                      stop_requested = nullptr;
  /// Optional. Called after the first batch for each file that changed in place, moved, or
  /// returned, so the thumbnail owner reads the file again.
  std::function<void(sl_element_id_t)>          invalidate_thumbnail;
  /// Optional. Called after the first batch and after each new file batch.
  std::function<void(const MountScanProgress&)> on_progress;
  std::size_t                                   new_file_batch_size = kMountScanNewFileBatchSize;
  /// When the root directory is unreachable and the mount has a volume identity, look for that
  /// volume under another mount point and relocate the root to the same path below it
  /// (Mounted Folder Plan, MF8). The scan of the project open sets it.
  bool                                          find_moved_volume   = false;
};

/// The mounted volumes for the volume search of MountScanRequest::find_moved_volume.
/// ListVolumeMountPoints in production; a test injects a list.
using VolumeMountPointList = std::function<std::vector<VolumeMountPoint>()>;

/// The volume identity of a directory in the form of ReadVolumeIdentity. ReadVolumeIdentity in
/// production; a test injects an identity.
using VolumeIdentityReader = std::function<std::string(const std::filesystem::path&)>;

/// The display name and the mount point of the volume of a directory. ReadVolumeLabel in
/// production; a test injects a label.
using VolumeLabelReader    = std::function<VolumeLabel(const std::filesystem::path&)>;

/// Removes the edit data (pipelines and edit history) of the photos that RemoveMissingPhotos or
/// DeleteFiles removed. PipelineMgmtService::DeletePipelines in production; MountService cannot
/// depend on PipelineMgmtService, which depends on ProjectService.
using MountEditDataRemoval = std::function<void(std::span<const sl_element_id_t>)>;

/// The photos that RemoveMissingPhotos removed.
struct MountMissingPhotoRemoval {
  std::vector<sl_element_id_t> element_ids;
  /// The image of each element of @ref element_ids, at the same index; 0 when it had none.
  std::vector<image_id_t>      image_ids;
};

/// A delete of the files of mounted photos of one mount (MountService::DeleteFiles).
struct MountFileDeleteRequest {
  mount_id_t                       mount_id = 0;
  /// The photos. An id that is not a mounted file of @ref mount_id is a failure of the result.
  std::span<const sl_element_id_t> element_ids;
  MountFileDisposal                disposal = MountFileDisposal::kTrash;
  /// Optional. Removes the edit data of the removed photos.
  MountEditDataRemoval             remove_edit_data;
};

/// A move of the files of mounted photos to a folder of their mount (MountService::MoveFiles).
struct MountFileMoveRequest {
  mount_id_t                       mount_id = 0;
  /// The photos. An id that is not a mounted file of @ref mount_id is a failure of the result.
  std::span<const sl_element_id_t> element_ids;
  /// The mount root folder or a mounted folder of @ref mount_id.
  sl_element_id_t                  destination_folder_id = 0;
};

/// A move of a mounted folder, with its directory, to another folder of its mount
/// (MountService::MoveFolder).
struct MountFolderMoveRequest {
  mount_id_t      mount_id              = 0;
  /// A mounted folder of @ref mount_id, not its root folder.
  sl_element_id_t folder_id             = 0;
  /// The mount root folder or a mounted folder of @ref mount_id.
  sl_element_id_t destination_folder_id = 0;
};

/**
 * @brief The mounts of one project: create, scan, and remove (Mounted Folder Plan, MF4), and the
 *        delete and the move of the files of mounted photos and the move of a mounted folder
 *        (Mounted File Operations Plan).
 *
 * @details A mount binds a new collection to a disk directory. The collection is always a child of
 * the library root: an ordinary collection never holds a mount (#1076), so the Collections
 * section holds the rows that the user arranges and the Disk section the rows that follow the
 * disk. A scan makes the collection equal
 * to the directory in one direction, from the disk to the library: folders follow the directory
 * tree, a moved file keeps its element, a new file is imported by reference, and a file that is
 * gone becomes missing. A scan, Locate, and each mount command never write, rename, move, or
 * delete a file of the directory; they open files only for the fingerprint read (read only,
 * shared).
 *
 * DeleteFiles and MoveFiles are the two operations that change a file of the directory. They give
 * a command of MountFileCommands to the operating system, read the disk again, and change the
 * library only from the comparison of that read with their records (the comparison and the apply
 * step of the scan). MoveFolder is the one operation that moves a directory: one command, then a
 * read of the old path and of the new path, then the write of the folder element and of the
 * recorded paths. The disk stays the only source of the structure.
 *
 * Owners: the sleeve tree through SleeveServiceImpl (the scan entry, one `fs_lock_` scope for
 * each batch), `Image.image_path` through ImagePoolService, and the MountRoot and SourceFile rows
 * through MountStore. ProjectService creates the service with the project and ends it with the
 * project.
 *
 * Write order of a batch: the sleeve tree, then `Image.image_path`, then the source records. The
 * relative path of a mounted file comes from `Image.image_path`, so an interrupted batch leaves a
 * state that the next scan completes (Mounted Folder Plan, MF4 completion record).
 *
 * Thread safety: the mutating operations run one at a time (one mutex). ScanMount blocks for the
 * length of the scan; call it from a worker thread. ListMounts reads storage and does not wait
 * for a scan.
 */
class MountService {
 public:
  /// @param list_volumes The mounted volumes; empty takes ListVolumeMountPoints.
  /// @param read_volume_identity The volume identity of a directory; empty takes
  ///        ReadVolumeIdentity.
  /// @param read_volume_label The name and the mount point of the volume of a directory; empty
  ///        takes ReadVolumeLabel.
  /// @param file_commands The commands of DeleteFiles, MoveFiles, and MoveFolder; an empty
  ///        member takes the
  ///        command of `utils/file/source_file_commands.hpp`.
  /// @throws std::invalid_argument when a service is null.
  MountService(std::shared_ptr<Storage> storage, std::shared_ptr<SleeveServiceImpl> sleeve_service,
               std::shared_ptr<ImagePoolService> image_pool_service,
               VolumeMountPointList              list_volumes         = {},
               VolumeIdentityReader              read_volume_identity = {},
               VolumeLabelReader                 read_volume_label    = {},
               MountFileCommands                 file_commands        = {});

  /**
   * @brief Bind a new collection in the library root to @p directory.
   *
   * The collection takes the name of the directory. The stored root directory is the canonical
   * path (`std::filesystem::canonical`), with the identity and the display name of its volume.
   * The first scan is a separate ScanMount call.
   *
   * @return The id of the new mount.
   * @throws MountOperationError with kDirectoryUnreachable, kNestedMount (the directory is, is
   *         inside, or contains a mounted directory), or kStorageFailure. A refused or failed
   *         call changes nothing.
   */
  auto CreateMount(const std::filesystem::path& directory) -> mount_id_t;

  /**
   * @brief List the root directory of a mount, compare it with the stored records, and apply the
   *        changes (Mounted Folder Plan, sections 2.4 and 2.6).
   *
   * Batch 1 holds the folder changes, the moved, adopted, changed, returned, and missing files.
   * Each later batch imports MountScanRequest::new_file_batch_size new files. Each batch is
   * stored before the next one starts.
   *
   * The comparison reads the fingerprint of a new file only when a lost record can pair with it
   * (BuildMountScanChangeList). Each other new file is read in the batch that imports it, so the
   * first scan of a directory stores its first photos after one batch of reads. A stop request
   * ends the scan within one fingerprint read plus the import of the current batch.
   *
   * The volume check comes before the listing: when the mount has a recorded volume identity
   * and the root directory has another identity (or none), the root is on another volume, and
   * the mount is offline (D5). Production case: on Linux or macOS the root is the mount point
   * of a volume, and after the volume is unmounted the empty mount point directory stays. A
   * listing of that directory would make each photo of the mount missing.
   *
   * A scan that reaches the volume stores the display name of the volume when it changed
   * (MountRootRecord::volume_name), before batch 1, and keeps its mount point for ListMounts.
   *
   * @return kOffline with no change when the root directory is unreachable or on another volume;
   *         kCanceled when the stop request ended the scan; kStorageFailure when a batch or the
   *         write of the volume name failed (MountScanResult::failed_batch is 0 for the name).
   * @throws MountOperationError with kUnknownMount; std::invalid_argument when the request has
   *         no importer.
   */
  auto ScanMount(const MountScanRequest& request) -> MountScanResult;

  /**
   * @brief Remove the mount @p mount_id. Each mounted file becomes an ordinary file with its
   *        current `Image.image_path`, its source record, and all its edits and marks; the
   *        mounted folders and the MountRoot row are removed (D11).
   * @throws MountOperationError with kUnknownMount or kStorageFailure.
   */
  void RemoveMount(mount_id_t mount_id);

  /**
   * @brief Bind the mount @p mount_id to the new location @p directory of its root directory
   *        (Locate Folder; Mounted Folder Plan, MF8).
   *
   * The mount keeps each element. The stored root directory becomes the canonical path of
   * @p directory, the volume identity is read again, and the `Image.image_path` of each file of
   * the mount moves from the old root to the new root. The next scan compares the new location:
   * a file that is not there becomes missing, and a new file is imported.
   *
   * Write order: the MountRoot row, then `Image.image_path`. When the second write fails, the
   * next scan finds each file at the new location by its fingerprint (a move) and completes the
   * relocation.
   *
   * @throws MountOperationError with kUnknownMount, kDirectoryUnreachable, kNestedMount (the
   *         directory is, is inside, or contains the directory of another mount), or
   *         kStorageFailure. A refused call changes nothing.
   */
  void RelocateRoot(mount_id_t mount_id, const std::filesystem::path& directory);

  /**
   * @brief Take @p file as the source of the missing mounted photo @p element_id (Locate;
   *        Mounted Folder Plan, MF8).
   *
   * The file must be below the root directory of the mount of the photo, be a file that a scan
   * lists, and be the present source of no other photo of the mount. The photo keeps its
   * element, edit history, marks, and collection links. It gets the file name, the home link in
   * the folder of the file's directory (a missing folder is added), `Image.image_path`, and the
   * source values of the file; the fingerprint can be different from the record.
   *
   * @throws MountOperationError with kPhotoIsNotMissing, kFileOutsideMount, kFileIsNotListed,
   *         kFileHasPhoto, kFileUnreadable, or kStorageFailure. A refused call changes nothing.
   */
  void LocateMissingFile(sl_element_id_t element_id, const std::filesystem::path& file);

  /**
   * @brief Remove each missing photo of the mount @p mount_id from the project: the element,
   *        its links, its source record, its Image row, and through @p remove_edit_data its
   *        pipelines and edit history (Remove Missing Photos; Mounted Folder Plan, MF8).
   *
   * It removes no file from the disk. A present photo stays. DeleteFiles is the other removal
   * of mounted photos from the project; both remove a photo only while its source record is
   * missing.
   *
   * @return The removed photos; empty when the mount has no missing photo.
   * @throws MountOperationError with kUnknownMount, or kStorageFailure when the sleeve write
   *         failed (nothing is removed then).
   */
  auto RemoveMissingPhotos(mount_id_t mount_id, const MountEditDataRemoval& remove_edit_data)
      -> MountMissingPhotoRemoval;

  /**
   * @brief Delete the files of the mounted photos of @p request from the disk, and remove each
   *        photo whose file is gone from the project (Mounted File Operations Plan, FO2).
   *
   * Order: the volume check of the root directory; for each present photo the check of its file
   * against its source record and the command of MountFileDeleteRequest::disposal; the read of
   * the disk; the comparison (BuildMountScanChangeList with the records of the request); the
   * source records of the lost photos become missing; then the removal of RemoveMissingPhotos
   * for the missing photos of the request: the element, its links, its source record, its Image
   * row, and through `remove_edit_data` its pipelines and edit history.
   *
   * The result of each photo comes from the read of the disk. A photo whose file is gone is
   * removed, also when its command reported a failure. A photo whose file the read still finds
   * stays with kFileStays, also when its command reported success; with kTrash this is the
   * result on a volume with no trash. A photo that was missing before the call is removed with
   * no command. A file that does not have the byte size and the modification time of its record
   * gets no command (kFileChanged).
   *
   * The operation stores no record of its intent. When the application stops after a command,
   * the next scan finds the file missing, and RemoveMissingPhotos removes the photo.
   *
   * @return The removed photos and the failure of each other id of the request.
   * @throws MountOperationError with kUnknownMount; with kDirectoryUnreachable when the root
   *         directory is unreachable or on another volume (no command ran, nothing changed); or
   *         with kStorageFailure. After kStorageFailure the deleted files stay deleted, and the
   *         next scan reads the disk.
   *
   * Blocks for the length of the commands; call it from a worker thread.
   */
  auto DeleteFiles(const MountFileDeleteRequest& request) -> MountFileOperationResult;

  /**
   * @brief Move the files of the mounted photos of @p request to the directory of
   *        MountFileMoveRequest::destination_folder_id (Mounted File Operations Plan, FO2).
   *
   * Order: the volume check of the root directory; the destination directory exists; for each
   * present photo the check of its file against its source record and the exclusive move
   * command; the read of the source path and of the destination path; the comparison; then the
   * apply step for each moved photo: its home link and its element name, `Image.image_path`,
   * and its source record.
   *
   * A moved photo keeps its element, its image, its edit history, its marks, and its links to
   * ordinary collections. The file keeps its name. A move never replaces a file: a name that is
   * taken in the destination directory, or that another photo of the mount has as its recorded
   * path, gives kNameTaken. The result of each photo comes from the read of the disk, as in
   * DeleteFiles.
   *
   * The operation removes no mounted folder. The scan that the caller requests after the
   * operation removes a folder whose directory holds no supported image file.
   *
   * @return The moved photos and the failure of each other id of the request.
   * @throws MountOperationError with kUnknownMount, kFolderNotInMount, kDirectoryUnreachable
   *         (the root directory is unreachable or on another volume, or the destination
   *         directory does not exist; no command ran, nothing changed), or kStorageFailure.
   *         After kStorageFailure the moved files stay moved, and the next scan finds each
   *         photo at its new path by its fingerprint.
   *
   * Blocks for the length of the commands; call it from a worker thread.
   */
  auto MoveFiles(const MountFileMoveRequest& request) -> MountFileOperationResult;

  /**
   * @brief Move the mounted folder MountFolderMoveRequest::folder_id, with its directory, below
   *        the folder MountFolderMoveRequest::destination_folder_id of the same mount (Mounted
   *        File Operations Plan, FO6).
   *
   * Order: the two folders are folders of the mount; the destination is not the folder, a
   * folder below it, or its parent (no read of the disk before these checks); the volume check
   * of the root directory; the directory of the destination folder exists; the destination
   * folder has no child folder with the name; the path of the folder is a directory and no
   * link; MountFileCommands::move_directory_exclusive; the read of the two paths; then the apply
   * step: the folder element, then `Image.image_path` of each mounted file below the old
   * directory, present or missing.
   *
   * The folder, its child folders, and its photos keep their elements, so each photo keeps its
   * image, its edit history, its marks, and its links to ordinary collections. The directory
   * keeps the name of the folder. A move never merges two directories and never replaces an
   * entry. The check of each file against its source record does not run: the rename changes
   * no file, and the scan that the caller requests reads each file at its new path. The
   * operation reads no fingerprint, writes no source record, requests no scan, and stores no
   * record of its intent: when the application stops after the command, the next scan pairs
   * each file by its fingerprint.
   *
   * @return The status and, for kMoved, the count of the photos whose recorded path changed.
   *         Each status other than kMoved reports that the disk and the library are unchanged.
   * @throws MountOperationError with kUnknownMount, kFolderNotInMount (also for the root folder
   *         as the source), kDirectoryUnreachable (the root directory is unreachable or on
   *         another volume, or the directory of the destination folder does not exist; no
   *         command ran, nothing changed), or kStorageFailure. After kStorageFailure the
   *         directory stays moved, and the next scan reads the disk.
   *
   * Blocks for the length of the command; call it from a worker thread.
   */
  auto               MoveFolder(const MountFolderMoveRequest& request) -> MountFolderMoveResult;

  /**
   * @brief The element id of each mounted file whose home folder is @p folder_id or a mounted
   *        folder below it, in ascending order. The root folder gives each file that a folder
   *        of the mount holds.
   *
   * Reads the tree only; it does not wait for a running operation. The caller of MoveFolder
   * reads the task locks of these photos before the move (FP24).
   *
   * @throws MountOperationError with kUnknownMount or kFolderNotInMount.
   */
  [[nodiscard]] auto ReadFileIdsBelowFolder(mount_id_t mount_id, sl_element_id_t folder_id) const
      -> std::vector<sl_element_id_t>;

  /// Replace the commands of DeleteFiles, MoveFiles, and MoveFolder; an empty member takes the
  /// platform command. For a test of a caller that reaches the service through the project (the
  /// delete of the Library, automation): it sets a stand-in trash, so the test puts nothing into
  /// the trash of the user. Waits for a running operation.
  void SetFileCommandsForTesting(MountFileCommands file_commands);

  /// Every mount in ascending id order, with its reachability, the mount point of its volume,
  /// and its file counts.
  auto ListMounts() const -> std::vector<MountSummary>;

 private:
  /// What this session knows about a mount: the state of its last scan and, while it is
  /// kOnline, the mount point of its volume.
  struct MountSessionState {
    MountReachability     reachability = MountReachability::kNotScanned;
    std::filesystem::path volume_mount_point;
  };

  auto FindMount(mount_id_t mount_id) const -> MountRootRecord;
  /// Set a state other than kOnline; the mount point is cleared.
  void SetReachability(mount_id_t mount_id, MountReachability reachability);
  /// Set kOnline with @p mount_point as the mount point of the volume.
  void SetOnline(mount_id_t mount_id, std::filesystem::path mount_point);
  /// Read the label of the volume of the root of @p mount, set the mount kOnline with the mount
  /// point, and store the name when it differs from `mount.volume_name`.
  /// @return True when the name was stored.
  /// @throws std::runtime_error when the name write fails; the mount is kOnline then.
  auto RecordVolumeReached(const MountRootRecord& mount) -> bool;
  /// RelocateRoot with the operation lock held. Returns the stored canonical root.
  auto RelocateRootLocked(const MountRootRecord& mount, const std::filesystem::path& directory)
      -> std::filesystem::path;
  /// The same path as the root of @p mount below a mount point of its recorded volume; empty
  /// when no listed volume has the identity or no such directory exists.
  auto FindRootOnMovedVolume(const MountRootRecord& mount) const
      -> std::optional<std::filesystem::path>;
  /// False when the mount has a recorded volume identity and its root directory has another
  /// identity, or none (#1021).
  auto IsRootOnRecordedVolume(const MountRootRecord& mount) const -> bool;
  /// @throws MountOperationError with kDirectoryUnreachable when the root of @p mount is not a
  ///         directory of the recorded volume. A file operation gives no command then.
  void RequireReachableRoot(const MountRootRecord& mount) const;
  /// Remove the photos @p element_ids of the mount, whose source records are missing, from the
  /// project, with the operation lock held: the removal of RemoveMissingPhotos and DeleteFiles.
  /// @throws MountOperationError with kStorageFailure.
  auto RemoveMissingPhotosLocked(mount_id_t mount_id, std::span<const sl_element_id_t> element_ids,
                                 const MountEditDataRemoval& remove_edit_data)
      -> MountMissingPhotoRemoval;
  /// The listing of the root of @p mount, or a kRootUnreachable listing when the root is on
  /// another volume than the recorded one.
  auto ListRootOnRecordedVolume(const MountRootRecord&   mount,
                                const std::atomic<bool>* stop_requested) const
      -> MountDirectoryListing;

  std::shared_ptr<Storage>                          storage_;
  std::shared_ptr<SleeveServiceImpl>                sleeve_service_;
  std::shared_ptr<ImagePoolService>                 image_pool_service_;
  VolumeMountPointList                              list_volumes_;
  VolumeIdentityReader                              read_volume_identity_;
  VolumeLabelReader                                 read_volume_label_;
  MountFileCommands                                 file_commands_;

  /// Serializes CreateMount, ScanMount, RemoveMount, RelocateRoot, LocateMissingFile,
  /// RemoveMissingPhotos, DeleteFiles, MoveFiles, and MoveFolder.
  std::mutex                                        operation_mutex_;
  mutable std::mutex                                session_mutex_;
  std::unordered_map<mount_id_t, MountSessionState> session_states_;
};

}  // namespace altraw
