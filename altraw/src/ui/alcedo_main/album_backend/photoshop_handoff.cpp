//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "ui/alcedo_main/album_backend/photoshop_handoff.hpp"

#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QPointer>
#include <QSettings>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "app/editor_parameter_catalog.hpp"
#include "app/pipeline_service.hpp"
#include "edit/graph/drt_node_model.hpp"
#include "edit/graph/pipeline_graph_snapshot.hpp"
#include "ui/alcedo_main/album_backend/project_module.hpp"
#include "utils/diagnostics/error_record.hpp"

namespace altraw::ui {
namespace {
constexpr auto kApplication = "photoshop/application";
}

PhotoshopHandoff::PhotoshopHandoff(ImportExportHandler& handler, ExportRecipeBuilder& recipe,
                                   ErrorRecordService& records, LibraryModule& library,
                                   QObject* parent)
    : QObject(parent), handler_(handler), recipe_(recipe), records_(records), library_(library) {}

bool PhotoshopHandoff::prepare() {
  application_ = PhotoshopLocator::Select(PhotoshopLocator::Find(),
                                          QSettings{}.value(kApplication).toString());
  emit ApplicationChanged();
  return Available() || chooseApplication();
}

bool PhotoshopHandoff::chooseApplication() {
#ifdef Q_OS_MACOS
  const auto path = QFileDialog::getOpenFileName(nullptr, tr("Choose Photoshop"), "/Applications",
                                                 "Photoshop (*.app)");
#else
  const auto path = QFileDialog::getOpenFileName(nullptr, tr("Choose Photoshop"), {},
                                                 "Photoshop (Photoshop.exe)");
#endif
  if (path.isEmpty()) return false;
  const auto selected = PhotoshopLocator::Select(PhotoshopLocator::Find(), path);
  if (selected.executable_path.isEmpty()) {
    QMessageBox::warning(nullptr, tr("Choose Photoshop"),
                         tr("Photoshop was not found at %1.").arg(path));
    return false;
  }
  application_ = selected;
  QSettings{}.setValue(kApplication, selected.version_key.isEmpty() ? path : selected.version_key);
  emit ApplicationChanged();
  return true;
}

QVariantList PhotoshopHandoff::colorProfiles(const QVariantList& targetEntries) const {
  if (targetEntries.empty()) return {};
  const auto row = [](const QString& text, bool hdr = false) {
    return QVariantMap{{"text", text}, {"hdr", hdr}};
  };
  const auto* project = library_.project();
  if (!project || !project->handler().pipeline_service()) {
    return QVariantList(targetEntries.size(), row(tr("Pipeline service unavailable")));
  }
  const auto&                  pipelines = project->handler().pipeline_service();
  // Preserve the selection order, including HDR rows and repeated encodings.
  std::vector<sl_element_id_t> ids;
  ids.reserve(targetEntries.size());
  for (const auto& target : targetEntries) {
    ids.push_back(target.toMap().value("elementId").toUInt());
  }
  const auto label = [](std::string_view key, const std::string& value) {
    const auto* entry = EditorParameterCatalog::Find("odt");
    if (!entry) throw std::runtime_error("Missing DRT parameter catalog entry");
    for (const auto& property : entry->properties) {
      if (property.name != key) continue;
      for (const auto& option : property.options) {
        if (option.value == value) {
          return QString::fromUtf8(option.label.data(), option.label.size());
        }
      }
    }
    throw std::runtime_error("Unknown DRT " + std::string(key) + ": " + value);
  };

  QVariantList profiles;
  try {
    for (const auto& read : pipelines->AcquireCommittedSnapshots(ids)) {
      if (!read.snapshot) {
        profiles.append(row(QString::fromStdString(read.error)));
        continue;
      }
      const auto* drt = read.snapshot->Document().Drt();
      if (!drt) {
        profiles.append(row(QStringLiteral("Missing DRT (%1)").arg(read.element_id)));
        continue;
      }

      const auto  output  = drt->Params().OutputTransformJson();
      const auto  space   = label("encoding_space", output.at("encoding_space").get<std::string>());
      const auto  curve   = label("encoding_eotf", output.at("encoding_eotf").get<std::string>());
      const auto  profile = space + QStringLiteral(" / ") + curve;
      const auto* item    = library_.FindAlbumItem(read.element_id);
      profiles.append(row(profile, IsHdrExportEncoding(*drt) || (item && item->is_hdr)));
    }
  } catch (const std::exception& error) {
    while (profiles.size() < targetEntries.size()) {
      profiles.append(row(QString::fromUtf8(error.what())));
    }
  }
  return profiles;
}

QVariantMap PhotoshopHandoff::options() const {
  return ExportRecipeBuilder::HandoffToVariantMap(ExportRecipeBuilder::StoredHandoffOptions());
}

QString PhotoshopHandoff::localFolder(const QUrl& url) const {
  return QDir::toNativeSeparators(url.toLocalFile());
}

QString PhotoshopHandoff::start(const QVariantMap& values, const QVariantList& targets) {
  if (!Available()) return tr("Choose Photoshop");
  const auto error =
      recipe_.StartHandoff(ExportRecipeBuilder::HandoffFromVariantMap(values), targets);
  if (error) return error->message;
  // Only this accepted run owns a launch. A direct export-layer call has no application.
  connect(
      &handler_, &ImportExportHandler::HandoffExportFinished, this,
      [this, app = application_](const QStringList& paths) {
        if (paths.isEmpty()) return;
        PhotoshopLauncher::Open(app, paths,
                                [self = QPointer<PhotoshopHandoff>(this),
                                 path = app.executable_path](const QString& error) {
                                  if (!self) return;
                                  const QString detail = path + QStringLiteral("\n") + error;
                                  self->records_.Report(MakeErrorRecord(
                                      ErrorCategory::HandoffLaunchFailed, detail.toStdString()));
                                  emit self->launchFailed(detail);
                                });
      },
      Qt::SingleShotConnection);
  return {};
}
}  // namespace altraw::ui
