//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// Mounted Folder Plan, MF6 (#988) and MF8 (#990): the mount fields of the folder rows and the
// mount commands of FolderController, in an ApplicationModuleHost with a real project, a real
// scan coordinator, and real directories.
// Mounted File Operations Plan, FO4 and FO5: the target rule of a photo drop, and the move of
// the files of mounted photos to a folder of their mount.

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
#include <functional>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "app/mount_service.hpp"
#include "app/project_package_backend.hpp"
#include "app/project_service.hpp"
#include "sleeve/storage.hpp"
#include "storage/store/mount/mount_store.hpp"
#include "utils/file/volume_identity.hpp"
#include "ui/album_backend_test_fixture.hpp"
#include "ui/alcedo_main/album_backend/application_module_host.hpp"
#include "ui/alcedo_main/album_backend/folder_controller.hpp"
#include "ui/alcedo_main/album_backend/import_export.hpp"
#include "ui/alcedo_main/album_backend/library_module.hpp"
#include "ui/alcedo_main/album_backend/library_selection.hpp"
#include "ui/alcedo_main/album_backend/mount_scan_coordinator.hpp"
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
