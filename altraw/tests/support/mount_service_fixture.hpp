//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

// The fixture of the MountServiceTest cases: a real project database, real temporary
// directories as the disk of the user, and the reads of the stored mount state. The scan cases
// (mount_service_test.cpp) and the file operation cases (mount_service_file_operation_test.cpp)
// use it.

#include <OpenImageIO/imageio.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "app/import_service.hpp"
#include "app/mount_service.hpp"
#include "app/photo_stack_service.hpp"
#include "app/pipeline_service.hpp"
#include "app/project_service.hpp"
#include "image/image.hpp"
#include "support/storage_invariants.hpp"
#include "support/test_temp_directory.hpp"
#include "type/mount_records.hpp"
#include "type/source_file_record.hpp"
#include "utils/clock/time_provider.hpp"
#include "utils/file/mount_directory_listing.hpp"
#include "utils/file/volume_identity.hpp"

namespace altraw {

namespace stdfs        = std::filesystem;

/// Names, byte sizes, and modification times of every entry below a directory.
using DirectoryContent = std::map<std::wstring, std::pair<std::uintmax_t, stdfs::file_time_type>>;

inline auto ReadDirectoryContent(const stdfs::path& root) -> DirectoryContent {
  DirectoryContent content;
  std::error_code  ec;
  if (!stdfs::exists(root, ec)) {
    return content;
  }
  for (const auto& entry : stdfs::recursive_directory_iterator(root)) {
    // Read each entry itself. The values that a directory read caches can lag on NTFS: the
    // index of a parent directory updates the time of a changed child directory later.
    const auto& path = entry.path();
    const auto  size = stdfs::is_regular_file(path) ? stdfs::file_size(path) : 0;
    content.emplace(path.lexically_relative(root).generic_wstring(),
                    std::make_pair(size, stdfs::last_write_time(path)));
  }
  return content;
}

/// Encode a 24x16 JPEG whose pixels depend on @p seed, so two seeds give two fingerprints.
inline void WriteJpeg(const stdfs::path& path, int seed) {
  stdfs::create_directories(path.parent_path());
  constexpr int             kWidth = 24, kHeight = 16, kChannels = 3;
  std::vector<std::uint8_t> pixels(kWidth * kHeight * kChannels);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      auto* px = &pixels[(y * kWidth + x) * kChannels];
      px[0]    = static_cast<std::uint8_t>(x * 10 + seed * 7);
      px[1]    = static_cast<std::uint8_t>(y * 15 + seed * 13);
      px[2]    = static_cast<std::uint8_t>(seed * 31);
    }
  }
  const auto encode_path = path.parent_path() / (path.stem().string() + "_encode.jpg");
  auto       output      = OIIO::ImageOutput::create(encode_path.string());
  ASSERT_TRUE(output);
  const OIIO::ImageSpec spec(kWidth, kHeight, kChannels, OIIO::TypeDesc::UINT8);
  ASSERT_TRUE(output->open(encode_path.string(), spec));
  ASSERT_TRUE(output->write_image(OIIO::TypeDesc::UINT8, pixels.data()));
  ASSERT_TRUE(output->close());
  output.reset();
  stdfs::rename(encode_path, path);
}

class MountServiceTest : public ::testing::Test {
 protected:
  test::TestTempDirectory              temp_dir_;
  stdfs::path                          db_path_;
  stdfs::path                          meta_path_;
  /// The user directories of the test. Only the test changes them.
  stdfs::path                          disk_;
  std::unique_ptr<ProjectService>      project_;
  std::shared_ptr<PipelineMgmtService> pipeline_;
  std::unique_ptr<ImportServiceImpl>   import_;

  void                                 SetUp() override {
    TimeProvider::Refresh();
    db_path_   = temp_dir_ / "project.db";
    meta_path_ = temp_dir_ / "project.json";
    stdfs::create_directories(temp_dir_ / "disk");
    disk_ = stdfs::canonical(temp_dir_ / "disk");
    OpenProject();
  }

  void TearDown() override {
    CloseProject();
    test::ExpectStoredStorageInvariants(db_path_);
  }

  void OpenProject() {
    project_  = std::make_unique<ProjectService>(db_path_, meta_path_);
    pipeline_ = std::make_shared<PipelineMgmtService>(project_->GetStorage());
    import_   = std::make_unique<ImportServiceImpl>(project_->GetSleeveService(),
                                                    project_->GetImagePoolService(), pipeline_);
  }

  void CloseProject() {
    if (!project_) {
      return;
    }
    import_.reset();
    project_->GetSleeveService()->Sync();
    project_->GetImagePoolService()->SyncWithStorage();
    project_->SaveProject(meta_path_);
    pipeline_.reset();
    project_.reset();
  }

  void ReopenProject() {
    CloseProject();
    OpenProject();
  }

  auto Mounts() -> MountService& { return *project_->GetMountService(); }
  auto Store() -> MountStore& { return project_->GetStorage()->GetMountStore(); }
  auto Sleeve() -> SleeveServiceImpl& { return *project_->GetSleeveService(); }

  /// Scan the mount and check that the scan left the directory content unchanged.
  auto ScanAndCheckDirectory(mount_id_t mount_id, MountScanRequest request = {})
      -> MountScanResult {
    const auto root   = MountOf(mount_id).root_path;
    const auto before = ReadDirectoryContent(root);
    request.mount_id  = mount_id;
    request.importer  = import_.get();
    const auto result = Mounts().ScanMount(request);
    EXPECT_EQ(ReadDirectoryContent(root), before) << "the scan changed the directory";
    return result;
  }

  auto MountOf(mount_id_t mount_id) -> MountRootRecord {
    for (const auto& summary : Mounts().ListMounts()) {
      if (summary.record.id == mount_id) {
        return summary.record;
      }
    }
    throw std::runtime_error("no mount with the id");
  }

  auto SummaryOf(mount_id_t mount_id) -> MountSummary {
    for (const auto& summary : Mounts().ListMounts()) {
      if (summary.record.id == mount_id) {
        return summary;
      }
    }
    throw std::runtime_error("no mount with the id");
  }

  /// The mounted files by relative path (from `Image.image_path`).
  auto FilesOf(mount_id_t mount_id) -> std::map<std::wstring, sl_element_id_t> {
    const auto                              root = MountOf(mount_id).root_path;
    std::map<std::wstring, sl_element_id_t> files;
    for (const auto& location : Store().ReadFileLocationsOfMount(mount_id)) {
      files.emplace(MountRelativePathOf(root, location.image_path).value_or(L"?"),
                    location.element_id);
    }
    return files;
  }

  auto FolderPathsOf(mount_id_t mount_id) -> std::vector<std::wstring> {
    std::vector<std::wstring> paths;
    for (const auto& folder :
         Sleeve().ReadMountTree(MountOf(mount_id).root_folder_id, mount_id).folders) {
      paths.push_back(folder.relative_path);
    }
    return paths;
  }

  /// The relative path of each mounted folder that holds the file; empty text for the root.
  auto HomeFoldersOf(mount_id_t mount_id, sl_element_id_t file_id) -> std::vector<std::wstring> {
    const auto                mount = MountOf(mount_id);
    const auto                tree  = Sleeve().ReadMountTree(mount.root_folder_id, mount_id);
    std::vector<std::wstring> paths;
    const auto                it = tree.home_folders.find(file_id);
    if (it == tree.home_folders.end()) {
      return paths;
    }
    for (const auto folder_id : it->second) {
      if (folder_id == mount.root_folder_id) {
        paths.emplace_back();
      }
      for (const auto& folder : tree.folders) {
        if (folder.folder_id == folder_id) {
          paths.push_back(folder.relative_path);
        }
      }
    }
    return paths;
  }

  auto LocationOf(sl_element_id_t file_id) -> FileLocationRecord {
    for (const auto& location : Store().ReadOrdinaryFileLocations()) {
      if (location.element_id == file_id) {
        return location;
      }
    }
    for (const auto& summary : Mounts().ListMounts()) {
      for (const auto& location : Store().ReadFileLocationsOfMount(summary.record.id)) {
        if (location.element_id == file_id) {
          return location;
        }
      }
    }
    throw std::runtime_error("no file with the id");
  }

  auto ElementOf(sl_element_id_t id) -> std::shared_ptr<SleeveElement> {
    return Sleeve().Read<std::shared_ptr<SleeveElement>>(
        [id](FileSystem& fs) { return fs.Get(id); });
  }

  auto RatingOf(sl_element_id_t file_id) -> int {
    return project_->GetImagePoolService()->Read<int>(
        LocationOf(file_id).image_id,
        [](const std::shared_ptr<Image>& image) { return image->exif_display_.rating_; });
  }

  void SetRating(sl_element_id_t file_id, int rating) {
    // Write_NoSync and a sync, as ImageController does.
    auto& pool = *project_->GetImagePoolService();
    pool.Write_NoSync<void>(
        LocationOf(file_id).image_id,
        [rating](const std::shared_ptr<Image>& image) { image->exif_display_.rating_ = rating; });
    ASSERT_TRUE(pool.SyncWithStorage().failed_images_.empty());
  }

  auto RootIdOf(sl_element_id_t file_id) -> root_id_t {
    auto       session = project_->GetStorage()->OpenSession();
    const auto graph   = session.CommitGraph().LoadGraph(file_id);
    EXPECT_TRUE(graph.has_value()) << "the file has no edit history";
    return graph.has_value() ? graph->GetRootId() : root_id_t{};
  }

  auto CreateCollection(const std::wstring& name) -> sl_element_id_t {
    return Sleeve().CreateFolder(L"/", name).first->element_id_;
  }

  auto IsInFolder(sl_element_id_t file_id, sl_element_id_t folder_id) -> bool {
    const auto ids = Sleeve().Read<std::vector<sl_element_id_t>>(
        [folder_id](FileSystem& fs) { return fs.ListFolderContent(folder_id); });
    return std::find(ids.begin(), ids.end(), file_id) != ids.end();
  }

  auto LibraryFileCount() -> std::size_t {
    return project_->GetStorage()->GetElementStore().CountFilesInFolder(0);
  }

  /// A mount of `disk_/<name>` in the library root, scanned once.
  auto MountAndScan(const std::wstring& name) -> mount_id_t {
    const auto mount_id = Mounts().CreateMount(disk_ / name);
    const auto result   = ScanAndCheckDirectory(mount_id);
    EXPECT_EQ(result.status, MountScanStatus::kComplete) << result.error;
    return mount_id;
  }

  /// The tree of the first tests: three levels, a directory with no image, a period directory,
  /// and a file of another type.
  void WriteTrip(const std::wstring& name) {
    const auto root = disk_ / name;
    WriteJpeg(root / "a.jpg", 1);
    WriteJpeg(root / "Day1" / "b.jpg", 2);
    WriteJpeg(root / "Day1" / "Morning" / "c.jpg", 3);
    WriteJpeg(root / "Day2" / "d.jpg", 4);
    stdfs::create_directories(root / "Empty");
    WriteJpeg(root / ".cache" / "e.jpg", 5);
    std::ofstream(root / "notes.txt") << "notes";
  }
};

inline auto CodeOf(const std::function<void()>& operation) -> std::optional<MountError> {
  try {
    operation();
  } catch (const MountOperationError& error) {
    return error.Code();
  }
  return std::nullopt;
}

}  // namespace altraw
