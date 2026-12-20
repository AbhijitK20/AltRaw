//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// Mounted File Operations Plan (#1620), FO6: MountService::MoveFolder and ReadFileIdsBelowFolder,
// on real temporary directories and a real project database. The library must change only when
// the directory command answered that it moved the directory and the read of the two paths shows
// the move, so the cases replace the command to make it fail, to leave the directory in place,
// or to move it with no apply step.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "app/mount_file_operation.hpp"
#include "app/mount_service.hpp"
#include "support/directory_link.hpp"
#include "support/mount_file_operation_fixture.hpp"
#include "type/source_file_record.hpp"
#include "utils/file/source_file_commands.hpp"

namespace altraw {
namespace {

using Status = MountFolderMoveStatus;

class MountServiceFolderMoveTest : public MountServiceFileOperationTest {
 protected:
  auto MoveFolder(mount_id_t mount_id, sl_element_id_t folder_id,
                  sl_element_id_t destination_folder_id) -> MountFolderMoveResult {
    MountFolderMoveRequest request;
    request.mount_id              = mount_id;
    request.folder_id             = folder_id;
    request.destination_folder_id = destination_folder_id;
    return service_->MoveFolder(request);
  }

  /// The move of the folder at @p directory below the folder at @p destination_directory.
  auto MoveFolder(mount_id_t mount_id, const std::wstring& directory,
                  const std::wstring& destination_directory) -> MountFolderMoveResult {
    return MoveFolder(mount_id, FolderIdOf(mount_id, directory),
                      FolderIdOf(mount_id, destination_directory));
  }

  /// The mounted folders by relative path.
  auto FoldersOf(mount_id_t mount_id) -> std::map<std::wstring, sl_element_id_t> {
    std::map<std::wstring, sl_element_id_t> folders;
    for (const auto& folder :
         Sleeve().ReadMountTree(MountOf(mount_id).root_folder_id, mount_id).folders) {
      folders.emplace(folder.relative_path, folder.folder_id);
    }
    return folders;
  }

  /// The state of each photo of the mount, by element id.
  auto StatesOf(mount_id_t mount_id) -> std::map<sl_element_id_t, PhotoState> {
    std::map<sl_element_id_t, PhotoState> states;
    for (const auto& [path, file_id] : FilesOf(mount_id)) {
      states.emplace(file_id, StateOf(mount_id, file_id));
    }
    return states;
  }

  /// The library part that a refused folder move must leave as it is.
  struct LibraryState {
    std::map<std::wstring, sl_element_id_t> folders;
    std::map<sl_element_id_t, PhotoState>   photos;

    auto                                    operator==(const LibraryState&) const -> bool = default;
  };

  auto LibraryOf(mount_id_t mount_id) -> LibraryState {
    return LibraryState{FoldersOf(mount_id), StatesOf(mount_id)};
  }
};

TEST_F(MountServiceFolderMoveTest, MoveFolderMovesTheDirectoryAndKeepsTheFolderAndThePhotos) {
  WriteTrip(L"Japan");
  const auto mount_id   = MountAndScan(L"Japan");
  const auto files      = FilesOf(mount_id);
  const auto folders    = FoldersOf(mount_id);
  const auto b          = files.at(L"Day1/b.jpg");
  const auto c          = files.at(L"Day1/Morning/c.jpg");
  const auto b_image    = LocationOf(b).image_id;
  const auto c_image    = LocationOf(c).image_id;
  const auto sources    = Store().ReadSourceFilesOfMount(mount_id);
  const auto b_root_id  = RootIdOf(b);
  const auto c_root_id  = RootIdOf(c);
  const auto other      = std::vector{StateOf(mount_id, files.at(L"a.jpg")),
                                 StateOf(mount_id, files.at(L"Day2/d.jpg"))};
  const auto b_bytes    = BytesOf(disk_ / "Japan" / "Day1" / "b.jpg");
  const auto c_bytes    = BytesOf(disk_ / "Japan" / "Day1" / "Morning" / "c.jpg");
  const auto collection = CreateCollection(L"Trips");
  ASSERT_TRUE(Sleeve().LinkFileToFolder(c, collection).success_);
  SetRating(b, 4);

  const auto result = MoveFolder(mount_id, L"Day1", L"Day2");

  EXPECT_EQ(result, (MountFolderMoveResult{Status::kMoved, 2}));
  EXPECT_EQ(commands_.directory_move_calls, 1);
  EXPECT_EQ(commands_.TotalCalls(), 0) << "a folder move gives no file command";
  // The directory is at the new path with each entry.
  const auto root = MountOf(mount_id).root_path;
  EXPECT_FALSE(stdfs::exists(root / "Day1"));
  EXPECT_EQ(BytesOf(root / "Day2" / "Day1" / "b.jpg"), b_bytes);
  EXPECT_EQ(BytesOf(root / "Day2" / "Day1" / "Morning" / "c.jpg"), c_bytes);
  // The folder and its child folder keep their elements.
  EXPECT_EQ(FoldersOf(mount_id), (std::map<std::wstring, sl_element_id_t>{
                                     {L"Day2", folders.at(L"Day2")},
                                     {L"Day2/Day1", folders.at(L"Day1")},
                                     {L"Day2/Day1/Morning", folders.at(L"Day1/Morning")}}));
  EXPECT_EQ(ElementOf(folders.at(L"Day1"))->element_name_, L"Day1");
  // The photos keep their elements, their images, their home folders, and their edit data.
  EXPECT_EQ(FilesOf(mount_id),
            (std::map<std::wstring, sl_element_id_t>{{L"a.jpg", files.at(L"a.jpg")},
                                                     {L"Day2/d.jpg", files.at(L"Day2/d.jpg")},
                                                     {L"Day2/Day1/b.jpg", b},
                                                     {L"Day2/Day1/Morning/c.jpg", c}}));
  EXPECT_EQ(LocationOf(b).image_id, b_image);
  EXPECT_EQ(LocationOf(c).image_id, c_image);
  EXPECT_EQ(LocationOf(b).image_path, root / "Day2" / "Day1" / "b.jpg");
  EXPECT_EQ(LocationOf(c).image_path, root / "Day2" / "Day1" / "Morning" / "c.jpg");
  EXPECT_EQ(HomeFoldersOf(mount_id, b), std::vector<std::wstring>{L"Day2/Day1"});
  EXPECT_EQ(HomeFoldersOf(mount_id, c), std::vector<std::wstring>{L"Day2/Day1/Morning"});
  EXPECT_EQ(ElementOf(b)->element_name_, L"b.jpg");
  EXPECT_EQ(RootIdOf(b), b_root_id);
  EXPECT_EQ(RootIdOf(c), c_root_id);
  EXPECT_EQ(RatingOf(b), 4);
  EXPECT_TRUE(IsInFolder(c, collection));
  // The operation writes no source record.
  EXPECT_EQ(Store().ReadSourceFilesOfMount(mount_id), sources);
  // The photos outside the folder are as they were.
  EXPECT_EQ((std::vector{StateOf(mount_id, files.at(L"a.jpg")),
                         StateOf(mount_id, files.at(L"Day2/d.jpg"))}),
            other);
  EXPECT_EQ(LibraryFileCount(), 4u);
  test::ExpectStorageInvariants(*project_->GetStorage());
}

TEST_F(MountServiceFolderMoveTest, MoveFolderWithThePlatformCommandMovesTheDirectory) {
  WriteTrip(L"Japan");
  const auto             mount_id = MountAndScan(L"Japan");
  const auto             morning  = FolderIdOf(mount_id, L"Day1/Morning");
  const auto             c        = FilesOf(mount_id).at(L"Day1/Morning/c.jpg");
  MountFolderMoveRequest request;
  request.mount_id              = mount_id;
  request.folder_id             = morning;
  request.destination_folder_id = FolderIdOf(mount_id, L"Day2");

  // The service of the project: its port has the command of the platform as the default.
  const auto result             = Mounts().MoveFolder(request);

  EXPECT_EQ(result, (MountFolderMoveResult{Status::kMoved, 1}));
  EXPECT_TRUE(stdfs::exists(disk_ / "Japan" / "Day2" / "Morning" / "c.jpg"));
  EXPECT_FALSE(stdfs::exists(disk_ / "Japan" / "Day1" / "Morning"));
  EXPECT_EQ(FolderIdOf(mount_id, L"Day2/Morning"), morning);
  EXPECT_EQ(FilesOf(mount_id).at(L"Day2/Morning/c.jpg"), c);
}

TEST_F(MountServiceFolderMoveTest, MoveFolderTakesTheMissingPhotosOfTheFolder) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto missing  = FilesOf(mount_id).at(L"Day1/b.jpg");
  stdfs::remove(disk_ / "Japan" / "Day1" / "b.jpg");
  ASSERT_EQ(ScanAndCheckDirectory(mount_id).missing_count, 1u);
  const auto source = Store().ReadSourceFile(missing);

  const auto result = MoveFolder(mount_id, L"Day1", L"Day2");

  // The count has the missing photo: its recorded path changed too.
  EXPECT_EQ(result, (MountFolderMoveResult{Status::kMoved, 2}));
  EXPECT_EQ(LocationOf(missing).image_path,
            MountOf(mount_id).root_path / "Day2" / "Day1" / "b.jpg");
  EXPECT_EQ(HomeFoldersOf(mount_id, missing), std::vector<std::wstring>{L"Day2/Day1"});
  EXPECT_EQ(Store().ReadSourceFile(missing), source);
  ASSERT_TRUE(source.has_value());
  EXPECT_EQ(source->state, SourceFileState::kMissing);
  // The scan finds the photo still missing, in the moved folder.
  const auto scan = ScanAndCheckDirectory(mount_id);
  ASSERT_EQ(scan.status, MountScanStatus::kComplete) << scan.error;
  EXPECT_EQ(scan.still_missing_count, 1u);
  EXPECT_EQ(scan.missing_count, 0u);
  EXPECT_EQ(scan.moved_count, 0u);
  EXPECT_EQ(scan.fingerprint_read_count, 0u);
  EXPECT_EQ(FilesOf(mount_id).at(L"Day2/Day1/b.jpg"), missing);
  EXPECT_EQ(HomeFoldersOf(mount_id, missing), std::vector<std::wstring>{L"Day2/Day1"});
}

TEST_F(MountServiceFolderMoveTest, MoveFolderTakesTheFilesThatAreNoPhotos) {
  WriteTrip(L"Japan");
  std::ofstream(disk_ / "Japan" / "Day1" / "notes.txt") << "day one";
  stdfs::create_directories(disk_ / "Japan" / "Day1" / "Sidecars");
  std::ofstream(disk_ / "Japan" / "Day1" / "Sidecars" / "b.xmp") << "sidecar";
  const auto mount_id = MountAndScan(L"Japan");

  const auto result   = MoveFolder(mount_id, L"Day1", L"Day2");

  EXPECT_EQ(result.status, Status::kMoved);
  const auto moved = disk_ / "Japan" / "Day2" / "Day1";
  EXPECT_EQ(BytesOf(moved / "notes.txt"), "day one");
  EXPECT_EQ(BytesOf(moved / "Sidecars" / "b.xmp"), "sidecar");
  EXPECT_FALSE(stdfs::exists(disk_ / "Japan" / "Day1"));
  // A directory with no image file has no folder, before and after the move.
  EXPECT_FALSE(FoldersOf(mount_id).contains(L"Day2/Day1/Sidecars"));
}

TEST_F(MountServiceFolderMoveTest, MoveFolderToTheMountRoot) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto folders  = FoldersOf(mount_id);
  const auto files    = FilesOf(mount_id);

  const auto result   = MoveFolder(mount_id, L"Day1/Morning", L"");

  EXPECT_EQ(result, (MountFolderMoveResult{Status::kMoved, 1}));
  const auto root = MountOf(mount_id).root_path;
  EXPECT_TRUE(stdfs::exists(root / "Morning" / "c.jpg"));
  EXPECT_FALSE(stdfs::exists(root / "Day1" / "Morning"));
  EXPECT_EQ(FoldersOf(mount_id),
            (std::map<std::wstring, sl_element_id_t>{{L"Day1", folders.at(L"Day1")},
                                                     {L"Day2", folders.at(L"Day2")},
                                                     {L"Morning", folders.at(L"Day1/Morning")}}));
  const auto c = files.at(L"Day1/Morning/c.jpg");
  EXPECT_EQ(LocationOf(c).image_path, root / "Morning" / "c.jpg");
  EXPECT_EQ(HomeFoldersOf(mount_id, c), std::vector<std::wstring>{L"Morning"});
  // The photo of the old parent stays in it.
  EXPECT_EQ(FilesOf(mount_id).at(L"Day1/b.jpg"), files.at(L"Day1/b.jpg"));
  ExpectScanChangesNothing(mount_id, 4);
}

TEST_F(MountServiceFolderMoveTest, MoveFolderRefusesATakenDirectoryName) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto library  = LibraryOf(mount_id);
  // After the last scan, another application made a directory with the name in the destination.
  // It holds no image file, so the library has no folder for it: the exclusive rename refuses.
  const auto taken    = disk_ / "Japan" / "Day2" / "Day1";
  stdfs::create_directories(taken);

  for (const bool with_file : {false, true}) {
    if (with_file) {
      std::ofstream(taken / "keep.txt") << "keep";
    }
    const auto content = ReadDirectoryContent(disk_);

    const auto result  = MoveFolder(mount_id, L"Day1", L"Day2");

    EXPECT_EQ(result, (MountFolderMoveResult{Status::kNameTaken, 0})) << "file: " << with_file;
    // No directory was merged: each entry is where it was.
    EXPECT_EQ(ReadDirectoryContent(disk_), content);
    EXPECT_EQ(LibraryOf(mount_id), library);
  }
  EXPECT_EQ(commands_.directory_move_calls, 2);
  EXPECT_EQ(BytesOf(taken / "keep.txt"), "keep");
  EXPECT_FALSE(stdfs::exists(taken / "b.jpg"));
}

TEST_F(MountServiceFolderMoveTest, MoveFolderRefusesANameOfAFolderWithOnlyMissingPhotos) {
  WriteJpeg(disk_ / "Japan" / "Day1" / "b.jpg", 2);
  WriteJpeg(disk_ / "Japan" / "Day2" / "d.jpg", 4);
  WriteJpeg(disk_ / "Japan" / "Day2" / "Day1" / "x.jpg", 6);
  const auto mount_id = MountAndScan(L"Japan");
  // The directory of the folder Day2/Day1 is gone. Its photo is missing, so the folder stays in
  // the library, and its name is free on the disk.
  stdfs::remove_all(disk_ / "Japan" / "Day2" / "Day1");
  ASSERT_EQ(ScanAndCheckDirectory(mount_id).missing_count, 1u);
  ASSERT_TRUE(FoldersOf(mount_id).contains(L"Day2/Day1"));
  const auto library = LibraryOf(mount_id);
  const auto content = ReadDirectoryContent(disk_);

  const auto result  = MoveFolder(mount_id, L"Day1", L"Day2");

  EXPECT_EQ(result, (MountFolderMoveResult{Status::kNameTaken, 0}));
  EXPECT_EQ(commands_.directory_move_calls, 0);
  EXPECT_EQ(ReadDirectoryContent(disk_), content);
  EXPECT_EQ(LibraryOf(mount_id), library);
}

TEST_F(MountServiceFolderMoveTest, MoveFolderRefusesItsOwnSubtreeAndItsParent) {
  std::string root_identity;
  const auto  mount_id = MountCardOnVolume(root_identity);
  const auto  library  = LibraryOf(mount_id);
  const auto  content  = ReadDirectoryContent(disk_);

  // The two refusals come before each read of the disk: the answers are equal while the root
  // directory is on another volume, where each other request is refused as unreachable.
  for (const auto& identity : {std::string("card volume"), std::string("system volume")}) {
    root_identity = identity;
    EXPECT_EQ(MoveFolder(mount_id, L"Day1", L"Day1").status, Status::kIntoOwnSubtree);
    EXPECT_EQ(MoveFolder(mount_id, L"Day1", L"Day1/Morning").status, Status::kIntoOwnSubtree);
    EXPECT_EQ(MoveFolder(mount_id, L"Day1", L"").status, Status::kAlreadyInFolder);
    EXPECT_EQ(MoveFolder(mount_id, L"Day1/Morning", L"Day1").status, Status::kAlreadyInFolder);
  }

  EXPECT_EQ(commands_.directory_move_calls, 0);
  EXPECT_EQ(ReadDirectoryContent(disk_), content);
  root_identity = "card volume";
  EXPECT_EQ(LibraryOf(mount_id), library);
}

TEST_F(MountServiceFolderMoveTest, MoveFolderRefusesTheMountRootAndAFolderOfAnotherMount) {
  WriteTrip(L"Japan");
  WriteTrip(L"Italy");
  const auto japan      = MountAndScan(L"Japan");
  const auto italy      = MountAndScan(L"Italy");
  const auto collection = CreateCollection(L"Trips");
  const auto japan_day1 = FolderIdOf(japan, L"Day1");
  const auto japan_day2 = FolderIdOf(japan, L"Day2");
  const auto japan_root = FolderIdOf(japan, L"");
  const auto italy_day2 = FolderIdOf(italy, L"Day2");
  const auto library    = std::vector{LibraryOf(japan), LibraryOf(italy)};
  const auto content    = ReadDirectoryContent(disk_);
  const auto code       = [&](sl_element_id_t folder_id, sl_element_id_t destination_folder_id) {
    return CodeOf([&] { (void)MoveFolder(japan, folder_id, destination_folder_id); });
  };

  // The source: the root folder, a folder of another mount, an ordinary collection.
  EXPECT_EQ(code(japan_root, japan_day2), MountError::kFolderNotInMount);
  EXPECT_EQ(code(italy_day2, japan_day2), MountError::kFolderNotInMount);
  EXPECT_EQ(code(collection, japan_day2), MountError::kFolderNotInMount);
  // The destination: a folder of another mount, its root folder, an ordinary collection.
  EXPECT_EQ(code(japan_day1, italy_day2), MountError::kFolderNotInMount);
  EXPECT_EQ(code(japan_day1, FolderIdOf(italy, L"")), MountError::kFolderNotInMount);
  EXPECT_EQ(code(japan_day1, collection), MountError::kFolderNotInMount);
  EXPECT_EQ(CodeOf([&] { (void)MoveFolder(japan + italy + 1, japan_day1, japan_day2); }),
            MountError::kUnknownMount);

  EXPECT_EQ(commands_.directory_move_calls, 0);
  EXPECT_EQ(ReadDirectoryContent(disk_), content);
  EXPECT_EQ((std::vector{LibraryOf(japan), LibraryOf(italy)}), library);
}

TEST_F(MountServiceFolderMoveTest, MoveFolderRefusesAnUnreachableRootOrDestinationDirectory) {
  std::string root_identity;
  const auto  mount_id = MountCardOnVolume(root_identity);
  const auto  library  = LibraryOf(mount_id);
  const auto  day1     = FolderIdOf(mount_id, L"Day1");
  const auto  day2     = FolderIdOf(mount_id, L"Day2");

  // The root directory is on another volume, or it has no volume identity.
  for (const auto& identity : {std::string("system volume"), std::string()}) {
    root_identity = identity;
    EXPECT_EQ(CodeOf([&] { (void)MoveFolder(mount_id, day1, day2); }),
              MountError::kDirectoryUnreachable)
        << "identity '" << identity << "'";
  }
  // The folder Day2 is stored; another application removed its directory after the last scan.
  root_identity = "card volume";
  stdfs::remove_all(disk_ / "Card" / "Day2");
  EXPECT_EQ(CodeOf([&] { (void)MoveFolder(mount_id, day1, day2); }),
            MountError::kDirectoryUnreachable);

  EXPECT_EQ(commands_.directory_move_calls, 0);
  EXPECT_TRUE(stdfs::exists(disk_ / "Card" / "Day1" / "Morning" / "c.jpg"));
  EXPECT_EQ(LibraryOf(mount_id), library);
}

TEST_F(MountServiceFolderMoveTest, MoveFolderLeavesTheLibraryWhenTheCommandFails) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto library  = LibraryOf(mount_id);
  const auto content  = ReadDirectoryContent(disk_);
  const auto answers  = std::vector<std::pair<SourceFileMoveStatus, Status>>{
      {SourceFileMoveStatus::kFailed, Status::kFolderStays},
      {SourceFileMoveStatus::kNameTaken, Status::kNameTaken},
      {SourceFileMoveStatus::kOtherVolume, Status::kOtherVolume}};

  for (const auto& [answer, status] : answers) {
    // A port that fails: an open file below the directory on Windows, or a read-only directory.
    commands_.move_directory = [answer = answer](const stdfs::path&, const stdfs::path&) {
      return answer;
    };

    EXPECT_EQ(MoveFolder(mount_id, L"Day1", L"Day2"), (MountFolderMoveResult{status, 0}));

    EXPECT_EQ(ReadDirectoryContent(disk_), content);
    EXPECT_EQ(LibraryOf(mount_id), library);
  }
  EXPECT_EQ(commands_.directory_move_calls, 3);
}

TEST_F(MountServiceFolderMoveTest,
       MoveFolderLeavesTheLibraryWhenTheCommandAnswersMovedAndTheDirectoryStays) {
  WriteTrip(L"Japan");
  const auto mount_id      = MountAndScan(L"Japan");
  const auto library       = LibraryOf(mount_id);
  const auto content       = ReadDirectoryContent(disk_);
  // The answer of the command alone changes no library data.
  commands_.move_directory = [](const stdfs::path&, const stdfs::path&) {
    return SourceFileMoveStatus::kMoved;
  };

  const auto result = MoveFolder(mount_id, L"Day1", L"Day2");

  EXPECT_EQ(result, (MountFolderMoveResult{Status::kFolderStays, 0}));
  EXPECT_EQ(commands_.directory_move_calls, 1);
  EXPECT_EQ(ReadDirectoryContent(disk_), content);
  EXPECT_EQ(LibraryOf(mount_id), library);

  // The answer is true for the old path, and another entry type is at the new path: the read
  // of the two paths must show a directory there.
  commands_.move_directory = [](const stdfs::path& source, const stdfs::path& destination) {
    stdfs::rename(source, source.parent_path() / "Elsewhere");
    std::ofstream(destination) << "a file with the name";
    return SourceFileMoveStatus::kMoved;
  };

  EXPECT_EQ(MoveFolder(mount_id, L"Day1", L"Day2"),
            (MountFolderMoveResult{Status::kFolderStays, 0}));
  EXPECT_EQ(LibraryOf(mount_id), library);
}

TEST_F(MountServiceFolderMoveTest, MoveFolderReportsADirectoryThatIsGone) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto library  = LibraryOf(mount_id);
  // After the last scan, another application moved the directory out of the mounted directory.
  stdfs::rename(disk_ / "Japan" / "Day1", disk_ / "Outside");

  EXPECT_EQ(MoveFolder(mount_id, L"Day1", L"Day2"),
            (MountFolderMoveResult{Status::kFolderChanged, 0}));

  // A file with the name of the directory is no directory.
  std::ofstream(disk_ / "Japan" / "Day1") << "a file";
  EXPECT_EQ(MoveFolder(mount_id, L"Day1", L"Day2").status, Status::kFolderChanged);
  stdfs::remove(disk_ / "Japan" / "Day1");

  // A link with the name is no directory: the command would move the link.
  if (test::CreateDirectoryLink(disk_ / "Japan" / "Day1", disk_ / "Outside")) {
    EXPECT_EQ(MoveFolder(mount_id, L"Day1", L"Day2").status, Status::kFolderChanged);
    test::RemoveDirectoryLink(disk_ / "Japan" / "Day1");
  }

  EXPECT_EQ(commands_.directory_move_calls, 0);
  EXPECT_FALSE(stdfs::exists(disk_ / "Japan" / "Day2" / "Day1"));
  EXPECT_TRUE(stdfs::exists(disk_ / "Outside" / "Morning" / "c.jpg"));
  EXPECT_EQ(LibraryOf(mount_id), library);
}

TEST_F(MountServiceFolderMoveTest, AScanAfterAFolderMoveChangesNothing) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");

  ASSERT_EQ(MoveFolder(mount_id, L"Day1", L"Day2"), (MountFolderMoveResult{Status::kMoved, 2}));

  // The change list is empty, and the scan reads no fingerprint.
  ExpectScanChangesNothing(mount_id, 4);
}

TEST_F(MountServiceFolderMoveTest, AScanCompletesAFolderMoveWhoseApplyStepDidNotRun) {
  WriteTrip(L"Japan");
  const auto mount_id  = MountAndScan(L"Japan");
  const auto files     = FilesOf(mount_id);
  const auto b         = files.at(L"Day1/b.jpg");
  const auto c         = files.at(L"Day1/Morning/c.jpg");
  const auto b_root_id = RootIdOf(b);
  const auto library   = LibraryOf(mount_id);
  SetRating(c, 3);
  // The directory moves, and the answer stops the operation before its apply step: the state
  // after a stop of the application between the command and the apply step.
  commands_.move_directory = [](const stdfs::path& source, const stdfs::path& destination) {
    (void)MoveSourceDirectoryExclusive(source, destination);
    return SourceFileMoveStatus::kFailed;
  };
  ASSERT_EQ(MoveFolder(mount_id, L"Day1", L"Day2"),
            (MountFolderMoveResult{Status::kFolderStays, 0}));
  ASSERT_TRUE(stdfs::exists(disk_ / "Japan" / "Day2" / "Day1" / "b.jpg"));
  ASSERT_EQ(FilesOf(mount_id), files);
  ASSERT_EQ(FoldersOf(mount_id), library.folders);

  const auto scan = ScanAndCheckDirectory(mount_id);

  // The scan pairs each file by its fingerprint: each photo keeps its element and its edits.
  ASSERT_EQ(scan.status, MountScanStatus::kComplete) << scan.error;
  EXPECT_EQ(scan.moved_count, 2u);
  EXPECT_EQ(scan.missing_count, 0u);
  EXPECT_EQ(scan.imported_count, 0u);
  EXPECT_EQ(FilesOf(mount_id),
            (std::map<std::wstring, sl_element_id_t>{{L"a.jpg", files.at(L"a.jpg")},
                                                     {L"Day2/d.jpg", files.at(L"Day2/d.jpg")},
                                                     {L"Day2/Day1/b.jpg", b},
                                                     {L"Day2/Day1/Morning/c.jpg", c}}));
  EXPECT_EQ(HomeFoldersOf(mount_id, c), std::vector<std::wstring>{L"Day2/Day1/Morning"});
  EXPECT_EQ(RootIdOf(b), b_root_id);
  EXPECT_EQ(RatingOf(c), 3);
  EXPECT_EQ(FolderPathsOf(mount_id),
            (std::vector<std::wstring>{L"Day2", L"Day2/Day1", L"Day2/Day1/Morning"}));
  EXPECT_EQ(LibraryFileCount(), 4u);
}

TEST_F(MountServiceFolderMoveTest,
       MoveFolderWithAChangedFileKeepsThePhotoAndTheScanReportsTheChange) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto changed  = FilesOf(mount_id).at(L"Day1/b.jpg");
  const auto source   = Store().ReadSourceFile(changed);
  // After the last scan, another application wrote the file. The folder move runs no check of
  // each file (FP23): the rename changes no file.
  std::ofstream(disk_ / "Japan" / "Day1" / "b.jpg", std::ios::binary | std::ios::app)
      << "more bytes";

  const auto result = MoveFolder(mount_id, L"Day1", L"Day2");

  EXPECT_EQ(result, (MountFolderMoveResult{Status::kMoved, 2}));
  EXPECT_EQ(FilesOf(mount_id).at(L"Day2/Day1/b.jpg"), changed);
  EXPECT_EQ(Store().ReadSourceFile(changed), source);
  // The scan reads the changed file at its new path.
  const auto scan = ScanAndCheckDirectory(mount_id);
  ASSERT_EQ(scan.status, MountScanStatus::kComplete) << scan.error;
  EXPECT_EQ(scan.changed_in_place_count, 1u);
  EXPECT_EQ(scan.moved_count, 0u);
  EXPECT_EQ(scan.missing_count, 0u);
  EXPECT_EQ(scan.imported_count, 0u);
  EXPECT_EQ(FilesOf(mount_id).at(L"Day2/Day1/b.jpg"), changed);
  EXPECT_NE(Store().ReadSourceFile(changed)->byte_size, source->byte_size);
}

TEST_F(MountServiceFolderMoveTest, ReopenAfterAFolderMoveShowsTheNewPaths) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  ASSERT_EQ(MoveFolder(mount_id, L"Day1", L"Day2").status, Status::kMoved);
  const auto library = LibraryOf(mount_id);
  const auto files   = FilesOf(mount_id);
  const auto sources = Store().ReadSourceFilesOfMount(mount_id);

  ReopenProjectAndService();

  EXPECT_EQ(LibraryOf(mount_id), library);
  EXPECT_EQ(FilesOf(mount_id), files);
  EXPECT_TRUE(files.contains(L"Day2/Day1/Morning/c.jpg"));
  EXPECT_EQ(Store().ReadSourceFilesOfMount(mount_id), sources);
  EXPECT_EQ(LibraryFileCount(), 4u);
  // The tree and the paths are equal to the disk: each stored path has its file, and each
  // folder has its directory.
  const auto root = MountOf(mount_id).root_path;
  for (const auto& location : Store().ReadFileLocationsOfMount(mount_id)) {
    EXPECT_TRUE(stdfs::exists(location.image_path)) << location.image_path.string();
  }
  for (const auto& [directory, folder_id] : FoldersOf(mount_id)) {
    EXPECT_TRUE(stdfs::is_directory(root / stdfs::path(directory)));
  }
  ExpectScanChangesNothing(mount_id, 4);
}

TEST_F(MountServiceFolderMoveTest,
       ReadFileIdsBelowFolderGivesThePhotosOfTheFolderAndOfItsChildFolders) {
  WriteTrip(L"Japan");
  WriteTrip(L"Italy");
  const auto japan  = MountAndScan(L"Japan");
  const auto italy  = MountAndScan(L"Italy");
  const auto files  = FilesOf(japan);
  const auto sorted = [](std::vector<sl_element_id_t> ids) {
    std::sort(ids.begin(), ids.end());
    return ids;
  };
  const auto b = files.at(L"Day1/b.jpg");
  const auto c = files.at(L"Day1/Morning/c.jpg");
  // A missing photo of the folder is a photo of the folder.
  stdfs::remove(disk_ / "Japan" / "Day1" / "b.jpg");
  ASSERT_EQ(ScanAndCheckDirectory(japan).missing_count, 1u);

  EXPECT_EQ(service_->ReadFileIdsBelowFolder(japan, FolderIdOf(japan, L"Day1")), sorted({b, c}));
  EXPECT_EQ(service_->ReadFileIdsBelowFolder(japan, FolderIdOf(japan, L"Day1/Morning")),
            std::vector<sl_element_id_t>{c});
  EXPECT_EQ(service_->ReadFileIdsBelowFolder(japan, FolderIdOf(japan, L"")),
            sorted({files.at(L"a.jpg"), b, c, files.at(L"Day2/d.jpg")}));
  EXPECT_EQ(
      CodeOf([&] { (void)service_->ReadFileIdsBelowFolder(japan, FolderIdOf(italy, L"Day1")); }),
      MountError::kFolderNotInMount);
  EXPECT_EQ(CodeOf([&] {
              (void)service_->ReadFileIdsBelowFolder(japan + italy + 1, FolderIdOf(japan, L""));
            }),
            MountError::kUnknownMount);
  EXPECT_EQ(commands_.directory_move_calls + commands_.TotalCalls(), 0);
}

// The measurement of FO6 step 7: the time of MoveFolder for a folder with 5000 photos. The
// directory command is one rename, so the time of the call is the time of the apply step: the
// tree write and the write of 5000 recorded paths. The test sets no limit; run it with
// --gtest_also_run_disabled_tests and read the printed line.
TEST_F(MountServiceFolderMoveTest, DISABLED_ReportsTheTimeOfAFolderMoveWith5000Photos) {
  constexpr int kPhotoCount = 5000;
  const auto    folder      = disk_ / "Japan" / "Day1";
  WriteJpeg(folder / "p0.jpg", 1);
  const auto bytes = BytesOf(folder / "p0.jpg");
  for (int i = 1; i < kPhotoCount; ++i) {
    // The bytes after the end marker of the JPEG give each file its own fingerprint.
    std::ofstream(folder / ("p" + std::to_string(i) + ".jpg"), std::ios::binary)
        << bytes << "photo " << i;
  }
  WriteJpeg(disk_ / "Japan" / "Day2" / "d.jpg", 4);
  const auto mount_id = MountAndScan(L"Japan");
  ASSERT_EQ(FilesOf(mount_id).size(), static_cast<std::size_t>(kPhotoCount) + 1);
  std::chrono::steady_clock::duration command_time{};
  commands_.move_directory = [&command_time](const stdfs::path& source,
                                             const stdfs::path& destination) {
    const auto begin  = std::chrono::steady_clock::now();
    const auto status = MoveSourceDirectoryExclusive(source, destination);
    command_time      = std::chrono::steady_clock::now() - begin;
    return status;
  };

  const auto begin  = std::chrono::steady_clock::now();
  const auto result = MoveFolder(mount_id, L"Day1", L"Day2");
  const auto total  = std::chrono::steady_clock::now() - begin;

  ASSERT_EQ(result, (MountFolderMoveResult{Status::kMoved, kPhotoCount}));
  const auto ms = [](std::chrono::steady_clock::duration time) {
    return std::chrono::duration<double, std::milli>(time).count();
  };
  std::cout << "[ MEASURED ] MoveFolder with " << kPhotoCount << " photos: " << ms(total)
            << " ms, of which the directory command " << ms(command_time) << " ms\n";
  ExpectScanChangesNothing(mount_id, static_cast<std::size_t>(kPhotoCount) + 1);
}

}  // namespace
}  // namespace altraw
