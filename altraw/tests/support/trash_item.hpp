//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

// The trash of the platform in a test: the removal of the item that a test put there, and the
// read of whether the volume of a path has a trash.

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace altraw::test {

/// Removes the item at @p location that the trash command made, with the record that the trash
/// keeps for it: `$I<id>` beside `$R<id>` on Windows, `info/<name>.trashinfo` of the XDG trash on
/// Linux. The trash of macOS keeps no record file.
inline void RemoveTrashItem(const std::filesystem::path& location) {
  std::error_code ec;
  std::filesystem::remove(location, ec);
  EXPECT_FALSE(ec) << "The item stays in the trash: " << location.string();
#if defined(_WIN32)
  auto name = location.filename().native();
  if (name.starts_with(L"$R")) {
    name[1] = L'I';
    std::filesystem::remove(location.parent_path() / name, ec);
  }
#elif !defined(__APPLE__)
  if (location.parent_path().filename() == "files") {
    std::filesystem::remove(location.parent_path().parent_path() / "info" /
                                (location.filename().native() + ".trashinfo"),
                            ec);
  }
#endif
}

/**
 * @brief True when the user disabled the Recycle Bin of the volume of @p path on Windows
 *        (the volume property "Don't move files to the Recycle Bin").
 *
 * The trash command fails on such a volume, and the file stays. A test of the platform trash
 * reads this to expect that result. The value is `NukeOnDelete` of the volume below
 * `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\BitBucket\Volume`. False on the other
 * platforms, and when the value cannot be read.
 */
inline auto IsRecycleBinDisabledForVolumeOf(const std::filesystem::path& path) -> bool {
#ifdef _WIN32
  wchar_t mount_point[MAX_PATH] = {};
  wchar_t volume_name[MAX_PATH] = {};
  if (GetVolumePathNameW(path.c_str(), mount_point, MAX_PATH) == 0 ||
      GetVolumeNameForVolumeMountPointW(mount_point, volume_name, MAX_PATH) == 0) {
    return false;
  }
  // `\\?\Volume{guid}\` gives the key name `{guid}`.
  const std::wstring name  = volume_name;
  const auto         begin = name.find(L'{');
  const auto         end   = name.find(L'}');
  if (begin == std::wstring::npos || end == std::wstring::npos || end < begin) {
    return false;
  }
  const std::wstring key =
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\BitBucket\\Volume\\" +
      name.substr(begin, end - begin + 1);
  DWORD value = 0;
  DWORD size  = sizeof(value);
  return RegGetValueW(HKEY_CURRENT_USER, key.c_str(), L"NukeOnDelete", RRF_RT_REG_DWORD, nullptr,
                      &value, &size) == ERROR_SUCCESS &&
         value != 0;
#else
  (void)path;
  return false;
#endif
}

}  // namespace altraw::test
