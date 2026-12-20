//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QStringList>
#include <vector>

#include "app/mount_file_operation.hpp"
#include "type/type.hpp"

/**
 * @file
 * @brief The result of a move of mounted photos to a folder of their mount (Mounted File
 *        Operations Plan, FO5), its reason names, and the result messages of plan section 2.3.
 */

namespace altraw::ui {

/**
 * @brief What one move request of FolderController::StartMoveMountedPhotos did. Each photo of the
 *        request is in one of the three lists. Filled on the UI thread before the worker starts
 *        (the locked photos) and on the worker (the other two lists), and read on the UI thread
 *        after the worker ended; the two threads never share it.
 */
struct MountedPhotoMove {
  /// The photos whose file is in the directory of the destination folder now.
  std::vector<sl_element_id_t>  moved_element_ids;
  /// The photos that stay, with the reason of MountService::MoveFiles, in the order of the
  /// request.
  std::vector<MountFileFailure> failures;
  /// The photos that a running task locks (InteractionCapability::DeleteImages). No command ran
  /// for them.
  std::vector<sl_element_id_t>  locked_element_ids;
};

/// The name of @p reason in the result of `library.mount.move`: `file_changed`, `file_stays`,
/// `name_taken`, `other_volume`, `not_in_mount`, `photo_is_missing`, `already_in_folder`.
[[nodiscard]] auto MountFileFailureReasonName(MountFileFailureReason reason) -> const char*;

/**
 * @brief The messages of @p move (plan section 2.3), one for each result, in the order: moved
 *        photos, a taken name, files that changed on the disk, another volume, files that the
 *        command left in place, photos that are not present photos of the mount, locked photos.
 *
 * A photo that is in the destination folder already (kAlreadyInFolder) has no message: it is
 * where the user wants it. Empty when @p move has no other photo.
 */
[[nodiscard]] auto MountedPhotoMoveMessages(const MountedPhotoMove& move) -> QStringList;

}  // namespace altraw::ui
