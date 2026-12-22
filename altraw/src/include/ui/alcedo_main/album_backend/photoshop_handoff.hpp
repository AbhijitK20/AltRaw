//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "app/photoshop_locator.hpp"
#include "ui/alcedo_main/album_backend/error_record_service.hpp"
#include "ui/alcedo_main/album_backend/export_recipe_builder.hpp"
#include "ui/alcedo_main/album_backend/import_export.hpp"
#include "ui/alcedo_main/album_backend/library_module.hpp"

namespace altraw::ui {
/// Library inspector operations on the UI thread. The module host owns the services.
class PhotoshopHandoff final : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool available READ Available NOTIFY ApplicationChanged)
  Q_PROPERTY(QString applicationName READ ApplicationName NOTIFY ApplicationChanged)

 public:
  PhotoshopHandoff(ImportExportHandler& handler, ExportRecipeBuilder& recipe,
                   ErrorRecordService& records, LibraryModule& library, QObject* parent);
  bool                     Available() const { return !application_.executable_path.isEmpty(); }
  QString                  ApplicationName() const { return application_.display_name; }
  /// Read installations on menu activation, outside the startup path.
  Q_INVOKABLE bool         prepare();
  /// Choose the application explicitly. Cancel keeps the previous choice.
  Q_INVOKABLE bool         chooseApplication();
  Q_INVOKABLE QVariantList colorProfiles(const QVariantList& targets) const;
  Q_INVOKABLE QVariantMap  options() const;
  Q_INVOKABLE QString      localFolder(const QUrl& url) const;
  /// Return a refusal message or start one handoff with the selected application.
  Q_INVOKABLE QString      start(const QVariantMap& values, const QVariantList& targets);

 signals:
  void ApplicationChanged();
  void colorProfilesChanged();
  void launchFailed(const QString& detail);

 private:
  ImportExportHandler&  handler_;
  ExportRecipeBuilder&  recipe_;
  ErrorRecordService&   records_;
  LibraryModule&        library_;
  PhotoshopInstallation application_;
};
}  // namespace altraw::ui
