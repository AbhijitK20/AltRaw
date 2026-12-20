//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// Mounted Folder Plan, MF6 (#988) and MF8 (#990): the mount fields of the folder rows and the
// mount commands of FolderController, in an ApplicationModuleHost with a real project, a real
// scan coordinator, and real directories.
// Mounted File Operations Plan, FO4 and FO5: the target rule of a photo drop, and the move of
// the files of mounted photos to a folder of their mount. Section 2.3a: the move of a mounted
// folder, with its directory, to another folder of its mount.

#include <OpenImageIO/imageio.h>
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QThread>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "app/mount_file_operation.hpp"
#include "app/mount_service.hpp"
#include "app/project_package_backend.hpp"
#include "app/project_service.hpp"
#include "sleeve/storage.hpp"
#include "storage/store/mount/mount_store.hpp"
#include "utils/file/source_file_commands.hpp"
#include "utils/file/volume_identity.hpp"
#include "ui/album_backend_test_fixture.hpp"
#include "ui/alcedo_main/album_backend/application_module_host.hpp"
#include "ui/alcedo_main/album_backend/background_task_controller.hpp"
#include "ui/alcedo_main/album_backend/folder_controller.hpp"
#include "ui/alcedo_main/album_backend/import_export.hpp"
#include "ui/alcedo_main/album_backend/library_module.hpp"
#include "ui/alcedo_main/album_backend/library_selection.hpp"
#include "ui/alcedo_main/album_backend/mount_scan_coordinator.hpp"
#include "ui/alcedo_main/album_backend/mounted_folder_move.hpp"
#include "ui/alcedo_main/album_backend/mounted_photo_move.hpp"
#include "ui/mounted_library_fixture.hpp"

namespace altraw::ui::test {
namespace {

namespace stdfs = std::filesystem;

auto TargetOf(sl_element_id_t element_id) -> QVariantMap {
  return QVariantMap{{"elementId", static_cast<uint>(element_id)}};
}

class FolderControllerMountTest : public MountedLibraryFixture {
 protected:
  auto RowId(const QString& name) -> uint {
    const auto row = RowNamed(name);
    EXPECT_TRUE(row.has_value()) << name.toStdString();
    return row.has_value() ? row->value("folderId").toUInt() : 0;
  }

  /// The move of a photo drop (FolderController::MoveMountedPhotos) to its
  /// MountedPhotoMoveFinished message and the end of the scan that it requested.
  auto MoveAsUser(const QVariantList& targets, uint folder_ui_id) -> QString {
    QSignalSpy    finished(&Folders(), &FolderController::MountedPhotoMoveFinished);
    const QString refusal = Folders().MoveMountedPhotos(targets, folder_ui_id);
    if (!refusal.isEmpty()) {
      ADD_FAILURE() << "The move did not start: " << refusal.toStdString();
      return {};
    }
    if (!WaitFor([&finished] { return finished.count() > 0; }, 60000)) {
      ADD_FAILURE() << "The move did not end.";
      return {};
    }
    const QString message = finished.takeFirst().at(0).toString();
    EXPECT_TRUE(WaitFor([this] { return !backend_.mount_scans()->HasPendingScans(); }));
    // The end of the move and of its scan start a count read, which carries the mount states.
    ProcessEvents(300);
    return message;
  }

  /// Add `Trip/Day2/c.jpg` to the mounted directory and wait for its folder row.
  void AddDay2() {
    WriteJpeg(disk_ / "Trip" / "Day2" / "c.jpg", 3);
    ASSERT_NO_FATAL_FAILURE(Synchronize());
    ASSERT_TRUE(
        WaitFor([this] { return RowNamed("Day2").has_value() && ProjectPhotoCount() == 3; }));
  }

  /// The move of a row drag (FolderController::MoveMountedFolder) to its
  /// MountedFolderMoveFinished message and the end of the scan that it requested. The folder
  /// moved when @p moved is true after the call.
  auto MoveFolderAsUser(uint folder_ui_id, uint parent_ui_id, bool* moved = nullptr) -> QString {
    QSignalSpy    finished(&Folders(), &FolderController::MountedFolderMoveFinished);
    const QString refusal = Folders().MoveMountedFolder(folder_ui_id, parent_ui_id);
    if (!refusal.isEmpty()) {
      ADD_FAILURE() << "The move did not start: " << refusal.toStdString();
      return {};
    }
    if (!WaitFor([&finished] { return finished.count() > 0; }, 60000)) {
      ADD_FAILURE() << "The move did not end.";
      return {};
    }
    const QVariantList arguments = finished.takeFirst();
    if (moved != nullptr) {
      *moved = arguments.at(1).toBool();
    }
    EXPECT_TRUE(WaitFor([this] { return !backend_.mount_scans()->HasPendingScans(); }));
    // The end of the move starts a tree read and a count read.
    EXPECT_TRUE(WaitFor([this] { return !Folders().tree_read_pending(); }));
    ProcessEvents(300);
    return arguments.at(0).toString();
  }

  /// The rows of the mounted folders: for each row, its element id, the element id of its
  /// parent row, and its photo count.
  auto MountedRowStates() -> QStringList {
    QStringList states;
    for (const auto& value : Folders().Folders()) {
      const auto row = value.toMap();
      if (row.value("mountId").toUInt() != 0) {
        states.push_back(QStringLiteral("%1 id=%2 parent=%3 count=%4")
                             .arg(row.value("name").toString())
                             .arg(row.value("elementId").toUInt())
                             .arg(row.value("parentElementId").toUInt())
                             .arg(row.value("imageCount").toLongLong()));
      }
    }
    states.sort();
    return states;
  }
};

// Mounted File Operations Plan, section 2.3: one message for each result of a move, and none for
// a photo that is in the destination folder already.
TEST(MountedPhotoMoveMessagesTest, EachResultOfAMoveHasItsMessage) {
  EXPECT_TRUE(MountedPhotoMoveMessages({}).isEmpty());

  MountedPhotoMove one;
  one.moved_element_ids = {1};
  one.failures          = {{2, MountFileFailureReason::kNameTaken},
                           {3, MountFileFailureReason::kAlreadyInFolder}};
  EXPECT_EQ(MountedPhotoMoveMessages(one),
            (QStringList{QStringLiteral("Moved 1 photo."),
                         QStringLiteral(
                             "The file stays: the folder has a file with the same name.")}));

  MountedPhotoMove many;
  many.moved_element_ids  = {1, 2, 3};
  many.failures           = {{4, MountFileFailureReason::kNameTaken},
                             {5, MountFileFailureReason::kNameTaken},
                             {6, MountFileFailureReason::kFileChanged},
                             {7, MountFileFailureReason::kOtherVolume},
                             {8, MountFileFailureReason::kFileStays},
                             {9, MountFileFailureReason::kNotInMount},
                             {10, MountFileFailureReason::kPhotoIsMissing}};
  many.locked_element_ids = {11};
  EXPECT_EQ(
      MountedPhotoMoveMessages(many),
      (QStringList{
          QStringLiteral("Moved 3 photos."),
          QStringLiteral("2 files stay: the folder has a file with the same name."),
          QStringLiteral(
              "The file changed on the disk. The folder is read again. Try the move again."),
          QStringLiteral("The file stays: the folder is on another volume."),
          QStringLiteral("The file could not be moved. Another application uses it, or the "
                         "folder is read-only."),
          QStringLiteral("2 photos are not in this mounted folder and stay."),
          QStringLiteral("1 photo stays while a task changes it.")}));
}

// Issue #1078: the Library row reads the photos directly in the library root and counts the root
// and the ordinary collections, without the mount trees. All Photos reads and counts every photo.
// A mounted row carries the volume of its mount for the Disk section.
// #1304: a mount command failure is a record for the error notice: an unreachable folder and a
// storage failure have their own categories, every other refusal is mount_operation_refused. The
// detail is the text of the command error.
TEST(MountCommandErrorRecordTest, CategoryFollowsTheMountError) {
  const auto record_of = [](MountError code) {
    return MountCommandErrorRecord(std::make_exception_ptr(MountOperationError(code, "detail")));
  };
  EXPECT_EQ(record_of(MountError::kDirectoryUnreachable).category,
            ErrorCategory::MountFolderUnreachable);
  EXPECT_EQ(record_of(MountError::kStorageFailure).category, ErrorCategory::StorageFailed);
  for (const MountError code :
       {MountError::kNestedMount, MountError::kUnknownMount, MountError::kPhotoIsNotMissing,
        MountError::kFileOutsideMount, MountError::kFileIsNotListed, MountError::kFileHasPhoto,
        MountError::kFileUnreadable, MountError::kFolderNotInMount}) {
    const ErrorRecord record = record_of(code);
    EXPECT_EQ(record.category, ErrorCategory::MountOperationRefused);
    EXPECT_EQ(record.scope, ErrorScope::Function);
    EXPECT_FALSE(record.retry_possible);
  }
  EXPECT_EQ(record_of(MountError::kNestedMount).detail,
            MountCommandErrorText(
                std::make_exception_ptr(MountOperationError(MountError::kNestedMount, "detail")))
                .toStdString());
  EXPECT_EQ(
      MountCommandErrorRecord(std::make_exception_ptr(std::runtime_error("disk full"))).category,
      ErrorCategory::StorageFailed);
}

TEST_F(FolderControllerMountTest, LibraryRowLeavesOutTheMountedPhotosAndAllPhotosHasThem) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());

  const auto root_row = Folders().Folders().front().toMap();
  EXPECT_EQ(root_row.value("folderId").toUInt(), 0u);
  EXPECT_EQ(root_row.value("imageCount").toLongLong(), 0);
  EXPECT_EQ(Folders().AllPhotosCount(), 2);

  Folders().SelectLibraryRoot();
  EXPECT_TRUE(Folders().LibraryRootSelected());
  EXPECT_EQ(Folders().CurrentFolderId(), 0u);
  ASSERT_TRUE(WaitFor([this] {
    return !backend_.library()->QueryReplacing() && backend_.library()->TotalCount() == 0;
  }));
  // The read of the scope has ended: the count stays.
  ProcessEvents(500);
  EXPECT_FALSE(backend_.library()->QueryReplacing());
  EXPECT_EQ(backend_.library()->TotalCount(), 0);

  Folders().SelectFolder(0);
  EXPECT_FALSE(Folders().LibraryRootSelected());
  ASSERT_TRUE(WaitFor([this] {
    return !backend_.library()->QueryReplacing() && backend_.library()->TotalCount() == 2;
  }));

  // A folder other than the root is never the Library row.
  Folders().SelectLibraryRoot();
  const auto trip = RowNamed("Trip");
  ASSERT_TRUE(trip.has_value());
  Folders().SelectFolder(trip->value("folderId").toUInt());
  EXPECT_FALSE(Folders().LibraryRootSelected());

  EXPECT_FALSE(trip->value("mountVolumeKey").toString().isEmpty());
  EXPECT_FALSE(trip->value("mountPoint").toString().isEmpty());
  EXPECT_FALSE(trip->value("mountVolumeRoot").toString().isEmpty());
}
TEST_F(FolderControllerMountTest, MountedRowReportsMountedAndNotStructureEditable) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());

  const auto root   = RowNamed("Trip");
  const auto folder = RowNamed("Day1");
  ASSERT_TRUE(root.has_value());
  ASSERT_TRUE(folder.has_value());
  EXPECT_GT(root->value("mountId").toUInt(), 0u);
  EXPECT_TRUE(root->value("mountRoot").toBool());
  EXPECT_FALSE(root->value("structureEditable").toBool());
  EXPECT_FALSE(root->value("mountOffline").toBool());
  EXPECT_EQ(root->value("mountMissingCount").toULongLong(), 0u);
  EXPECT_EQ(folder->value("mountId").toUInt(), root->value("mountId").toUInt());
  EXPECT_FALSE(folder->value("mountRoot").toBool());
  EXPECT_FALSE(folder->value("structureEditable").toBool());

  // The library root row stays editable and is not mounted.
  const auto library_root = Folders().Folders().front().toMap();
  EXPECT_EQ(library_root.value("mountId").toUInt(), 0u);
  EXPECT_TRUE(library_root.value("structureEditable").toBool());

  EXPECT_FALSE(Folders().CurrentFolderMounted());
  Folders().SelectFolder(folder->value("folderId").toUInt());
  EXPECT_TRUE(Folders().CurrentFolderMounted());

  // Each mounted photo is present and stays in the library.
  const auto present_ids = Summary().present_element_ids;
  EXPECT_EQ(present_ids.size(), 2u);
  for (const auto id : present_ids) {
    EXPECT_TRUE(Folders().IsMountedPhoto(static_cast<uint>(id)));
  }
  EXPECT_FALSE(Folders().IsMountedPhoto(0));
}

// Mounted File Operations Plan, FO3: the dialog "Delete Files from Disk" counts the mounted
// photos of the delete targets, present and missing, and leaves out an ordinary photo, an id of
// no photo, and a second entry of one photo.
TEST_F(FolderControllerMountTest, CountMountedPhotosCountsPresentAndMissingTargets) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  stdfs::remove(disk_ / "Trip" / "a.jpg");
  ASSERT_NO_FATAL_FAILURE(Synchronize());
  ASSERT_TRUE(
      WaitFor([this] { return RowNamed("Trip")->value("mountMissingCount").toULongLong() == 1; }));
  const auto summary = Summary();
  ASSERT_EQ(summary.present_element_ids.size(), 1u);
  ASSERT_EQ(summary.missing_element_ids.size(), 1u);
  const auto target_of = [](sl_element_id_t element_id) {
    return QVariantMap{{"elementId", static_cast<uint>(element_id)}};
  };
  const auto present = target_of(summary.present_element_ids.front());
  const auto missing = target_of(summary.missing_element_ids.front());

  EXPECT_EQ(Folders().CountMountedPhotos({}), 0);
  EXPECT_EQ(Folders().CountMountedPhotos({present}), 1);
  EXPECT_EQ(Folders().CountMountedPhotos({missing}), 1);
  EXPECT_EQ(Folders().CountMountedPhotos({present, missing, present, target_of(999999)}), 2);
}

// Mounted File Operations Plan, section 2.2: a drop of a photo drag on an ordinary collection
// links the photos. The answer is the same for a mounted photo and for a row below another
// collection.
TEST_F(FolderControllerMountTest, PhotoDropActionLinksToAnOrdinaryCollection) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  ASSERT_NE(Folders().CreateFolderIn(0, QStringLiteral("Album")), 0u);
  ASSERT_TRUE(WaitFor([this] { return RowNamed("Album").has_value(); }));
  const uint album = RowNamed("Album")->value("folderId").toUInt();
  ASSERT_NE(Folders().CreateFolderIn(album, QStringLiteral("Inner")), 0u);
  ASSERT_TRUE(WaitFor([this] { return RowNamed("Inner").has_value(); }));
  const uint inner   = RowNamed("Inner")->value("folderId").toUInt();
  const uint mounted = static_cast<uint>(Summary().present_element_ids.front());

  EXPECT_EQ(Folders().PhotoDropAction(mounted, album), QStringLiteral("link"));
  EXPECT_EQ(Folders().PhotoDropAction(mounted, inner), QStringLiteral("link"));
  // The rule of an ordinary collection reads no state of the photo.
  EXPECT_EQ(Folders().PhotoDropAction(999999, album), QStringLiteral("link"));
}

// Section 2.2: a mount root and a mounted folder take a present photo of their mount. A view of
// several folders (the library root here) has no folder of the photo, so each row of the mount
// answers `move`; the view of a mounted folder refuses the row of that folder only.
TEST_F(FolderControllerMountTest, PhotoDropActionMovesToAnotherFolderOfTheMountOfThePhoto) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  const uint trip = RowId("Trip");
  const uint day  = RowId("Day1");

  EXPECT_EQ(Folders().PhotoDropAction(static_cast<uint>(a_id_), day), QStringLiteral("move"));
  EXPECT_EQ(Folders().PhotoDropAction(static_cast<uint>(b_id_), trip), QStringLiteral("move"));

  Folders().SelectFolder(day);
  ASSERT_TRUE(WaitFor([this] { return backend_.library()->Thumbnails().size() == 1; }));
  EXPECT_EQ(Folders().PhotoDropAction(static_cast<uint>(b_id_), trip), QStringLiteral("move"));
  EXPECT_TRUE(Folders().PhotoDropAction(static_cast<uint>(b_id_), day).isEmpty());
}

// The library root, a row id of no row, a drag with no photo, the folder that shows the photo, a
// folder of another mount, an ordinary photo, and an offline mount take no drop.
TEST_F(FolderControllerMountTest,
       PhotoDropActionRefusesTheHomeFolderAnotherMountAnOfflineMountAndAnOrdinaryPhoto) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_NO_FATAL_FAILURE(ImportOrdinaryPhoto());
  WriteJpeg(disk_ / "Second" / "s.jpg", 7);
  Folders().MountFolder(QUrl::fromLocalFile(PathToQString(disk_ / "Second")));
  ASSERT_TRUE(WaitFor([this] {
    return RowNamed("Second").has_value() && ProjectPhotoCount() == 4 &&
           !backend_.mount_scans()->HasPendingScans() && Folders().MountSummaries().size() == 2 &&
           Folders().MountSummaries().back().present_element_ids.size() == 1;
  }));
  const uint trip   = RowId("Trip");
  const uint day    = RowId("Day1");
  const uint second = RowId("Second");
  const uint a      = static_cast<uint>(a_id_);
  const uint s      = static_cast<uint>(Folders().MountSummaries().back().present_element_ids[0]);

  EXPECT_TRUE(Folders().PhotoDropAction(a, 0).isEmpty());
  EXPECT_TRUE(Folders().PhotoDropAction(a, 777777).isEmpty());
  EXPECT_TRUE(Folders().PhotoDropAction(0, day).isEmpty());
  EXPECT_TRUE(Folders().PhotoDropAction(a, second).isEmpty());
  EXPECT_TRUE(Folders().PhotoDropAction(s, day).isEmpty());
  EXPECT_TRUE(Folders().PhotoDropAction(static_cast<uint>(ordinary_id_), day).isEmpty());
  EXPECT_EQ(Folders().PhotoDropAction(s, second), QStringLiteral("move"));

  // The folder that shows the photo is its folder.
  Folders().SelectFolder(trip);
  ASSERT_TRUE(WaitFor([this] {
    const auto shown = backend_.library()->Thumbnails();
    return shown.size() == 1 && shown.front().toMap().value("elementId").toUInt() == a_id_;
  }));
  EXPECT_TRUE(Folders().PhotoDropAction(a, trip).isEmpty());
  EXPECT_EQ(Folders().PhotoDropAction(a, day), QStringLiteral("move"));

  std::filesystem::rename(disk_ / "Trip", disk_ / "Trip 2026");
  ASSERT_NO_FATAL_FAILURE(Synchronize());
  ASSERT_TRUE(WaitFor([this] { return RowNamed("Trip")->value("mountOffline").toBool(); }));
  EXPECT_TRUE(Folders().PhotoDropAction(a, RowId("Day1")).isEmpty());
}

// Section 2.3: the file is in the directory of the destination folder, with its name. The photo
// keeps its element. The row of the destination counts the photo (the row of the mount root
// counts each photo of the mount), and a scan changes nothing.
TEST_F(FolderControllerMountTest, MoveMountedPhotosMovesTheFileAndKeepsThePhoto) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_EQ(RowNamed("Trip")->value("imageCount").toLongLong(), 2);
  ASSERT_EQ(RowNamed("Day1")->value("imageCount").toLongLong(), 1);
  auto ids = std::vector{a_id_, b_id_};
  std::sort(ids.begin(), ids.end());

  EXPECT_EQ(MoveAsUser({TargetOf(a_id_)}, RowId("Day1")), QStringLiteral("Moved 1 photo."));

  EXPECT_FALSE(stdfs::exists(a_path_));
  EXPECT_TRUE(stdfs::exists(disk_ / "Trip" / "Day1" / "a.jpg"));
  EXPECT_TRUE(stdfs::exists(b_path_));
  ASSERT_TRUE(
      WaitFor([this] { return RowNamed("Day1")->value("imageCount").toLongLong() == 2; }));
  EXPECT_EQ(RowNamed("Trip")->value("imageCount").toLongLong(), 2);
  EXPECT_EQ(ProjectPhotoCount(), 2);
  EXPECT_EQ(Summary().present_element_ids, ids);
  EXPECT_EQ(Summary().missing_count, 0u);

  // The Library shows the photo in the destination folder.
  Folders().SelectFolder(RowId("Day1"));
  ASSERT_TRUE(WaitFor([this] { return backend_.library()->Thumbnails().size() == 2; }));
  EXPECT_NE(backend_.library()->FindAlbumItem(a_id_), nullptr);

  ASSERT_NO_FATAL_FAILURE(Synchronize());
  EXPECT_EQ(Summary().present_element_ids, ids);
  EXPECT_EQ(Summary().missing_count, 0u);
  EXPECT_EQ(RowNamed("Day1")->value("imageCount").toLongLong(), 2);
}

// A move replaces no file (FP5): a file with the name in the destination keeps both files and
// both photos.
TEST_F(FolderControllerMountTest, MoveToATakenNameReportsTheFileAndKeepsBothPhotos) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  WriteJpeg(disk_ / "Trip" / "b.jpg", 5);
  ASSERT_NO_FATAL_FAILURE(Synchronize());
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 3; }));
  const auto      present = Summary().present_element_ids;
  sl_element_id_t taken   = 0;
  for (const auto id : present) {
    if (id != a_id_ && id != b_id_) {
      taken = id;
    }
  }
  ASSERT_NE(taken, 0u);

  EXPECT_EQ(MoveAsUser({TargetOf(taken)}, RowId("Day1")),
            QStringLiteral("The file stays: the folder has a file with the same name."));

  EXPECT_TRUE(stdfs::exists(disk_ / "Trip" / "b.jpg"));
  EXPECT_TRUE(stdfs::exists(b_path_));
  EXPECT_EQ(Summary().present_element_ids, present);
  EXPECT_EQ(Summary().missing_count, 0u);
  EXPECT_EQ(RowNamed("Trip")->value("imageCount").toLongLong(), 3);
  EXPECT_EQ(RowNamed("Day1")->value("imageCount").toLongLong(), 1);
}

TEST_F(FolderControllerMountTest, MoveIsRefusedWhileAnImportRuns) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  const uint day = RowId("Day1");
  WriteJpeg(temp_dir_ / "Other" / "c.jpg", 3);
  QSignalSpy finished(&Folders(), &FolderController::MountedPhotoMoveFinished);

  backend_.import_export()->StartImport({PathToQString(temp_dir_ / "Other" / "c.jpg")});
  ASSERT_TRUE(backend_.import_export()->ImportRunning());
  EXPECT_EQ(Folders().MoveMountedPhotos({TargetOf(a_id_)}, day),
            QStringLiteral("Cannot change a mounted folder while import is running."));

  ASSERT_TRUE(WaitFor([this] {
    return !backend_.import_export()->ImportRunning() && !backend_.mount_scans()->HasPendingScans();
  }));
  ProcessEvents(300);
  EXPECT_EQ(finished.count(), 0);
  EXPECT_TRUE(stdfs::exists(a_path_));
  EXPECT_FALSE(stdfs::exists(disk_ / "Trip" / "Day1" / "a.jpg"));
}

// Section 2.5: the scan after the move applies the folder rules. The directory of Day1 holds no
// supported file after the move of its last photo, so the scan removes the mounted folder.
TEST_F(FolderControllerMountTest, MoveRequestsAScanOfTheMount) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());

  EXPECT_EQ(MoveAsUser({TargetOf(b_id_)}, RowId("Trip")), QStringLiteral("Moved 1 photo."));

  EXPECT_TRUE(stdfs::exists(disk_ / "Trip" / "b.jpg"));
  ASSERT_TRUE(WaitFor([this] { return !RowNamed("Day1").has_value(); }));
  ASSERT_TRUE(
      WaitFor([this] { return RowNamed("Trip")->value("imageCount").toLongLong() == 2; }));
  EXPECT_EQ(Summary().present_count, 2u);
  EXPECT_EQ(Summary().missing_count, 0u);
}

// A mounted folder shows its own photos: a moved photo leaves the selection of that view. All
// Photos still shows the photo, so its selection keeps it.
TEST_F(FolderControllerMountTest, MoveTakesThePhotoOutOfTheSelectionOfItsMountedFolderOnly) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  WriteJpeg(disk_ / "Trip" / "Day1" / "d.jpg", 4);
  ASSERT_NO_FATAL_FAILURE(Synchronize());
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 3; }));
  auto* selection = backend_.library()->selection();

  Folders().SelectFolder(0);
  ASSERT_TRUE(WaitFor([this] { return backend_.library()->Thumbnails().size() == 3; }));
  selection->Replace(QVariantList{TargetOf(a_id_)});
  ASSERT_TRUE(selection->IsSelected(static_cast<uint>(a_id_)));
  EXPECT_EQ(MoveAsUser({TargetOf(a_id_)}, RowId("Day1")), QStringLiteral("Moved 1 photo."));
  EXPECT_TRUE(selection->IsSelected(static_cast<uint>(a_id_)));

  Folders().SelectFolder(RowId("Day1"));
  ASSERT_TRUE(WaitFor([this] { return backend_.library()->Thumbnails().size() == 3; }));
  selection->Replace(QVariantList{TargetOf(a_id_), TargetOf(b_id_)});
  ASSERT_EQ(selection->SelectedCount(), 2);
  EXPECT_EQ(MoveAsUser({TargetOf(b_id_)}, RowId("Trip")), QStringLiteral("Moved 1 photo."));
  EXPECT_FALSE(selection->IsSelected(static_cast<uint>(b_id_)));
  EXPECT_TRUE(selection->IsSelected(static_cast<uint>(a_id_)));
}

// Mounted File Operations Plan, section 2.3a: one message for each result of a folder move, with
// the name of the folder. A locked photo has its message also when the result holds another
// status. The two statuses that the Collections panel cannot request have no message.
TEST(MountedFolderMoveMessagesTest, EachResultOfAFolderMoveHasItsMessage) {
  const QString name = QStringLiteral("Day 1");
  const auto    of   = [&name](MountFolderMoveStatus status) {
    return MountedFolderMoveMessage(MountedFolderMove{.result = {.status = status}}, name);
  };
  const auto reason = [](MountFolderMoveStatus status) {
    return QString::fromLatin1(
        MountedFolderMoveReasonName(MountedFolderMove{.result = {.status = status}}));
  };

  EXPECT_EQ(of(MountFolderMoveStatus::kMoved), QStringLiteral("Moved the folder \"Day 1\"."));
  EXPECT_EQ(of(MountFolderMoveStatus::kNameTaken),
            QStringLiteral(
                "The folder \"Day 1\" stays: the destination has a folder with the same name."));
  EXPECT_EQ(of(MountFolderMoveStatus::kFolderChanged),
            QStringLiteral("The folder \"Day 1\" changed on the disk. The mounted folder is read "
                           "again. Try the move again."));
  EXPECT_EQ(of(MountFolderMoveStatus::kOtherVolume),
            QStringLiteral("The folder \"Day 1\" stays: the destination is on another volume."));
  EXPECT_EQ(of(MountFolderMoveStatus::kFolderStays),
            QStringLiteral("The folder \"Day 1\" could not be moved. An application uses a file "
                           "in it, or the folder is read-only."));
  EXPECT_TRUE(of(MountFolderMoveStatus::kAlreadyInFolder).isEmpty());
  EXPECT_TRUE(of(MountFolderMoveStatus::kIntoOwnSubtree).isEmpty());

  const MountedFolderMove locked{.result = {}, .photo_locked = true};
  EXPECT_EQ(MountedFolderMoveMessage(locked, name),
            QStringLiteral("The folder \"Day 1\" stays: a task uses a photo in it."));
  EXPECT_FALSE(locked.Moved());
  EXPECT_EQ(QString::fromLatin1(MountedFolderMoveReasonName(locked)),
            QStringLiteral("photo_locked"));

  EXPECT_TRUE(reason(MountFolderMoveStatus::kMoved).isEmpty());
  EXPECT_EQ(reason(MountFolderMoveStatus::kAlreadyInFolder), QStringLiteral("already_in_folder"));
  EXPECT_EQ(reason(MountFolderMoveStatus::kIntoOwnSubtree), QStringLiteral("into_own_subtree"));
  EXPECT_EQ(reason(MountFolderMoveStatus::kNameTaken), QStringLiteral("name_taken"));
  EXPECT_EQ(reason(MountFolderMoveStatus::kOtherVolume), QStringLiteral("other_volume"));
  EXPECT_EQ(reason(MountFolderMoveStatus::kFolderChanged), QStringLiteral("folder_changed"));
  EXPECT_EQ(reason(MountFolderMoveStatus::kFolderStays), QStringLiteral("folder_stays"));
}

// Section 2.3a: the directory is below the directory of the destination folder, with each
// entry. The row of the folder keeps its element and is below the destination row, which now
// counts the photos of the folder also. Each photo keeps its element, and a scan changes nothing.
TEST_F(FolderControllerMountTest, MoveMountedFolderMovesTheDirectoryAndKeepsTheRowId) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_NO_FATAL_FAILURE(AddDay2());
  std::ofstream(disk_ / "Trip" / "Day1" / "notes.txt") << "an entry that is no photo";
  const uint day1_element = RowNamed("Day1")->value("elementId").toUInt();
  const uint day2_element = RowNamed("Day2")->value("elementId").toUInt();
  const uint trip_element = RowNamed("Trip")->value("elementId").toUInt();
  const auto present      = Summary().present_element_ids;
  ASSERT_EQ(present.size(), 3u);
  QStringList expected_rows = MountedRowStates();
  ASSERT_EQ(expected_rows.size(), 3);

  bool moved = false;
  EXPECT_EQ(MoveFolderAsUser(RowId("Day1"), RowId("Day2"), &moved),
            QStringLiteral("Moved the folder \"Day1\"."));
  EXPECT_TRUE(moved);

  EXPECT_FALSE(stdfs::exists(disk_ / "Trip" / "Day1"));
  EXPECT_TRUE(stdfs::exists(disk_ / "Trip" / "Day2" / "Day1" / "b.jpg"));
  EXPECT_TRUE(stdfs::exists(disk_ / "Trip" / "Day2" / "Day1" / "notes.txt"));
  EXPECT_TRUE(stdfs::exists(disk_ / "Trip" / "Day2" / "c.jpg"));
  // The rows of before the move, with the new parent of the row of Day1.
  const QString day1_row = QStringLiteral("Day1 id=%1 parent=%2 count=1").arg(day1_element);
  ASSERT_TRUE(expected_rows.removeOne(day1_row.arg(trip_element)))
      << expected_rows.join(QStringLiteral("; ")).toStdString();
  expected_rows.push_back(day1_row.arg(day2_element));
  // A row counts the photos of its folder and of the folders below it.
  const QString day2_row = QStringLiteral("Day2 id=%1 parent=%2 count=%3").arg(day2_element);
  ASSERT_TRUE(expected_rows.removeOne(day2_row.arg(trip_element).arg(1)));
  expected_rows.push_back(day2_row.arg(trip_element).arg(2));
  expected_rows.sort();
  ASSERT_TRUE(WaitFor([&] { return MountedRowStates() == expected_rows; }))
      << MountedRowStates().join(QStringLiteral("; ")).toStdString();
  EXPECT_EQ(ProjectPhotoCount(), 3);
  EXPECT_EQ(Summary().present_element_ids, present);
  EXPECT_EQ(Summary().missing_count, 0u);

  // The Library shows the photo of the folder at its new place.
  Folders().SelectFolder(RowId("Day1"));
  ASSERT_TRUE(WaitFor([this] {
    const auto shown = backend_.library()->Thumbnails();
    return shown.size() == 1 && shown.front().toMap().value("elementId").toUInt() == b_id_;
  }));

  ASSERT_NO_FATAL_FAILURE(Synchronize());
  EXPECT_EQ(MountedRowStates(), expected_rows);
  EXPECT_EQ(Summary().present_element_ids, present);
  EXPECT_EQ(Summary().missing_count, 0u);
}

// The element of the moved folder did not change, so the Library still shows that folder and
// its photo after the tree read, at the new library path.
TEST_F(FolderControllerMountTest, MoveMountedFolderKeepsTheShownFolder) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_NO_FATAL_FAILURE(AddDay2());
  Folders().SelectFolder(RowId("Day1"));
  ASSERT_TRUE(WaitFor([this] { return backend_.library()->Thumbnails().size() == 1; }));
  const auto day1_element = Folders().CurrentFolderElementId();
  ASSERT_TRUE(day1_element.has_value());

  EXPECT_EQ(MoveFolderAsUser(RowId("Day1"), RowId("Day2")),
            QStringLiteral("Moved the folder \"Day1\"."));

  EXPECT_EQ(Folders().CurrentFolderElementId(), day1_element);
  EXPECT_EQ(Folders().CurrentFolderId(), RowId("Day1"));
  EXPECT_EQ(Folders().current_folder_path().filename(), stdfs::path("Day1"));
  EXPECT_EQ(Folders().current_folder_path().parent_path().filename(), stdfs::path("Day2"));
  EXPECT_TRUE(Folders().CurrentFolderMounted());
  ASSERT_TRUE(WaitFor([this] {
    const auto shown = backend_.library()->Thumbnails();
    return !backend_.library()->QueryReplacing() && shown.size() == 1 &&
           shown.front().toMap().value("elementId").toUInt() == b_id_;
  }));
}

// A move never merges two directories (FP20): a directory with the name in the destination
// keeps the folder, its directory, and each row. That directory holds no supported file, so it
// has no folder row and only the disk has the name.
TEST_F(FolderControllerMountTest, MoveMountedFolderToATakenNameReportsTheFolderAndChangesNothing) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_NO_FATAL_FAILURE(AddDay2());
  stdfs::create_directories(disk_ / "Trip" / "Day2" / "Day1");
  std::ofstream(disk_ / "Trip" / "Day2" / "Day1" / "notes.txt") << "kept";
  const QStringList rows    = MountedRowStates();
  const auto        present = Summary().present_element_ids;

  bool moved = true;
  EXPECT_EQ(
      MoveFolderAsUser(RowId("Day1"), RowId("Day2"), &moved),
      QStringLiteral("The folder \"Day1\" stays: the destination has a folder with the same name."));
  EXPECT_FALSE(moved);

  EXPECT_TRUE(stdfs::exists(b_path_));
  EXPECT_TRUE(stdfs::exists(disk_ / "Trip" / "Day2" / "Day1" / "notes.txt"));
  EXPECT_FALSE(stdfs::exists(disk_ / "Trip" / "Day2" / "Day1" / "b.jpg"));
  EXPECT_EQ(MountedRowStates(), rows);
  EXPECT_EQ(Summary().present_element_ids, present);
  EXPECT_EQ(Summary().missing_count, 0u);
}

// The root row of a mount is no source, and an offline mount takes no move: both refusals come
// before the worker. A row of another mount and an ordinary collection are no destination: the
// mount service refuses them, and no directory moves.
TEST_F(FolderControllerMountTest,
       MoveMountedFolderIsRefusedForAMountRootAnotherMountAndAnOfflineMount) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_NO_FATAL_FAILURE(AddDay2());
  WriteJpeg(disk_ / "Second" / "s.jpg", 7);
  Folders().MountFolder(QUrl::fromLocalFile(PathToQString(disk_ / "Second")));
  ASSERT_TRUE(WaitFor([this] {
    return RowNamed("Second").has_value() && ProjectPhotoCount() == 4 &&
           !backend_.mount_scans()->HasPendingScans() && Folders().MountSummaries().size() == 2;
  }));
  ASSERT_NE(Folders().CreateFolderIn(0, QStringLiteral("Album")), 0u);
  ASSERT_TRUE(WaitFor([this] { return RowNamed("Album").has_value(); }));
  const QStringList rows = MountedRowStates();
  QSignalSpy        finished(&Folders(), &FolderController::MountedFolderMoveFinished);

  EXPECT_EQ(Folders().MoveMountedFolder(RowId("Trip"), RowId("Day2")),
            QStringLiteral("The folder is not in this mounted folder."));
  // An ordinary collection is no mounted row.
  EXPECT_EQ(Folders().MoveMountedFolder(RowId("Album"), RowId("Day2")),
            QStringLiteral("The collection is not a mounted folder."));
  ProcessEvents(300);
  EXPECT_EQ(finished.count(), 0);

  for (const char* destination : {"Second", "Album"}) {
    bool moved = true;
    EXPECT_EQ(MoveFolderAsUser(RowId("Day1"), RowId(destination), &moved),
              QStringLiteral("The folder is not in this mounted folder."))
        << destination;
    EXPECT_FALSE(moved) << destination;
  }
  EXPECT_TRUE(stdfs::exists(b_path_));
  EXPECT_FALSE(stdfs::exists(disk_ / "Second" / "Day1"));
  EXPECT_EQ(MountedRowStates(), rows);

  stdfs::rename(disk_ / "Trip", disk_ / "Trip 2026");
  ASSERT_NO_FATAL_FAILURE(Synchronize());
  ASSERT_TRUE(WaitFor([this] { return RowNamed("Trip")->value("mountOffline").toBool(); }));
  finished.clear();
  EXPECT_EQ(Folders().MoveMountedFolder(RowId("Day1"), RowId("Day2")),
            QStringLiteral("The folder cannot be reached."));
  ProcessEvents(300);
  EXPECT_EQ(finished.count(), 0);
  EXPECT_TRUE(stdfs::exists(disk_ / "Trip 2026" / "Day1" / "b.jpg"));
}

TEST_F(FolderControllerMountTest, MoveMountedFolderIsRefusedWhileAnImportRuns) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_NO_FATAL_FAILURE(AddDay2());
  const uint day1 = RowId("Day1");
  const uint day2 = RowId("Day2");
  WriteJpeg(temp_dir_ / "Other" / "o.jpg", 8);
  QSignalSpy finished(&Folders(), &FolderController::MountedFolderMoveFinished);

  backend_.import_export()->StartImport({PathToQString(temp_dir_ / "Other" / "o.jpg")});
  ASSERT_TRUE(backend_.import_export()->ImportRunning());
  EXPECT_EQ(Folders().MoveMountedFolder(day1, day2),
            QStringLiteral("Cannot change a mounted folder while import is running."));

  ASSERT_TRUE(WaitFor([this] {
    return !backend_.import_export()->ImportRunning() && !backend_.mount_scans()->HasPendingScans();
  }));
  ProcessEvents(300);
  EXPECT_EQ(finished.count(), 0);
  EXPECT_TRUE(stdfs::exists(b_path_));
  EXPECT_FALSE(stdfs::exists(disk_ / "Trip" / "Day2" / "Day1"));
}

// FP24: a task that locks one photo below the folder keeps the folder. The directory command
// does not run. After the task the same move runs.
TEST_F(FolderControllerMountTest, MoveMountedFolderIsRefusedWhileATaskLocksAPhotoOfTheFolder) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_NO_FATAL_FAILURE(AddDay2());
  int               directory_commands = 0;
  MountFileCommands commands;
  commands.move_directory_exclusive = [&directory_commands](const stdfs::path& source,
                                                            const stdfs::path& destination) {
    ++directory_commands;
    return MoveSourceDirectoryExclusive(source, destination);
  };
  Mounts().SetFileCommandsForTesting(std::move(commands));
  auto* tasks = qobject_cast<BackgroundTaskController*>(backend_.background_tasks());
  ASSERT_NE(tasks, nullptr);
  BackgroundTaskSnapshot task;
  task.kind_            = BackgroundTaskKind::AdjustmentPaste;
  task.state_           = BackgroundTaskState::Running;
  task.title_           = QStringLiteral("paste");
  task.cancelable_      = false;
  task.shutdown_policy_ = BackgroundTaskShutdownPolicy::CancelAndWait;
  task.locks_.push_back(InteractionLock{InteractionCapability::DeleteImages,
                                        static_cast<quint64>(b_id_),
                                        QStringLiteral("locked by the test")});
  const QString     task_id = tasks->RegisterTask(task);
  const QStringList rows    = MountedRowStates();

  bool moved = true;
  EXPECT_EQ(MoveFolderAsUser(RowId("Day1"), RowId("Day2"), &moved),
            QStringLiteral("The folder \"Day1\" stays: a task uses a photo in it."));
  EXPECT_FALSE(moved);
  EXPECT_EQ(directory_commands, 0);
  EXPECT_TRUE(stdfs::exists(b_path_));
  EXPECT_EQ(MountedRowStates(), rows);

  // A lock of a photo of another folder does not keep the folder.
  tasks->FinishTask(task_id, BackgroundTaskState::Succeeded);
  task.locks_.front().element_id_ = static_cast<quint64>(a_id_);
  const QString other_task        = tasks->RegisterTask(task);
  EXPECT_EQ(MoveFolderAsUser(RowId("Day1"), RowId("Day2"), &moved),
            QStringLiteral("Moved the folder \"Day1\"."));
  tasks->FinishTask(other_task, BackgroundTaskState::Succeeded);
  EXPECT_TRUE(moved);
  EXPECT_EQ(directory_commands, 1);
  EXPECT_TRUE(stdfs::exists(disk_ / "Trip" / "Day2" / "Day1" / "b.jpg"));
}

// Section 2.3a: a scan of the mount follows each result, also a failure. Here the command
// reports a move and puts the directory at another path than the requested one, so the folder
// stays in the library; only the scan that follows finds the photo at the path on the disk.
TEST_F(FolderControllerMountTest, MoveMountedFolderRequestsAScanOfTheMount) {
  ASSERT_NO_FATAL_FAILURE(MountTripAndFindPhotos());
  ASSERT_NO_FATAL_FAILURE(AddDay2());
  const auto        present = Summary().present_element_ids;
  MountFileCommands commands;
  commands.move_directory_exclusive = [this](const stdfs::path& source, const stdfs::path&) {
    stdfs::create_directories(disk_ / "Trip" / "Elsewhere");
    stdfs::rename(source, disk_ / "Trip" / "Elsewhere" / "Day1");
    return SourceFileMoveStatus::kMoved;
  };
  Mounts().SetFileCommandsForTesting(std::move(commands));

  bool moved = true;
  EXPECT_EQ(MoveFolderAsUser(RowId("Day1"), RowId("Day2"), &moved),
            QStringLiteral("The folder \"Day1\" could not be moved. An application uses a file in "
                           "it, or the folder is read-only."));
  EXPECT_FALSE(moved);

  // The watcher of the mount starts its own scan 5 s after a change; this wait ends before it.
  ASSERT_TRUE(WaitFor([this] { return RowNamed("Elsewhere").has_value(); }, 3000));
  EXPECT_EQ(Summary().present_element_ids, present);
  EXPECT_EQ(Summary().missing_count, 0u);
  EXPECT_EQ(ProjectPhotoCount(), 3);
}

TEST_F(FolderControllerMountTest, OfflineMountRowReportsOfflineUntilLocateFolder) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  const auto ids = Summary().present_element_ids;

  stdfs::rename(disk_ / "Trip", disk_ / "Trip 2026");
  ASSERT_NO_FATAL_FAILURE(Synchronize());
  ASSERT_TRUE(WaitFor([this] { return RowNamed("Trip")->value("mountOffline").toBool(); }));
  EXPECT_EQ(RowNamed("Trip")->value("mountMissingCount").toULongLong(), 0u);
  EXPECT_TRUE(RowNamed("Day1")->value("mountOffline").toBool());

  Folders().LocateMountFolder(RowNamed("Trip")->value("folderId").toUInt(),
                              QUrl::fromLocalFile(PathToQString(disk_ / "Trip 2026")));
  ASSERT_TRUE(WaitFor([this] {
    return !RowNamed("Trip")->value("mountOffline").toBool() &&
           !backend_.mount_scans()->HasPendingScans();
  }));
  EXPECT_EQ(Summary().record.root_path, disk_ / "Trip 2026");
  EXPECT_EQ(Summary().present_element_ids, ids);
  EXPECT_EQ(Summary().missing_count, 0u);
}

TEST_F(FolderControllerMountTest, RemoveMissingPhotosRemovesTheMissingPhotoOfTheRow) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  stdfs::remove(disk_ / "Trip" / "a.jpg");
  ASSERT_NO_FATAL_FAILURE(Synchronize());
  ASSERT_TRUE(
      WaitFor([this] { return RowNamed("Trip")->value("mountMissingCount").toULongLong() == 1; }));
  const auto missing_id = Summary().missing_element_ids.front();
  EXPECT_TRUE(Folders().IsMissingMountedPhoto(static_cast<uint>(missing_id)));
  EXPECT_TRUE(backend_.library()->thumbs().IsStoredMissingSource(missing_id));
  // A missing mounted photo also keeps Delete disabled: it leaves only through Remove Missing.
  EXPECT_TRUE(Folders().IsMountedPhoto(static_cast<uint>(missing_id)));

  Folders().RemoveMissingPhotos(RowNamed("Trip")->value("folderId").toUInt());
  ASSERT_TRUE(WaitFor([this] {
    return RowNamed("Trip")->value("mountMissingCount").toULongLong() == 0 &&
           ProjectPhotoCount() == 1;
  }));
  EXPECT_FALSE(Folders().IsMissingMountedPhoto(static_cast<uint>(missing_id)));
  EXPECT_FALSE(backend_.library()->thumbs().IsStoredMissingSource(missing_id));
  EXPECT_EQ(Summary().present_count, 1u);
  EXPECT_EQ(RowNamed("Day1")->value("imageCount").toLongLong(), 1);
}

TEST_F(FolderControllerMountTest, LocatedPhotoIsPresentAgain) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  stdfs::remove(disk_ / "Trip" / "Day1" / "b.jpg");
  ASSERT_NO_FATAL_FAILURE(Synchronize());
  ASSERT_TRUE(
      WaitFor([this] { return RowNamed("Trip")->value("mountMissingCount").toULongLong() == 1; }));
  const auto        missing_id    = Summary().missing_element_ids.front();
  // The dialog opens in the last directory of the photo.
  const stdfs::path locate_folder = Folders()
                                        .MissingPhotoLocateFolder(static_cast<uint>(missing_id))
                                        .toLocalFile()
                                        .toStdWString();
  EXPECT_EQ(locate_folder.lexically_normal(), (disk_ / "Trip" / "Day1").lexically_normal());

  // The rewritten file has another fingerprint, so only Locate joins it to the photo.
  WriteJpeg(disk_ / "Trip" / "Day1" / "b-edited.jpg", 9);
  Folders().LocateMissingPhoto(
      static_cast<uint>(missing_id),
      QUrl::fromLocalFile(PathToQString(disk_ / "Trip" / "Day1" / "b-edited.jpg")));
  ASSERT_TRUE(
      WaitFor([this] { return RowNamed("Trip")->value("mountMissingCount").toULongLong() == 0; }));
  EXPECT_FALSE(Folders().IsMissingMountedPhoto(static_cast<uint>(missing_id)));
  const auto present = Summary().present_element_ids;
  EXPECT_TRUE(std::find(present.begin(), present.end(), missing_id) != present.end());
  EXPECT_EQ(ProjectPhotoCount(), 2);
  EXPECT_EQ(RowNamed("Day1")->value("imageCount").toLongLong(), 1);
}

TEST_F(FolderControllerMountTest, UnmountLeavesOrdinaryRowsAndPhotos) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  Folders().Unmount(RowNamed("Trip")->value("folderId").toUInt());
  ASSERT_TRUE(WaitFor([this] { return !RowNamed("Trip").has_value(); }));
  EXPECT_TRUE(Mounts().ListMounts().empty());
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 2; }));
}

// #1088: a scan that only stored a new volume name did not save the project file, so the next
// open of the .alcd showed the old name.
TEST_F(FolderControllerMountTest, ScanThatOnlyRenamesTheVolumeSavesTheProjectFile) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  const auto& handler    = backend_.project()->handler();
  const auto  mount_id   = Summary().record.id;
  const auto  volume     = ReadVolumeLabel(disk_ / "Trip").name;
  const auto  saved_name = [this, &handler]() -> std::optional<std::string> {
    const auto workspace = temp_dir_ / "volume_name_unpack";
    std::error_code ec;
    stdfs::remove_all(workspace, ec);
    stdfs::create_directories(workspace);
    stdfs::path db_path;
    stdfs::path meta_path;
    if (!project_pack::UnpackProjectToWorkspace(handler.package_path(), workspace,
                                                "volume_name_unpack", &db_path, &meta_path,
                                                nullptr)) {
      return std::nullopt;
    }
    std::optional<std::string> name;
    {
      ProjectService project(db_path, meta_path, ProjectOpenMode::kLoadExisting);
      const auto     roots = project.GetStorage()->GetMountStore().ReadMountRoots();
      if (roots.size() == 1) {
        name = roots.front().volume_name;
      }
    }
    stdfs::remove_all(workspace, ec);
    return name;
  };

  // The volume had another name when the project file was last saved; nothing on the disk
  // changed since.
  const std::string old_name = volume + " (old)";
  handler.project()->GetStorage()->GetMountStore().UpdateMountVolumeName(mount_id, old_name);
  ASSERT_TRUE(handler.MakeSaveAndPackageJob()(nullptr));
  ASSERT_EQ(saved_name(), old_name);

  ASSERT_NO_FATAL_FAILURE(Synchronize());
  EXPECT_EQ(Summary().record.volume_name, volume);
  EXPECT_EQ(saved_name(), volume);
}

TEST_F(FolderControllerMountTest, MountInsideAMountedFolderIsRefusedWithNoRow) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  const auto rows_before = Folders().Folders().size();
  Folders().MountFolder(QUrl::fromLocalFile(PathToQString(disk_ / "Trip" / "Day1")));
  ASSERT_TRUE(WaitFor([this] { return !backend_.mount_scans()->HasPendingScans(); }));
  ProcessEvents(300);
  EXPECT_EQ(Folders().Folders().size(), rows_before);
  EXPECT_EQ(Mounts().ListMounts().size(), 1u);
}

// ── #1016: user import and scan ─────────────────────────────────────────────

TEST_F(FolderControllerMountTest, UserImportOfAFileInAMountedFolderLeavesOneElement) {
  // Decision D10: one file has one element. The user import gave a mounted file a second,
  // ordinary element.
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  WriteJpeg(temp_dir_ / "Other" / "c.jpg", 3);

  backend_.import_export()->StartImport(
      {PathToQString(disk_ / "Trip" / "a.jpg"), PathToQString(temp_dir_ / "Other" / "c.jpg")});
  ASSERT_TRUE(WaitFor([this] {
    return !backend_.import_export()->ImportRunning() && !backend_.mount_scans()->HasPendingScans();
  }));
  EXPECT_EQ(backend_.import_export()->ImportCompleted(), 1);
  // #1089: the Library snackbar of the finished import reports the file left to the mount.
  EXPECT_EQ(backend_.import_export()->ImportLeftToMounts(), 1);
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 3; }));
  ProcessEvents(300);
  EXPECT_EQ(ProjectPhotoCount(), 3);
  EXPECT_EQ(Summary().present_count, 2u);
}

TEST_F(FolderControllerMountTest, UserImportOfOnlyMountedFilesReportsThemAndRunsNoImport) {
  // #1089: with every file in a mounted folder no import runs, so no import state change
  // reports the result; the signal gives the Library snackbar the count.
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  auto*      import_export = backend_.import_export();
  QSignalSpy left_all(import_export, &ImportExportHandler::importLeftAllToMounts);

  import_export->StartImport({PathToQString(disk_ / "Trip" / "a.jpg"),
                              PathToQString(disk_ / "Trip" / "Day1" / "b.jpg")});
  EXPECT_FALSE(import_export->ImportRunning());
  ASSERT_EQ(left_all.size(), 1);
  EXPECT_EQ(left_all.front().front().toInt(), 2);
  EXPECT_EQ(import_export->ImportLeftToMounts(), 2);

  ProcessEvents(300);
  EXPECT_EQ(ProjectPhotoCount(), 2);
  EXPECT_EQ(Summary().present_count, 2u);

  // The next import with no mounted file clears the count, so its snackbar has no mount line.
  WriteJpeg(temp_dir_ / "Other" / "c.jpg", 3);
  import_export->StartImport({PathToQString(temp_dir_ / "Other" / "c.jpg")});
  EXPECT_EQ(import_export->ImportLeftToMounts(), 0);
  ASSERT_TRUE(WaitFor([&] {
    return !import_export->ImportRunning() && !backend_.mount_scans()->HasPendingScans();
  }));
  EXPECT_EQ(left_all.size(), 1);
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 3; }));
}

TEST_F(FolderControllerMountTest, NoScanRunsFromTheStartToTheFinalizeOfAUserImport) {
  ASSERT_NO_FATAL_FAILURE(MountTrip());
  WriteJpeg(temp_dir_ / "Other" / "c.jpg", 3);
  WriteJpeg(disk_ / "Trip" / "Day1" / "d.jpg", 4);
  auto* scans = backend_.mount_scans();

  backend_.import_export()->StartImport({PathToQString(temp_dir_ / "Other" / "c.jpg")});
  ASSERT_TRUE(backend_.import_export()->ImportRunning());
  EXPECT_TRUE(scans->IsHeld());
  const auto mount_id = Summary().record.id;
  bool       ended    = false;
  ASSERT_TRUE(scans->RequestScan(mount_id, MountScanTrigger::kSynchronize,
                                 [&ended](const MountScanResult&) { ended = true; }));

  bool scan_ran_during_import = false;
  ASSERT_TRUE(WaitFor([&] {
    if (backend_.import_export()->ImportRunning()) {
      scan_ran_during_import = scan_ran_during_import || scans->HasWorker();
      return false;
    }
    return true;
  }));
  EXPECT_FALSE(scan_ran_during_import);
  EXPECT_FALSE(scans->IsHeld());
  ASSERT_TRUE(WaitFor([&ended] { return ended; }));
  ASSERT_TRUE(WaitFor([this] { return ProjectPhotoCount() == 4; }));
}

}  // namespace
}  // namespace altraw::ui::test
