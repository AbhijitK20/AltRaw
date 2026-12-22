//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// ExportRecipeBuilder rules that ExportInspectorPanel.qml had: the defaults, the limits of the
// size values, the bit depths of each format, and the output folder rule.

#include "ui/alcedo_main/album_backend/export_recipe_builder.hpp"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDir>
#include <QList>
#include <QLocale>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVariantMap>
#include <utility>

#include "edit/operators/utils/color_utils.hpp"

namespace altraw::ui::test {
namespace {

using Builder = ExportRecipeBuilder;

TEST(ExportRecipeBuilderTest, DefaultsMatchPreviousPanelDefaults) {
  const ExportRecipeOptions defaults = Builder::Defaults();
  EXPECT_EQ(defaults.format, QStringLiteral("JPEG"));
  EXPECT_EQ(defaults.bit_depth, 8);
  EXPECT_EQ(defaults.quality, 95);
  EXPECT_EQ(defaults.png_level, 5);
  EXPECT_EQ(defaults.tiff_compression, QStringLiteral("NONE"));
  EXPECT_TRUE(defaults.include_metadata);
  EXPECT_TRUE(defaults.embed_icc_profile);
  EXPECT_TRUE(defaults.include_gps);
  EXPECT_EQ(defaults.ultra_hdr_quality, 95);
  EXPECT_TRUE(defaults.ultra_hdr_dither);
  EXPECT_EQ(defaults.ultra_hdr_long_edge, 8192);
  EXPECT_FALSE(defaults.subfolder_enabled);
  EXPECT_EQ(defaults.subfolder, QStringLiteral("Processed"));
  EXPECT_EQ(defaults.resize_mode, QStringLiteral("original"));
  EXPECT_EQ(defaults.long_edge, 2048);
  EXPECT_EQ(defaults.width, 2048);
  EXPECT_EQ(defaults.height, 2048);
  EXPECT_EQ(defaults.print_width, 210);
  EXPECT_EQ(defaults.print_height, 297);
  EXPECT_EQ(defaults.print_unit, QStringLiteral("mm"));
  EXPECT_EQ(defaults.dpi, 300);
  EXPECT_EQ(defaults.file_name_pattern, QStringLiteral("{source}"));
  EXPECT_FALSE(Builder::Validate(defaults).has_value());

  // The map form that the panel reads has the same values.
  Builder           builder(nullptr);
  const QVariantMap map = builder.DefaultOptions();
  EXPECT_EQ(map.value(QStringLiteral("format")).toString(), QStringLiteral("JPEG"));
  EXPECT_EQ(map.value(QStringLiteral("long_edge")).toInt(), 2048);
  EXPECT_EQ(map.value(QStringLiteral("dpi")).toInt(), 300);
}

TEST(ExportRecipeBuilderTest, BitDepthNotAllowedForFormatIsRejected) {
  EXPECT_EQ(Builder::AllowedBitDepths(QStringLiteral("JPEG")), (QList<int>{8}));
  EXPECT_EQ(Builder::AllowedBitDepths(QStringLiteral("PNG")), (QList<int>{8, 16}));
  EXPECT_EQ(Builder::AllowedBitDepths(QStringLiteral("TIFF")), (QList<int>{8, 16, 32}));
  EXPECT_EQ(Builder::AllowedBitDepths(QStringLiteral("EXR")), (QList<int>{16, 32}));
  EXPECT_EQ(Builder::PreferredBitDepth(QStringLiteral("JPEG")), 8);
  EXPECT_EQ(Builder::PreferredBitDepth(QStringLiteral("EXR")), 16);

  ExportRecipeOptions options = Builder::Defaults();
  options.bit_depth           = 16;
  const auto error            = Builder::Validate(options);
  ASSERT_TRUE(error.has_value());
  EXPECT_EQ(error->field, QStringLiteral("bit_depth"));
  EXPECT_EQ(error->message, QStringLiteral("bit_depth for JPEG must be one of: 8"));

  options.format    = QStringLiteral("EXR");
  options.bit_depth = 8;
  EXPECT_EQ(Builder::Validate(options)->field, QStringLiteral("bit_depth"));
  options.bit_depth = 32;
  EXPECT_FALSE(Builder::Validate(options).has_value());

  options.format          = QStringLiteral("WEBP");
  const auto format_error = Builder::Validate(options);
  ASSERT_TRUE(format_error.has_value());
  EXPECT_EQ(format_error->message, QStringLiteral("format must be one of: JPEG, PNG, TIFF, EXR"));
}

TEST(ExportRecipeBuilderTest, SizeValuesOutsideLimitsAreRejectedWithTheRange) {
  ExportRecipeOptions options = Builder::Defaults();
  options.resize_mode         = QStringLiteral("long_edge");
  options.long_edge           = 100;
  const auto long_edge_error  = Builder::Validate(options);
  ASSERT_TRUE(long_edge_error.has_value());
  EXPECT_EQ(long_edge_error->field, QStringLiteral("long_edge"));
  EXPECT_EQ(long_edge_error->message, QStringLiteral("long_edge must be in [256, 16384]"));
  options.long_edge = 256;
  EXPECT_FALSE(Builder::Validate(options).has_value());
  options.long_edge = 16384.5;
  EXPECT_TRUE(Builder::Validate(options).has_value());

  // Only the values of the selected mode are checked.
  options.long_edge   = 100;
  options.resize_mode = QStringLiteral("bounds");
  options.width       = 100000;
  options.height      = 0;
  EXPECT_EQ(Builder::Validate(options)->field, QStringLiteral("height"));
  options.height = 1;
  EXPECT_FALSE(Builder::Validate(options).has_value());

  options.resize_mode = QStringLiteral("print");
  options.print_width = 0;
  EXPECT_EQ(Builder::Validate(options)->field, QStringLiteral("print_width"));
  options.print_width = 100000;
  options.dpi         = 10001;
  EXPECT_EQ(Builder::Validate(options)->message, QStringLiteral("dpi must be in [1, 10000]"));
  options.dpi = 1;
  EXPECT_FALSE(Builder::Validate(options).has_value());

  options.quality = 0;
  EXPECT_EQ(Builder::Validate(options)->field, QStringLiteral("quality"));
  options.quality   = 100;
  options.png_level = 10;
  EXPECT_EQ(Builder::Validate(options)->message, QStringLiteral("png_level must be in [0, 9]"));
}

TEST(ExportRecipeBuilderTest, PanelTextValuesAreReadLikeThePanelFields) {
  Builder builder(nullptr);
  // Trimmed integer text is valid; text that is not a number or not an integer is not.
  EXPECT_TRUE(
      builder.ValidateOptions(QVariantMap{{"resize_mode", "long_edge"}, {"long_edge", " 512 "}})
          .value(QStringLiteral("valid"))
          .toBool());
  EXPECT_FALSE(
      builder.ValidateOptions(QVariantMap{{"resize_mode", "long_edge"}, {"long_edge", "5x"}})
          .value(QStringLiteral("valid"))
          .toBool());
  EXPECT_FALSE(builder.ValidateOptions(QVariantMap{{"resize_mode", "bounds"}, {"width", "12.5"}})
                   .value(QStringLiteral("valid"))
                   .toBool());
  // Print sizes are read in the default locale, as Number.fromLocaleString did.
  const QString print_width = QLocale().toString(210.5);
  EXPECT_TRUE(builder
                  .ValidateOptions(QVariantMap{
                      {"resize_mode", "print"}, {"print_width", print_width}, {"dpi", "300"}})
                  .value(QStringLiteral("valid"))
                  .toBool());
  const QVariantMap rejected =
      builder.ValidateOptions(QVariantMap{{"resize_mode", "print"}, {"print_height", ""}});
  EXPECT_FALSE(rejected.value(QStringLiteral("valid")).toBool());
  EXPECT_EQ(rejected.value(QStringLiteral("field")).toString(), QStringLiteral("print_height"));
}

TEST(ExportRecipeBuilderTest, OutputFolderAppendsEnabledSubfolder) {
  ExportRecipeOptions options = Builder::Defaults();
  options.out_dir             = QStringLiteral("D:/Exports/");
  EXPECT_EQ(Builder::OutputFolder(options), QStringLiteral("D:/Exports/"));
  options.subfolder_enabled = true;
  options.subfolder         = QStringLiteral("  Web  ");
  EXPECT_EQ(Builder::OutputFolder(options), QStringLiteral("D:/Exports/Web"));
  options.out_dir = QStringLiteral("D:\\Exports\\\\");
  EXPECT_EQ(Builder::OutputFolder(options), QStringLiteral("D:\\Exports/Web"));
  options.subfolder = QStringLiteral("   ");
  EXPECT_EQ(Builder::OutputFolder(options), QStringLiteral("D:\\Exports\\\\"));
}

TEST(ExportRecipeBuilderTest, StartWithRejectedOptionDoesNotReachTheHandler) {
  Builder             builder(nullptr);
  ExportRecipeOptions options = Builder::Defaults();
  options.resize_mode         = QStringLiteral("long_edge");
  options.long_edge           = 100;
  const auto error            = builder.Start(options, {});
  ASSERT_TRUE(error.has_value());
  EXPECT_EQ(error->field, QStringLiteral("long_edge"));
}

TEST(ExportRecipeBuilderTest, UltraHdrLongEdgeOutsideUltraHdrLimitIsRejected) {
  ExportRecipeOptions options = Builder::Defaults();
  options.ultra_hdr_long_edge = 8193;
  const auto error            = Builder::Validate(options);
  ASSERT_TRUE(error.has_value());
  EXPECT_EQ(error->message, QStringLiteral("ultra_hdr_long_edge must be in [256, 8192]"));
  options.ultra_hdr_long_edge = 256;
  EXPECT_FALSE(Builder::Validate(options).has_value());

  Builder builder(nullptr);
  EXPECT_FALSE(builder.ValidateOptions(QVariantMap{{"ultra_hdr_long_edge", "4096.5"}})
                   .value(QStringLiteral("valid"))
                   .toBool());
  const QVariantMap map = Builder::ToVariantMap(Builder::FromVariantMap(
      QVariantMap{{"include_gps", false}, {"ultra_hdr_long_edge", " 4096 "}}));
  EXPECT_FALSE(map.value(QStringLiteral("include_gps")).toBool());
  EXPECT_EQ(map.value(QStringLiteral("ultra_hdr_long_edge")).toInt(), 4096);
}

TEST(ExportRecipeBuilderTest, BuiltInPresetsAreValidAndStandardMatchesTheDefaults) {
  const auto presets = Builder::BuiltInPresets();
  ASSERT_EQ(presets.size(), 7);
  QSet<QString> ids;
  for (const auto& preset : presets) {
    SCOPED_TRACE(preset.id.toStdString());
    EXPECT_TRUE(preset.built_in);
    EXPECT_TRUE(preset.id.startsWith(QStringLiteral("builtin:")));
    EXPECT_FALSE(Builder::Validate(preset.options).has_value());
    EXPECT_LE(preset.options.ultra_hdr_long_edge, Builder::kUltraHdrMaxLongEdge);
    ids.insert(preset.id);
  }
  EXPECT_EQ(ids.size(), presets.size());
  EXPECT_EQ(Builder::MatchingPresetId(Builder::Defaults()), QStringLiteral("builtin:standard"));

  // Each built-in preset matches itself and no earlier preset.
  for (const auto& preset : presets) {
    EXPECT_EQ(Builder::MatchingPresetId(preset.options), preset.id);
  }

  const auto web = presets[1];
  EXPECT_EQ(web.id, QStringLiteral("builtin:web"));
  EXPECT_EQ(web.options.format, QStringLiteral("JPEG"));
  EXPECT_EQ(web.options.resize_mode, QStringLiteral("long_edge"));
  EXPECT_EQ(web.options.long_edge, 2048);
  EXPECT_FALSE(web.options.include_gps);
  EXPECT_EQ(web.options.ultra_hdr_long_edge, 2048);

  const auto exr = presets.back();
  EXPECT_EQ(exr.id, QStringLiteral("builtin:exr_archive"));
  EXPECT_EQ(exr.options.format, QStringLiteral("EXR"));
  EXPECT_EQ(exr.options.ultra_hdr_long_edge, Builder::kUltraHdrMaxLongEdge);
}

TEST(ExportRecipeBuilderTest, PresetMatchComparesOnlyTheSelectedFormatAndResizeValues) {
  const ExportRecipeOptions web = Builder::BuiltInPresets()[1].options;

  ExportRecipeOptions changed = web;
  changed.png_level           = 9;  // Not a JPEG value.
  changed.print_width         = 99;  // Not a long edge value.
  changed.out_dir             = QStringLiteral("D:/Elsewhere");
  EXPECT_EQ(Builder::MatchingPresetId(changed), QStringLiteral("builtin:web"));

  changed.quality = 81;
  EXPECT_TRUE(Builder::MatchingPresetId(changed).isEmpty());
  changed.quality     = web.quality;
  changed.include_gps = true;
  EXPECT_TRUE(Builder::MatchingPresetId(changed).isEmpty());
  changed.include_gps         = false;
  changed.ultra_hdr_long_edge = 4096;
  EXPECT_TRUE(Builder::MatchingPresetId(changed).isEmpty());
}

TEST(ExportRecipeBuilderTest, ApplyPresetKeepsTheDestination) {
  ExportRecipeOptions current = Builder::Defaults();
  current.out_dir             = QStringLiteral("D:/Exports");
  current.subfolder_enabled   = true;
  current.subfolder           = QStringLiteral("Client");
  current.quality             = 42;

  Builder           builder(nullptr);
  const QVariantMap applied =
      builder.OptionsWithPreset(Builder::ToVariantMap(current), QStringLiteral("builtin:tiff16"));
  EXPECT_EQ(applied.value(QStringLiteral("format")).toString(), QStringLiteral("TIFF"));
  EXPECT_EQ(applied.value(QStringLiteral("bit_depth")).toInt(), 16);
  EXPECT_EQ(applied.value(QStringLiteral("quality")).toInt(), 95);
  EXPECT_EQ(applied.value(QStringLiteral("out_dir")).toString(), QStringLiteral("D:/Exports"));
  EXPECT_TRUE(applied.value(QStringLiteral("subfolder_enabled")).toBool());
  EXPECT_EQ(applied.value(QStringLiteral("subfolder")).toString(), QStringLiteral("Client"));

  // An unknown preset leaves the options unchanged.
  EXPECT_EQ(builder.OptionsWithPreset(Builder::ToVariantMap(current), QStringLiteral("user:None")),
            Builder::ToVariantMap(current));
}

// Plan section 3.1: each handoff profile is an SDR encoding at 100 nits; `drt` keeps the encoding
// of the DRT of each photo.
TEST(ExportRecipeBuilderTest, OutputColorIdsMapToTheSdrEncodingsOfTheHandoffProfiles) {
  using ColorUtils::ColorSpace;
  using ColorUtils::EOTF;
  EXPECT_EQ(Builder::HandoffOutputColors(),
            (QStringList{QStringLiteral("srgb"), QStringLiteral("display_p3"),
                         QStringLiteral("adobe_rgb"), QStringLiteral("prophoto")}));
  EXPECT_EQ(Builder::OutputColors().front(), QStringLiteral("drt"));
  EXPECT_EQ(Builder::OutputColors().size(), 5);

  const std::pair<QString, std::pair<ColorSpace, EOTF>> expected[] = {
      {QStringLiteral("srgb"), {ColorSpace::REC709, EOTF::SRGB_PIECEWISE}},
      {QStringLiteral("display_p3"), {ColorSpace::P3_D65, EOTF::SRGB_PIECEWISE}},
      {QStringLiteral("adobe_rgb"), {ColorSpace::ADOBE_RGB, EOTF::GAMMA_2_2}},
      {QStringLiteral("prophoto"), {ColorSpace::PROPHOTO, EOTF::GAMMA_1_8}},
  };
  for (const auto& [id, encoding] : expected) {
    SCOPED_TRACE(id.toStdString());
    const auto profile = Builder::OutputColorProfile(id);
    ASSERT_TRUE(profile.has_value());
    EXPECT_EQ(profile->encoding_space, encoding.first);
    EXPECT_EQ(profile->encoding_eotf, encoding.second);
    EXPECT_EQ(profile->peak_luminance, 100.0f);
    EXPECT_FALSE(ColorUtils::IsHdrDisplayEotf(profile->encoding_eotf));
  }
  EXPECT_FALSE(Builder::OutputColorProfile(QStringLiteral("drt")).has_value());
  EXPECT_FALSE(Builder::OutputColorProfile(QStringLiteral("rec2020_pq")).has_value());

  // An export keeps the DRT encoding by default; an unknown id is rejected.
  ExportRecipeOptions options = Builder::Defaults();
  EXPECT_EQ(options.output_color, QStringLiteral("drt"));
  options.output_color = QStringLiteral("rec2020_pq");
  ASSERT_TRUE(Builder::Validate(options).has_value());
  EXPECT_EQ(Builder::Validate(options)->field, QStringLiteral("output_color"));
  options.output_color = QStringLiteral("adobe_rgb");
  EXPECT_FALSE(Builder::Validate(options).has_value());
  EXPECT_EQ(Builder::FromVariantMap(Builder::ToVariantMap(options)).output_color,
            QStringLiteral("adobe_rgb"));
  // A preset with another output color writes other files.
  EXPECT_FALSE(Builder::HasSamePresetOptions(options, Builder::Defaults()));
}

// HP1, HP2, HD8: Display P3, 16 bits, no compression, `~/.alcedo/photoshop`, `{source}-AltRaw`.
TEST(ExportRecipeBuilderTest, HandoffDefaultsAreDisplayP3SixteenBitTiffInTheHomeAlcedoFolder) {
  EXPECT_EQ(Builder::DefaultHandoffFolder(),
            QDir::cleanPath(QDir::homePath() + QStringLiteral("/.alcedo/photoshop")));
  const HandoffOptions defaults = Builder::HandoffDefaults();
  EXPECT_EQ(defaults.output_color, QStringLiteral("display_p3"));
  EXPECT_EQ(defaults.bit_depth, 16);
  EXPECT_EQ(defaults.tiff_compression, QStringLiteral("NONE"));
  EXPECT_EQ(defaults.out_dir, Builder::DefaultHandoffFolder());
  EXPECT_EQ(defaults.file_name_pattern, QStringLiteral("{source}-AltRaw"));
  EXPECT_FALSE(Builder::ValidateHandoff(defaults).has_value());
}

// HP6 and plan section 3.2: the fixed options of a handoff cannot come from the handoff options.
TEST(ExportRecipeBuilderTest, HandoffExportOptionsFixTheFormatSizeProfileAndMetadata) {
  HandoffOptions handoff            = Builder::HandoffDefaults();
  handoff.output_color              = QStringLiteral("prophoto");
  handoff.bit_depth                 = 8;
  handoff.tiff_compression          = QStringLiteral("ZIP");
  handoff.out_dir                   = QStringLiteral("D:/Handoff");
  handoff.file_name_pattern         = QStringLiteral("{source}-PS");

  const ExportRecipeOptions options = Builder::HandoffExportOptions(handoff);
  EXPECT_EQ(options.format, QStringLiteral("TIFF"));
  EXPECT_EQ(options.bit_depth, 8);
  EXPECT_EQ(options.tiff_compression, QStringLiteral("ZIP"));
  EXPECT_EQ(options.resize_mode, QStringLiteral("original"));
  EXPECT_TRUE(options.include_metadata);
  EXPECT_TRUE(options.include_gps);
  EXPECT_TRUE(options.embed_icc_profile);
  EXPECT_FALSE(options.subfolder_enabled);
  EXPECT_EQ(options.out_dir, QStringLiteral("D:/Handoff"));
  EXPECT_EQ(options.file_name_pattern, QStringLiteral("{source}-PS"));
  EXPECT_EQ(options.output_color, QStringLiteral("prophoto"));
  EXPECT_FALSE(Builder::Validate(options).has_value());

  // A blank destination is the default folder.
  handoff.out_dir = QStringLiteral("  ");
  EXPECT_EQ(Builder::HandoffExportOptions(handoff).out_dir, Builder::DefaultHandoffFolder());
}

// HD3, HD4: only the four SDR profiles, 8 or 16 bits, and a valid name.
TEST(ExportRecipeBuilderTest, HandoffRejectsDrtOutputThirtyTwoBitsAndInvalidNames) {
  HandoffOptions options = Builder::HandoffDefaults();
  options.output_color   = QStringLiteral("drt");
  ASSERT_TRUE(Builder::ValidateHandoff(options).has_value());
  EXPECT_EQ(Builder::ValidateHandoff(options)->field, QStringLiteral("output_color"));

  options           = Builder::HandoffDefaults();
  options.bit_depth = 32;
  ASSERT_TRUE(Builder::ValidateHandoff(options).has_value());
  EXPECT_EQ(Builder::ValidateHandoff(options)->field, QStringLiteral("bit_depth"));

  options                  = Builder::HandoffDefaults();
  options.tiff_compression = QStringLiteral("JPEG");
  ASSERT_TRUE(Builder::ValidateHandoff(options).has_value());
  EXPECT_EQ(Builder::ValidateHandoff(options)->field, QStringLiteral("tiff_compression"));

  options                   = Builder::HandoffDefaults();
  options.file_name_pattern = QStringLiteral("{source");
  ASSERT_TRUE(Builder::ValidateHandoff(options).has_value());
  EXPECT_EQ(Builder::ValidateHandoff(options)->field, QStringLiteral("file_name_pattern"));

  // A rejected handoff does not reach the handler.
  Builder    builder(nullptr);
  const auto error = builder.StartHandoff(options, {});
  ASSERT_TRUE(error.has_value());
  EXPECT_EQ(error->field, QStringLiteral("file_name_pattern"));
}

/// QSettings in an INI file of a temporary folder, so the tests do not touch the user settings.
class ExportRecipePresetSettingsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(settings_dir_.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_dir_.path());
    QCoreApplication::setOrganizationName(QStringLiteral("AlcedoTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ExportRecipeBuilderTest"));
    QSettings{}.clear();
  }

  void TearDown() override { QSettings{}.clear(); }

  QTemporaryDir settings_dir_;
};

TEST_F(ExportRecipePresetSettingsTest, UserPresetIsSavedMatchedReplacedAndDeleted) {
  Builder    builder(nullptr);
  QSignalSpy presets_changed(&builder, &Builder::PresetsChanged);

  ExportRecipeOptions client = Builder::Defaults();
  client.quality             = 88;
  client.file_name_pattern   = QStringLiteral("Client-{sequence:000}");
  client.out_dir             = QStringLiteral("D:/NotStored");
  const auto saved           = builder.SaveUserPreset(QStringLiteral("  Client  "), client, {});
  ASSERT_TRUE(std::holds_alternative<QString>(saved));
  EXPECT_EQ(std::get<QString>(saved), QStringLiteral("user:Client"));
  EXPECT_EQ(presets_changed.count(), 1);

  const auto user_presets = Builder::UserPresets();
  ASSERT_EQ(user_presets.size(), 1);
  EXPECT_EQ(user_presets[0].name, QStringLiteral("Client"));
  EXPECT_FALSE(user_presets[0].built_in);
  EXPECT_TRUE(user_presets[0].options.out_dir.isEmpty());
  EXPECT_EQ(Builder::MatchingPresetId(client), QStringLiteral("user:Client"));
  const QVariantList listed = builder.PresetList();
  ASSERT_EQ(listed.size(), 8);
  EXPECT_EQ(listed.back().toMap().value(QStringLiteral("id")).toString(),
            QStringLiteral("user:Client"));
  EXPECT_FALSE(listed.back().toMap().value(QStringLiteral("builtIn")).toBool());

  // Saving under a new name with the old id renames the preset.
  client.quality       = 70;
  const auto renamed   = builder.SaveUserPreset(QStringLiteral("Proofs"), client,
                                                QStringLiteral("user:Client"));
  ASSERT_TRUE(std::holds_alternative<QString>(renamed));
  ASSERT_EQ(Builder::UserPresets().size(), 1);
  EXPECT_EQ(Builder::UserPresets()[0].name, QStringLiteral("Proofs"));
  EXPECT_EQ(Builder::UserPresets()[0].options.quality, 70);

  // Invalid names and options are rejected; built-in presets cannot be deleted.
  const auto empty_name = builder.SaveUserPreset(QStringLiteral("   "), client, {});
  ASSERT_TRUE(std::holds_alternative<ExportRecipeError>(empty_name));
  EXPECT_EQ(std::get<ExportRecipeError>(empty_name).field, QStringLiteral("name"));
  ExportRecipeOptions invalid = client;
  invalid.quality             = 0;
  EXPECT_TRUE(std::holds_alternative<ExportRecipeError>(
      builder.SaveUserPreset(QStringLiteral("Invalid"), invalid, {})));
  EXPECT_FALSE(builder.DeletePreset(QStringLiteral("builtin:web")));

  EXPECT_TRUE(builder.DeletePreset(QStringLiteral("user:proofs")));
  EXPECT_TRUE(Builder::UserPresets().isEmpty());
  EXPECT_FALSE(builder.DeletePreset(QStringLiteral("user:Proofs")));
}

TEST_F(ExportRecipePresetSettingsTest, LastUsedOptionsAreRestoredWithoutTheDestination) {
  EXPECT_TRUE(Builder::HasSamePresetOptions(Builder::LastUsedOptions(), Builder::Defaults()));

  ExportRecipeOptions options = Builder::BuiltInPresets()[2].options;
  options.out_dir             = QStringLiteral("D:/Exports");
  options.subfolder_enabled   = true;
  Builder::SaveLastUsedOptions(options);
  const ExportRecipeOptions restored = Builder::LastUsedOptions();
  EXPECT_TRUE(Builder::HasSamePresetOptions(restored, options));
  EXPECT_TRUE(restored.out_dir.isEmpty());
  EXPECT_FALSE(restored.subfolder_enabled);
  EXPECT_EQ(Builder::MatchingPresetId(restored), QStringLiteral("builtin:social"));

  // Invalid options are not stored, and an invalid stored entry gives the defaults.
  ExportRecipeOptions invalid = options;
  invalid.quality             = 0;
  Builder::SaveLastUsedOptions(invalid);
  EXPECT_EQ(Builder::LastUsedOptions().quality, options.quality);
  QSettings{}.setValue(QStringLiteral("export/lastOptions"),
                       QVariantMap{{QStringLiteral("format"), QStringLiteral("WEBP")}});
  EXPECT_TRUE(Builder::HasSamePresetOptions(Builder::LastUsedOptions(), Builder::Defaults()));
}

// HP7: the handoff options have their own key and keep the destination; the last export options
// stay as they are.
TEST_F(ExportRecipePresetSettingsTest, HandoffOptionsAreStoredApartFromTheLastExportOptions) {
  EXPECT_EQ(Builder::HandoffToVariantMap(Builder::StoredHandoffOptions()),
            Builder::HandoffToVariantMap(Builder::HandoffDefaults()));

  HandoffOptions options    = Builder::HandoffDefaults();
  options.output_color      = QStringLiteral("adobe_rgb");
  options.bit_depth         = 8;
  options.tiff_compression  = QStringLiteral("LZW");
  options.out_dir           = QStringLiteral("D:/Retouch");
  options.file_name_pattern = QStringLiteral("{source}-{sequence:00}");
  Builder::SaveHandoffOptions(options);

  const HandoffOptions restored = Builder::StoredHandoffOptions();
  EXPECT_EQ(Builder::HandoffToVariantMap(restored), Builder::HandoffToVariantMap(options));
  EXPECT_TRUE(QSettings{}.contains(QStringLiteral("export/handoffOptions")));
  EXPECT_FALSE(QSettings{}.contains(QStringLiteral("export/lastOptions")));

  // Invalid options are not stored, and an invalid stored entry gives the defaults.
  HandoffOptions invalid = options;
  invalid.bit_depth      = 32;
  Builder::SaveHandoffOptions(invalid);
  EXPECT_EQ(Builder::StoredHandoffOptions().bit_depth, 8);
  QSettings{}.setValue(QStringLiteral("export/handoffOptions"),
                       QVariantMap{{QStringLiteral("output_color"), QStringLiteral("drt")}});
  EXPECT_EQ(Builder::HandoffToVariantMap(Builder::StoredHandoffOptions()),
            Builder::HandoffToVariantMap(Builder::HandoffDefaults()));
}

}  // namespace
}  // namespace altraw::ui::test
