//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "ui/alcedo_main/album_backend/mounted_folder_move.hpp"

#include "ui/alcedo_main/i18n.hpp"

namespace altraw::ui {

auto MountedFolderMoveReasonName(const MountedFolderMove& move) -> const char* {
  if (move.photo_locked) {
    return "photo_locked";
  }
  switch (move.result.status) {
    case MountFolderMoveStatus::kMoved:
      return "";
    case MountFolderMoveStatus::kAlreadyInFolder:
      return "already_in_folder";
    case MountFolderMoveStatus::kIntoOwnSubtree:
      return "into_own_subtree";
    case MountFolderMoveStatus::kNameTaken:
      return "name_taken";
    case MountFolderMoveStatus::kOtherVolume:
      return "other_volume";
    case MountFolderMoveStatus::kFolderChanged:
      return "folder_changed";
    case MountFolderMoveStatus::kFolderStays:
      return "folder_stays";
  }
  return "folder_stays";
}

auto MountedFolderMoveMessage(const MountedFolderMove& move, const QString& folder_name)
    -> QString {
  if (move.photo_locked) {
    return Tr("The folder \"%1\" stays: a task uses a photo in it.").arg(folder_name);
  }
  switch (move.result.status) {
    case MountFolderMoveStatus::kMoved:
      return Tr("Moved the folder \"%1\".").arg(folder_name);
    case MountFolderMoveStatus::kAlreadyInFolder:
    case MountFolderMoveStatus::kIntoOwnSubtree:
      return {};
    case MountFolderMoveStatus::kNameTaken:
      return Tr("The folder \"%1\" stays: the destination has a folder with the same name.")
          .arg(folder_name);
    case MountFolderMoveStatus::kOtherVolume:
      return Tr("The folder \"%1\" stays: the destination is on another volume.").arg(folder_name);
    case MountFolderMoveStatus::kFolderChanged:
      return Tr("The folder \"%1\" changed on the disk. The mounted folder is read again. Try "
                "the move again.")
          .arg(folder_name);
    case MountFolderMoveStatus::kFolderStays:
      break;
  }
  return Tr("The folder \"%1\" could not be moved. An application uses a file in it, or the "
            "folder is read-only.")
      .arg(folder_name);
}

}  // namespace altraw::ui
