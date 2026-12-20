//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>
#include <cstdint>
#include <exception>
#include <optional>
#include <span>
#include <vector>

#include "app/mount_file_operation.hpp"
#include "app/mount_service.hpp"
#include "type/type.hpp"

/**
 * @file
 * @brief The mounted part of a photo delete of the Library (Mounted File Operations Plan, FO3):
 *        the rule of a request, the call of MountService::DeleteFiles for each mount, and the
 *        result messages of plan section 2.1.
 */

namespace altraw::ui {

/// What a delete from the library does with the file of a mounted photo.
enum class MountedFileRule : std::uint8_t {
  /// The mounted photo and its file stay. The rule of each caller that names no rule.
  kKeep,
  /// The file moves to the trash of the operating system, and the photo leaves the project. A
  /// file that the trash does not take stays with its photo.
  kTrash,
  /// The file is deleted from the disk, and the photo leaves the project.
  kPermanent,
};

/// The rule with the name @p name (`keep`, `trash`, `permanent`); nothing for another text.
[[nodiscard]] auto MountedFileRuleFromName(const QString& name) -> std::optional<MountedFileRule>;

/// Why the file of one mounted photo of a delete stays.
enum class MountedFileStayReason : std::uint8_t {
  /// MountFileFailureReason::kFileChanged: the file is not the file of the source record. No
  /// command ran.
  kFileChanged,
  /// MountFileFailureReason::kFileStays: the command ran, and the file is at its path.
  kFileStays,
  /// The root directory of the mount is unreachable or on another volume. No command ran.
  kMountOffline,
  /// The library change of the mount failed (MountError::kStorageFailure) or the mount is gone.
  kStorageFailure,
};

/// The name of @p reason in the delete result and in automation: `file_changed`, `file_stays`,
/// `mount_offline`, `storage_failure`.
[[nodiscard]] auto MountedFileStayReasonName(MountedFileStayReason reason) -> const char*;

/// One mounted photo that a delete kept, with the reason.
struct MountedFileStay {
  sl_element_id_t       element_id = 0;
  MountedFileStayReason reason     = MountedFileStayReason::kFileStays;

  auto                  operator==(const MountedFileStay&) const -> bool = default;
};

/**
 * @brief What the mounted part of one delete job did. Produced on the worker of the delete and
 *        read on the UI thread after the worker ended; the two threads never share it.
 */
struct MountedPhotoDeletion {
  /// The photos that left the project, with the image of each at the same index (0 for none).
  /// MountService removed their source records, Image rows, and edit data.
  std::vector<sl_element_id_t>    removed_element_ids;
  std::vector<image_id_t>         removed_image_ids;
  /// The photos that stay, in ascending mount id order, then in the order of the request.
  std::vector<MountedFileStay>    stays;
  /// The ids of the request that no mount lists (a mounted file with no source record). No
  /// command ran for them.
  std::vector<sl_element_id_t>    unlisted_element_ids;
  /// Each mount that had a photo of the request, in ascending order. The caller requests a scan
  /// of each.
  std::vector<mount_id_t>         mount_ids;
  /// The exception of each mount whose library change failed, for the error record (#1304).
  std::vector<std::exception_ptr> storage_errors;
};

/**
 * @brief Delete the files of the mounted photos @p element_ids and remove each photo whose file
 *        is gone from the project: one MountService::DeleteFiles call for each mount, in
 *        ascending mount id order.
 *
 * The mount of a photo comes from MountService::ListMounts at the time of the call. A
 * MountOperationError of one mount ends that mount only: each of its photos is in
 * MountedPhotoDeletion::stays, with kMountOffline for kDirectoryUnreachable and kStorageFailure
 * for the other codes.
 *
 * The function requests no scan and removes no thumbnail state; the caller does both on the UI
 * thread. Blocks for the length of the file commands: call it from the delete worker, while a
 * MountScanHold keeps the scans stopped.
 *
 * @param disposal MountFileDisposal::kTrash or kPermanent.
 * @param remove_edit_data MountFileDeleteRequest::remove_edit_data.
 */
[[nodiscard]] auto DeleteMountedPhotoFiles(MountService&                    mounts,
                                           std::span<const sl_element_id_t> element_ids,
                                           MountFileDisposal                disposal,
                                           const MountEditDataRemoval&      remove_edit_data)
    -> MountedPhotoDeletion;

/**
 * @brief The messages of a delete for the photos of @p stays (plan section 2.1), one for each
 *        result, in the order: files that stay after the command, files that changed on the disk,
 *        an offline mount, a failed library change. Empty when @p stays is empty.
 *
 * The message of kFileStays names the trash of the platform for @p disposal kTrash, and the
 * reasons of a failed permanent delete for kPermanent.
 */
[[nodiscard]] auto MountedFileStayMessages(std::span<const MountedFileStay> stays,
                                           MountFileDisposal                disposal) -> QStringList;

/// @p stays as the `fileFailures` list of the delete result: maps `{elementId, reason}` with the
/// name of MountedFileStayReasonName.
[[nodiscard]] auto MountedFileStayList(std::span<const MountedFileStay> stays) -> QVariantList;

}  // namespace altraw::ui
