# Edit in Photoshop Handoff Plan

Date: 2026-12-20

Status: **planned**. No phase has started.

Parent: [Roadmap](../../README.md).

Tracking issue: [#1642](https://github.com/zidage/AltRaw/issues/1642). It is a backlog issue. A
phase gets its own issue when its work starts.

Source audit revision: `86be65a91` on `main`.

Unless a path starts with `altraw/` or `docs/`, it is relative to `altraw/src/`.
Test paths are relative to `altraw/`.

Section 9 defines the terms and parameters that this plan uses.

---

## 1. Decision record

### 1.1 User goal

A user who finishes a photo in AltRaw wants to continue the work in Photoshop (retouch, compositing,
layers). The user right-clicks the photo, chooses **Edit in Photoshop...**, and Photoshop opens a
file that looks like the AltRaw render.

### 1.2 Approved decisions

The user approved these decisions on 2026-12-20.

| Id | Decision |
| --- | --- |
| HD1 | The handoff is a mode of the export. It uses the export service and the export code; it does not get its own render path. |
| HD2 | The command is in the image context menu. The handoff options appear on a hidden page in the export card area of the inspector, the same pattern as the Masks page of the adjustment stack. The panel layout is decided during implementation. |
| HD3 | The transfer file is a TIFF, 8 or 16 bits, display-referred (after the DRT), with an SDR encoding and an embedded ICC profile. The user chooses the bit depth and the profile. |
| HD4 | No linear, PQ, HLG, 32-bit float, or EXR transfer file. Photoshop handles these inconsistently (section 2.3). Users who need such files use the normal export. |
| HD5 | An HDR photo is not handed off. The handoff shows an error that names the photo. |
| HD6 | The handoff does not read or change the Export Queue. |
| HD7 | The handoff is refused while an export runs. |
| HD8 | The default file name pattern is `{source}-AltRaw`. |
| HD9 | The default destination is a folder under the home folder, at the same place as the default LUT library. The user can change it. |
| HD10 | After the export, AltRaw opens the files in the Photoshop that is installed on the computer. |

### 1.3 Decisions made in this plan

| Id | Decision | Reason |
| --- | --- | --- |
| HP1 | The default destination is `~/.alcedo/photoshop`. The folder is created on the first handoff. | The default LUT library is `~/.alcedo/luts` (`DefaultLutLibraryRoot`, `app/lut_library_service.cpp`). HD9. |
| HP2 | The four profiles of section 3.1 are the only output colors of a handoff. The default is Display P3, 16 bits, no TIFF compression. | Each one is an SDR profile that Photoshop reads from an embedded ICC profile. Display P3 holds the gamut of most DRT renders, and Photoshop opens it without a conversion prompt when the color policy is "Preserve Embedded Profiles". |
| HP3 | A photo is an HDR photo for the handoff when its source is HDR (`ExifDisplayMetaData::is_hdr_`, the flag that makes the export write an UltraHDR JPEG) or when the DRT of its committed snapshot has ST 2084 or HLG output. | The first condition is known when the queue is built; the second is known only from the committed snapshot. Each one would give an HDR render. |
| HP4 | In a handoff of several photos, the HDR photos are refused and the other photos export and open. A handoff with no exported file does not start Photoshop. | One HDR photo in a selection must not block the others. HD5: the error names each refused photo. |
| HP5 | A taken file name gets the free-name rule of the export: `<stem> (1).tif`, `<stem> (2).tif`, ... (`ImportExportHandler::BuildExportQueue`). The commit keeps `ExportCollisionPolicy::FAIL`. | One rule for the export and the handoff. A file that the user edited in Photoshop is never replaced. |
| HP6 | The handoff always embeds the ICC profile and writes the standard metadata with the location. Resize is always "original pixels". | The file is a working file for the same user. Photoshop needs the profile to show the colors of AltRaw. |
| HP7 | The handoff options are stored under their own settings key, `export/handoffOptions`. | HD6: the handoff must not change the last export options (`export/lastOptions`). |
| HP8 | The menu item is shown for the Library origin of the image menu only. | The handoff page is in the Library inspector. The editor filmstrip menu has no inspector. |
| HP9 | Windows: the locator reads `HKLM\SOFTWARE\Adobe\Photoshop\<version>\ApplicationPath`, with `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\Photoshop.exe` as fallback. macOS: LaunchServices with the bundle id `com.adobe.Photoshop`. Linux: no menu item. | Section 2.2. Both Windows keys are present on the development computer (Photoshop 2025, checked 2026-12-20). Photoshop has no Linux version. |
| HP10 | The launch gives the absolute paths to the operating system; it uses no Photoshop scripting. | Section 2.1. Scripting is needed only for features outside this plan (Smart Object, no profile prompt). |
| HP11 | When the locator finds no Photoshop, the menu item opens a file dialog to select the application. The selection is stored. | Photoshop can be installed in a place that no key records (portable or older installs). |

---

## 2. Research

### 2.1 How applications open a file in Photoshop

Adobe has no public interface for an "Edit in Photoshop" command of another application.

- Lightroom Classic uses a private channel. For a RAW file it gives the file and its settings to
  the Camera Raw plug-in in Photoshop, which renders it. Camera Raw and Lightroom Classic must
  have matching versions; else Lightroom offers "Render using Lightroom".
- Other applications render a file and give its path to Photoshop through the operating system.
  - Windows: `Photoshop.exe "<absolute path>" ...`. A running Photoshop receives the file. Users
    report that a relative path fails with a disk error, and that a file opened this way takes
    about 2 s longer than a file opened from the menu.
  - macOS: `NSWorkspace openURLs:withApplicationAtURL:configuration:completionHandler:`, the same
    as `open -a`. The running instance receives the file through an Apple Event.
- The scripting interfaces can do more: COM `Photoshop.Application` on Windows (`Open(path)`),
  AppleScript on macOS, and ExtendScript through both. Adobe documents them in the Photoshop
  Scripting Guide and the JavaScript reference; there is no current COM reference. UXP plug-ins
  run inside Photoshop and cannot be called by another process.

### 2.2 Where Photoshop is installed

On the development computer (Windows 11, Photoshop 2025), 2026-12-20:

| Key | Value |
| --- | --- |
| `HKLM\SOFTWARE\Adobe\Photoshop\190.0` | `ApplicationPath` = `D:\Adobe\Adobe Photoshop 2025\` (the folder) |
| `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\Photoshop.exe` | default value = `D:\Adobe\Adobe Photoshop 2025\Photoshop.exe` |

The subkey name is the internal version: `190.0` is Photoshop 2025. Several installed versions
give several subkeys. The `App Paths` key holds one path, of the last installed version.

On macOS each version has the bundle id `com.adobe.Photoshop`.
`URLsForApplicationsWithBundleIdentifier:` (macOS 12 and later) lists them.

### 2.3 Photoshop and linear or HDR files

These reports are the reason for HD4. They come from user forums, not from Adobe.

- OpenEXR has no ICC profile, only a `chromaticities` attribute. Photoshop reportedly ignores the
  attribute and treats the file as linear sRGB.
- In 32-bit mode Photoshop treats the pixels as linear and drops the curve of an assigned ICC
  profile.
- An April 2026 report states that Photoshop 27.5 changed the colors of OpenEXR files.

Photoshop handles a 16-bit document as 0 to 32768 internally, one bit less than the TIFF.
For a display-referred file this is below visible steps.

---

## 3. Design

### 3.1 Output colors

| Profile id | Name | Encoding space | EOTF |
| --- | --- | --- | --- |
| `srgb` | sRGB | `ColorSpace::REC709` | `EOTF::SRGB_PIECEWISE` |
| `display_p3` | Display P3 | `ColorSpace::P3_D65` | `EOTF::SRGB_PIECEWISE` |
| `adobe_rgb` | Adobe RGB (1998) | `ColorSpace::ADOBE_RGB` | `EOTF::GAMMA_2_2` |
| `prophoto` | ProPhoto RGB | `ColorSpace::PROPHOTO` | `EOTF::GAMMA_1_8` |

The peak luminance is 100 nits for each one. `ExportRecipe::output_color_` carries the pair. When
it is set, `ExportService` renders the DRT to this encoding and `ExportIccProfileResolver` builds
the profile of the same pair; no new color code is needed.

### 3.2 Handoff options

| Option | Values | Default | Stored |
| --- | --- | --- | --- |
| Profile | the four ids of section 3.1 | `display_p3` | yes |
| Bit depth | 8, 16 | 16 | yes |
| TIFF compression | NONE, LZW, ZIP | NONE | yes |
| Destination folder | any writable folder | `~/.alcedo/photoshop` | yes |
| File name pattern | an export pattern | `{source}-AltRaw` | yes |
| Format | TIFF | TIFF | fixed |
| Resize | original pixels | original pixels | fixed |
| ICC profile | embedded | embedded | fixed |
| Metadata | standard, with location | standard, with location | fixed |

### 3.3 Flow

1. The user chooses **Edit in Photoshop...** in the Library image menu.
2. The command resolves its targets with the rule of the other commands of the menu (#1135): the
   clicked photo, or the selection when the clicked photo is part of it.
3. The inspector shows the handoff page with the stored handoff options.
4. The user presses the primary button. `ExportRecipeBuilder` validates the handoff options and
   starts a handoff run of `ImportExportHandler`.
5. `BuildExportQueue` refuses each photo with an HDR source; `ExportService::EnqueueExportTask`
   refuses each photo whose committed DRT has HDR output (HP3). The other photos render as in
   any export.
6. When the run ends, the handler emits the output paths of the successful tasks.
7. When the list is not empty, the launcher opens the files in the chosen Photoshop.

### 3.4 HDR refusal

- `ExportRecipe` gets `bool refuse_hdr_output_ = false`. A handoff sets it.
- `ExportService::EnqueueExportTask`: when the flag is set, the service reads the DRT output color of
  the committed snapshot (`ExportColorProfileFromDrt`) before it applies `output_color_`. ST 2084
  or HLG: it throws `ExportHdrRefusedError` (a `std::runtime_error`) and queues nothing.
- `BuildExportQueue`: in a handoff run, a photo with an HDR source throws the same error before
  the enqueue. The catch of the queue builder adds the photo name to
  `ExportQueueBuildResult::hdr_refused_names_` and counts it as skipped.
- The handler reports one error record of the new category `ErrorCategory::HandoffHdrRefused` for
  the run, whose detail lists the refused photo names. The status text says how many photos were
  refused.

### 3.5 Locator and launcher

`PhotoshopLocator` (`app/photoshop_locator.hpp`) returns a list of `PhotoshopInstallation`:
`{version_key, display_name, executable_path}`.

- Windows: each subkey of `HKLM\SOFTWARE\Adobe\Photoshop` with an `ApplicationPath` value whose
  folder holds `Photoshop.exe`; then the `App Paths` entry when its path is not in the list yet.
  The list is ordered by the numeric version key, newest first.
- macOS: the URLs of `URLsForApplicationsWithBundleIdentifier:@"com.adobe.Photoshop"`, ordered by
  `CFBundleShortVersionString`, newest first.
- An entry whose executable does not exist is skipped.

The settings key `photoshop/application` stores the user's choice: a version key, or the path of an
application selected by hand (HP11). With no stored choice, the newest installation is used.

`PhotoshopLauncher::Open(installation, paths)`:

- Windows: `QProcess::startDetached(executable, paths)`; each path is absolute and native.
- macOS: `NSWorkspace openURLs:withApplicationAtURL:configuration:completionHandler:`.
- A failure reports an error record of the new category `ErrorCategory::HandoffLaunchFailed` with
  the application path and the system error.

### 3.6 UI

- `ImageContextMenu` gets the action `edit-in-photoshop`, label **Edit in Photoshop...**, after
  the export entries. It is shown for the Library origin on Windows and macOS. It is disabled while
  `exportInFlight` is true.
- `InspectorPanel` gets a fourth `StackLayout` page, `PhotoshopHandoffPanel`, with no tab. The
  command sets the page, and **Close** returns to the page that was shown before.
- The page reuses the controls of `ExportInspectorPanel` for the profile, bit depth, compression,
  destination, and file name. The primary button is **Open in Photoshop**.
- Progress and errors use the export status and the error records.
- Translations: `alcedo_main_en.ts` and `alcedo_main_zh_CN.ts`, edited by hand.

---

## 4. Phases

### HO1: Handoff export in the export layer

- `ExportRecipeOptions` gets `output_color` (`drt` or a profile id of section 3.1); `drt` keeps
  the current behavior. `ExportRecipeBuilder` gets `ValidateHandoff`, `StartHandoff`, and the
  stored handoff options (HP7).
- `ImportExportHandler` gets a handoff run: it sets `output_color_`, `refuse_hdr_output_`, the
  fixed options of section 3.2, and the default folder (HP1). It never calls `ExportQueue`.
- The HDR refusal of section 3.4.
- The signal `HandoffExportFinished(QStringList output_paths)` at the end of a handoff run.
- Tests: `tests/ui/export_recipe_builder_test.cpp` (validation, profile mapping, default folder and
  pattern, separate settings key); `tests/app/export_service_test.cpp` (a 16-bit Display P3 handoff
  writes a TIFF whose embedded profile has the P3 primaries; a document with PQ DRT output throws
  `ExportHdrRefusedError` and queues nothing).

### HO2: Photoshop locator and launcher

- `PhotoshopLocator` and `PhotoshopLauncher` of section 3.5, with the registry read on Windows and
  the LaunchServices read on macOS.
- A QML-facing `PhotoshopHandoff` object (`available`, `applicationName`, `chooseApplication()`)
  that listens to `HandoffExportFinished` and calls the launcher.
- Tests: the ordering of versions, the skip of missing executables, and the default choice, on
  parsed entries. The registry and LaunchServices reads are checked by hand on Windows and macOS.

### HO3: Handoff UI

- The menu action, the hidden inspector page, and the translations of section 3.6.
- No automated test (pure UI). Manual check on Windows and macOS against section 5.

---

## 5. Done when

- **Edit in Photoshop...** on a RAW photo writes `~/.alcedo/photoshop/<source>-AltRaw.tif`
  (16 bits, Display P3) and opens it in Photoshop on Windows and on macOS. Photoshop reports the
  embedded profile as Display P3.
- The command on an HDR photo writes no file, does not start Photoshop, and the error names the
  photo. In a selection of SDR and HDR photos, the SDR photos open and the error names the HDR
  photos.
- A second handoff of the same photo writes `<source>-AltRaw (1).tif`; the first file is unchanged.
- A destination folder chosen on the page is used by the next handoff.
- The Export Queue entries and the last export options are unchanged after a handoff.

---

## 6. Out of scope

- Linear, PQ, HLG, 32-bit float, EXR, and PSD transfer files (HD4).
- Photoshop scripting: open as a Smart Object, control of the profile prompt.
- Import of the edited file into the library, and a watch of the file for changes.
- The command in the editor filmstrip menu (HP8).

---

## 7. Risks

| Risk | Effect | Handling |
| --- | --- | --- |
| A second Photoshop process starts instead of the running one (forum reports on Windows). | The file opens in a new window or the start is slow. | Manual check in HO2 with Photoshop running and not running. |
| The Photoshop color policy is "Ask When Opening". | Photoshop shows a profile prompt. | Accepted; the prompt is a Photoshop setting. |
| The `App Paths` entry points to an uninstalled version. | Start fails. | Entries whose executable does not exist are skipped (section 3.5). |

---

## 8. Phase records

No phase has a record yet.

---

## 9. Terms and parameters

| Term | Meaning |
| --- | --- |
| Handoff | An export run that writes transfer files and then opens them in Photoshop. |
| Transfer file | The TIFF that a handoff writes. |
| HDR photo | A photo with an HDR source, or whose committed DRT has ST 2084 or HLG output (HP3). |
| Handoff page | The inspector page with no tab that holds the handoff options. |

| Parameter | Value |
| --- | --- |
| Default destination | `~/.alcedo/photoshop` |
| Default file name pattern | `{source}-AltRaw` |
| Default profile | `display_p3` |
| Default bit depth | 16 |
| Handoff settings key | `export/handoffOptions` |
| Application settings key | `photoshop/application` |
| macOS bundle id | `com.adobe.Photoshop` |
