//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QString>

#include "app/mount_file_operation.hpp"

/**
 * @file
 * @brief The result of a move of a mounted folder to another folder of its mount (Mounted File
 *        Operations Plan, section 2.3a), its reason names, and its result message.
 */

namespace altraw::ui {

/**
 * @brief What one request of FolderController::StartMoveMountedFolder did. Written on the UI
 *        thread (the lock read) or on the worker (the result of MountService::MoveFolder), and
 *        read on the UI thread after the worker ended; the two threads never share it.
 */
struct MountedFolderMove {
  /// The result of MountService::MoveFolder. kFolderStays with a photo count of 0 when no
  /// command ran because of @ref photo_locked.
  MountFolderMoveResult result;
  /// A running task locks a photo of the folder or of a folder below it
  /// (InteractionCapability::DeleteImages). MountService::MoveFolder did not run.
  bool                  photo_locked = false;

  /// True when the directory and the folder moved.
  [[nodiscard]] auto    Moved() const -> bool {
    return !photo_locked && result.status == MountFolderMoveStatus::kMoved;
  }
};

/// The reason of @p move in the result of `library.mount.move_folder`: `photo_locked`,
/// `already_in_folder`, `into_own_subtree`, `name_taken`, `other_volume`, `folder_changed`, or
/// `folder_stays`. An empty text when the folder moved.
[[nodiscard]] auto MountedFolderMoveReasonName(const MountedFolderMove& move) -> const char*;

/**
 * @brief The message of @p move for the folder with the name @p folder_name (plan section 2.3a).
 *
 * Empty for kAlreadyInFolder (the folder is where the request wants it) and for kIntoOwnSubtree
 * (the Collections panel gives no such destination).
 */
[[nodiscard]] auto MountedFolderMoveMessage(const MountedFolderMove& move,
                                            const QString&           folder_name) -> QString;

}  // namespace altraw::ui
