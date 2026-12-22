# Edit in Photoshop Handoff Plan

Date: 2026-12-20

Status: **implemented**. HO1 complete (2026-12-20). HO2 and HO3 implemented (2026-12-22).
Windows TIFF and ICC checks passed. macOS verification remains.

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
| HD3 | The transfer file is a TIFF, 8 or 16 bits, display-referred (after the DRT), with an SDR encoding and an embedded ICC profile. The user chooses the bit depth. Each photo keeps its committed DRT encoding. |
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
| HP2 | Use the committed DRT encoding of each SDR photo for its pixels and embedded ICC. Default to 16 bits and no TIFF compression. | The monitor transform belongs to the viewer. A batch may contain different color spaces and transfer curves. |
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

The handoff always uses `drt`. ExportService resolves the primaries, transfer curve and peak
luminance from each committed DRT via ExportColorProfileFromDrt. The render and TIFF writer
receive the same encoding. For example, Rec.709 with gamma 2.2 and Rec.709 with the piecewise
sRGB curve need distinct ICC profiles. The viewer applies monitor correction separately.

The handoff ignores a stored output_color from an earlier version and keeps the remaining
settings. Explicit SDR profiles remain available in regular export.

### 3.2 Handoff options

| Option | Values | Default | Stored |
| --- | --- | --- | --- |
| Profile | per-photo DRT | per-photo DRT | fixed |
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
- The Library image context menu is the only entry to the Photoshop page. Keep Album, Image
  and Export visible. Append a temporary Photoshop InspectorTab with the Tabler
  brand-adobe-photoshop SVG and a close icon under one active indicator. Switching pages preserves edits. Closing the active tab restores the last
  permanent page. Closing an inactive tab leaves the current page selected.
- The page reuses the controls of `ExportInspectorPanel` for bit depth, compression,
  destination, and file name. The primary button is **Open in Photoshop**.
- Progress and errors use the export status and the error records.
- Translations: `alcedo_main_en.ts` and `alcedo_main_zh_CN.ts`, edited by hand.

---

## 4. Phases

### HO1: Handoff export in the export layer

- `ExportRecipeOptions` gets `output_color` (`drt` or an explicit SDR export profile); `drt` keeps
  the current behavior. `ExportRecipeBuilder` gets `ValidateHandoff`, `StartHandoff`, and the
  stored handoff options (HP7).
- `ImportExportHandler` gets a handoff run: it leaves `output_color_` unset and sets `refuse_hdr_output_`, the
  fixed options of section 3.2, and the default folder (HP1). It never calls `ExportQueue`.
- The HDR refusal of section 3.4.
- The signal `HandoffExportFinished(QStringList output_paths)` at the end of a handoff run.
- Tests: `tests/ui/export_recipe_builder_test.cpp` (validation, profile mapping, default folder and
  pattern, separate settings key); `tests/app/export_service_test.cpp` (a 16-bit Display P3 handoff
  writes a TIFF whose embedded profile has the P3 primaries; a document with PQ DRT output throws
  `ExportHdrRefusedError` and queues nothing).

##### HO1 completion record (2026-12-20)

**Status:** complete. The handoff export run, the HDR refusal, the stored handoff options, and
`HandoffExportFinished` are in the export layer. No UI and no launcher (HO2, HO3).

**Decisions made during the implementation:**

| Id | Decision | Reason |
| --- | --- | --- |
| HI1 | A handoff run does not change `ExportRunId`, `exportItemStatuses`, or `exportItemErrors`. It publishes only the export status text, the counts, and the error records. | `ExportQueue::ApplyExportState` removes each queue row that has the status `succeeded` in a new run. A handoff of a photo that is in the queue would remove its row (HD6). |
| HI2 | The handoff options are a separate struct, `HandoffOptions` (bit depth, compression, destination, name pattern). `ExportRecipeBuilder::HandoffExportOptions` adds the fixed options of section 3.2. | The fixed options cannot be given a value that is not allowed. |
| HI3 | The default folder comes from `ExportRecipeBuilder::DefaultHandoffFolder`, not from the handler. A blank destination selects it. | The builder owns all option defaults. The plan text of HO1 put it in the handler. |
| HI4 | An HDR source is refused in `BuildExportQueue` without an exception. An HDR DRT output is refused by `ExportService::EnqueueExportTask` with `ExportHdrRefusedError`. The refused names do not go into `first_error_`. | Only the service reads the committed snapshot. The record of section 3.4 lists the names. |
| HI5 | The error category token is `handoff_hdr_refused`, scope function, no retry. The title is "HDR photos cannot be opened in Photoshop" (zh_CN translated). | Section 3.4. |
| HI6 | A handoff while an export or a handoff runs returns the refusal text and changes no export state. | HD7. The refusal path of the export (`SetExportFailureState`) clears the row states of the running export. |
| HI7 | The handoff options are stored when a handoff starts. | HP7. HO3 can also store them when the user changes them. |
| HI8 | `HandoffExportFinished` gives absolute native paths. It is emitted after `ExportFinished`, and only by a run that started. | HO2 gives the paths to the operating system. A run with no queued photo starts nothing (HP4). |
| HI9 | `ExportRecipeOptions::output_color` is also part of the presets, the last export options, and the `export.run` parameters. A stored entry without the key reads as `drt`. | The plan adds the field to the export options. `export.options` returns it in its defaults. |

**Primary success call chain:**

```text
ExportRecipeBuilder::StartHandoff(HandoffOptions, targets)
  -> ValidateHandoff -> HandoffExportOptions (TIFF, original pixels, ICC, metadata + location)
  -> ImportExportHandler::StartHandoffExportForTargets (refuse while exportInFlight)
  -> StartExportRun(kind = Handoff) -> BuildExportQueue (outputColor = drt,
     refuseHdrOutput -> refuse_hdr_output_, free name "<stem> (1).tif")
  -> ExportService::EnqueueExportTask (committed snapshot; DRT HDR check)
  -> RenderQueuedExport (no queue row state) -> ExportService::ExportAll -> CommitExportFile (FAIL)
  -> FinishExport -> ExportFinished -> HandoffExportFinished(output paths)
  -> ExportRecipeBuilder::SaveHandoffOptions (export/handoffOptions)
```

**Primary failure call chains:**

```text
HDR source or HDR DRT output
  -> BuildExportQueue skip / ExportHdrRefusedError catch -> hdr_refused_names_
  -> ReportHandoffHdrRefused (ErrorCategory::HandoffHdrRefused, names in the detail)
  -> other photos run; no photo queued: no run, no HandoffExportFinished, StartHandoff returns
     the status and the names

Export or handoff in flight
  -> StartHandoffExportForTargets returns the refusal text; export state unchanged
  -> StartHandoff returns {field: export, message}
```

**What was proven (executed tests):**

| Criterion | Test | Target | Result |
| --- | --- | --- | --- |
| Regular export profiles map to SDR encodings; `drt` default; unknown id rejected | `ExplicitExportProfilesMapToSdrEncodings` | `ExportRecipeBuilderTest` | PASS |
| HP1, HP2, HD8 defaults | `HandoffDefaultsKeepPhotoDrtAndUseSixteenBitTiff` | `ExportRecipeBuilderTest` | PASS |
| HP6 fixed options; blank folder is the default | `HandoffExportOptionsFixTheFormatSizeProfileAndMetadata` | `ExportRecipeBuilderTest` | PASS |
| HD3, HD4 validation; a rejected handoff does not reach the handler | `HandoffRejectsInvalidBitDepthCompressionAndNames` | `ExportRecipeBuilderTest` | PASS |
| HP7 separate key with the destination | `HandoffOptionsAreStoredApartFromTheLastExportOptions` | `ExportRecipeBuilderTest` | PASS |
| 16-bit TIFF with the Display P3 profile | `HandoffRecipeWritesSixteenBitTiffWithTheDisplayP3Profile` | `ExportServiceTest` | PASS |
| ST 2084 and HLG DRT output: `ExportHdrRefusedError`, nothing queued, no file | `HandoffRecipeRefusesDocumentsWithHdrDrtOutputAndQueuesNothing` | `ExportServiceTest` | PASS |
| `<source>-AltRaw.tif`, then `<source>-AltRaw (1).tif`; first file unchanged; Export Queue, run id, row states, last export options unchanged (Done when 3 and 5) | `HandoffWritesSourceNamedTiffsAndLeavesTheExportQueue` | `PhotoshopHandoffExportTest` | PASS |
| PQ photo refused by name, SDR photo written; HDR photo alone starts nothing (HP4, HD5) | `HdrOutputPhotoIsRefusedByNameAndTheOtherPhotoIsWritten` | `PhotoshopHandoffExportTest` | PASS |
| HD7 refusal leaves the export state | `HandoffIsRefusedWhileAnExportRuns` | `PhotoshopHandoffExportTest` | PASS |
| New category token round trip | `ErrorRecordTest` (all) | `ErrorRecordTest` | PASS |

Commands (Windows, `build/debug`, RTX 3080 Laptop GPU, Vulkan):
`cmd /c scripts\msvc_env.cmd --build build\debug --target ExportRecipeBuilderTest ErrorRecordTest ExportServiceTest PhotoshopHandoffExportTest ExportQueueTest ErrorRecordServiceTest AutomationExportE2ETest --parallel 4`, then
`ctest --test-dir build\debug -R "^(ExportRecipeBuilderTest|ErrorRecordTest|ExportServiceTest|PhotoshopHandoffExportTest|ExportQueueTest|ErrorRecordServiceTest|AutomationExportE2ETest)\." -j 1`.
Suite totals: ExportRecipeBuilderTest 17/17, ErrorRecordTest 16/16, ExportServiceTest 10/10
(3 disabled, unchanged), PhotoshopHandoffExportTest 3/3, ExportQueueTest 9/9,
ErrorRecordServiceTest 7/7, AutomationExportE2ETest 3/3.

**Checklist / exit condition:** all HO1 items done.

**LOC note:** `import_export.cpp` has 1578 lines (1458 before HO1). The export run (`StartExportRun`,
`BuildExportQueue`, `RenderQueuedExport`, `FinishExport`) is a split candidate, recorded in the
#1642 backlog. `export_recipe_builder.cpp` has 816 lines.

**Remaining gaps:** the source-HDR refusal (`ExifDisplayMetaData::is_hdr_`) has no automated test:
no CI fixture has an HDR source. It uses the same name list and record as the DRT refusal, which
`HdrOutputPhotoIsRefusedByNameAndTheOtherPhotoIsWritten` covers. The macOS run of these tests and
the Photoshop open are HO2 work.

### HO2: Photoshop locator and launcher

- `PhotoshopLocator` and `PhotoshopLauncher` of section 3.5, with the registry read on Windows and
  the LaunchServices read on macOS.
- A QML-facing `PhotoshopHandoff` object (`available`, `applicationName`, `chooseApplication()`)
  that listens to `HandoffExportFinished` and calls the launcher.
- Tests: the ordering of versions, the skip of missing executables, and the default choice, on
  parsed entries. The registry and LaunchServices reads are checked by hand on Windows and macOS.

##### HO2 completion record (2026-12-22)

**Status:** Implemented. Windows registry detection, export and launch passed. No macOS run.

**Success:** PhotoshopHandoff.prepare reads the installed applications and the saved choice.
PhotoshopHandoff.start calls ExportRecipeBuilder::StartHandoff. Only an accepted run connects
to HandoffExportFinished for one delivery. PhotoshopLauncher gives the successful absolute
paths to QProcess on Windows or NSWorkspace on macOS.

**Failure:** A missing choice opens the application picker. Cancel starts no export.
An empty result starts no application. A system error reports HandoffLaunchFailed with the
application path and error text. The written files stay on disk.

**Evidence:** PhotoshopLocatorTest passed 2/2. PhotoshopHandoffExportTest passed 4/4,
including removal of the executable after selection. The manual test
DISABLED_InstalledPhotoshopReceivesTheRenderedTiff passed separately on Windows with
ALTRAW_PHOTOSHOP_TEST_FOLDER set to a dedicated output directory. Photoshop 2025 received
the 4600 x 3064 TIFF through Camera Raw 17.0. TIFF tag 34675 matched all 480 bytes of
upstream_displayp3_compat_v4.icc (description sP3C). Camera Raw showed ProPhoto RGB as
its workflow output. The user accepts the embedded profile as the color check (section 5).

### HO3: Handoff UI

- The menu action, the hidden inspector page, and the translations of section 3.6.
- No automated test (pure UI). Manual check on Windows and macOS against section 5.

##### HO3 completion record (2026-12-22)

**Status:** Implemented. The Library image menu calls ResolveTargets once. The hidden
inspector page shows the source file name or selection count and the application name. Close restores the
previous page. The primary action starts the HO2 path. The depth and compression switches and
progress bar use the export controls. Edit the name directly in one text field. The .tif
suffix stays fixed. An unchanged source pattern still applies to each selected photo. The folder picker leaves the normal export
destination alone.

**Failure:** An active export disables the action. An invalid pattern disables the start button.
The page shows the refusal or the export status and error details, including HDR names.
A mixed selection sends only the successful paths.

**Verification:** Rendered the panel with sample data in Chinese and English, including a
300 px inspector. Compiled both translation files. Did not drive the full Library menu in
the desktop app. The C++ tests exercised the handoff, collision handling, HDR refusal,
queue isolation and settings. Windows Debug build passed. CTest ran 67 tests, 66 passed.
The only failure was the existing LUT and preset service destruction order (#1172).
The manual launch ran separately. Three other disabled export tests did not run.

Commands for both phases:

```text
cmd /c scripts\msvc_env.cmd --build build/debug --target PhotoshopLocatorTest ErrorRecordTest ErrorRecordServiceTest ExportRecipeBuilderTest ApplicationModuleHostLifecycleTest PhotoshopHandoffExportTest ExportServiceTest ExportQueueTest alcedo_main --parallel 4
ctest --test-dir build/debug -R '^(PhotoshopLocatorTest|PhotoshopHandoffExportTest|ErrorRecordTest|ErrorRecordServiceTest|ExportRecipeBuilderTest|ApplicationModuleHostLifecycleTest|ExportQueueTest|ExportServiceTest)\.' -j 1 --output-on-failure
PhotoshopHandoffExportTest.exe --gtest_also_run_disabled_tests --gtest_filter=PhotoshopHandoffExportTest.DISABLED_InstalledPhotoshopReceivesTheRenderedTiff
```

**Inspector revision (2026-12-22).** Use SVG actions with tooltips and UI type for paths
and file names. Keep the primary Open in Photoshop label. The Windows Debug app built.
An isolated QML check with sample data verified initial hiding and return from all three
tabs through the close action. The HTML mock also checked the context menu entry.
The read-only color profile row above bit depth uses the editor catalog labels for the
committed DRT encoding space and transfer curve. For multiple photos the header gives the
count. A scrollable list replaces the single value in place. Each row pairs one source file
name with its own encoding in selection order, including identical settings and skipped HDR
photos. The shared InspectorList shows up to four rows at a time with file names at
left and DRT values at right. Muted text alone identifies an HDR row.
Isolated QML checks verified that the temporary tab retains edits across page switches,
that closing it in the background keeps the current page, and that changing projects
removes it. English and Chinese previews used a 300 px panel.

**Size:** Each new source file is under 300 lines. The existing module host and Library shell
only connect the new object and page. The panel owns the form and the launcher owns OS calls.

---

## 5. Done when

- **Edit in Photoshop...** on a RAW photo writes `~/.alcedo/photoshop/<source>-AltRaw.tif`
  (16 bits, per-photo DRT) and sends it to Photoshop on Windows and macOS. Check the embedded
  TIFF ICC profile against the committed DRT encoding. Photoshop can open the TIFF in Camera Raw.
  The Camera Raw workflow output does not determine the embedded profile. Direct entry into
  the Photoshop document window is optional (user decision, 2026-12-22).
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

- HO1: complete 2026-12-20. The record is under HO1 in section 4.

---

## 9. Terms and parameters

| Term | Meaning |
| --- | --- |
| Handoff | An export run that writes transfer files and then opens them in Photoshop. |
| Transfer file | The TIFF that a handoff writes. |
| HDR photo | A photo with an HDR source, or whose committed DRT has ST 2084 or HLG output (HP3). |
| Handoff page | The hidden inspector page that the Library image context menu opens. |

| Parameter | Value |
| --- | --- |
| Default destination | `~/.alcedo/photoshop` |
| Default file name pattern | `{source}-AltRaw` |
| Profile | Per-photo DRT |
| Default bit depth | 16 |
| Handoff settings key | `export/handoffOptions` |
| Application settings key | `photoshop/application` |
| macOS bundle id | `com.adobe.Photoshop` |
