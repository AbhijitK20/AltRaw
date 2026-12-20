//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

// A directory link in a test: an NTFS junction on Windows, a symbolic link on the other
// platforms. The listing of a mounted folder and the directory command must not follow one.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>
#endif

namespace altraw::test {

/// A directory link of the platform: an NTFS junction on Windows, a symbolic link elsewhere.
/// A junction needs no privilege, so the link is always possible on Windows.
inline auto CreateDirectoryLink(const std::filesystem::path& link,
                                const std::filesystem::path& target) -> bool {
#ifdef _WIN32
  std::error_code ec;
  std::filesystem::create_directory(link, ec);
  if (ec) return false;
  const HANDLE handle =
      ::CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (handle == INVALID_HANDLE_VALUE) return false;

  // REPARSE_DATA_BUFFER.MountPointReparseBuffer: the substitute name `\??\<target>`, then the
  // print name `<target>`, each with a terminator.
  const std::wstring substitute = L"\\??\\" + std::filesystem::absolute(target).wstring();
  const std::wstring print      = std::filesystem::absolute(target).wstring();
  const auto         path_bytes = (substitute.size() + 1 + print.size() + 1) * sizeof(wchar_t);
  std::vector<std::uint8_t> buffer(16 + path_bytes, 0);
  const auto                put16 = [&](std::size_t at, std::size_t value) {
    const auto v   = static_cast<std::uint16_t>(value);
    buffer[at]     = static_cast<std::uint8_t>(v & 0xFF);
    buffer[at + 1] = static_cast<std::uint8_t>(v >> 8);
  };
  const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
  std::memcpy(buffer.data(), &tag, sizeof(tag));
  put16(4, 8 + path_bytes);                              // ReparseDataLength
  put16(8, 0);                                           // SubstituteNameOffset
  put16(10, substitute.size() * sizeof(wchar_t));        // SubstituteNameLength
  put16(12, (substitute.size() + 1) * sizeof(wchar_t));  // PrintNameOffset
  put16(14, print.size() * sizeof(wchar_t));             // PrintNameLength
  std::memcpy(buffer.data() + 16, substitute.c_str(), (substitute.size() + 1) * sizeof(wchar_t));
  std::memcpy(buffer.data() + 16 + (substitute.size() + 1) * sizeof(wchar_t), print.c_str(),
              (print.size() + 1) * sizeof(wchar_t));
  DWORD      returned = 0;
  const BOOL ok =
      ::DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(),
                        static_cast<DWORD>(buffer.size()), nullptr, 0, &returned, nullptr);
  ::CloseHandle(handle);
  return ok != FALSE;
#else
  std::error_code ec;
  std::filesystem::create_directory_symlink(target, link, ec);
  return !ec;
#endif
}

/// Remove a directory link without an entry into its target.
inline void RemoveDirectoryLink(const std::filesystem::path& link) {
#ifdef _WIN32
  ::RemoveDirectoryW(link.c_str());
#else
  std::error_code ec;
  std::filesystem::remove(link, ec);
#endif
}

}  // namespace altraw::test
