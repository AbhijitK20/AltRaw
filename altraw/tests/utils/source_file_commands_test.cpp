//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// The move, trash, and delete commands for a source file of the user, and the move command for a
// source directory (mounted_file_operations_plan.md), on real files.
//
// The files are in the temporary directory of the test. To run the suite on another volume (an
// exFAT drive, a network share, a removable drive), set ALTRAW_SOURCE_FILE_COMMANDS_TEST_ROOT to
// a directory of that volume. Each test prints the platform results that it measured.

#include "utils/file/source_file_commands.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <system_error>
#include <thread>

#include "../support/directory_link.hpp"
#include "../support/test_temp_directory.hpp"
#include "../support/trash_item.hpp"
#include "utils/file/source_file.hpp"

#ifdef _WIN32
#include "image/metadata/read_only_file_mapping.hpp"
#endif

namespace altraw {
namespace {

namespace stdfs = std::filesystem;

/// The directory of one test. It is in the directory of ALTRAW_SOURCE_FILE_COMMANDS_TEST_ROOT
/// when the variable is set, else in the temporary directory of the tests.
class CommandTestDirectory {
 public:
  CommandTestDirectory() {
    // NOLINTNEXTLINE(concurrency-mt-unsafe): the test reads the variable before it starts threads.
    const char* const root = std::getenv("ALTRAW_SOURCE_FILE_COMMANDS_TEST_ROOT");
    if (root == nullptr || *root == '\0') {
      temp_.emplace();
      path_ = temp_->Path();
      return;
    }
    path_ = stdfs::path(root) / test::CurrentTestTempDirectoryName();
    std::error_code ec;
    stdfs::remove_all(path_, ec);
    stdfs::create_directories(path_);
  }

  ~CommandTestDirectory() {
    std::error_code ec;
    stdfs::remove_all(path_, ec);
  }

  CommandTestDirectory(const CommandTestDirectory&)                                  = delete;
  auto               operator=(const CommandTestDirectory&) -> CommandTestDirectory& = delete;

  [[nodiscard]] auto operator/(const stdfs::path& name) const -> stdfs::path {
    return path_ / name;
  }

 private:
  std::optional<test::TestTempDirectory> temp_;
  stdfs::path                            path_;
};

void WriteText(const stdfs::path& path, const std::string& text) {
  stdfs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << text;
  ASSERT_TRUE(out.good()) << path.string();
}

auto ReadText(const stdfs::path& path) -> std::string {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// True when @p path has an entry. A link counts as an entry, also when its target is missing.
auto HasEntry(const stdfs::path& path) -> bool {
  std::error_code ec;
  return stdfs::symlink_status(path, ec).type() != stdfs::file_type::not_found;
}

/// True when the volume of @p directory gives one entry for two names that differ in case only.
auto VolumeComparesNamesWithoutCase(const stdfs::path& directory) -> bool {
  WriteText(directory / "CaseProbe.txt", "probe");
  const bool      same_entry = HasEntry(directory / "caseprobe.txt");
  std::error_code ec;
  stdfs::remove(directory / "CaseProbe.txt", ec);
  return same_entry;
}

auto StatusName(SourceFileMoveStatus status) -> const char* {
  switch (status) {
    case SourceFileMoveStatus::kMoved:
      return "kMoved";
    case SourceFileMoveStatus::kNameTaken:
      return "kNameTaken";
    case SourceFileMoveStatus::kOtherVolume:
      return "kOtherVolume";
    case SourceFileMoveStatus::kFailed:
      return "kFailed";
  }
  return "unknown";
}

TEST(SourceFileCommandsTest, MoveKeepsSizeAndModificationTime) {
  const CommandTestDirectory directory;
  const auto                 source      = directory / "a" / "x.NEF";
  const auto                 destination = directory / "b" / "x.NEF";
  WriteText(source, "source bytes");
  stdfs::create_directories(destination.parent_path());
  // A modification time that is not the time of the move. Two seconds is the resolution of FAT.
  stdfs::last_write_time(source, stdfs::last_write_time(source) - std::chrono::hours(24 * 30 + 1));
  const auto before = ReadSourceFileAttributes(source);
  ASSERT_TRUE(before.has_value());

  const auto status = MoveSourceFileExclusive(source, destination);

  RecordProperty("move_to_free_name", StatusName(status));
  ASSERT_EQ(status, SourceFileMoveStatus::kMoved);
  EXPECT_FALSE(HasEntry(source));
  const auto after = ReadSourceFileAttributes(destination);
  ASSERT_TRUE(after.has_value());
  EXPECT_EQ(after->byte_size, before->byte_size);
  EXPECT_EQ(after->modified_ns, before->modified_ns);
  EXPECT_EQ(ReadText(destination), "source bytes");
}

TEST(SourceFileCommandsTest, MoveToATakenNameKeepsBothFiles) {
  const CommandTestDirectory directory;
  const auto                 source      = directory / "a" / "x.NEF";
  const auto                 destination = directory / "b" / "x.NEF";
  WriteText(source, "source bytes");
  WriteText(destination, "destination bytes");

  const auto status = MoveSourceFileExclusive(source, destination);

  EXPECT_EQ(status, SourceFileMoveStatus::kNameTaken) << StatusName(status);
  EXPECT_EQ(ReadText(source), "source bytes");
  EXPECT_EQ(ReadText(destination), "destination bytes");
}

TEST(SourceFileCommandsTest, MoveToANameThatDiffersInCaseKeepsBothFiles) {
  const CommandTestDirectory directory;
  const auto                 source      = directory / "a" / "x.NEF";
  const auto                 destination = directory / "b" / "x.NEF";
  WriteText(source, "source bytes");
  WriteText(directory / "b" / "X.nef", "destination bytes");
  if (!VolumeComparesNamesWithoutCase(directory / "b")) {
    GTEST_SKIP() << "The volume of the test directory compares names with case, so x.NEF and "
                    "X.nef are two names.";
  }

  const auto status = MoveSourceFileExclusive(source, destination);

  EXPECT_EQ(status, SourceFileMoveStatus::kNameTaken) << StatusName(status);
  EXPECT_EQ(ReadText(source), "source bytes");
  EXPECT_EQ(ReadText(directory / "b" / "X.nef"), "destination bytes");
}

TEST(SourceFileCommandsTest, MoveOfADirectoryIsRefused) {
  const CommandTestDirectory directory;
  const auto                 source      = directory / "a" / "album";
  const auto                 destination = directory / "b" / "album";
  WriteText(source / "x.NEF", "source bytes");
  stdfs::create_directories(destination.parent_path());

  const auto status = MoveSourceFileExclusive(source, destination);

  EXPECT_EQ(status, SourceFileMoveStatus::kFailed) << StatusName(status);
  EXPECT_EQ(ReadText(source / "x.NEF"), "source bytes");
  EXPECT_FALSE(HasEntry(destination));
}

TEST(SourceFileCommandsTest, MoveOfASymbolicLinkIsRefused) {
  const CommandTestDirectory directory;
  const auto                 target      = directory / "a" / "x.NEF";
  const auto                 link        = directory / "a" / "link.NEF";
  const auto                 destination = directory / "b" / "link.NEF";
  WriteText(target, "source bytes");
  stdfs::create_directories(destination.parent_path());
  std::error_code ec;
  stdfs::create_symlink(target, link, ec);
  if (ec) {
    GTEST_SKIP() << "The test directory cannot hold a symbolic link: " << ec.message();
  }

  const auto status = MoveSourceFileExclusive(link, destination);

  EXPECT_EQ(status, SourceFileMoveStatus::kFailed) << StatusName(status);
  EXPECT_TRUE(stdfs::is_symlink(link));
  EXPECT_EQ(ReadText(target), "source bytes");
  EXPECT_FALSE(HasEntry(destination));
}

TEST(SourceFileCommandsTest, MoveToAMissingDirectoryFailsAndKeepsTheFile) {
  const CommandTestDirectory directory;
  const auto                 source      = directory / "a" / "x.NEF";
  const auto                 destination = directory / "missing" / "x.NEF";
  WriteText(source, "source bytes");

  const auto status = MoveSourceFileExclusive(source, destination);

  EXPECT_EQ(status, SourceFileMoveStatus::kFailed) << StatusName(status);
  EXPECT_EQ(ReadText(source), "source bytes");
  EXPECT_FALSE(HasEntry(destination.parent_path()));
}

TEST(SourceFileCommandsTest, PermanentDeleteRemovesTheFile) {
  const CommandTestDirectory directory;
  const auto                 file = directory / "a" / "x.NEF";
  WriteText(file, "source bytes");

  EXPECT_TRUE(DeleteSourceFilePermanently(file));

  EXPECT_FALSE(HasEntry(file));
  EXPECT_TRUE(stdfs::is_directory(file.parent_path()));
}

TEST(SourceFileCommandsTest, PermanentDeleteOfADirectoryIsRefused) {
  const CommandTestDirectory directory;
  const auto                 empty  = directory / "empty";
  const auto                 filled = directory / "filled";
  stdfs::create_directories(empty);
  WriteText(filled / "x.NEF", "source bytes");

  EXPECT_FALSE(DeleteSourceFilePermanently(empty));
  EXPECT_FALSE(DeleteSourceFilePermanently(filled));

  EXPECT_TRUE(stdfs::is_directory(empty));
  EXPECT_EQ(ReadText(filled / "x.NEF"), "source bytes");
}

TEST(SourceFileCommandsTest, PermanentDeleteOfASymbolicLinkKeepsTheLinkAndItsTarget) {
  const CommandTestDirectory directory;
  const auto                 target = directory / "a" / "x.NEF";
  const auto                 link   = directory / "a" / "link.NEF";
  WriteText(target, "source bytes");
  std::error_code ec;
  stdfs::create_symlink(target, link, ec);
  if (ec) {
    GTEST_SKIP() << "The test directory cannot hold a symbolic link: " << ec.message();
  }

  EXPECT_FALSE(DeleteSourceFilePermanently(link));

  EXPECT_TRUE(stdfs::is_symlink(link));
  EXPECT_EQ(ReadText(target), "source bytes");
}

// The command runs on a std::thread with no QCoreApplication, as a worker of the application
// calls it. On Windows this is also the measurement of the COM state that the command needs.
TEST(SourceFileCommandsTest, TrashRemovesTheFileFromItsPath) {
  const CommandTestDirectory directory;
  const auto                 file = directory / "a" / "x.NEF";
  WriteText(file, "source bytes");

  bool        trashed = false;
  stdfs::path trash_location;
  std::thread worker([&] { trashed = MoveSourceFileToTrash(file, &trash_location); });
  worker.join();

  if (test::IsRecycleBinDisabledForVolumeOf(file)) {
    // The user disabled the Recycle Bin of the volume. The command must fail and keep the file:
    // it never deletes a file permanently in place of the trash.
    EXPECT_FALSE(trashed);
    EXPECT_EQ(ReadText(file), "source bytes");
    GTEST_SKIP() << "The Recycle Bin of the volume of " << file.string()
                 << " is disabled. The command reported the failure, and the file stays.";
  }
  ASSERT_TRUE(trashed);
  EXPECT_FALSE(HasEntry(file));
  EXPECT_TRUE(stdfs::is_directory(file.parent_path()));
  RecordProperty("trash_location", trash_location.empty() ? "not given" : "given");
  if (trash_location.empty()) {
    // The item stays in the trash of the user: the platform gave no location to remove it from.
    ADD_FAILURE() << "The platform gave no trash location for " << file.string();
    return;
  }
  EXPECT_NE(trash_location, file);
  EXPECT_EQ(ReadText(trash_location), "source bytes") << trash_location.string();
  test::RemoveTrashItem(trash_location);
}

TEST(SourceFileCommandsTest, TrashOfADirectoryIsRefused) {
  const CommandTestDirectory directory;
  const auto                 folder = directory / "album";
  WriteText(folder / "x.NEF", "source bytes");

  stdfs::path trash_location;
  EXPECT_FALSE(MoveSourceFileToTrash(folder, &trash_location));

  EXPECT_TRUE(trash_location.empty());
  EXPECT_EQ(ReadText(folder / "x.NEF"), "source bytes");
}

TEST(SourceFileCommandsTest, EachCommandFailsForAMissingFile) {
  const CommandTestDirectory directory;

  EXPECT_FALSE(MoveSourceFileToTrash(directory / "missing.NEF"));
  EXPECT_FALSE(DeleteSourceFilePermanently(directory / "missing.NEF"));
  EXPECT_EQ(MoveSourceFileExclusive(directory / "missing.NEF", directory / "x.NEF"),
            SourceFileMoveStatus::kFailed);
  EXPECT_FALSE(HasEntry(directory / "x.NEF"));
}

/// The directory of the directory command cases: one file and one child directory with one file.
void WriteAlbum(const stdfs::path& album) {
  WriteText(album / "x.NEF", "x bytes");
  WriteText(album / "Selects" / "y.NEF", "y bytes");
}

TEST(SourceFileCommandsTest, DirectoryMoveTakesEachEntryToTheNewPath) {
  const CommandTestDirectory directory;
  const auto                 source      = directory / "a" / "Album";
  const auto                 destination = directory / "b" / "Album";
  WriteAlbum(source);
  stdfs::create_directories(source / "Empty");
  stdfs::create_directories(destination.parent_path());
  const auto modified = stdfs::last_write_time(source / "Selects" / "y.NEF");

  const auto status   = MoveSourceDirectoryExclusive(source, destination);

  EXPECT_EQ(status, SourceFileMoveStatus::kMoved) << StatusName(status);
  EXPECT_FALSE(HasEntry(source));
  EXPECT_EQ(ReadText(destination / "x.NEF"), "x bytes");
  EXPECT_EQ(ReadText(destination / "Selects" / "y.NEF"), "y bytes");
  EXPECT_EQ(stdfs::last_write_time(destination / "Selects" / "y.NEF"), modified);
  EXPECT_TRUE(stdfs::is_directory(destination / "Empty"));
}

TEST(SourceFileCommandsTest, DirectoryMoveRefusesATakenName) {
  const CommandTestDirectory directory;
  const auto                 source = directory / "a" / "Album";
  WriteAlbum(source);
  const auto empty_directory = directory / "empty" / "Album";
  const auto full_directory  = directory / "full" / "Album";
  const auto file            = directory / "file" / "Album";
  stdfs::create_directories(empty_directory);
  WriteText(full_directory / "keep.NEF", "keep bytes");
  WriteText(file, "file bytes");

  for (const auto& destination : {empty_directory, full_directory, file}) {
    const auto status = MoveSourceDirectoryExclusive(source, destination);

    EXPECT_EQ(status, SourceFileMoveStatus::kNameTaken)
        << StatusName(status) << " for " << destination.parent_path().filename().string();
    EXPECT_EQ(ReadText(source / "x.NEF"), "x bytes");
    EXPECT_EQ(ReadText(source / "Selects" / "y.NEF"), "y bytes");
  }
  // No directory was merged and no entry was replaced.
  EXPECT_TRUE(stdfs::is_empty(empty_directory));
  EXPECT_EQ(ReadText(full_directory / "keep.NEF"), "keep bytes");
  EXPECT_FALSE(HasEntry(full_directory / "x.NEF"));
  EXPECT_EQ(ReadText(file), "file bytes");
}

TEST(SourceFileCommandsTest, DirectoryMoveRefusesALink) {
  const CommandTestDirectory directory;
  const auto                 target      = directory / "a" / "Album";
  const auto                 link        = directory / "a" / "Link";
  const auto                 destination = directory / "b" / "Link";
  WriteAlbum(target);
  stdfs::create_directories(destination.parent_path());
  // A junction on Windows, a symbolic link on the other platforms. The platform call would move
  // the link and leave the directory that it names.
  if (!test::CreateDirectoryLink(link, target)) {
    GTEST_SKIP() << "The test directory cannot hold a directory link.";
  }

  const auto status = MoveSourceDirectoryExclusive(link, destination);

  EXPECT_EQ(status, SourceFileMoveStatus::kFailed) << StatusName(status);
  EXPECT_TRUE(HasEntry(link));
  EXPECT_FALSE(HasEntry(destination));
  EXPECT_EQ(ReadText(target / "x.NEF"), "x bytes");
  test::RemoveDirectoryLink(link);

#ifdef _WIN32
  // Windows has the symbolic link of a directory too. Its creation needs a privilege.
  std::error_code ec;
  stdfs::create_directory_symlink(target, link, ec);
  if (!ec) {
    const auto symlink_status = MoveSourceDirectoryExclusive(link, destination);
    EXPECT_EQ(symlink_status, SourceFileMoveStatus::kFailed) << StatusName(symlink_status);
    EXPECT_TRUE(HasEntry(link));
    EXPECT_FALSE(HasEntry(destination));
    EXPECT_EQ(ReadText(target / "x.NEF"), "x bytes");
    test::RemoveDirectoryLink(link);
  }
#endif
}

TEST(SourceFileCommandsTest, DirectoryMoveRefusesAFile) {
  const CommandTestDirectory directory;
  const auto                 source      = directory / "a" / "x.NEF";
  const auto                 destination = directory / "b" / "x.NEF";
  WriteText(source, "source bytes");
  stdfs::create_directories(destination.parent_path());

  const auto status = MoveSourceDirectoryExclusive(source, destination);

  EXPECT_EQ(status, SourceFileMoveStatus::kFailed) << StatusName(status);
  EXPECT_EQ(ReadText(source), "source bytes");
  EXPECT_FALSE(HasEntry(destination));
  EXPECT_EQ(MoveSourceDirectoryExclusive(directory / "a" / "missing", destination),
            SourceFileMoveStatus::kFailed);
  EXPECT_FALSE(HasEntry(destination));
}

TEST(SourceFileCommandsTest, DirectoryMoveIntoItselfOrToAMissingDirectoryFailsAndKeepsIt) {
  const CommandTestDirectory directory;
  const auto                 source = directory / "a" / "Album";
  WriteAlbum(source);

  for (const auto& destination : {source / "Selects" / "Album", directory / "missing" / "Album"}) {
    const auto status = MoveSourceDirectoryExclusive(source, destination);

    EXPECT_EQ(status, SourceFileMoveStatus::kFailed) << StatusName(status);
    EXPECT_EQ(ReadText(source / "x.NEF"), "x bytes");
    EXPECT_EQ(ReadText(source / "Selects" / "y.NEF"), "y bytes");
    EXPECT_FALSE(HasEntry(destination));
  }
  EXPECT_FALSE(HasEntry(directory / "missing"));
}

#ifdef _WIN32
// Measured on Windows 11, NTFS: an open handle of a file below a directory makes the rename of
// the directory fail with ERROR_ACCESS_DENIED, with each share mode. The command reports it and
// moves nothing; macOS and Linux move such a directory.
TEST(SourceFileCommandsTest, DirectoryMoveReportsAnOpenFileBelowTheDirectory) {
  const CommandTestDirectory directory;
  const auto                 source      = directory / "a" / "Album";
  const auto                 destination = directory / "b" / "Album";
  WriteAlbum(source);
  stdfs::create_directories(destination.parent_path());
  const HANDLE open_file = ::CreateFileW((source / "Selects" / "y.NEF").c_str(), GENERIC_READ,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                         nullptr, OPEN_EXISTING, 0, nullptr);
  ASSERT_NE(open_file, INVALID_HANDLE_VALUE);

  const auto status = MoveSourceDirectoryExclusive(source, destination);

  ::CloseHandle(open_file);
  EXPECT_EQ(status, SourceFileMoveStatus::kFailed) << StatusName(status);
  EXPECT_EQ(ReadText(source / "x.NEF"), "x bytes");
  EXPECT_EQ(ReadText(source / "Selects" / "y.NEF"), "y bytes");
  EXPECT_FALSE(HasEntry(destination));
  // With the handle closed, the same call moves the directory.
  EXPECT_EQ(MoveSourceDirectoryExclusive(source, destination), SourceFileMoveStatus::kMoved);
  EXPECT_EQ(ReadText(destination / "Selects" / "y.NEF"), "y bytes");
}

// The mapping of a metadata read is open with FILE_SHARE_DELETE, so the commands do not get
// ERROR_SHARING_VIOLATION for a file that the application reads.
TEST(SourceFileCommandsTest, MappedFileCanBeMovedOnWindows) {
  const CommandTestDirectory directory;
  const auto                 source      = directory / "a" / "x.NEF";
  const auto                 destination = directory / "b" / "x.NEF";
  WriteText(source, "source bytes");
  stdfs::create_directories(destination.parent_path());
  const metadata_detail::ReadOnlyFileMapping mapping(source);
  ASSERT_EQ(mapping.Bytes().size(), std::string("source bytes").size());

  const auto status = MoveSourceFileExclusive(source, destination);

  EXPECT_EQ(status, SourceFileMoveStatus::kMoved) << StatusName(status);
  EXPECT_FALSE(HasEntry(source));
  EXPECT_TRUE(HasEntry(destination));
  // The view stays valid after the move: the mapping holds the file, not its name.
  EXPECT_EQ(
      std::string(reinterpret_cast<const char*>(mapping.Bytes().data()), mapping.Bytes().size()),
      "source bytes");
}
#endif

}  // namespace
}  // namespace altraw
