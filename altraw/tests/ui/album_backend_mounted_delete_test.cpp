//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// Mounted File Operations Plan, FO3 (#1623): the delete of the Library with a mounted file rule,
// from LibraryMutationOperations::StartDeleteTargetsAsUser to the files of the mounted directory,
// in an ApplicationModuleHost with a real project, a real scan coordinator, and real files.
//
// The permanent delete is the platform command. The trash is a stand-in that the test sets
// through MountService::SetFileCommandsForTesting, so a test puts nothing into the trash of the
// user; SourceFileCommandsTest covers the platform trash.

#include <gtest/gtest.h>

#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <algorithm>
#include <filesystem>
#include <vector>

#include "app/mount_file_operation.hpp"
#include "app/mount_service.hpp"
#include "ui/album_backend_test_fixture.hpp"
#include "ui/alcedo_main/album_backend/image_controller.hpp"
#include "ui/alcedo_main/album_backend/import_export.hpp"
#include "ui/alcedo_main/album_backend/library_module.hpp"
#include "ui/alcedo_main/album_backend/library_mutation_operations.hpp"
#include "ui/alcedo_main/album_backend/mount_scan_coordinator.hpp"
#include "ui/alcedo_main/album_backend/mounted_photo_delete.hpp"
#include "ui/mounted_library_fixture.hpp"

namespace altraw::ui::test {
namespace {

namespace stdfs = std::filesystem;

auto TargetOf(sl_element_id_t element_id) -> QVariantMap {
  return QVariantMap{{"elementId", static_cast<uint>(element_id)}};
}

auto IdsOf(const QVariant& list) -> std::vector<sl_element_id_t> {
  std::vector<sl_element_id_t> ids;
  for (const QVariant& value : list.toList()) {
    ids.push_back(static_cast<sl_element_id_t>(value.toUInt()));
  }
  std::sort(ids.begin(), ids.end());
  return ids;
}

class MountedPhotoDeleteTest : public MountedLibraryFixture {
 protected:
  /// MountTrip, then the element of `Day1/b.jpg` (from the rows of its folder) and of `a.jpg`.
  /// The library root is the current folder at the end.
  void MountTripAndFindPhotos() {
    ASSERT_NO_FATAL_FAILURE(MountTrip());
    const auto present = Summary().present_element_ids;
    ASSERT_EQ(present.size(), 2u);
    Folders().SelectFolder(RowNamed("Day1")->value("folderId").toUInt());
    ASSERT_TRUE(WaitFor([this] { return backend_.library()->Thumbnails().size() == 1; }));
    b_id_ = static_cast<sl_element_id_t>(
        backend_.library()->Thumbnails().front().toMap().value("elementId").toUInt());
    ASSERT_TRUE(b_id_ == present[0] || b_id_ == present[1]);
    a_id_ = b_id_ == present[0] ? present[1] : present[0];
    Folders().SelectLibraryRoot();
    ASSERT_TRUE(WaitFor([this] { return Folders().CurrentFolderId() == 0; }));
    a_path_ = disk_ / "Trip" / "a.jpg";
    b_path_ = disk_ / "Trip" / "Day1" / "b.jpg";
  }

  /// Import one ordinary photo from outside the mounted directory; the library root shows it.
  void ImportOrdinaryPhoto() {
    ordinary_path_ = temp_dir_ / "Other" / "c.jpg";
    WriteJpeg(ordinary_path_, 3);
    backend_.import_export()->StartImport({PathToQString(ordinary_path_)});
    ASSERT_TRUE(WaitFor([this] {
      return !backend_.import_export()->ImportRunning() &&
             !backend_.mount_scans()->HasPendingScans() && ProjectPhotoCount() == 3 &&
             backend_.library()->Thumbnails().size() == 1;
    }));
    ordinary_id_ = static_cast<sl_element_id_t>(
        backend_.library()->Thumbnails().front().toMap().value("elementId").toUInt());
    ASSERT_NE(ordinary_id_, 0u);
    ASSERT_NE(ordinary_id_, a_id_);
    ASSERT_NE(ordinary_id_, b_id_);
  }

  /// The user delete of the image menu with the rule @p mounted_files (empty: no rule), to its
  /// DeleteImagesFinished result and the end of the scans that it requested.
  auto DeleteAsUser(const QVariantList& targets, const QString& mounted_files) -> QVariantMap {
    QSignalSpy finished(backend_.images(), &ImageController::DeleteImagesFinished);
    const QVariantMap started =
        mounted_files.isEmpty()
            ? backend_.library_mutations()->StartDeleteTargetsAsUser(targets)
            : backend_.library_mutations()->StartDeleteTargetsAsUser(targets, mounted_files);
    if (!started.value("started").toBool()) {
      ADD_FAILURE() << "The delete did not start: "
                    << started.value("message").toString().toStdString();
      return {};
    }
    if (!WaitFor([&finished] { return finished.count() > 0; }, 60000)) {
      ADD_FAILURE() << "The delete did not end.";
      return {};
    }
    const QVariantMap result = finished.takeFirst().at(0).toMap();
    EXPECT_TRUE(WaitFor([this] { return !backend_.mount_scans()->HasPendingScans(); }));
    // The end of the delete and of a scan start a count read, which carries the mount states.
    ProcessEvents(300);
    return result;
  }

  sl_element_id_t a_id_        = 0;
  sl_element_id_t b_id_        = 0;
  sl_element_id_t ordinary_id_ = 0;
  stdfs::path     a_path_;
  stdfs::path     b_path_;
  stdfs::path     ordinary_path_;
};

TEST_F(MountedPhotoDeleteTest, DeleteFromDiskRemovesTheMountedPhotoAndItsFile) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());

  const auto result = DeleteAsUser({TargetOf(a_id_)}, QStringLiteral("permanent"));

  EXPECT_TRUE(result.value("success").toBool()) << result.value("message").toString().toStdString();
  EXPECT_EQ(IdsOf(result.value("deletedElementIds")), std::vector{a_id_});
  EXPECT_TRUE(result.value("failedElementIds").toList().isEmpty());
  EXPECT_TRUE(result.value("fileFailures").toList().isEmpty());
  EXPECT_TRUE(result.value("fileMessages").toStringList().isEmpty());
  EXPECT_FALSE(stdfs::exists(a_path_));
  EXPECT_TRUE(stdfs::exists(b_path_));
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 1; }));
  const auto summary = Summary();
  EXPECT_EQ(summary.present_element_ids, std::vector{b_id_});
  EXPECT_EQ(summary.missing_count, 0u);
  EXPECT_FALSE(Folders().IsMountedPhoto(static_cast<uint>(a_id_)));

  // A scan after the delete finds the library equal to the directory.
  ASSERT_NO_FATAL_FAILURE(Synchronize());
  EXPECT_EQ(Summary().present_element_ids, std::vector{b_id_});
  EXPECT_EQ(Summary().missing_count, 0u);
  EXPECT_EQ(ProjectPhotoCount(), 1);
}

TEST_F(MountedPhotoDeleteTest, DeleteWithTheTrashRuleGivesTheFileToTheTrashCommandOnly) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  std::vector<stdfs::path> trashed;
  int                      permanent_calls = 0;
  MountFileCommands        commands;
  commands.move_to_trash = [&trashed](const stdfs::path& path) {
    trashed.push_back(path);
    return stdfs::remove(path);
  };
  commands.delete_permanently = [&permanent_calls](const stdfs::path&) {
    ++permanent_calls;
    return false;
  };
  Mounts().SetFileCommandsForTesting(commands);

  const auto result = DeleteAsUser({TargetOf(a_id_)}, QStringLiteral("trash"));

  EXPECT_EQ(IdsOf(result.value("deletedElementIds")), std::vector{a_id_});
  ASSERT_EQ(trashed.size(), 1u);
  EXPECT_TRUE(stdfs::equivalent(trashed.front().parent_path(), a_path_.parent_path()));
  EXPECT_EQ(trashed.front().filename(), a_path_.filename());
  EXPECT_EQ(permanent_calls, 0);
  EXPECT_FALSE(stdfs::exists(a_path_));
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 1; }));
}

TEST_F(MountedPhotoDeleteTest, DeleteWithTheKeepRuleLeavesTheMountedPhotoAndItsFile) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_NO_FATAL_FAILURE(ImportOrdinaryPhoto());
  int               command_calls = 0;
  MountFileCommands commands;
  commands.move_to_trash = commands.delete_permanently = [&command_calls](const stdfs::path&) {
    ++command_calls;
    return false;
  };
  Mounts().SetFileCommandsForTesting(commands);

  // A caller that names no rule: the mounted photo is kept, and the ordinary one is deleted.
  const auto result = DeleteAsUser({TargetOf(a_id_), TargetOf(ordinary_id_)}, QString());

  EXPECT_EQ(IdsOf(result.value("deletedElementIds")), std::vector{ordinary_id_});
  EXPECT_EQ(IdsOf(result.value("keptMountedElementIds")), std::vector{a_id_});
  EXPECT_TRUE(result.value("failedElementIds").toList().isEmpty());
  EXPECT_TRUE(result.value("fileFailures").toList().isEmpty());
  EXPECT_EQ(command_calls, 0);
  EXPECT_TRUE(stdfs::exists(a_path_));
  EXPECT_TRUE(stdfs::exists(ordinary_path_));
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 2; }));
  EXPECT_EQ(Summary().present_count, 2u);
}

TEST_F(MountedPhotoDeleteTest, DeleteOfAMixedSelectionKeepsTheFileOfTheOrdinaryPhoto) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_NO_FATAL_FAILURE(ImportOrdinaryPhoto());

  const auto result =
      DeleteAsUser({TargetOf(ordinary_id_), TargetOf(a_id_)}, QStringLiteral("permanent"));

  auto expected = std::vector{ordinary_id_, a_id_};
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(IdsOf(result.value("deletedElementIds")), expected);
  EXPECT_TRUE(result.value("keptMountedElementIds").toList().isEmpty());
  EXPECT_TRUE(result.value("failedElementIds").toList().isEmpty());
  // Each photo takes its own rule: the ordinary photo leaves the project and keeps its file.
  EXPECT_TRUE(stdfs::exists(ordinary_path_));
  EXPECT_FALSE(stdfs::exists(a_path_));
  EXPECT_TRUE(stdfs::exists(b_path_));
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 1; }));
  EXPECT_EQ(Summary().present_element_ids, std::vector{b_id_});
}

TEST_F(MountedPhotoDeleteTest, DeleteInAMountedFolderIsALibraryDelete) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  // The row of the mount root: the folder of a.jpg.
  Folders().SelectFolder(RowNamed("Trip")->value("folderId").toUInt());
  ASSERT_TRUE(WaitFor([this] { return Folders().CurrentFolderMounted(); }));
  EXPECT_EQ(backend_.library_mutations()->DeleteScope(), QStringLiteral("disk"));

  const auto result = DeleteAsUser({TargetOf(a_id_)}, QStringLiteral("permanent"));

  EXPECT_TRUE(result.value("success").toBool()) << result.value("message").toString().toStdString();
  EXPECT_EQ(IdsOf(result.value("deletedElementIds")), std::vector{a_id_});
  EXPECT_TRUE(result.value("refusal").toString().isEmpty());
  EXPECT_FALSE(stdfs::exists(a_path_));
  // The photo left the project, not only the folder.
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 1; }));
  EXPECT_EQ(Summary().present_element_ids, std::vector{b_id_});
}

TEST_F(MountedPhotoDeleteTest, AFileThatStaysIsReportedAndItsPhotoStays) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  // The command of the port reports a failure and leaves the file, as the platform command does
  // for a file that another application uses.
  MountFileCommands commands;
  commands.delete_permanently = [](const stdfs::path&) { return false; };
  Mounts().SetFileCommandsForTesting(commands);

  const auto result =
      DeleteAsUser({TargetOf(a_id_), TargetOf(b_id_)}, QStringLiteral("permanent"));

  EXPECT_FALSE(result.value("success").toBool());
  EXPECT_TRUE(result.value("deletedElementIds").toList().isEmpty());
  auto both = std::vector{a_id_, b_id_};
  std::sort(both.begin(), both.end());
  EXPECT_EQ(IdsOf(result.value("failedElementIds")), both);
  const auto failures = result.value("fileFailures").toList();
  ASSERT_EQ(failures.size(), 2);
  std::vector<sl_element_id_t> failure_ids;
  for (const QVariant& failure : failures) {
    EXPECT_EQ(failure.toMap().value("reason").toString(), QStringLiteral("file_stays"));
    failure_ids.push_back(
        static_cast<sl_element_id_t>(failure.toMap().value("elementId").toUInt()));
  }
  std::sort(failure_ids.begin(), failure_ids.end());
  EXPECT_EQ(failure_ids, both);
  const auto messages = result.value("fileMessages").toStringList();
  ASSERT_EQ(messages.size(), 1);
  EXPECT_TRUE(messages.front().startsWith(QStringLiteral("2 files could not be deleted.")))
      << messages.front().toStdString();
  EXPECT_EQ(result.value("message").toString(), messages.front());

  EXPECT_TRUE(stdfs::exists(a_path_));
  EXPECT_TRUE(stdfs::exists(b_path_));
  EXPECT_EQ(ProjectPhotoCount(), 2);
  auto present = Summary().present_element_ids;
  EXPECT_EQ(present, both);
  EXPECT_EQ(Summary().missing_count, 0u);
}

TEST_F(MountedPhotoDeleteTest, AFileThatChangedOnTheDiskGetsNoCommandAndItsPhotoStays) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  int               command_calls = 0;
  MountFileCommands commands;
  commands.move_to_trash = commands.delete_permanently = [&command_calls](const stdfs::path&) {
    ++command_calls;
    return false;
  };
  Mounts().SetFileCommandsForTesting(commands);
  // Another file at the path of a.jpg: the byte size is not the size of the source record.
  WriteJpeg(a_path_, 9);
  stdfs::resize_file(a_path_, stdfs::file_size(a_path_) + 16);

  const auto result = DeleteAsUser({TargetOf(a_id_)}, QStringLiteral("trash"));

  EXPECT_FALSE(result.value("success").toBool());
  const auto failures = result.value("fileFailures").toList();
  ASSERT_EQ(failures.size(), 1);
  EXPECT_EQ(failures.front().toMap().value("reason").toString(), QStringLiteral("file_changed"));
  EXPECT_EQ(failures.front().toMap().value("elementId").toUInt(), static_cast<uint>(a_id_));
  EXPECT_EQ(command_calls, 0);
  EXPECT_TRUE(stdfs::exists(a_path_));
  EXPECT_EQ(ProjectPhotoCount(), 2);
}

TEST_F(MountedPhotoDeleteTest, DeleteOfAMissingMountedPhotoRemovesThePhotoWithNoCommand) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  stdfs::remove(a_path_);
  ASSERT_NO_FATAL_FAILURE(Synchronize());
  ASSERT_TRUE(WaitFor([this] { return Summary().missing_count == 1; }));
  int               command_calls = 0;
  MountFileCommands commands;
  commands.move_to_trash = commands.delete_permanently = [&command_calls](const stdfs::path&) {
    ++command_calls;
    return false;
  };
  Mounts().SetFileCommandsForTesting(commands);

  const auto result = DeleteAsUser({TargetOf(a_id_)}, QStringLiteral("trash"));

  EXPECT_EQ(IdsOf(result.value("deletedElementIds")), std::vector{a_id_});
  EXPECT_TRUE(result.value("fileFailures").toList().isEmpty());
  EXPECT_EQ(command_calls, 0);
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 1; }));
  EXPECT_EQ(Summary().missing_count, 0u);
  EXPECT_EQ(Summary().present_element_ids, std::vector{b_id_});
}

TEST_F(MountedPhotoDeleteTest, DeleteWhileTheMountIsOfflineGivesNoCommandAndKeepsThePhotos) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  int               command_calls = 0;
  MountFileCommands commands;
  commands.move_to_trash = commands.delete_permanently = [&command_calls](const stdfs::path&) {
    ++command_calls;
    return false;
  };
  Mounts().SetFileCommandsForTesting(commands);
  stdfs::rename(disk_ / "Trip", disk_ / "Trip 2026");

  const auto result = DeleteAsUser({TargetOf(a_id_)}, QStringLiteral("permanent"));

  EXPECT_FALSE(result.value("success").toBool());
  const auto failures = result.value("fileFailures").toList();
  ASSERT_EQ(failures.size(), 1);
  EXPECT_EQ(failures.front().toMap().value("reason").toString(), QStringLiteral("mount_offline"));
  EXPECT_EQ(result.value("fileMessages").toStringList(),
            QStringList{QStringLiteral("The folder is offline. No file was deleted.")});
  EXPECT_EQ(command_calls, 0);
  EXPECT_TRUE(stdfs::exists(disk_ / "Trip 2026" / "a.jpg"));
  EXPECT_EQ(ProjectPhotoCount(), 2);
  // An offline mount keeps each photo present: a scan of an unreachable root changes nothing.
  EXPECT_EQ(Summary().present_count, 2u);
}

TEST_F(MountedPhotoDeleteTest, DeleteFromDiskRequestsAScanOfTheMount) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  const auto        mount_id          = Summary().record.id;
  // The scan request comes before DeleteImagesFinished. The watcher of the directory starts its
  // scan only after its delay, so at the signal only the request of the delete can be there.
  MountScanActivity activity_at_end   = MountScanActivity::kIdle;
  const auto        read_the_activity = QObject::connect(
      backend_.images(), &ImageController::DeleteImagesFinished, backend_.images(),
      [this, mount_id, &activity_at_end](const QVariantMap&) {
        activity_at_end = backend_.mount_scans()->ScanActivity(mount_id);
      });

  // b.jpg is the only photo of Day1.
  const auto result = DeleteAsUser({TargetOf(b_id_)}, QStringLiteral("permanent"));
  QObject::disconnect(read_the_activity);

  EXPECT_EQ(IdsOf(result.value("deletedElementIds")), std::vector{b_id_});
  EXPECT_NE(activity_at_end, MountScanActivity::kIdle);
  // The scan applies the folder rules: the directory of Day1 holds no image file now.
  ASSERT_TRUE(WaitFor([this] { return !RowNamed("Day1").has_value(); }));
  EXPECT_TRUE(RowNamed("Trip").has_value());
  EXPECT_EQ(ProjectPhotoCount(), 1);
}

// The messages of plan section 2.1: one for each result, in the order of the table.
TEST(MountedFileStayMessagesTest, GivesOneMessageForEachResultInTheOrderOfThePlan) {
  const std::vector<MountedFileStay> stays{
      {1, MountedFileStayReason::kMountOffline}, {2, MountedFileStayReason::kFileChanged},
      {3, MountedFileStayReason::kFileStays},    {4, MountedFileStayReason::kFileStays},
      {5, MountedFileStayReason::kFileChanged},  {6, MountedFileStayReason::kFileChanged}};

  const auto trash = MountedFileStayMessages(stays, MountFileDisposal::kTrash);
  ASSERT_EQ(trash.size(), 3);
  EXPECT_TRUE(trash[0].startsWith(QStringLiteral("2 files could not be moved to the ")));
  EXPECT_TRUE(trash[0].contains(QStringLiteral("\"Delete permanently\"")));
  EXPECT_TRUE(trash[1].startsWith(QStringLiteral("3 files changed on the disk.")));
  EXPECT_EQ(trash[2], QStringLiteral("The folder is offline. No file was deleted."));

  const auto permanent = MountedFileStayMessages(stays, MountFileDisposal::kPermanent);
  ASSERT_EQ(permanent.size(), 3);
  EXPECT_TRUE(permanent[0].startsWith(QStringLiteral("2 files could not be deleted.")));
  EXPECT_FALSE(permanent[0].contains(QStringLiteral("Delete permanently")));

  EXPECT_TRUE(MountedFileStayMessages({}, MountFileDisposal::kTrash).isEmpty());
}

TEST(MountedFileRuleTest, OnlyTheThreeRuleNamesGiveARule) {
  EXPECT_EQ(MountedFileRuleFromName(QStringLiteral("keep")), MountedFileRule::kKeep);
  EXPECT_EQ(MountedFileRuleFromName(QStringLiteral("trash")), MountedFileRule::kTrash);
  EXPECT_EQ(MountedFileRuleFromName(QStringLiteral("permanent")), MountedFileRule::kPermanent);
  EXPECT_FALSE(MountedFileRuleFromName(QString()).has_value());
  EXPECT_FALSE(MountedFileRuleFromName(QStringLiteral("Permanent")).has_value());
}

}  // namespace
}  // namespace altraw::ui::test
