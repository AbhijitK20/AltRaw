//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

namespace altraw {
struct PhotoshopInstallation {
  QString version_key;
  QString display_name;
  QString executable_path;
};

class PhotoshopLocator {
 public:
  /// Discover the local installations. The path on macOS is the application bundle.
  static auto Find() -> QList<PhotoshopInstallation>;
  /// Remove missing and duplicate applications and sort numeric versions newest first.
  static auto Ordered(QList<PhotoshopInstallation> entries) -> QList<PhotoshopInstallation>;
  /// Resolve a saved version or manual path. An empty choice selects the newest installation.
  static auto Select(const QList<PhotoshopInstallation>& entries, const QString& choice)
      -> PhotoshopInstallation;
};

class PhotoshopLauncher {
 public:
  /// Open successful outputs only. Report system failures on the main thread, possibly later.
  static void Open(const PhotoshopInstallation& app, const QStringList& paths,
                   std::function<void(QString)> failed);
};
}  // namespace altraw
