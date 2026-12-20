//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// Mounted File Operations Plan (#1620): MountService::DeleteFiles, on real temporary directories
// and a real project database. Each library change must come from the read of the disk after the
// command, so the cases replace a command to make it fail or to leave the file in place.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "app/mount_file_operation.hpp"
#include "app/mount_service.hpp"
#include "support/mount_file_operation_fixture.hpp"
#include "support/trash_item.hpp"
#include "type/source_file_record.hpp"
#include "utils/file/source_file_commands.hpp"

namespace altraw {
namespace {

using Reason = MountFileFailureReason;

TEST_F(MountServiceFileOperationTest, DeleteFilesRemovesThePhotoWhoseFileIsGone) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto files    = FilesOf(mount_id);
  const auto file_id  = files.at(L"Day2/d.jpg");
  const auto other_id = files.at(L"Day1/b.jpg");
  const auto image_id = LocationOf(file_id).image_id;
  const auto other    = StateOf(mount_id, other_id);
  ASSERT_TRUE(HasEditHistory(file_id));

  const auto result = Delete(mount_id, {file_id}, MountFileDisposal::kTrash);

  EXPECT_EQ(result.element_ids, std::vector<sl_element_id_t>{file_id});
  EXPECT_EQ(result.image_ids, std::vector<image_id_t>{image_id});
  EXPECT_TRUE(result.failures.empty());
  EXPECT_EQ(commands_.trash_calls, 1);
  EXPECT_EQ(commands_.delete_calls, 0);
  EXPECT_FALSE(stdfs::exists(disk_ / "Japan" / "Day2" / "d.jpg"));
  // The element, its Image binding, its source record, and its edit data are gone.
  EXPECT_FALSE(FilesOf(mount_id).contains(L"Day2/d.jpg"));
  EXPECT_FALSE(Store().ReadSourceFile(file_id).has_value());
  EXPECT_EQ(edit_data_removed_, std::vector<sl_element_id_t>{file_id});
  EXPECT_FALSE(HasEditHistory(file_id));
  EXPECT_EQ(LibraryFileCount(), 3u);
  EXPECT_EQ(SummaryOf(mount_id).present_count, 3u);
  EXPECT_EQ(SummaryOf(mount_id).missing_count, 0u);
  // Another photo of the mount is unchanged.
  EXPECT_EQ(StateOf(mount_id, other_id), other);
  EXPECT_TRUE(HasEditHistory(other_id));
  EXPECT_TRUE(stdfs::exists(disk_ / "Japan" / "Day1" / "b.jpg"));
  test::ExpectStorageInvariants(*project_->GetStorage());
}

TEST_F(MountServiceFileOperationTest, DeleteFilesKeepsThePhotoWhoseFileStays) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto file_id  = FilesOf(mount_id).at(L"a.jpg");
  const auto before   = StateOf(mount_id, file_id);
  // A trash that reports success and does not take the file.
  commands_.trash     = [](const stdfs::path&) { return true; };

  const auto result   = Delete(mount_id, {file_id}, MountFileDisposal::kTrash);

  EXPECT_TRUE(result.element_ids.empty());
  EXPECT_EQ(result.failures, Failures({{file_id, Reason::kFileStays}}));
  EXPECT_EQ(commands_.trash_calls, 1);
  EXPECT_EQ(commands_.delete_calls, 0) << "a file that the trash left is never deleted";
  EXPECT_TRUE(stdfs::exists(disk_ / "Japan" / "a.jpg"));
  EXPECT_EQ(StateOf(mount_id, file_id), before);
  EXPECT_TRUE(HasEditHistory(file_id));
  EXPECT_TRUE(edit_data_removed_.empty());
  EXPECT_EQ(LibraryFileCount(), 4u);
}

TEST_F(MountServiceFileOperationTest,
       DeleteFilesRemovesAPhotoWhoseCommandFailedButWhoseFileIsGone) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto file_id  = FilesOf(mount_id).at(L"a.jpg");
  commands_.remove    = [](const stdfs::path& path) {
    stdfs::remove(path);
    return false;
  };

  const auto result = Delete(mount_id, {file_id});

  EXPECT_EQ(result.element_ids, std::vector<sl_element_id_t>{file_id});
  EXPECT_TRUE(result.failures.empty());
  EXPECT_FALSE(FilesOf(mount_id).contains(L"a.jpg"));
  EXPECT_FALSE(Store().ReadSourceFile(file_id).has_value());
  EXPECT_EQ(LibraryFileCount(), 3u);
}

TEST_F(MountServiceFileOperationTest, DeleteFilesSkipsAFileThatChangedOnDisk) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto file_id  = FilesOf(mount_id).at(L"a.jpg");
  const auto before   = StateOf(mount_id, file_id);
  // Another application wrote the file after the last scan: it has another byte size.
  std::ofstream(disk_ / "Japan" / "a.jpg", std::ios::binary | std::ios::app) << "more bytes";

  const auto result = Delete(mount_id, {file_id});

  EXPECT_TRUE(result.element_ids.empty());
  EXPECT_EQ(result.failures, Failures({{file_id, Reason::kFileChanged}}));
  EXPECT_EQ(commands_.TotalCalls(), 0);
  EXPECT_TRUE(stdfs::exists(disk_ / "Japan" / "a.jpg"));
  EXPECT_EQ(StateOf(mount_id, file_id), before);
  EXPECT_EQ(LibraryFileCount(), 4u);
}

TEST_F(MountServiceFileOperationTest, DeleteFilesRemovesAMissingPhotoWithoutACommand) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto file_id  = FilesOf(mount_id).at(L"Day2/d.jpg");
  stdfs::remove(disk_ / "Japan" / "Day2" / "d.jpg");
  ASSERT_EQ(ScanAndCheckDirectory(mount_id).missing_count, 1u);

  const auto result = Delete(mount_id, {file_id}, MountFileDisposal::kTrash);

  EXPECT_EQ(result.element_ids, std::vector<sl_element_id_t>{file_id});
  EXPECT_TRUE(result.failures.empty());
  EXPECT_EQ(commands_.TotalCalls(), 0);
  EXPECT_FALSE(Store().ReadSourceFile(file_id).has_value());
  EXPECT_EQ(edit_data_removed_, std::vector<sl_element_id_t>{file_id});
  EXPECT_EQ(SummaryOf(mount_id).missing_count, 0u);
  EXPECT_EQ(LibraryFileCount(), 3u);
}

TEST_F(MountServiceFileOperationTest, DeleteFilesKeepsAMissingPhotoWhoseFileIsAtItsPathAgain) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto file_id  = FilesOf(mount_id).at(L"Day2/d.jpg");
  const auto path     = disk_ / "Japan" / "Day2" / "d.jpg";
  stdfs::rename(path, disk_ / "d kept.jpg");
  ASSERT_EQ(ScanAndCheckDirectory(mount_id).missing_count, 1u);
  // The file returned after the last scan. The library did not see it.
  stdfs::rename(disk_ / "d kept.jpg", path);
  const auto before = StateOf(mount_id, file_id);

  const auto result = Delete(mount_id, {file_id});

  EXPECT_TRUE(result.element_ids.empty());
  EXPECT_EQ(result.failures, Failures({{file_id, Reason::kFileChanged}}));
  EXPECT_EQ(commands_.TotalCalls(), 0);
  EXPECT_TRUE(stdfs::exists(path));
  EXPECT_EQ(StateOf(mount_id, file_id), before);
  // The scan that follows the operation makes the photo present with its edit data.
  EXPECT_EQ(ScanAndCheckDirectory(mount_id).returned_count, 1u);
  EXPECT_TRUE(HasEditHistory(file_id));
}

TEST_F(MountServiceFileOperationTest, DeleteFilesRefusesWhenTheRootIsOnAnotherVolume) {
  std::string root_identity;
  const auto  mount_id = MountCardOnVolume(root_identity);
  const auto  files    = FilesOf(mount_id);
  const auto  sources  = Store().ReadSourceFilesOfMount(mount_id);
  const auto  content  = ReadDirectoryContent(disk_);

  for (const auto& identity : {std::string("system volume"), std::string()}) {
    root_identity = identity;
    EXPECT_EQ(CodeOf([&] { (void)Delete(mount_id, {files.at(L"a.jpg")}); }),
              MountError::kDirectoryUnreachable)
        << "identity '" << identity << "'";
  }

  EXPECT_EQ(commands_.TotalCalls(), 0);
  EXPECT_EQ(ReadDirectoryContent(disk_), content);
  EXPECT_EQ(FilesOf(mount_id), files);
  EXPECT_EQ(Store().ReadSourceFilesOfMount(mount_id), sources);
}

TEST_F(MountServiceFileOperationTest,
       DeleteFilesWithThePermanentDisposalCallsThePermanentCommandOnly) {
  WriteTrip(L"Japan");
  const auto mount_id  = MountAndScan(L"Japan");
  const auto files     = FilesOf(mount_id);

  const auto permanent = Delete(mount_id, {files.at(L"a.jpg")}, MountFileDisposal::kPermanent);
  EXPECT_EQ(permanent.element_ids, std::vector<sl_element_id_t>{files.at(L"a.jpg")});
  EXPECT_EQ(commands_.delete_calls, 1);
  EXPECT_EQ(commands_.trash_calls, 0);
  EXPECT_FALSE(stdfs::exists(disk_ / "Japan" / "a.jpg"));

  const auto trashed = Delete(mount_id, {files.at(L"Day1/b.jpg")}, MountFileDisposal::kTrash);
  EXPECT_EQ(trashed.element_ids, std::vector<sl_element_id_t>{files.at(L"Day1/b.jpg")});
  EXPECT_EQ(commands_.delete_calls, 1);
  EXPECT_EQ(commands_.trash_calls, 1);
  EXPECT_EQ(commands_.move_calls, 0);
}

TEST_F(MountServiceFileOperationTest, DeleteFilesReportsAnIdThatIsNotAPhotoOfTheMount) {
  WriteTrip(L"Japan");
  WriteTrip(L"Italy");
  const auto            japan       = MountAndScan(L"Japan");
  const auto            italy       = MountAndScan(L"Italy");
  const auto            japan_id    = FilesOf(japan).at(L"a.jpg");
  const auto            italy_id    = FilesOf(italy).at(L"a.jpg");
  const auto            italy_state = StateOf(italy, italy_id);
  const sl_element_id_t unknown_id  = 987654;

  // The second japan_id is a repeat: each id has one result.
  const auto            result      = Delete(japan, {italy_id, japan_id, unknown_id, japan_id});

  EXPECT_EQ(result.element_ids, std::vector<sl_element_id_t>{japan_id});
  EXPECT_EQ(result.failures,
            Failures({{italy_id, Reason::kNotInMount}, {unknown_id, Reason::kNotInMount}}));
  EXPECT_EQ(commands_.delete_calls, 1);
  EXPECT_TRUE(stdfs::exists(disk_ / "Italy" / "a.jpg"));
  EXPECT_EQ(StateOf(italy, italy_id), italy_state);
  EXPECT_EQ(CodeOf([&] { (void)Delete(japan + italy + 100, {japan_id}); }),
            MountError::kUnknownMount);
}

TEST_F(MountServiceFileOperationTest,
       DeleteFilesWithThePlatformTrashRemovesThePhotoOnlyWhenTheFileIsGone) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  const auto file_id  = FilesOf(mount_id).at(L"Day2/d.jpg");
  const auto path     = disk_ / "Japan" / "Day2" / "d.jpg";
  const auto before   = StateOf(mount_id, file_id);
  // The test removes its item from the trash.
  commands_.trash     = [](const stdfs::path& file) {
    stdfs::path location;
    const bool  trashed = MoveSourceFileToTrash(file, &location);
    if (trashed && !location.empty()) {
      test::RemoveTrashItem(location);
    }
    return trashed;
  };
  const bool trash_disabled = test::IsRecycleBinDisabledForVolumeOf(path);
  RecordProperty("platform_trash", trash_disabled ? "disabled for the volume" : "available");

  const auto result = Delete(mount_id, {file_id}, MountFileDisposal::kTrash);

  EXPECT_EQ(commands_.trash_calls, 1);
  EXPECT_EQ(commands_.delete_calls, 0);
  if (trash_disabled) {
    EXPECT_TRUE(stdfs::exists(path)) << "a file that the trash refused must stay";
    EXPECT_TRUE(result.element_ids.empty());
    EXPECT_EQ(result.failures, Failures({{file_id, Reason::kFileStays}}));
    EXPECT_EQ(StateOf(mount_id, file_id), before);
    EXPECT_TRUE(HasEditHistory(file_id));
  } else {
    EXPECT_FALSE(stdfs::exists(path));
    EXPECT_EQ(result.element_ids, std::vector<sl_element_id_t>{file_id});
    EXPECT_TRUE(result.failures.empty());
    EXPECT_FALSE(Store().ReadSourceFile(file_id).has_value());
  }
}

TEST_F(MountServiceFileOperationTest, ScanAfterDeleteFilesChangesNothing) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");

  ASSERT_EQ(Delete(mount_id, {FilesOf(mount_id).at(L"a.jpg")}).element_ids.size(), 1u);

  ExpectScanChangesNothing(mount_id, 3);
}

TEST_F(MountServiceFileOperationTest, StateAfterDeleteFilesIsEqualAfterProjectReopen) {
  WriteTrip(L"Japan");
  const auto mount_id = MountAndScan(L"Japan");
  ASSERT_EQ(Delete(mount_id, {FilesOf(mount_id).at(L"a.jpg")}).element_ids.size(), 1u);
  const auto after   = FilesOf(mount_id);
  const auto sources = Store().ReadSourceFilesOfMount(mount_id);

  ReopenProjectAndService();

  EXPECT_EQ(FilesOf(mount_id), after);
  EXPECT_EQ(Store().ReadSourceFilesOfMount(mount_id), sources);
  EXPECT_EQ(SummaryOf(mount_id).present_count, 3u);
  EXPECT_EQ(SummaryOf(mount_id).missing_count, 0u);
  EXPECT_EQ(LibraryFileCount(), 3u);
  // Each stored path has its file on the disk.
  for (const auto& location : Store().ReadFileLocationsOfMount(mount_id)) {
    EXPECT_TRUE(stdfs::exists(location.image_path)) << location.image_path.string();
  }
}

}  // namespace
}  // namespace altraw
