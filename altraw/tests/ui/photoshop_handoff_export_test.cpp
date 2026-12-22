//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// Edit in Photoshop handoff, phase HO1 (docs/roadmap/altraw/ui/edit_in_photoshop_handoff_plan.md):
// the handoff export run of ImportExportHandler, started through ExportRecipeBuilder, with real
// CI RAW files and the Vulkan render.

#include <OpenImageIO/imageio.h>
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

#include "app/photoshop_locator.hpp"
#include "io/image/export_icc_profile_resolver.hpp"
#include "support/drt_output_commit.hpp"
#include "ui/album_backend_test_fixture.hpp"
#include "ui/alcedo_main/album_backend/export_queue.hpp"
#include "ui/alcedo_main/album_backend/export_recipe_builder.hpp"
#include "ui/alcedo_main/album_backend/photoshop_handoff.hpp"

namespace altraw::ui::test {
namespace {

/// One imported photo: the target map of the export calls and its file name.
struct HandoffPhoto {
  QVariantMap target;
  QString     file_name;
};

/// The @p count smallest CI RAW files; the handoff renders the original pixels.
auto SmallestCiRawFiles(std::size_t count) -> std::vector<std::filesystem::path> {
  const std::filesystem::path        root{std::string(TEST_IMG_PATH) + "/ci_rawfiles"};
  std::vector<std::filesystem::path> paths;
  if (!std::filesystem::exists(root)) {
    return paths;
  }
  for (const auto& entry : std::filesystem::directory_iterator(root)) {
    if (entry.is_regular_file() && is_supported_file(entry.path())) {
      paths.push_back(entry.path());
    }
  }
  std::sort(paths.begin(), paths.end(), [](const auto& a, const auto& b) {
    return std::filesystem::file_size(a) < std::filesystem::file_size(b);
  });
  if (paths.size() > count) {
    paths.resize(count);
  }
  return paths;
}

/// `<stem of the photo file name>-AltRaw<suffix>.tif` in @p folder, as the handoff names it.
auto HandoffFilePath(const QString& folder, const HandoffPhoto& photo, const QString& suffix = {})
    -> QString {
  return QDir::toNativeSeparators(
      QDir(folder).absoluteFilePath(QFileInfo(photo.file_name).completeBaseName() +
                                    QStringLiteral("-AltRaw") + suffix + QStringLiteral(".tif")));
}

class PhotoshopHandoffExportTest : public ApplicationModuleHostTestFixture {
 protected:
  void SetUp() override {
    ApplicationModuleHostTestFixture::SetUp();
    // The handoff stores its options: QSettings in a temporary INI file.
    ASSERT_TRUE(settings_dir_.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_dir_.path());
    QCoreApplication::setOrganizationName(QStringLiteral("AlcedoTests"));
    QCoreApplication::setApplicationName(QStringLiteral("PhotoshopHandoffExportTest"));
    QSettings{}.clear();
    handoff_dir_ = PathToQString(temp_dir_ / "handoff");
  }

  void TearDown() override {
    QSettings{}.clear();
    ApplicationModuleHostTestFixture::TearDown();
  }

  /// Create a project and import the @p count smallest CI RAW files into it.
  auto ImportPhotos(ApplicationModuleHost& backend, std::size_t count)
      -> std::optional<std::vector<HandoffPhoto>> {
    const auto files = SmallestCiRawFiles(count);
    // As production main.cpp: the export renders on Vulkan. Set before the project opens, when
    // the project pipeline reads the preference.
    backend.project()->SetRuntimeAcceleratorPreference(AcceleratorBackendPreference::Vulkan);
    if (files.size() < count || !CreateTestProject(backend)) {
      return std::nullopt;
    }
    backend.import_export()->StartImport(PathsToQStringList(files));
    QSignalSpy state(backend.import_export(), &ImportExportHandler::ImportStateChanged);
    for (int waited = 0; backend.import_export()->ImportRunning() && waited < 120000;
         waited += 200) {
      state.wait(200);
    }
    ProcessEvents(500);
    std::vector<HandoffPhoto> photos;
    for (const QVariant& value : backend.library()->Thumbnails()) {
      const QVariantMap item = value.toMap();
      photos.push_back(HandoffPhoto{
          QVariantMap{{QStringLiteral("elementId"), item.value(QStringLiteral("elementId"))},
                      {QStringLiteral("imageId"), item.value(QStringLiteral("imageId"))},
                      {QStringLiteral("fileName"), item.value(QStringLiteral("fileName"))}},
          item.value(QStringLiteral("fileName")).toString()});
    }
    if (photos.size() != count) {
      return std::nullopt;
    }
    return photos;
  }

  /// Start a handoff of @p targets to handoff_dir_ and wait for HandoffExportFinished.
  auto RunHandoff(ApplicationModuleHost& backend, const QVariantList& targets) -> QStringList {
    QSignalSpy     finished(backend.import_export(), &ImportExportHandler::HandoffExportFinished);
    HandoffOptions options = ExportRecipeBuilder::HandoffDefaults();
    options.out_dir        = handoff_dir_;
    const auto error       = backend.export_recipe()->StartHandoff(options, targets);
    EXPECT_FALSE(error.has_value()) << (error ? error->message.toStdString() : std::string());
    if (error.has_value() || !finished.wait(600000)) {
      return {};
    }
    EXPECT_FALSE(backend.import_export()->ExportInFlight());
    EXPECT_EQ(backend.import_export()->ExportFailed(), 0)
        << backend.import_export()->ExportErrorSummary().toStdString();
    return finished.takeFirst().at(0).toStringList();
  }

  QTemporaryDir settings_dir_;
  QString       handoff_dir_;
};

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
// Manual desktop check only. Keep the TIFF for inspection in the running Photoshop.
TEST_F(PhotoshopHandoffExportTest, DISABLED_InstalledPhotoshopReceivesTheRenderedTiff) {
  const QString destination = qEnvironmentVariable("ALTRAW_PHOTOSHOP_TEST_FOLDER");
  ASSERT_TRUE(QDir::isAbsolutePath(destination));
  ASSERT_TRUE(QDir(destination).exists());
  const auto installations = PhotoshopLocator::Find();
  ASSERT_FALSE(installations.isEmpty());
  ApplicationModuleHost backend;
  const auto            photos = ImportPhotos(backend, 1);
  ASSERT_TRUE(photos.has_value());
  auto* handoff = backend.photoshop();
  ASSERT_TRUE(handoff->prepare());
  EXPECT_EQ(handoff->ApplicationName(), installations.first().display_name);
  auto values       = handoff->options();
  values["out_dir"] = destination;
  QSignalSpy errors(handoff, &PhotoshopHandoff::launchFailed);
  QSignalSpy finished(backend.import_export(), &ImportExportHandler::HandoffExportFinished);
  const auto refusal = handoff->start(values, QVariantList{photos->front().target});
  ASSERT_TRUE(refusal.isEmpty()) << refusal.toStdString();
  ASSERT_TRUE(finished.wait(600000));
  const auto paths = finished.first().first().toStringList();
  ASSERT_EQ(paths.size(), 1);
  EXPECT_TRUE(QFileInfo(paths.front()).isAbsolute());
  EXPECT_TRUE(QFileInfo::exists(paths.front()));
  ProcessEvents(2000);
  if (!errors.empty()) FAIL() << errors.first().first().toString().toStdString();
}
#endif

#ifdef Q_OS_WIN
TEST_F(PhotoshopHandoffExportTest, RemovedApplicationReportsItsPathAndKeepsTheWrittenTiff) {
  ApplicationModuleHost backend;
  const auto            photos = ImportPhotos(backend, 1);
  if (!photos) GTEST_SKIP() << "CI RAW fixtures missing under TEST_IMG_PATH/ci_rawfiles";
  auto* handoff     = backend.photoshop();
  auto  values      = handoff->options();
  values["out_dir"] = handoff_dir_;
  const QVariantList targets{photos->front().target};
  EXPECT_FALSE(handoff->start(values, targets).isEmpty());
  EXPECT_FALSE(backend.import_export()->ExportInFlight());

  const QString application = settings_dir_.filePath("Photoshop.exe");
  QFile         file(application);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.close();
  QSettings{}.setValue("photoshop/application", application);
  ASSERT_TRUE(handoff->prepare());
  ASSERT_TRUE(file.remove());
  QSignalSpy errors(handoff, &PhotoshopHandoff::launchFailed);
  QSignalSpy notices(backend.error_records(), &ErrorRecordService::functionErrorReported);
  QSignalSpy finished(backend.import_export(), &ImportExportHandler::HandoffExportFinished);
  ASSERT_TRUE(handoff->start(values, targets).isEmpty());
  ASSERT_TRUE(finished.wait(600000));
  ASSERT_TRUE(QFileInfo::exists(HandoffFilePath(handoff_dir_, photos->front())));
  ASSERT_EQ(errors.size(), 1);
  const auto detail = errors.first().first().toString();
  EXPECT_TRUE(detail.startsWith(application + "\n"));
  EXPECT_GT(detail.size(), application.size() + 1);
  ASSERT_EQ(notices.size(), 1);
  EXPECT_EQ(notices.first().first().toString(), "Could not open the exported files in Photoshop");
  EXPECT_EQ(handoff->options().value("out_dir").toString(), handoff_dir_);
  EXPECT_EQ(RunHandoff(backend, targets).size(), 1);
  EXPECT_EQ(errors.size(), 1);
}
#endif

// HD6, HD8, HP5, HP7: the handoff writes `<source>-AltRaw.tif`, then `<source>-AltRaw (1).tif`
// without changing the first file; the Export Queue, its run, its row states, and the last export
// options do not change; the handoff options with the destination are stored.
TEST_F(PhotoshopHandoffExportTest, HandoffWritesSourceNamedTiffsAndLeavesTheExportQueue) {
  ApplicationModuleHost backend;
  const auto            photos = ImportPhotos(backend, 1);
  if (!photos.has_value()) {
    GTEST_SKIP() << "CI RAW fixtures missing under TEST_IMG_PATH/ci_rawfiles";
  }
  const HandoffPhoto& photo   = photos->front();
  ExportQueue*        queue   = backend.export_queue();
  auto*               handler = backend.import_export();
  queue->AddTargets(QVariantList{photo.target});
  const QVariantMap queue_rows    = queue->EntriesById();
  const quint64     run_id        = handler->ExportRunId();
  const QVariantMap item_statuses = handler->ExportItemStatuses();
  QSignalSpy        queue_changed(queue, &ExportQueue::QueueChanged);

  const QStringList first = RunHandoff(backend, QVariantList{photo.target});
  ASSERT_EQ(first, QStringList{HandoffFilePath(handoff_dir_, photo)});
  const QFileInfo first_file(first.front());
  ASSERT_TRUE(first_file.exists());
  EXPECT_GT(first_file.size(), 0);
  const QDateTime first_modified = first_file.lastModified();
  EXPECT_TRUE(handler->ExportRunIsHandoff());
  EXPECT_EQ(handler->ExportSucceeded(), 1);

  const QStringList second = RunHandoff(backend, QVariantList{photo.target});
  ASSERT_EQ(second, QStringList{HandoffFilePath(handoff_dir_, photo, QStringLiteral(" (1)"))});
  EXPECT_TRUE(QFileInfo::exists(second.front()));
  EXPECT_EQ(QFileInfo(first.front()).size(), first_file.size());
  EXPECT_EQ(QFileInfo(first.front()).lastModified(), first_modified);

  EXPECT_EQ(queue->EntriesById(), queue_rows);
  EXPECT_EQ(queue_changed.count(), 0);
  EXPECT_EQ(handler->ExportRunId(), run_id);
  EXPECT_EQ(handler->ExportItemStatuses(), item_statuses);
  EXPECT_FALSE(QSettings{}.contains(QStringLiteral("export/lastOptions")));
  EXPECT_FALSE(QSettings{}.contains(QStringLiteral("export/lastFolder")));
  EXPECT_EQ(ExportRecipeBuilder::StoredHandoffOptions().out_dir, handoff_dir_);
}

TEST_F(PhotoshopHandoffExportTest, EachTiffEmbedsItsOwnCommittedDrtPrimariesAndCurve) {
  ApplicationModuleHost backend;
  const auto            photos = ImportPhotos(backend, 3);
  if (!photos.has_value()) {
    GTEST_SKIP() << "CI RAW fixtures missing under TEST_IMG_PATH/ci_rawfiles";
  }
  const auto& pipelines = backend.project()->handler().pipeline_service();
  ASSERT_NE(pipelines, nullptr);
  using ColorUtils::ColorSpace;
  using ColorUtils::EOTF;
  const auto commit = [&](const HandoffPhoto& photo, const char* space, const char* curve) {
    altraw::test::CommitDrtOutputValue(
        *pipelines, static_cast<sl_element_id_t>(photo.target.value("elementId").toUInt()),
        {{"encoding_space", space}, {"encoding_eotf", curve}});
  };
  const auto& gamma = photos->at(0);
  const auto& srgb  = photos->at(1);
  const auto& p3    = photos->at(2);
  commit(gamma, "rec709", "gamma_2_2");
  commit(srgb, "rec709", "srgb_piecewise");
  commit(p3, "p3_d65", "srgb_piecewise");
  const QVariantList targets{gamma.target, srgb.target, p3.target};
  const auto         profileLabels = [&](const QVariantList& selection) {
    QStringList result;
    for (const auto& profile : backend.photoshop()->colorProfiles(selection)) {
      result.append(profile.toMap().value("text").toString());
    }
    return result;
  };
  const auto labels = profileLabels(targets);
  EXPECT_EQ(labels, (QStringList{"Rec.709 / Gamma 2.2", "Rec.709 / sRGB", "P3-D65 / sRGB"}));
  commit(srgb, "rec709", "gamma_2_2");
  EXPECT_EQ(profileLabels({p3.target, srgb.target, gamma.target}),
            (QStringList{"P3-D65 / sRGB", "Rec.709 / Gamma 2.2", "Rec.709 / Gamma 2.2"}));
  commit(srgb, "rec709", "srgb_piecewise");
  const auto files = RunHandoff(backend, targets);
  ASSERT_EQ(files.size(), 3);
  const auto check = [&](const HandoffPhoto& photo, ColorSpace space, EOTF curve) {
    SCOPED_TRACE(photo.file_name.toStdString());
    const auto path = HandoffFilePath(handoff_dir_, photo);
    ASSERT_TRUE(files.contains(path));
    auto input = OIIO::ImageInput::open(path.toStdString());
    ASSERT_NE(input, nullptr);
    const auto* profile = input->spec().find_attribute("ICCProfile");
    ASSERT_NE(profile, nullptr);
    const auto expected = ExportIccProfileResolver::ResolveIccProfileBytes(
        {space, curve, ColorUtils::kSdrDisplayPeakNits});
    ASSERT_FALSE(expected.empty());
    ASSERT_EQ(profile->datasize(), expected.size());
    const auto* bytes = static_cast<const uint8_t*>(profile->data());
    EXPECT_TRUE(std::equal(expected.begin(), expected.end(), bytes));
  };
  check(gamma, ColorSpace::REC709, EOTF::GAMMA_2_2);
  check(srgb, ColorSpace::REC709, EOTF::SRGB_PIECEWISE);
  check(p3, ColorSpace::P3_D65, EOTF::SRGB_PIECEWISE);
}

// HP3, HP4, HD5: a photo whose committed DRT has PQ output is refused and named; the SDR photo of
// the same handoff is written. A handoff of the HDR photo alone does not start.
TEST_F(PhotoshopHandoffExportTest, HdrOutputPhotoIsRefusedByNameAndTheOtherPhotoIsWritten) {
  ApplicationModuleHost backend;
  const auto            photos = ImportPhotos(backend, 2);
  if (!photos.has_value()) {
    GTEST_SKIP() << "CI RAW fixtures missing under TEST_IMG_PATH/ci_rawfiles";
  }
  const HandoffPhoto& sdr       = (*photos)[0];
  const HandoffPhoto& hdr       = (*photos)[1];
  auto*               handler   = backend.import_export();
  const auto&         pipelines = backend.project()->handler().pipeline_service();
  ASSERT_NE(pipelines, nullptr);
  altraw::test::CommitDrtOutputValue(
      *pipelines, static_cast<sl_element_id_t>(hdr.target.value("elementId").toUInt()),
      {{"encoding_space", "rec2020"}, {"encoding_eotf", "st2084"}});

  const auto profiles = backend.photoshop()->colorProfiles({hdr.target, sdr.target});
  ASSERT_EQ(profiles.size(), 2);
  EXPECT_EQ(profiles.first().toMap().value("text").toString(), "Rec.2020 / ST 2084 (PQ)");
  EXPECT_TRUE(profiles.first().toMap().value("hdr").toBool());
  EXPECT_FALSE(profiles.last().toMap().value("hdr").toBool());

  QSignalSpy        notices(backend.error_records(), &ErrorRecordService::functionErrorReported);
  const QStringList written = RunHandoff(backend, QVariantList{sdr.target, hdr.target});
  EXPECT_EQ(written, QStringList{HandoffFilePath(handoff_dir_, sdr)});
  EXPECT_FALSE(QFileInfo::exists(HandoffFilePath(handoff_dir_, hdr)));
  EXPECT_EQ(handler->ExportSucceeded(), 1);
  EXPECT_EQ(handler->ExportSkipped(), 1);
  EXPECT_TRUE(handler->ExportErrorSummary().contains(hdr.file_name));
  EXPECT_FALSE(handler->ExportErrorSummary().contains(sdr.file_name));
  ASSERT_EQ(notices.count(), 1);
  EXPECT_EQ(notices.takeFirst().at(0).toString(),
            QStringLiteral("HDR photos cannot be opened in Photoshop"));

  // The HDR photo alone: nothing is queued, the run does not start, no file list is published.
  QSignalSpy     finished(handler, &ImportExportHandler::HandoffExportFinished);
  HandoffOptions options = ExportRecipeBuilder::HandoffDefaults();
  options.out_dir        = handoff_dir_;
  const auto error       = backend.export_recipe()->StartHandoff(options, QVariantList{hdr.target});
  ASSERT_TRUE(error.has_value());
  EXPECT_EQ(error->field, QStringLiteral("export"));
  EXPECT_TRUE(error->message.contains(hdr.file_name)) << error->message.toStdString();
  EXPECT_FALSE(handler->ExportInFlight());
  ProcessEvents(300);
  EXPECT_EQ(finished.count(), 0);
  EXPECT_FALSE(QFileInfo::exists(HandoffFilePath(handoff_dir_, hdr)));
}

// HD7: a handoff is refused while an export runs, and the refusal leaves the export state.
TEST_F(PhotoshopHandoffExportTest, HandoffIsRefusedWhileAnExportRuns) {
  ApplicationModuleHost backend;
  const auto            photos = ImportPhotos(backend, 1);
  if (!photos.has_value()) {
    GTEST_SKIP() << "CI RAW fixtures missing under TEST_IMG_PATH/ci_rawfiles";
  }
  auto*               handler        = backend.import_export();
  ExportRecipeOptions export_options = ExportRecipeBuilder::Defaults();
  export_options.out_dir             = PathToQString(temp_dir_ / "export");
  export_options.resize_mode         = QStringLiteral("long_edge");
  export_options.long_edge           = 512;
  QSignalSpy export_finished(handler, &ImportExportHandler::ExportFinished);
  ASSERT_FALSE(
      backend.export_recipe()->Start(export_options, QVariantList{photos->front().target}));
  ASSERT_TRUE(handler->ExportInFlight());
  const QString     status   = handler->ExportStatus();
  const QVariantMap statuses = handler->ExportItemStatuses();

  QSignalSpy        handoff_finished(handler, &ImportExportHandler::HandoffExportFinished);
  HandoffOptions    options = ExportRecipeBuilder::HandoffDefaults();
  options.out_dir           = handoff_dir_;
  const auto refusal =
      backend.export_recipe()->StartHandoff(options, QVariantList{photos->front().target});
  ASSERT_TRUE(refusal.has_value());
  EXPECT_EQ(refusal->field, QStringLiteral("export"));
  EXPECT_EQ(refusal->message,
            QStringLiteral("Edit in Photoshop is not available while an export runs."));
  EXPECT_EQ(handler->ExportStatus(), status);
  EXPECT_EQ(handler->ExportItemStatuses(), statuses);
  EXPECT_FALSE(handler->ExportRunIsHandoff());
  EXPECT_FALSE(QSettings{}.contains(QStringLiteral("export/handoffOptions")));

  ASSERT_TRUE(export_finished.wait(600000));
  EXPECT_EQ(handoff_finished.count(), 0);
  EXPECT_FALSE(std::filesystem::exists(temp_dir_ / "handoff"));
}

}  // namespace
}  // namespace altraw::ui::test
