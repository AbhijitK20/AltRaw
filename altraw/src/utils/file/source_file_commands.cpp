//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "utils/file/source_file_commands.hpp"

#include <QFile>
#include <QString>
#include <filesystem>
#include <string>
#include <system_error>

#include "utils/logging/log.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <stdio.h>  // NOLINT(modernize-deprecated-headers): renamex_np and renameat2 are not in <cstdio>.
#include <sys/stat.h>

#include <cerrno>
#include <cstring>
#endif

namespace altraw {
namespace {

namespace stdfs = std::filesystem;

/// @p path as a QString with the code units of the path, with no normalization.
auto ToQString(const stdfs::path& path) -> QString {
#ifdef _WIN32
  return QString::fromStdWString(path.native());
#else
  return QString::fromStdString(path.native());
#endif
}

auto ToPath(const QString& text) -> stdfs::path {
#ifdef _WIN32
  return stdfs::path(text.toStdWString());
#else
  return stdfs::path(text.toStdString());
#endif
}

/// @p path as UTF-8 for a log line. It does not throw for a name that is not valid Unicode.
auto LogText(const stdfs::path& path) -> std::string { return ToQString(path).toStdString(); }

/// True when the entry at @p path is a regular file. A symbolic link and an NTFS junction give
/// false, also when their target is a regular file.
auto IsRegularFileEntry(const stdfs::path& path) -> bool {
  std::error_code ec;
  return stdfs::symlink_status(path, ec).type() == stdfs::file_type::regular;
}

/// True when the entry at @p path is a directory. A symbolic link and an NTFS junction give
/// false, also when their target is a directory.
auto IsDirectoryEntry(const stdfs::path& path) -> bool {
  std::error_code ec;
  return stdfs::symlink_status(path, ec).type() == stdfs::file_type::directory;
}

#ifdef _WIN32

/// The exclusive rename of one entry, a file or a directory. @p command starts the log line of a
/// failure.
auto RenameExclusive(const char* command, const stdfs::path& source, const stdfs::path& destination)
    -> SourceFileMoveStatus {
  // No flag: no MOVEFILE_REPLACE_EXISTING, so a taken name fails, and no MOVEFILE_COPY_ALLOWED,
  // so another volume fails and no data is copied.
  if (::MoveFileExW(source.c_str(), destination.c_str(), 0) != 0) {
    return SourceFileMoveStatus::kMoved;
  }
  const DWORD error = ::GetLastError();
  if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS) {
    return SourceFileMoveStatus::kNameTaken;
  }
  if (error == ERROR_NOT_SAME_DEVICE) return SourceFileMoveStatus::kOtherVolume;
  ALCEDO_LOG_WARN(Library) << command << ": MoveFileExW of " << LogText(source) << " to "
                           << LogText(destination) << " failed with Windows error " << error;
  return SourceFileMoveStatus::kFailed;
}

#else

/// The exclusive rename of one entry, a file or a directory. @p command starts the log line of a
/// failure.
auto RenameExclusive(const char* command, const stdfs::path& source, const stdfs::path& destination)
    -> SourceFileMoveStatus {
#ifdef __APPLE__
  const char* const call          = "renamex_np";
  constexpr int     kNotSupported = ENOTSUP;
  const int         rename_result = ::renamex_np(source.c_str(), destination.c_str(), RENAME_EXCL);
#else
  const char* const call          = "renameat2";
  constexpr int     kNotSupported = EINVAL;
  const int         rename_result =
      ::renameat2(AT_FDCWD, source.c_str(), AT_FDCWD, destination.c_str(), RENAME_NOREPLACE);
#endif
  if (rename_result == 0) return SourceFileMoveStatus::kMoved;
  int         error       = errno;
  const char* failed_call = call;

  if (error == kNotSupported) {
    // The volume has no exclusive rename. Read the name, then rename: rename() replaces a file
    // and an empty directory with no error, so it runs only when the read found no entry.
    struct stat entry{};
    if (::lstat(destination.c_str(), &entry) == 0) return SourceFileMoveStatus::kNameTaken;
    if (errno == ENOENT) {
      if (::rename(source.c_str(), destination.c_str()) == 0) return SourceFileMoveStatus::kMoved;
      error       = errno;
      failed_call = "rename";
    } else {
      error       = errno;
      failed_call = "lstat of the destination";
    }
  }

  if (error == EEXIST) return SourceFileMoveStatus::kNameTaken;
  if (error == EXDEV) return SourceFileMoveStatus::kOtherVolume;
  ALCEDO_LOG_WARN(Library) << command << ": " << failed_call << " of " << LogText(source) << " to "
                           << LogText(destination) << " failed with errno " << error << " ("
                           << std::strerror(error) << ")";
  return SourceFileMoveStatus::kFailed;
}

#endif

}  // namespace

auto MoveSourceFileExclusive(const stdfs::path& source, const stdfs::path& destination)
    -> SourceFileMoveStatus {
  if (!IsRegularFileEntry(source)) {
    ALCEDO_LOG_WARN(Library) << "Source file move: " << LogText(source) << " is not a regular file";
    return SourceFileMoveStatus::kFailed;
  }
  return RenameExclusive("Source file move", source, destination);
}

auto MoveSourceDirectoryExclusive(const stdfs::path& source, const stdfs::path& destination)
    -> SourceFileMoveStatus {
  if (!IsDirectoryEntry(source)) {
    ALCEDO_LOG_WARN(Library) << "Source directory move: " << LogText(source)
                             << " is not a directory";
    return SourceFileMoveStatus::kFailed;
  }
  return RenameExclusive("Source directory move", source, destination);
}

auto MoveSourceFileToTrash(const stdfs::path& path, stdfs::path* trash_location) -> bool {
  if (trash_location != nullptr) trash_location->clear();
  if (!IsRegularFileEntry(path)) {
    ALCEDO_LOG_WARN(Library) << "Source file trash: " << LogText(path) << " is not a regular file";
    return false;
  }
  QFile file(ToQString(path));
  if (!file.moveToTrash()) {
    ALCEDO_LOG_WARN(Library) << "Source file trash: the trash did not take " << LogText(path)
                             << ": " << file.errorString().toStdString();
    return false;
  }
  // After success, the file name of the QFile is the path of the item in the trash. A platform
  // that gives no location leaves the first path.
  const QString location = file.fileName();
  if (trash_location != nullptr && location != ToQString(path)) {
    *trash_location = ToPath(location);
  }
  return true;
}

auto DeleteSourceFilePermanently(const stdfs::path& path) -> bool {
  if (!IsRegularFileEntry(path)) {
    ALCEDO_LOG_WARN(Library) << "Source file delete: " << LogText(path) << " is not a regular file";
    return false;
  }
  std::error_code ec;
  const bool      removed = stdfs::remove(path, ec);
  if (!removed) {
    ALCEDO_LOG_WARN(Library) << "Source file delete: " << LogText(path)
                             << " was not removed: " << ec.message();
  }
  return removed;
}

}  // namespace altraw
