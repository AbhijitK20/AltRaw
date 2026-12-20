//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// Mounted File Operations Plan (#1620): MountService::MoveFiles, on real temporary directories and
// a real project database. Each library change must come from the read of the disk after the
// command, so the cases replace a command to make it fail or to leave the file in place.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "app/mount_file_operation.hpp"
#include "app/mount_service.hpp"
#include "support/mount_file_operation_fixture.hpp"
#include "type/source_file_record.hpp"
#include "utils/file/source_file_commands.hpp"

namespace altraw {
namespace {

using Reason = MountFileFailureReason;

TEST_F(MountServiceFileOperationTest, MoveFilesKeepsTheElementAndItsEditData) {
  WriteTrip(L"Japan");
  const auto mount_id   = MountAndScan(L"Japan");
  const auto file_id    = FilesOf(mount_id).at(L"Day2/d.jpg");
  const auto image_id   = LocationOf(file_id).image_id;
  const auto source     = *Store().ReadSourceFile(file_id);
  const auto root_id    = RootIdOf(file_id);
  const auto bytes      = BytesOf(disk_ / "Japan" / "Day2" / "d.jpg");
  const auto collection = CreateCollection(L"Trips");
  ASSERT_TRUE(Sleeve().LinkFileToFolder(file_id, collection).success_);
  SetRating(file_id, 4);
  MountFileMoveRequest request;
  request.mount_id                       = mount_id;
  const std::vector<sl_element_id_t> ids = {file_id};
  request.element_ids                    = ids;
  request.destination_folder_id          = FolderIdOf(mount_id, L"Day1/Morning");

  // The service of the project: it has the platform commands.
  const auto result                      = Mounts().MoveFiles(request);

  EXPECT_EQ(result.element_ids, std::vector<sl_element_id_t>{file_id});
  EXPECT_EQ(result.image_ids, std::vector<image_id_t>{image_id});
  EXPECT_TRUE(result.failures.empty());
  const auto root = MountOf(mount_id).root_path;
  EXPECT_FALSE(stdfs::exists(root / "Day2" / "d.jpg"));
  EXPECT_EQ(BytesOf(root / "Day1" / "Morning" / "d.jpg"), bytes);
  // The element, the image, the fingerprint, the edit history, the mark, and the link stay.
  const auto files = FilesOf(mount_id);
  EXPECT_EQ(files.size(), 4u);
  ASSERT_TRUE(files.contains(L"Day1/Morning/d.jpg"));
  EXPECT_EQ(files.at(L"Day1/Morning/d.jpg"), file_id);
  EXPECT_EQ(LocationOf(file_id).image_id, image_id);
  EXPECT_EQ(LocationOf(file_id).image_path, root / "Day1" / "Morning" / "d.jpg");
  EXPECT_EQ(HomeFoldersOf(mount_id, file_id), std::vector<std::wstring>{L"Day1/Morning"});
  EXPECT_EQ(ElementOf(file_id)->element_name_, L"d.jpg");
  const auto moved_source = Store().ReadSourceFile(file_id);
  ASSERT_TRUE(moved_source.has_value());
  EXPECT_EQ(moved_source->state, SourceFileState::kPresent);
  EXPECT_EQ(moved_source->fingerprint, source.fingerprint);
  EXPECT_EQ(moved_source->byte_size, source.byte_size);
  EXPECT_EQ(RootIdOf(file_id), root_id);
  EXPECT_EQ(RatingOf(file_id), 4);
  EXPECT_TRUE(IsInFolder(file_id, collection));
  EXPECT_EQ(LibraryFileCount(), 4u);
  test::ExpectStorageInvariants(*project_->GetStorage());
}

TEST_F(MountServiceFileOperationTest, MoveFilesToTheMountRootPlacesThePhotoInTheRootFolder) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto file_id  = FilesOf(mount_id).at(L"Day1/Morning/c.jpg");

  const auto result   = Move(mount_id, {file_id}, FolderIdOf(mount_id, L""));

  EXPECT_EQ(result.element_ids, std::vector<sl_element_id_t>{file_id});
  const auto root = MountOf(mount_id).root_path;
  EXPECT_TRUE(stdfs::exists(root / "c.jpg"));
  EXPECT_EQ(FilesOf(mount_id).at(L"c.jpg"), file_id);
  EXPECT_EQ(LocationOf(file_id).image_path, root / "c.jpg");
  EXPECT_EQ(HomeFoldersOf(mount_id, file_id), std::vector<std::wstring>{L""});
}

TEST_F(MountServiceFileOperationTest, MoveFilesToATakenNameKeepsBothPhotos) {
  WriteJpeg(disk_ / "Japan" / "Day1" / "x.jpg", 6);
  WriteJpeg(disk_ / "Japan" / "Day2" / "x.jpg", 7);
  const auto mount_id = MountAndScan(L"Japan");
  const auto files    = FilesOf(mount_id);
  const auto first    = files.at(L"Day1/x.jpg");
  const auto second   = files.at(L"Day2/x.jpg");
  const auto states   = std::vector{StateOf(mount_id, first), StateOf(mount_id, second)};
  const auto content  = ReadDirectoryContent(disk_);

  const auto result   = Move(mount_id, {first}, FolderIdOf(mount_id, L"Day2"));

  EXPECT_TRUE(result.element_ids.empty());
  EXPECT_EQ(result.failures, Failures({{first, Reason::kNameTaken}}));
  EXPECT_EQ(ReadDirectoryContent(disk_), content);
  EXPECT_EQ(FilesOf(mount_id), files);
  EXPECT_EQ((std::vector{StateOf(mount_id, first), StateOf(mount_id, second)}), states);
}

TEST_F(MountServiceFileOperationTest, MoveFilesToANameOfAFileWithNoPhotoKeepsBothFiles) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto file_id  = FilesOf(mount_id).at(L"Day1/b.jpg");
  const auto before   = StateOf(mount_id, file_id);
  // A file that the last scan did not see has the name in the destination directory. The
  // exclusive move of the platform refuses it.
  WriteJpeg(disk_ / "Japan" / "Day2" / "b.jpg", 8);
  const auto content = ReadDirectoryContent(disk_);
  const auto bytes   = BytesOf(disk_ / "Japan" / "Day2" / "b.jpg");

  const auto result  = Move(mount_id, {file_id}, FolderIdOf(mount_id, L"Day2"));

  EXPECT_TRUE(result.element_ids.empty());
  EXPECT_EQ(result.failures, Failures({{file_id, Reason::kNameTaken}}));
  EXPECT_EQ(commands_.move_calls, 1);
  EXPECT_EQ(ReadDirectoryContent(disk_), content);
  EXPECT_EQ(BytesOf(disk_ / "Japan" / "Day2" / "b.jpg"), bytes);
  EXPECT_EQ(StateOf(mount_id, file_id), before);
}

TEST_F(MountServiceFileOperationTest, MoveFilesToTheRecordedPathOfAMissingPhotoRunsNoCommand) {
  WriteJpeg(disk_ / "Japan" / "Day1" / "x.jpg", 6);
  WriteJpeg(disk_ / "Japan" / "Day2" / "x.jpg", 7);
  const auto mount_id = MountAndScan(L"Japan");
  const auto files    = FilesOf(mount_id);
  const auto first    = files.at(L"Day1/x.jpg");
  const auto missing  = files.at(L"Day2/x.jpg");
  stdfs::remove(disk_ / "Japan" / "Day2" / "x.jpg");
  ASSERT_EQ(ScanAndCheckDirectory(mount_id).missing_count, 1u);
  const auto states = std::vector{StateOf(mount_id, first), StateOf(mount_id, missing)};

  // The name is free on the disk, but a scan would give a file at this path to the missing
  // photo, and the moved photo would become missing.
  const auto result = Move(mount_id, {first}, FolderIdOf(mount_id, L"Day2"));

  EXPECT_EQ(result.failures, Failures({{first, Reason::kNameTaken}}));
  EXPECT_EQ(commands_.TotalCalls(), 0);
  EXPECT_TRUE(stdfs::exists(disk_ / "Japan" / "Day1" / "x.jpg"));
  EXPECT_EQ((std::vector{StateOf(mount_id, first), StateOf(mount_id, missing)}), states);
}

TEST_F(MountServiceFileOperationTest,
       MoveFilesOfTwoPhotosWithOneFingerprintMovesTheRequestedPhoto) {
  WriteJpeg(disk_ / "Japan" / "Day1" / "one.jpg", 6);
  stdfs::copy_file(disk_ / "Japan" / "Day1" / "one.jpg", disk_ / "Japan" / "Day1" / "two.jpg");
  WriteJpeg(disk_ / "Japan" / "Day2" / "d.jpg", 4);
  const auto mount_id  = MountAndScan(L"Japan");
  const auto files     = FilesOf(mount_id);
  const auto one       = files.at(L"Day1/one.jpg");
  const auto two       = files.at(L"Day1/two.jpg");
  const auto one_state = StateOf(mount_id, one);
  ASSERT_EQ(Store().ReadSourceFile(one)->fingerprint, Store().ReadSourceFile(two)->fingerprint);

  const auto result = Move(mount_id, {two}, FolderIdOf(mount_id, L"Day2"));

  EXPECT_EQ(result.element_ids, std::vector<sl_element_id_t>{two});
  EXPECT_TRUE(result.failures.empty());
  EXPECT_EQ(FilesOf(mount_id).at(L"Day2/two.jpg"), two);
  EXPECT_EQ(HomeFoldersOf(mount_id, two), std::vector<std::wstring>{L"Day2"});
  EXPECT_EQ(StateOf(mount_id, one), one_state);
  EXPECT_TRUE(stdfs::exists(disk_ / "Japan" / "Day1" / "one.jpg"));
}

TEST_F(MountServiceFileOperationTest, MoveFilesToTheFolderOfThePhotoIsRefused) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto files    = FilesOf(mount_id);
  const auto in_day1  = files.at(L"Day1/b.jpg");
  const auto in_root  = files.at(L"a.jpg");
  const auto content  = ReadDirectoryContent(disk_);

  EXPECT_EQ(Move(mount_id, {in_day1}, FolderIdOf(mount_id, L"Day1")).failures,
            Failures({{in_day1, Reason::kAlreadyInFolder}}));
  EXPECT_EQ(Move(mount_id, {in_root}, FolderIdOf(mount_id, L"")).failures,
            Failures({{in_root, Reason::kAlreadyInFolder}}));

  EXPECT_EQ(commands_.TotalCalls(), 0);
  EXPECT_EQ(ReadDirectoryContent(disk_), content);
  EXPECT_EQ(FilesOf(mount_id), files);
}

TEST_F(MountServiceFileOperationTest, MoveFilesRefusesAFolderOfAnotherMount) {
  WriteTrip(L"Japan");
  WriteTrip(L"Italy");
  const auto japan      = MountAndScan(L"Japan");
  const auto italy      = MountAndScan(L"Italy");
  const auto file_id    = FilesOf(japan).at(L"a.jpg");
  const auto collection = CreateCollection(L"Trips");
  const auto content    = ReadDirectoryContent(disk_);

  EXPECT_EQ(CodeOf([&] { (void)Move(japan, {file_id}, FolderIdOf(italy, L"Day1")); }),
            MountError::kFolderNotInMount);
  EXPECT_EQ(CodeOf([&] { (void)Move(japan, {file_id}, FolderIdOf(italy, L"")); }),
            MountError::kFolderNotInMount);
  EXPECT_EQ(CodeOf([&] { (void)Move(japan, {file_id}, collection); }),
            MountError::kFolderNotInMount);

  EXPECT_EQ(commands_.TotalCalls(), 0);
  EXPECT_EQ(ReadDirectoryContent(disk_), content);
  EXPECT_EQ(FilesOf(japan).at(L"a.jpg"), file_id);
}

TEST_F(MountServiceFileOperationTest, MoveFilesRefusesADestinationDirectoryThatIsGone) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto files    = FilesOf(mount_id);
  // The folder is stored; another application removed its directory after the last scan.
  const auto day2     = FolderIdOf(mount_id, L"Day2");
  stdfs::remove_all(disk_ / "Japan" / "Day2");

  EXPECT_EQ(CodeOf([&] { (void)Move(mount_id, {files.at(L"a.jpg")}, day2); }),
            MountError::kDirectoryUnreachable);

  EXPECT_EQ(commands_.TotalCalls(), 0);
  EXPECT_TRUE(stdfs::exists(disk_ / "Japan" / "a.jpg"));
  EXPECT_EQ(FilesOf(mount_id), files);
}

TEST_F(MountServiceFileOperationTest, MoveFilesGivesEachPhotoThatStaysItsReason) {
  WriteTrip(L"Japan");
  WriteTrip(L"Italy");
  const auto japan       = MountAndScan(L"Japan");
  const auto italy       = MountAndScan(L"Italy");
  const auto files       = FilesOf(japan);
  const auto changed     = files.at(L"a.jpg");
  const auto missing     = files.at(L"Day1/Morning/c.jpg");
  const auto gone        = files.at(L"Day1/b.jpg");
  const auto other_mount = FilesOf(italy).at(L"a.jpg");
  stdfs::remove(disk_ / "Japan" / "Day1" / "Morning" / "c.jpg");
  ASSERT_EQ(ScanAndCheckDirectory(japan).missing_count, 1u);
  // After the last scan: another application wrote one file and removed another.
  std::ofstream(disk_ / "Japan" / "a.jpg", std::ios::binary | std::ios::app) << "more bytes";
  stdfs::remove(disk_ / "Japan" / "Day1" / "b.jpg");

  const auto result =
      Move(japan, {changed, missing, gone, other_mount}, FolderIdOf(japan, L"Day2"));

  EXPECT_TRUE(result.element_ids.empty());
  EXPECT_EQ(result.failures, Failures({{changed, Reason::kFileChanged},
                                       {missing, Reason::kPhotoIsMissing},
                                       {gone, Reason::kFileChanged},
                                       {other_mount, Reason::kNotInMount}}));
  EXPECT_EQ(commands_.TotalCalls(), 0);
  EXPECT_TRUE(stdfs::exists(disk_ / "Japan" / "a.jpg"));
  EXPECT_TRUE(stdfs::exists(disk_ / "Italy" / "a.jpg"));
}

TEST_F(MountServiceFileOperationTest, MoveFilesKeepsThePhotoWhoseFileStays) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto files    = FilesOf(mount_id);
  const auto stays    = files.at(L"a.jpg");
  const auto volume   = files.at(L"Day1/b.jpg");
  const auto states   = std::vector{StateOf(mount_id, stays), StateOf(mount_id, volume)};
  // The commands report a success and a failure, and move no file.
  commands_.move      = [](const stdfs::path& source, const stdfs::path&) {
    return source.filename() == "a.jpg" ? SourceFileMoveStatus::kMoved
                                             : SourceFileMoveStatus::kOtherVolume;
  };

  const auto result = Move(mount_id, {stays, volume}, FolderIdOf(mount_id, L"Day2"));

  EXPECT_TRUE(result.element_ids.empty());
  EXPECT_EQ(result.failures,
            Failures({{stays, Reason::kFileStays}, {volume, Reason::kOtherVolume}}));
  EXPECT_EQ(commands_.move_calls, 2);
  EXPECT_EQ(FilesOf(mount_id), files);
  EXPECT_EQ((std::vector{StateOf(mount_id, stays), StateOf(mount_id, volume)}), states);
}

TEST_F(MountServiceFileOperationTest, MoveFilesMovesAPhotoWhoseCommandFailedButWhoseFileMoved) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto file_id  = FilesOf(mount_id).at(L"a.jpg");
  commands_.move      = [](const stdfs::path& source, const stdfs::path& destination) {
    stdfs::rename(source, destination);
    return SourceFileMoveStatus::kFailed;
  };

  const auto result = Move(mount_id, {file_id}, FolderIdOf(mount_id, L"Day2"));

  EXPECT_EQ(result.element_ids, std::vector<sl_element_id_t>{file_id});
  EXPECT_TRUE(result.failures.empty());
  EXPECT_EQ(FilesOf(mount_id).at(L"Day2/a.jpg"), file_id);
  EXPECT_EQ(HomeFoldersOf(mount_id, file_id), std::vector<std::wstring>{L"Day2"});
}

TEST_F(MountServiceFileOperationTest, MoveFilesRefusesWhenTheRootIsOnAnotherVolume) {
  std::string root_identity;
  const auto  mount_id = MountCardOnVolume(root_identity);
  const auto  files    = FilesOf(mount_id);
  const auto  day1     = FolderIdOf(mount_id, L"Day1");
  const auto  content  = ReadDirectoryContent(disk_);

  for (const auto& identity : {std::string("system volume"), std::string()}) {
    root_identity = identity;
    EXPECT_EQ(CodeOf([&] { (void)Move(mount_id, {files.at(L"a.jpg")}, day1); }),
              MountError::kDirectoryUnreachable)
        << "identity '" << identity << "'";
  }

  EXPECT_EQ(commands_.TotalCalls(), 0);
  EXPECT_EQ(ReadDirectoryContent(disk_), content);
  EXPECT_EQ(FilesOf(mount_id), files);
}

TEST_F(MountServiceFileOperationTest, ScanAfterMoveFilesChangesNothing) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");

  // Day1 keeps the directory Morning with a photo, so the scan keeps the folder Day1.
  ASSERT_EQ(Move(mount_id, {FilesOf(mount_id).at(L"Day1/b.jpg")}, FolderIdOf(mount_id, L"Day2"))
                .element_ids.size(),
            1u);

  ExpectScanChangesNothing(mount_id, 4);
}

TEST_F(MountServiceFileOperationTest, StateAfterMoveFilesIsEqualAfterProjectReopen) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto moved    = FilesOf(mount_id).at(L"Day2/d.jpg");
  ASSERT_EQ(Move(mount_id, {moved}, FolderIdOf(mount_id, L"Day1")).element_ids.size(), 1u);
  const auto after   = FilesOf(mount_id);
  const auto state   = StateOf(mount_id, moved);
  const auto sources = Store().ReadSourceFilesOfMount(mount_id);

  ReopenProjectAndService();

  EXPECT_EQ(FilesOf(mount_id), after);
  EXPECT_EQ(StateOf(mount_id, moved), state);
  EXPECT_EQ(Store().ReadSourceFilesOfMount(mount_id), sources);
  EXPECT_EQ(LibraryFileCount(), 4u);
  // Each stored path has its file on the disk.
  for (const auto& location : Store().ReadFileLocationsOfMount(mount_id)) {
    EXPECT_TRUE(stdfs::exists(location.image_path)) << location.image_path.string();
  }
}

TEST_F(MountServiceFileOperationTest, ScanFindsTheFilesOfAnOperationThatStoppedBeforeItsApplyStep) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto files    = FilesOf(mount_id);
  const auto deleted  = files.at(L"a.jpg");
  const auto moved    = files.at(L"Day1/b.jpg");
  const auto root_id  = RootIdOf(moved);
  SetRating(deleted, 5);
  const auto root = MountOf(mount_id).root_path;

  // The commands alone: the application stopped before the read of the disk.
  ASSERT_TRUE(DeleteSourceFilePermanently(root / "a.jpg"));
  ASSERT_EQ(MoveSourceFileExclusive(root / "Day1" / "b.jpg", root / "Day2" / "b.jpg"),
            SourceFileMoveStatus::kMoved);
  const auto scan = ScanAndCheckDirectory(mount_id);

  ASSERT_EQ(scan.status, MountScanStatus::kComplete) << scan.error;
  EXPECT_EQ(scan.missing_count, 1u);
  EXPECT_EQ(scan.moved_count, 1u);
  EXPECT_EQ(scan.imported_count, 0u);
  // The deleted file is a missing photo with its data.
  EXPECT_EQ(Store().ReadSourceFile(deleted)->state, SourceFileState::kMissing);
  EXPECT_EQ(RatingOf(deleted), 5);
  EXPECT_TRUE(HasEditHistory(deleted));
  // The moved file is the same photo at the new path.
  EXPECT_EQ(FilesOf(mount_id).at(L"Day2/b.jpg"), moved);
  EXPECT_EQ(RootIdOf(moved), root_id);
  EXPECT_EQ(LibraryFileCount(), 4u);
}

}  // namespace
}  // namespace altraw
