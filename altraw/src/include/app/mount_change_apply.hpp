//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <filesystem>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "app/image_pool_service.hpp"
#include "app/mount_scan_change_list.hpp"
#include "app/sleeve_service.hpp"
#include "storage/store/mount/mount_store.hpp"
#include "type/mount_records.hpp"
#include "type/source_file_record.hpp"
#include "type/type.hpp"

/**
 * @file
 * @brief The apply step of a mount: the writes that make the library equal to a change list.
 *
 * @details A scan of a mount and the file operations of MountService (delete, move) call the same
 * step, so one rule set writes the tree, `Image.image_path`, and the source records of a mounted
 * file (Mounted Folder Plan, P2; Mounted File Operations Plan, FP2).
 */

namespace altraw {

/// The parent directory of a relative path of a mount; empty for a file of the mount root.
[[nodiscard]] auto MountParentDirectory(const std::wstring& relative_path) -> std::wstring;

/// The last element name of a relative path of a mount.
[[nodiscard]] auto MountLastName(const std::wstring& relative_path) -> std::wstring;

/// The root directory plus a relative path, with the separator of the platform. An empty relative
/// path gives the root.
[[nodiscard]] auto MountPathBelowRoot(const std::filesystem::path& root,
                                      const std::wstring& relative_path) -> std::filesystem::path;

/// A present source record of @p element_id with the values of a listed file.
[[nodiscard]] auto PresentSourceRecord(sl_element_id_t              element_id,
                                       const MountScanSourceValues& values) -> SourceFileRecord;

/// @throws std::runtime_error when @p sync reports that the sleeve tree was not written.
void               RequireMountTreeSynced(const SyncResult& sync);

/**
 * @brief Write `Image.image_path` and the file name of each image of @p locations below @p root,
 *        in one pool sync.
 * @param locations The image and its relative path below @p root.
 * @throws std::runtime_error when an Image row was not written.
 */
void               WriteMountImageLocations(ImagePoolService&            image_pool_service,
                                            const std::filesystem::path& root,
                                            const std::vector<std::pair<image_id_t, std::wstring>>& locations);

/// One stored mounted file that a change list can name: its image and its source record.
struct MountAppliedFile {
  image_id_t       image_id = 0;
  /// The stored record, or a record with zero values when a batch stopped before the record was
  /// written. A zero record matches no listed file, so the file is changed in place or missing.
  SourceFileRecord source;
};

/**
 * @brief The stored values that ApplyMountChanges reads for the elements of a change list.
 *
 * A point-in-time read of one scan or one file operation. The caller reads it before the
 * comparison and drops it after the apply step.
 */
struct MountApplyRecords {
  /// Each mounted file that the change list can name in `moved` or `missing`.
  std::unordered_map<sl_element_id_t, MountAppliedFile> files;
  /// The image of each ordinary file that the change list can name in `adopted`.
  std::unordered_map<sl_element_id_t, image_id_t>       ordinary_images;
};

/**
 * @brief Apply the folder changes and the moved, adopted, changed, returned, and missing files of
 *        @p changes to the mount @p mount.
 *
 * Write order: the sleeve tree (SleeveServiceImpl::ApplyMountTreeChanges), then
 * `Image.image_path` (ImagePoolService), then the source records (MountStore). The relative path
 * of a mounted file comes from `Image.image_path`, so a failure between two writes leaves a state
 * that the next scan completes.
 *
 * The function does not import `new_files` and `unread_new_files`; the scan imports them in its
 * later batches. A caller that applies a part of a change list passes a list with that part only.
 *
 * @param records The stored values of each element of `moved`, `missing`, and `adopted`.
 * @throws std::runtime_error when a write failed; std::out_of_range when @p records lacks an
 *         element of the lists above. The completed writes stay.
 *
 * Thread safety: the caller holds the operation lock of MountService.
 */
void ApplyMountChanges(MountStore& mounts, SleeveServiceImpl& sleeve_service,
                       ImagePoolService& image_pool_service, const MountRootRecord& mount,
                       const MountScanChangeList& changes, const MountApplyRecords& records);

}  // namespace altraw
