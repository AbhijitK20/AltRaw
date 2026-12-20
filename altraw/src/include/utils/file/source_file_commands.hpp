//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <filesystem>

/**
 * @file
 * @brief The commands that change a source file or a source directory of the user: the move, the
 *        trash, and the delete of a file, and the move of a directory.
 *
 * @details These are the only first-party functions that move or delete a file or a directory of
 * the user (Mounted File Operations Plan). Each command changes one regular file, or one
 * directory entry, and gives the result that the platform reported. A caller that changes library
 * data must read the disk after the command and decide from that read: a platform can report
 * success for an entry that did not change.
 *
 * Rules of each command:
 * - The path of a file command must name a regular file, and the path of the directory command
 *   must name a directory. Each other entry type is refused, also a symbolic link and an NTFS
 *   junction, so no command follows or moves a link of the last path element.
 * - No command copies file data, and no command replaces an entry.
 * - A command blocks until the platform call returns. Call it from a worker thread: the trash of
 *   200 files took 40 ms on APFS and 4 s on exFAT and FAT32 (macOS 27.0.1).
 * - A command throws no exception. It writes the platform error of a failure to the log.
 */

namespace altraw {

/// Result of MoveSourceFileExclusive() and of MoveSourceDirectoryExclusive().
enum class SourceFileMoveStatus : std::uint8_t {
  /// The file is at the destination path with its byte size and its modification time. A
  /// directory is at the destination path with each entry that it held.
  kMoved,
  /// The destination directory has an entry with the name. Both entries are as they were.
  kNameTaken,
  /// The destination is on another volume. The source is where it was.
  kOtherVolume,
  /// The platform refused the move for another reason, or the source does not have the entry
  /// type of the command. The source and the destination are as they were.
  kFailed
};

/**
 * @brief Moves the regular file @p source to the path @p destination of the same volume.
 *
 * @details The move is the rename of the platform that refuses an existing destination name:
 * - Windows: `MoveFileExW` with no flag. It gives `ERROR_ALREADY_EXISTS` for a taken name and
 *   `ERROR_NOT_SAME_DEVICE` for another volume.
 * - macOS: `renamex_np` with `RENAME_EXCL`. Measured on macOS 27.0.1: it gives `EEXIST` for a
 *   taken name on APFS, HFS+, FAT32, and exFAT, also for a name that differs in case only on a
 *   volume that compares names without case. For a free name, exFAT gives `ENOTSUP`.
 * - Linux: `renameat2` with `RENAME_NOREPLACE`. Measured on Ubuntu 24.04: ext4, tmpfs, and the
 *   kernel drivers of FAT32 and exFAT have the flag. A file system without it gives `EINVAL` for a
 *   free name (measured with the FUSE driver of NTFS).
 *
 * Measured on Windows Server 2022: a file that another handle has open without
 * `FILE_SHARE_DELETE` gives `ERROR_SHARING_VIOLATION`, and the result is `kFailed`. A file with a
 * mapped view moves when each of its handles has `FILE_SHARE_DELETE`.
 *
 * When the volume refuses the exclusive rename itself (`ENOTSUP` on macOS, `EINVAL` on Linux), the
 * command reads the destination name with `lstat` and calls `rename()` only when no entry has the
 * name. `rename()` replaces a file with no error, so an entry that another process creates
 * between the read and the rename is lost. That is the accepted limit of such a volume.
 *
 * The destination directory must exist. The command creates no directory.
 *
 * @param source Absolute path of a regular file.
 * @param destination Absolute path that the file gets. The last element is the new file name.
 * @return The status. Only `kMoved` reports a change.
 */
[[nodiscard]] auto MoveSourceFileExclusive(const std::filesystem::path& source,
                                           const std::filesystem::path& destination)
    -> SourceFileMoveStatus;

/**
 * @brief Moves the directory @p source, with each entry that it holds, to the path
 *        @p destination of the same volume.
 *
 * @details The move is one call of the exclusive rename of MoveSourceFileExclusive(). It changes
 * one directory entry: no file below the directory is read or written. The command never merges
 * two directories and never replaces an entry.
 *
 * Measured with a directory that held one file and one child directory with one file:
 * - Windows 11, NTFS, `MoveFileExW` with no flag: an empty directory, a directory with a file, or
 *   a file at the destination gives `ERROR_ALREADY_EXISTS`. An open handle of a file below the
 *   directory gives `ERROR_ACCESS_DENIED` with each share mode, so the result is `kFailed`; the
 *   same error is the answer for a destination inside the source.
 * - macOS 27.0.1, `renamex_np` with `RENAME_EXCL`, on APFS, HFS+, FAT32, and exFAT: each entry
 *   type at the destination gives `EEXIST`, also a name that differs in case only. An open file
 *   below the directory does not stop the move. exFAT gives `ENOTSUP` for a free name.
 * - Ubuntu 24.04 (kernel 7.0), `renameat2` with `RENAME_NOREPLACE`, on ext4, tmpfs, FAT32, and
 *   exFAT: each entry type at the destination gives `EEXIST`. An open file below the directory
 *   does not stop the move. The FUSE driver of NTFS gives `EINVAL` for a free name.
 * - macOS and Linux: a destination inside the source gives `EINVAL`, and the result is `kFailed`.
 *
 * The platform call moves a symbolic link, or an NTFS junction, and leaves the directory that
 * the link names. The command refuses such a source before the call.
 *
 * On a volume that refuses the exclusive rename itself, the command reads the destination name
 * with `lstat` and calls `rename()` only when no entry has the name, as the file command does.
 * Measured on macOS and Linux: `rename()` of a directory replaces an empty directory at the
 * destination with no error, gives `ENOTEMPTY` for a directory with an entry, and gives
 * `ENOTDIR` for a file. So an empty directory that another process creates between the read and
 * the rename is lost; a directory with an entry and a file are not.
 *
 * The parent directory of @p destination must exist. The command creates no directory.
 *
 * @param source Absolute path of a directory.
 * @param destination Absolute path that the directory gets. The last element is its name.
 * @return The status. Only `kMoved` reports a change.
 */
[[nodiscard]] auto MoveSourceDirectoryExclusive(const std::filesystem::path& source,
                                                const std::filesystem::path& destination)
    -> SourceFileMoveStatus;

/**
 * @brief Gives the regular file @p path to the trash of the platform.
 *
 * @details The command is `QFile::moveToTrash`: `IFileOperation` with the recycle flag on
 * Windows, `NSFileManager trashItemAtURL` on macOS, and the XDG trash on Linux. The command
 * deletes no file permanently: when the platform has no trash for the file, the command fails and
 * the file stays. Measured on macOS 27.0.1: the item keeps its inode and its modification time, a
 * taken name in the trash gets a time suffix, a file with the `uchg` flag gives error 513, and a
 * file that a process has mapped moves.
 *
 * Measured on Windows Server 2022 with Qt 6.9.3: the command fails and the file stays on a volume
 * with no recycle bin (a network share by its UNC path or as a mapped drive, a `subst` drive, a
 * removable volume), for a file that a handle has open without `FILE_SHARE_DELETE`, and for a file
 * with a mapped view, also when each handle has `FILE_SHARE_DELETE`. On Linux, the item goes to
 * the home trash, or to `.Trash-<uid>` at the top directory of another volume.
 *
 * The command needs no `QCoreApplication` and can run on a thread that Qt did not start. On
 * Windows, the caller does not initialize COM: the command succeeded on a `std::thread` with no COM
 * call of the caller, and gave the same result on a thread that the caller made a single-threaded
 * or a multithreaded apartment.
 *
 * @param path Absolute path of a regular file.
 * @param trash_location When not null and the command succeeds, receives the path of the item in
 *        the trash. It is empty when the platform gives no location.
 * @return True when the platform reported success.
 */
[[nodiscard]] auto MoveSourceFileToTrash(const std::filesystem::path& path,
                                         std::filesystem::path* trash_location = nullptr) -> bool;

/**
 * @brief Deletes the regular file @p path. The file cannot be restored.
 *
 * @details The command is `std::filesystem::remove` after a check of the file type. It never
 * deletes a directory or a link.
 *
 * @param path Absolute path of a regular file.
 * @return True when the platform reported that it removed the file.
 */
[[nodiscard]] auto DeleteSourceFilePermanently(const std::filesystem::path& path) -> bool;

}  // namespace altraw
