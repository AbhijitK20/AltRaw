//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

// An ApplicationModuleHost with a real project, a real scan coordinator, and the mounted
// directory `disk_/Trip` with two photos: `a.jpg` in the root and `Day1/b.jpg`. The fixture of
// the mount cases of FolderController and of the delete of mounted photo files.

#include <OpenImageIO/imageio.h>
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

#include "app/mount_service.hpp"
#include "app/project_service.hpp"
#include "ui/album_backend_test_fixture.hpp"
#include "ui/alcedo_main/album_backend/application_module_host.hpp"
#include "ui/alcedo_main/album_backend/folder_controller.hpp"

namespace altraw::ui::test {

/// Encode a 24x16 JPEG whose pixels depend on @p seed, so two seeds give two fingerprints.
inline void WriteJpeg(const std::filesystem::path& path, int seed) {
  std::filesystem::create_directories(path.parent_path());
  constexpr int             kWidth = 24, kHeight = 16, kChannels = 3;
  std::vector<std::uint8_t> pixels(kWidth * kHeight * kChannels);
  for (std::size_t index = 0; index < pixels.size(); ++index) {
    pixels[index] = static_cast<std::uint8_t>(index * 7 + seed * 31);
  }
  auto output = OIIO::ImageOutput::create(path.string());
  ASSERT_TRUE(output);
  const OIIO::ImageSpec spec(kWidth, kHeight, kChannels, OIIO::TypeDesc::UINT8);
  ASSERT_TRUE(output->open(path.string(), spec));
  ASSERT_TRUE(output->write_image(OIIO::TypeDesc::UINT8, pixels.data()));
  ASSERT_TRUE(output->close());
}

/// Process events until @p condition is true or @p timeout_ms passed.
inline auto WaitFor(const std::function<bool()>& condition, int timeout_ms = 20000) -> bool {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < timeout_ms) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (condition()) {
      return true;
    }
    QThread::msleep(10);
  }
  return condition();
}

class MountedLibraryFixture : public ApplicationModuleHostTestFixture {
 protected:
  void SetUp() override {
    ApplicationModuleHostTestFixture::SetUp();
    disk_ = temp_dir_ / "disk";
    WriteJpeg(disk_ / "Trip" / "a.jpg", 1);
    WriteJpeg(disk_ / "Trip" / "Day1" / "b.jpg", 2);
    disk_ = std::filesystem::canonical(disk_);
  }

  auto Folders() -> FolderController& { return *backend_.folders(); }
  auto Mounts() -> MountService& {
    return *backend_.project()->handler().project()->GetMountService();
  }

  /// The row whose name is @p name; empty when no row has it.
  auto RowNamed(const QString& name) -> std::optional<QVariantMap> {
    for (const auto& value : Folders().Folders()) {
      const auto row = value.toMap();
      if (row.value("name").toString() == name) {
        return row;
      }
    }
    return std::nullopt;
  }

  /// All Photos: every photo of the project. The root row counts the Library row, which leaves
  /// out the mount trees (#1076).
  auto ProjectPhotoCount() -> qint64 { return Folders().AllPhotosCount(); }

  auto Summary() -> MountSummary {
    const auto summaries = Mounts().ListMounts();
    EXPECT_EQ(summaries.size(), 1u);
    return summaries.empty() ? MountSummary{} : summaries.front();
  }

  /// Mount `disk_/Trip` in the root row and wait for the first scan and the row counts.
  void MountTrip() {
    ASSERT_TRUE(CreateTestProject(backend_));
    ASSERT_TRUE(backend_.mount_scans()->IsStarted());
    Folders().MountFolder(QUrl::fromLocalFile(PathToQString(disk_ / "Trip")));
    // A row counts the photos of its own folder; All Photos counts the project.
    ASSERT_TRUE(WaitFor([this] {
      return RowNamed("Trip").has_value() && RowNamed("Day1").has_value() &&
             ProjectPhotoCount() == 2 && !backend_.mount_scans()->HasPendingScans();
    }));
  }

  /// Request a Synchronize scan and wait for its end and the next row read.
  void Synchronize() {
    const auto row = RowNamed("Trip");
    ASSERT_TRUE(row.has_value());
    bool ended = false;
    ASSERT_TRUE(Folders()
                    .StartSynchronize(row->value("mountId").toUInt(),
                                      [&ended](const MountScanResult&) { ended = true; })
                    .isEmpty());
    ASSERT_TRUE(WaitFor([&ended] { return ended; }));
    // The scan end starts a count read, which carries the mount states.
    QCoreApplication::processEvents();
    ProcessEvents(300);
  }

  ApplicationModuleHost backend_;
  std::filesystem::path disk_;
};

}  // namespace altraw::ui::test
