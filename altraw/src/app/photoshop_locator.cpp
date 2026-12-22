//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "app/photoshop_locator.hpp"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QVersionNumber>
#include <algorithm>

namespace altraw {
#ifdef Q_OS_MACOS
auto IsPhotoshopBundle(const QString& path) -> bool;
#endif
namespace {
auto ApplicationExists(const QString& path) -> bool {
#ifdef Q_OS_MACOS
  if (path.endsWith(".app", Qt::CaseInsensitive)) {
    return IsPhotoshopBundle(path);
  }
#endif
  return QFileInfo(path).isFile() && QFileInfo(path).isExecutable();
}
}  // namespace

auto PhotoshopLocator::Ordered(QList<PhotoshopInstallation> entries)
    -> QList<PhotoshopInstallation> {
  std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
    return QVersionNumber::fromString(a.version_key) > QVersionNumber::fromString(b.version_key);
  });
  QSet<QString> seen;
  entries.removeIf([&seen](const PhotoshopInstallation& entry) {
    const QFileInfo file(entry.executable_path);
    if (!ApplicationExists(entry.executable_path)) return true;
    auto key = file.canonicalFilePath();
#ifdef Q_OS_WIN
    key = key.toCaseFolded();
#endif
    if (seen.contains(key)) return true;
    seen.insert(key);
    return false;
  });
  return entries;
}

auto PhotoshopLocator::Select(const QList<PhotoshopInstallation>& entries, const QString& choice)
    -> PhotoshopInstallation {
  if (choice.isEmpty()) return entries.value(0);
  for (const auto& app : entries) {
    if (app.version_key == choice || app.executable_path == choice) return app;
  }
#ifdef Q_OS_WIN
  if (QFileInfo(choice).fileName().compare("Photoshop.exe", Qt::CaseInsensitive) != 0) return {};
#elif defined(Q_OS_MACOS)
  if (!choice.endsWith(".app", Qt::CaseInsensitive)) return {};
#endif
  if (QDir::isAbsolutePath(choice) && ApplicationExists(choice)) {
#ifdef Q_OS_MACOS
    return {QString(), QFileInfo(choice).completeBaseName(), choice};
#else
    return {QString(), QFileInfo(choice).dir().dirName(), choice};
#endif
  }
  return {};
}

#ifndef Q_OS_MACOS
auto PhotoshopLocator::Find() -> QList<PhotoshopInstallation> {
  QList<PhotoshopInstallation> entries;
#ifdef Q_OS_WIN
  QSettings adobe(R"(HKEY_LOCAL_MACHINE\SOFTWARE\Adobe\Photoshop)", QSettings::NativeFormat);
  for (const auto& version : adobe.childGroups()) {
    const auto folder = adobe.value(version + "/ApplicationPath").toString();
    if (!QDir::isAbsolutePath(folder)) continue;
    const QDir dir(folder);
    entries.append({version, dir.dirName(), dir.filePath("Photoshop.exe")});
  }
  QSettings app(
      R"(HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\Photoshop.exe)",
      QSettings::NativeFormat);
  const auto path = app.value(".").toString();
  if (QDir::isAbsolutePath(path)) entries.append({{}, QFileInfo(path).dir().dirName(), path});
#endif
  return Ordered(entries);
}

void PhotoshopLauncher::Open(const PhotoshopInstallation& app, const QStringList& paths,
                             std::function<void(QString)> failed) {
  if (paths.isEmpty()) return;
  QStringList files;
  for (const auto& path : paths)
    files.append(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()));
  QProcess process;
  process.setProgram(app.executable_path);
  process.setArguments(files);
  if (!process.startDetached()) failed(process.errorString());
}
#endif
}  // namespace altraw
