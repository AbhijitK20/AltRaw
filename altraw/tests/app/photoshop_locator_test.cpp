//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "app/photoshop_locator.hpp"

#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

namespace altraw {
TEST(PhotoshopLocatorTest, NewestNumericVersionWinsAndMissingAndDuplicateFilesAreSkipped) {
  QTemporaryDir folder;
  ASSERT_TRUE(folder.isValid());
  const auto older = folder.filePath("Photoshop.exe");
  const auto newer = folder.filePath("new.exe");
  for (const auto& path : {older, newer}) {
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.close();
#ifndef Q_OS_WIN
    ASSERT_TRUE(file.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
#endif
  }
  const auto entries = PhotoshopLocator::Ordered({{"9.2", "older", older},
                                                  {"10.2", "newer", newer},
                                                  {"11", "missing", folder.filePath("missing.exe")},
                                                  {"", "App Paths", newer}});
  ASSERT_EQ(entries.size(), 2);
  EXPECT_EQ(PhotoshopLocator::Select(entries, {}).executable_path, newer);
  EXPECT_EQ(PhotoshopLocator::Select(entries, "9.2").executable_path, older);
#ifndef Q_OS_MACOS
  EXPECT_EQ(PhotoshopLocator::Select({}, older).executable_path, older);
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
  EXPECT_TRUE(PhotoshopLocator::Select({}, newer).executable_path.isEmpty());
#endif
  EXPECT_TRUE(PhotoshopLocator::Select(entries, "11").executable_path.isEmpty());
  EXPECT_TRUE(PhotoshopLocator::Select({}, {}).executable_path.isEmpty());
}

TEST(PhotoshopLauncherTest, EmptyListStartsNothingAndMissingApplicationReportsAnError) {
  QString error;
  auto    report = [&](const QString& message) { error = message; };
  PhotoshopLauncher::Open({}, {}, report);
  EXPECT_TRUE(error.isEmpty());
#ifdef Q_OS_WIN
  PhotoshopLauncher::Open({"", "", "Z:/no-such-photoshop.exe"}, {"photo.tif"}, report);
  EXPECT_FALSE(error.isEmpty());
#endif
}
}  // namespace altraw
