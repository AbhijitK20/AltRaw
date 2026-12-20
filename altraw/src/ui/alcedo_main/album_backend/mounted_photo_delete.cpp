//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "ui/alcedo_main/album_backend/mounted_photo_delete.hpp"

#include <QVariantMap>
#include <algorithm>
#include <map>
#include <utility>

#include "ui/alcedo_main/i18n.hpp"

namespace altraw::ui {

namespace {

/// The name of the trash of the platform in a message.
auto TrashName() -> QString {
#ifdef _WIN32
  return Tr("Recycle Bin");
#else
  return Tr("Trash");
#endif
}

auto CountOf(std::span<const MountedFileStay> stays, MountedFileStayReason reason) -> qsizetype {
  return std::count_if(stays.begin(), stays.end(),
                       [reason](const MountedFileStay& stay) { return stay.reason == reason; });
}

/// The mount of each id of @p element_ids that a mount of @p summaries lists, in ascending
/// mount id order with the ids of a mount in the order of the request. The other ids go to
/// @p unlisted.
auto GroupByMount(const std::vector<MountSummary>& summaries,
                  std::span<const sl_element_id_t> element_ids,
                  std::vector<sl_element_id_t>&    unlisted)
    -> std::map<mount_id_t, std::vector<sl_element_id_t>> {
  std::map<mount_id_t, std::vector<sl_element_id_t>> groups;
  for (const auto element_id : element_ids) {
    const auto mount =
        std::find_if(summaries.begin(), summaries.end(), [element_id](const MountSummary& summary) {
          // MountSummary: both lists are in ascending element id order.
          return std::binary_search(summary.present_element_ids.begin(),
                                    summary.present_element_ids.end(), element_id) ||
                 std::binary_search(summary.missing_element_ids.begin(),
                                    summary.missing_element_ids.end(), element_id);
        });
    if (mount == summaries.end()) {
      unlisted.push_back(element_id);
    } else {
      groups[mount->record.id].push_back(element_id);
    }
  }
  return groups;
}

}  // namespace

auto MountedFileRuleFromName(const QString& name) -> std::optional<MountedFileRule> {
  if (name == QStringLiteral("keep")) {
    return MountedFileRule::kKeep;
  }
  if (name == QStringLiteral("trash")) {
    return MountedFileRule::kTrash;
  }
  if (name == QStringLiteral("permanent")) {
    return MountedFileRule::kPermanent;
  }
  return std::nullopt;
}

auto MountedFileStayReasonName(MountedFileStayReason reason) -> const char* {
  switch (reason) {
    case MountedFileStayReason::kFileChanged:
      return "file_changed";
    case MountedFileStayReason::kFileStays:
      return "file_stays";
    case MountedFileStayReason::kMountOffline:
      return "mount_offline";
    case MountedFileStayReason::kStorageFailure:
      return "storage_failure";
  }
  return "storage_failure";
}

auto DeleteMountedPhotoFiles(MountService& mounts, std::span<const sl_element_id_t> element_ids,
                             MountFileDisposal           disposal,
                             const MountEditDataRemoval& remove_edit_data) -> MountedPhotoDeletion {
  MountedPhotoDeletion deletion;
  const auto groups = GroupByMount(mounts.ListMounts(), element_ids, deletion.unlisted_element_ids);
  for (const auto& [mount_id, ids] : groups) {
    deletion.mount_ids.push_back(mount_id);
    const auto keep_all = [&deletion, &ids](MountedFileStayReason reason) {
      for (const auto element_id : ids) {
        deletion.stays.push_back({element_id, reason});
      }
    };
    try {
      auto result = mounts.DeleteFiles({.mount_id         = mount_id,
                                        .element_ids      = ids,
                                        .disposal         = disposal,
                                        .remove_edit_data = remove_edit_data});
      deletion.removed_element_ids.insert(deletion.removed_element_ids.end(),
                                          result.element_ids.begin(), result.element_ids.end());
      deletion.removed_image_ids.insert(deletion.removed_image_ids.end(), result.image_ids.begin(),
                                        result.image_ids.end());
      for (const auto& failure : result.failures) {
        switch (failure.reason) {
          case MountFileFailureReason::kFileChanged:
            deletion.stays.push_back({failure.element_id, MountedFileStayReason::kFileChanged});
            break;
          case MountFileFailureReason::kFileStays:
            deletion.stays.push_back({failure.element_id, MountedFileStayReason::kFileStays});
            break;
          default:
            // kNotInMount: the photo left the mount after the ListMounts read. The other
            // reasons belong to a move.
            deletion.unlisted_element_ids.push_back(failure.element_id);
            break;
        }
      }
    } catch (const MountOperationError& e) {
      if (e.Code() == MountError::kDirectoryUnreachable) {
        keep_all(MountedFileStayReason::kMountOffline);
      } else {
        keep_all(MountedFileStayReason::kStorageFailure);
        deletion.storage_errors.push_back(std::current_exception());
      }
    } catch (const std::exception&) {
      keep_all(MountedFileStayReason::kStorageFailure);
      deletion.storage_errors.push_back(std::current_exception());
    }
  }
  return deletion;
}

auto MountedFileStayMessages(std::span<const MountedFileStay> stays, MountFileDisposal disposal)
    -> QStringList {
  QStringList messages;
  if (const auto count = CountOf(stays, MountedFileStayReason::kFileStays); count > 0) {
    if (disposal == MountFileDisposal::kTrash) {
      messages.push_back(
          count == 1 ? Tr("The file could not be moved to the %1. Select \"Delete permanently\" "
                          "to delete it.")
                           .arg(TrashName())
                     : Tr("%1 files could not be moved to the %2. Select \"Delete permanently\" "
                          "to delete them.")
                           .arg(count)
                           .arg(TrashName()));
    } else {
      messages.push_back(count == 1 ? Tr("The file could not be deleted. Another application "
                                         "uses it, or the folder is read-only.")
                                    : Tr("%1 files could not be deleted. Another application "
                                         "uses them, or the folder is read-only.")
                                          .arg(count));
    }
  }
  if (const auto count = CountOf(stays, MountedFileStayReason::kFileChanged); count > 0) {
    messages.push_back(count == 1 ? Tr("The file changed on the disk. The folder is read again. "
                                       "Try the delete again.")
                                  : Tr("%1 files changed on the disk. The folder is read again. "
                                       "Try the delete again.")
                                        .arg(count));
  }
  if (CountOf(stays, MountedFileStayReason::kMountOffline) > 0) {
    messages.push_back(Tr("The folder is offline. No file was deleted."));
  }
  if (CountOf(stays, MountedFileStayReason::kStorageFailure) > 0) {
    messages.push_back(Tr("The change could not be stored."));
  }
  return messages;
}

auto MountedFileStayList(std::span<const MountedFileStay> stays) -> QVariantList {
  QVariantList list;
  list.reserve(static_cast<qsizetype>(stays.size()));
  for (const auto& stay : stays) {
    list.push_back(QVariantMap{
        {QStringLiteral("elementId"), static_cast<uint>(stay.element_id)},
        {QStringLiteral("reason"), QString::fromLatin1(MountedFileStayReasonName(stay.reason))}});
  }
  return list;
}

}  // namespace altraw::ui
