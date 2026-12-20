//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "ui/alcedo_main/album_backend/mounted_photo_move.hpp"

#include <algorithm>
#include <initializer_list>

#include "ui/alcedo_main/i18n.hpp"

namespace altraw::ui {

namespace {

auto CountOf(const MountedPhotoMove& move, std::initializer_list<MountFileFailureReason> reasons)
    -> qsizetype {
  return std::count_if(move.failures.begin(), move.failures.end(),
                       [&reasons](const MountFileFailure& failure) {
                         return std::find(reasons.begin(), reasons.end(), failure.reason) !=
                                reasons.end();
                       });
}

}  // namespace

auto MountFileFailureReasonName(MountFileFailureReason reason) -> const char* {
  switch (reason) {
    case MountFileFailureReason::kFileChanged:
      return "file_changed";
    case MountFileFailureReason::kFileStays:
      return "file_stays";
    case MountFileFailureReason::kNameTaken:
      return "name_taken";
    case MountFileFailureReason::kOtherVolume:
      return "other_volume";
    case MountFileFailureReason::kNotInMount:
      return "not_in_mount";
    case MountFileFailureReason::kPhotoIsMissing:
      return "photo_is_missing";
    case MountFileFailureReason::kAlreadyInFolder:
      return "already_in_folder";
  }
  return "file_stays";
}

auto MountedPhotoMoveMessages(const MountedPhotoMove& move) -> QStringList {
  QStringList messages;
  if (const auto count = static_cast<qsizetype>(move.moved_element_ids.size()); count > 0) {
    messages.push_back(count == 1 ? Tr("Moved 1 photo.") : Tr("Moved %1 photos.").arg(count));
  }
  if (const auto count = CountOf(move, {MountFileFailureReason::kNameTaken}); count > 0) {
    messages.push_back(count == 1
                           ? Tr("The file stays: the folder has a file with the same name.")
                           : Tr("%1 files stay: the folder has a file with the same name.")
                                 .arg(count));
  }
  if (const auto count = CountOf(move, {MountFileFailureReason::kFileChanged}); count > 0) {
    messages.push_back(count == 1 ? Tr("The file changed on the disk. The folder is read again. "
                                       "Try the move again.")
                                  : Tr("%1 files changed on the disk. The folder is read again. "
                                       "Try the move again.")
                                        .arg(count));
  }
  if (const auto count = CountOf(move, {MountFileFailureReason::kOtherVolume}); count > 0) {
    messages.push_back(count == 1 ? Tr("The file stays: the folder is on another volume.")
                                  : Tr("%1 files stay: the folder is on another volume.").arg(count));
  }
  if (const auto count = CountOf(move, {MountFileFailureReason::kFileStays}); count > 0) {
    messages.push_back(count == 1 ? Tr("The file could not be moved. Another application uses "
                                       "it, or the folder is read-only.")
                                  : Tr("%1 files could not be moved. Another application uses "
                                       "them, or the folder is read-only.")
                                        .arg(count));
  }
  if (const auto count = CountOf(move, {MountFileFailureReason::kNotInMount,
                                        MountFileFailureReason::kPhotoIsMissing});
      count > 0) {
    messages.push_back(count == 1 ? Tr("1 photo is not in this mounted folder and stays.")
                                  : Tr("%1 photos are not in this mounted folder and stay.")
                                        .arg(count));
  }
  if (const auto count = static_cast<qsizetype>(move.locked_element_ids.size()); count > 0) {
    messages.push_back(count == 1 ? Tr("1 photo stays while a task changes it.")
                                  : Tr("%1 photos stay while a task changes them.").arg(count));
  }
  return messages;
}

}  // namespace altraw::ui
