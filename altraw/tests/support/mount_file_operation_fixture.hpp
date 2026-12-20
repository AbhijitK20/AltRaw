//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

// The fixture of the file operation cases of MountService (Mounted File Operations Plan, #1620):
// the fixture of the scan cases, a service whose file commands are a port that counts the calls,
// and the reads of the state that an operation must keep. A test replaces a command of the port
// to make it fail or to leave the file in place.

#include <gtest/gtest.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "app/mount_file_operation.hpp"
#include "app/mount_service.hpp"
#include "support/mount_service_fixture.hpp"
#include "type/source_file_record.hpp"
#include "utils/file/source_file_commands.hpp"

namespace altraw {

/// The bytes of a file. A moved file must have the bytes that it had before.
inline auto BytesOf(const stdfs::path& path) -> std::string {
  std::ifstream stream(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

/// The failures of a result in the order of the request.
inline auto Failures(std::initializer_list<MountFileFailure> failures)
    -> std::vector<MountFileFailure> {
  return failures;
}

/**
 * @brief The command port of the tests: it counts the calls and runs the command that the test
 *        set.
 *
 * The moves and the permanent delete are the platform commands at the start. The trash is a
 * stand-in that removes the file, so a test puts nothing into the trash of the user; the test of
 * the platform trash sets the platform command and removes its item.
 */
struct MountFileCommandProbe {
  int                                                                         move_calls   = 0;
  int                                                                         trash_calls  = 0;
  int                                                                         delete_calls = 0;
  /// The calls of the directory command. TotalCalls counts the file commands only.
  int directory_move_calls                                                                 = 0;
  std::function<SourceFileMoveStatus(const stdfs::path&, const stdfs::path&)> move =
      &MoveSourceFileExclusive;
  std::function<bool(const stdfs::path&)> trash = [](const stdfs::path& path) {
    return stdfs::remove(path);
  };
  std::function<bool(const stdfs::path&)> remove = &DeleteSourceFilePermanently;
  std::function<SourceFileMoveStatus(const stdfs::path&, const stdfs::path&)> move_directory =
      &MoveSourceDirectoryExclusive;

  [[nodiscard]] auto TotalCalls() const -> int { return move_calls + trash_calls + delete_calls; }

  auto               Port() -> MountFileCommands {
    MountFileCommands port;
    port.move_exclusive = [this](const stdfs::path& source, const stdfs::path& destination) {
      ++move_calls;
      return move(source, destination);
    };
    port.move_to_trash = [this](const stdfs::path& path) {
      ++trash_calls;
      return trash(path);
    };
    port.delete_permanently = [this](const stdfs::path& path) {
      ++delete_calls;
      return remove(path);
    };
    port.move_directory_exclusive = [this](const stdfs::path& source,
                                           const stdfs::path& destination) {
      ++directory_move_calls;
      return move_directory(source, destination);
    };
    return port;
  }
};

class MountServiceFileOperationTest : public MountServiceTest {
 protected:
  MountFileCommandProbe         commands_;
  /// A service of the open project whose file commands are @ref commands_.
  std::unique_ptr<MountService> service_;
  /// The ids that the edit data removal of the last Delete received.
  std::vector<sl_element_id_t>  edit_data_removed_;

  void                          SetUp() override {
    MountServiceTest::SetUp();
    MakeService();
  }

  void TearDown() override {
    service_.reset();
    MountServiceTest::TearDown();
  }

  /// @param read_volume_identity Empty takes the identity of the platform.
  void MakeService(VolumeIdentityReader read_volume_identity = {}) {
    service_ = std::make_unique<MountService>(
        project_->GetStorage(), project_->GetSleeveService(), project_->GetImagePoolService(),
        VolumeMountPointList{}, std::move(read_volume_identity), VolumeLabelReader{},
        commands_.Port());
  }

  /// Close and open the project, with a new service on the opened project.
  void ReopenProjectAndService() {
    service_.reset();
    ReopenProject();
    MakeService();
  }

  /// A mount of `disk_/Card` whose volume identity is the text of @p identity at each read,
  /// scanned once while the text is "card volume". The test changes the text to move the root
  /// to another volume (#1021).
  auto MountCardOnVolume(std::string& identity) -> mount_id_t {
    WriteTrip(L"Card");
    identity = "card volume";
    MakeService([&identity](const stdfs::path&) { return identity; });
    const auto mount_id = service_->CreateMount(disk_ / "Card");
    EXPECT_EQ(service_->ScanMount({.mount_id = mount_id, .importer = import_.get()}).status,
              MountScanStatus::kComplete);
    return mount_id;
  }

  auto Delete(mount_id_t mount_id, const std::vector<sl_element_id_t>& ids,
              MountFileDisposal disposal = MountFileDisposal::kPermanent)
      -> MountFileOperationResult {
    edit_data_removed_.clear();
    MountFileDeleteRequest request;
    request.mount_id         = mount_id;
    request.element_ids      = ids;
    request.disposal         = disposal;
    request.remove_edit_data = [this](std::span<const sl_element_id_t> removed) {
      edit_data_removed_.assign(removed.begin(), removed.end());
      pipeline_->DeletePipelines(removed);
    };
    return service_->DeleteFiles(request);
  }

  auto Move(mount_id_t mount_id, const std::vector<sl_element_id_t>& ids,
            sl_element_id_t destination_folder_id) -> MountFileOperationResult {
    MountFileMoveRequest request;
    request.mount_id              = mount_id;
    request.element_ids           = ids;
    request.destination_folder_id = destination_folder_id;
    return service_->MoveFiles(request);
  }

  /// The mounted folder with the relative path; the empty path gives the mount root folder.
  auto FolderIdOf(mount_id_t mount_id, const std::wstring& relative_path) -> sl_element_id_t {
    const auto mount = MountOf(mount_id);
    if (relative_path.empty()) {
      return mount.root_folder_id;
    }
    for (const auto& folder : Sleeve().ReadMountTree(mount.root_folder_id, mount_id).folders) {
      if (folder.relative_path == relative_path) {
        return folder.folder_id;
      }
    }
    ADD_FAILURE() << "the mount has no folder with the path";
    return 0;
  }

  auto HasEditHistory(sl_element_id_t file_id) -> bool {
    auto session = project_->GetStorage()->OpenSession();
    return session.CommitGraph().LoadGraph(file_id).has_value();
  }

  /// The state of a photo that an operation must leave as it is.
  struct PhotoState {
    FileLocationRecord              location;
    std::optional<SourceFileRecord> source;
    std::vector<std::wstring>       home_folders;

    auto                            operator==(const PhotoState&) const -> bool = default;
  };

  auto StateOf(mount_id_t mount_id, sl_element_id_t file_id) -> PhotoState {
    return PhotoState{LocationOf(file_id), Store().ReadSourceFile(file_id),
                      HomeFoldersOf(mount_id, file_id)};
  }

  /// Scan the mount and check that the scan stored no change and read no file: the library was
  /// equal to the disk, with @p unchanged present photos.
  void ExpectScanChangesNothing(mount_id_t mount_id, std::size_t unchanged) {
    const auto files = FilesOf(mount_id);
    const auto scan  = ScanAndCheckDirectory(mount_id);
    ASSERT_EQ(scan.status, MountScanStatus::kComplete) << scan.error;
    EXPECT_EQ(scan.unchanged_count, unchanged);
    EXPECT_EQ(scan.moved_count, 0u);
    EXPECT_EQ(scan.missing_count, 0u);
    EXPECT_EQ(scan.still_missing_count, 0u);
    EXPECT_EQ(scan.imported_count, 0u);
    EXPECT_EQ(scan.changed_in_place_count, 0u);
    EXPECT_EQ(scan.returned_count, 0u);
    EXPECT_EQ(scan.adopted_count, 0u);
    EXPECT_EQ(scan.folders_added_count, 0u);
    EXPECT_EQ(scan.folders_removed_count, 0u);
    EXPECT_EQ(scan.fingerprint_read_count, 0u);
    EXPECT_EQ(FilesOf(mount_id), files);
  }
};

}  // namespace altraw
