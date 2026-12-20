# Mounted File Operations Plan

Date: 2026-12-19

Status: **in work**. FO1, FO2, FO3, and FO4 have their completion records (2026-12-19), and FO5
has its record (2026-12-20). The manual checks of FO3, FO4, and FO5 by the user are open. FO6, the
service part of the folder move, and FO7, the drag of a folder, have their completion records
(2026-12-20); their tests ran on macOS and on Windows. The manual check of FO7 by the user is
open.

Parent: [Roadmap](../../README.md).

Direct prerequisite: the [Mounted Folder Plan](mounted_folder_plan.md), phases MF1 to MF8, which
are merged. This plan replaces its decisions D1 and P7 for two operations: the delete and the move
of a photo file. It replaces its decision D6 for one operation: the move of a folder inside its
mount (FD8). Its other decisions stay.

Tracking issue: [#1620](https://github.com/zidage/AltRaw/issues/1620). It is a backlog: its
Backlog section has one entry for each phase, FO1 to FO7, with the steps of the phase. A phase
gets its own issue when its work starts.

Source audit revision: `c12393a5b` on `main` for FO1 to FO5. For FO6 and FO7: `ae694c97f` on
`feat/mounted-photo-move`, the branch of FO5.

Unless a path starts with `altraw/` or `docs/`, it is relative to `altraw/src/`.
Test paths are relative to `altraw/`.

Section 14 defines the terms and parameters that this plan uses. The terms of the Mounted Folder
Plan, section 14, apply too.

---

## 1. Decision record

### 1.1 User goal

A user who works in a mounted folder wants to delete a photo and to move a photo to another
folder of the mount without a change to the file manager. The file on the disk must follow the
command, because a mounted folder shows the disk.

The disk stays the only source of the structure. AltRaw gives the command to the operating
system. When the command has ended, AltRaw reads the disk and makes the library equal to it, in
the one direction of the scan.

### 1.2 Approved decisions

The user approved these decisions on 2026-12-19.

| Id | Decision |
| --- | --- |
| FD1 | AltRaw can delete and move the file of a mounted photo. This replaces D1 of the Mounted Folder Plan for these two operations. |
| FD2 | The disk is the only source of truth. The operation gives a command to the operating system. Each library change of the operation comes from a read of the disk after the command has ended. The return value of a command changes no library data. |
| FD3 | A mounted photo whose file the user deleted leaves the project with its edit history and its Versions. This is the result of the library delete of an ordinary photo. |
| FD4 | The operation applies to the file of the photo only. A file with the same base name (a sidecar of another application, the JPEG of a RAW and JPEG pair) stays. AltRaw has no rule for such files. |
| FD5 | The delete moves the file to the trash of the operating system. The dialog has the check box **Delete permanently**. Only a checked box deletes a file permanently. Many users have no trash on a drive, so the permanent delete must be available. |
| FD6 | The confirmation dialog states the loss in strong words. |
| FD7 | The user moves a photo with a drag from the Library grid to a folder. The Library gets a photo drag. A menu command with a folder dialog in place of the drag is rejected. |
| FD8 | The user moves a folder of a mounted folder to another folder of the same mount (request of 2026-12-20). The directory moves on the disk with each entry that it holds. This replaces D6 of the Mounted Folder Plan for the move of a folder. |

### 1.3 Decisions made in this plan

| Id | Decision | Reason |
| --- | --- | --- |
| FP1 | The scope is the photo file: delete, and move to a folder of the same mount. | The comparison of a scan pairs a lost record with a new path inside one mount. A file that moves to another mount is missing in the first mount and new in the second, and the photo loses its edits. |
| FP2 | The read of the disk after the command is the comparison of the scan (`BuildMountScanChangeList`), with the records and the paths of the operation as its input. An ordinary scan of the mount follows. | One comparison function gives one rule set. The operation gets its result at once and does not wait for a listing of the whole directory. The ordinary scan applies the folder rules. |
| FP3 | The operation stores no record of its intent. | When AltRaw stops between the command and the read, the next scan finds each file where it is. A deleted file shows as a missing photo with its edits, and **Remove Missing Photos** removes it. No stored state can disagree with the disk. |
| FP4 | Before the command, the file at the recorded path must have the byte size and the modification time of its source record, and the root directory must be on the recorded volume. A file that fails the check stays, and the scan reads it. | The library must not command a change of a file that it did not see. A root path on another volume can hold other files (#1021). |
| FP5 | A move never replaces a file. When the destination directory has an entry with the name, the file stays where it is. AltRaw does not rename a file. | `rename()` replaces the destination silently on each tested file system (section 4.2). A replaced file cannot be restored. |
| FP6 | On a volume that refuses the exclusive rename with `ENOTSUP` or `EINVAL`, the move reads the destination name first and then calls the plain rename. | exFAT on macOS answers `ENOTSUP` for a free name (section 4.2). The exclusive rename still refuses an existing name on that volume, so the first call catches the usual conflict. The time between the read and the rename is the remaining risk. |
| FP7 | The trash command is `QFile::moveToTrash`. | It calls the trash of each platform and deletes no file permanently (section 4.3). |
| FP8 | With the box clear, a file that the trash cannot take stays on the disk and in the library. The result message names the check box. | FD5: only a checked box deletes permanently. |
| FP9 | The check box is clear each time the dialog opens. No preference stores it. | A stored permanent delete would run without the user reading the warning. |
| FP10 | A delete of a missing mounted photo removes the photo from the project and calls no file command. | The file is gone already. The photo has the state that the delete of a present photo produces after its read of the disk. |
| FP11 | The automation command `library.delete` deletes the file of a mounted photo only with the new parameter `mounted_files: "trash"`. It has no permanent delete. The new command `library.mount.move` moves photos. | An agent script that exists today must not start to delete files. An agent cannot read the warning of FD6. |
| FP12 | `ReadOnlyFileMapping` opens the file with `FILE_SHARE_DELETE` on Windows. | Without the flag, a metadata read of AltRaw blocks its own delete or move of that file. |
| FP13 | In a mounted folder and at the library root, the menu item of a mounted photo is **Delete from Disk...**. In an ordinary collection, **Remove from Album** stays and removes the link only. | The label shows the effect before the dialog opens. |
| FP14 | A press on a photo tile starts the photo drag. The rubber band starts from the space between tiles, or from any point with a selection modifier. | One press cannot start both. File managers and photo applications use this rule. Today a press on a tile starts the rubber band; the modifier keeps a band that starts on a tile. |
| FP15 | The photo drag is a drag inside the window (`Drag.Internal`) with the key `application/x-altraw-photos`. It carries no file URL. | A system drag with file URLs lets another application answer with a move and delete the files. The drop areas for local files (`text/uri-list`) do not take the photo drag. |
| FP16 | A drop of photos on an ordinary collection links them, for ordinary and mounted photos. | A drag that works only for mounted folders would have no meaning on the other rows. The link is the existing **Add to** operation. |
| FP17 | A drop that moves files asks no confirmation. | Section 2.2: no file is replaced, the move stays in the mount, and a drag back restores the state. |
| FP18 | The user moves a folder with a drag of its row in the Collections panel to another row of the same mount. No menu command and no folder dialog do the move. | FD7 decided this for the photo. The Collections panel has the row drag for ordinary collections already. |
| FP19 | A folder move is one exclusive rename of the directory. AltRaw gives no command for an entry below the directory. | One call of the file system moves the directory with all its entries, or it moves nothing. No state with a part of the files in each directory can occur. The files that are no photos move with their directory; this is the move of the directory and no handling of companion files (FD4). |
| FP20 | A folder move never merges two directories, and it gives the directory no new name. When the destination directory has an entry with the name, or the destination folder of the library has a child folder with the name, the folder stays. | FP5. A merge needs a command for each file and can end with a part of the files moved. A folder that holds only missing photos has no directory on the disk; a directory that takes its path would mix the photos of two folders. |
| FP21 | The moved folder keeps its folder element, its child folders, and its photos. The missing photos of the folder move with it: their recorded path gets the new directory. | The selected folder and the expanded rows stay valid. The rules of the scan (remove the old folder, add a new folder) would give a new element id and would leave the missing photos in a folder with no directory. |
| FP22 | The library changes when the command answered that it moved the directory and the read of the disk shows no entry at the old path and a directory at the new path. Then the apply step writes the new directory into the recorded path of each mounted file of the folder. It reads no file and no listing; the source records stay. The ordinary scan that follows compares each file at its new path. | The comparison of FP2 pairs a lost record with a new path by the fingerprint, which is a read of each file of the folder. The exclusive rename proves that the destination name was free before the command, so each entry below the new path came with the directory. The answer of the command alone still changes nothing (section 1.4): the read is required too. |
| FP23 | The check of FP4 for each file does not run before a folder move. The checks are: the root directory is on the recorded volume, the path of the folder is a directory and no link, and the directory of the destination folder exists. | The rename changes no file. A file that another application changed or added moves with the directory, and the scan reads it at its new path. |
| FP24 | A folder move is refused while a task locks a photo of the folder (the lock that the delete reads). | On Windows, an open handle of a file below the directory makes the rename fail (section 4.4). On macOS and Linux, the rename would succeed and change the path of a file that a task reads. One rule on each platform. |
| FP25 | The automation command `library.mount.move_folder` moves a folder. `library.folder.move` still refuses a mounted folder. | FP11: an agent script that exists today must not start to change the directories of the user. |

### 1.4 Rejected options that must not return

- A library change from the return value of a file command. The read of the disk is the only input.
- A stored list of pending file operations, or an undo list of file operations in the project.
- A permanent delete as the silent result of a failed move to the trash.
- A move that replaces a file, or that gives the file a new name to avoid a conflict.
- A copy and a delete of the source as a move between volumes.
- A delete or a move of companion files.
- `std::filesystem::rename` and `QFile::rename` for the move. Both can replace the destination.
- A menu command with a folder dialog as the way to move a photo (FD7).
- A system drag of photos with file URLs (FP15).
- A folder move that merges into a directory of the same name, or that moves the files one at a
  time (FP19, FP20).
- A remove and a new creation of the folder element for a folder move of the application (FP21).
- A fingerprint read of each file of a moved folder in the operation (FP22).

---

## 2. Product design specification

### 2.1 Delete a mounted photo

The image menu of the Library has one delete item. Its label and its effect come from the
clicked photo and the selected folder. The menu reads the clicked photo only (#1135).

| Selected folder | Clicked photo | Label | Effect on the clicked photo |
| --- | --- | --- | --- |
| Library root or All Photos | Ordinary | **Delete** | Leaves the project. The file stays. Unchanged. |
| Library root or All Photos | Mounted | **Delete from Disk...** | The file is deleted. The photo leaves the project. |
| Mounted folder | Mounted | **Delete from Disk...** | The file is deleted. The photo leaves the project. |
| Ordinary collection | Ordinary or mounted | **Remove from Album** | The link is removed. Unchanged. |

The command applies to the selection when the selection holds the clicked photo. Each photo
takes its own rule: an ordinary photo of the selection leaves the project and keeps its file, and
a mounted photo is deleted with its file. A missing mounted photo leaves the project (FP10). A
photo that a task locks is skipped, as today.

The dialog for a delete with one mounted photo or more:

```text
+--------------------------------------------------------------+
|  Delete Files from Disk                                      |
|                                                              |
|  Delete 12 photos and their files?                           |
|                                                              |
|  The files move to the Trash. The edit history and the       |
|  Versions of the photos are removed.                         |
|                                                              |
|  [ ] Delete permanently                                      |
|                                                              |
|                                  [ Cancel ]  [ Delete Files ]|
+--------------------------------------------------------------+
```

With the box checked:

```text
+--------------------------------------------------------------+
|  Delete Files from Disk                                      |
|                                                              |
|  Delete 12 photos and their files?                           |
|                                                              |
|  The files are deleted from the disk permanently. They       |
|  cannot be restored. The edit history and the Versions of    |
|  the photos are removed.                                     |
|                                                              |
|  [x] Delete permanently                                      |
|                                                              |
|                           [ Cancel ]  [ Delete Permanently ] |
+--------------------------------------------------------------+
```

- The title is **Delete Files from Disk**.
- The first line gives the count of mounted photos: `Delete this photo and its file?` or
  `Delete %1 photos and their files?`.
- The second paragraph names the trash of the platform: `Recycle Bin` on Windows, `Trash` on
  macOS and Linux.
- With the box checked, the second paragraph has `colDanger` as its text color, and the confirm
  button has the label **Delete Permanently**. The confirm button has the danger fill in both
  states.
- When the selection also holds ordinary photos, one line follows the second paragraph:
  `%1 other photos leave the project. Their files stay on the disk.`
- When the selection also holds missing mounted photos, they count in the first line. They have no
  file.
- The box is clear when the dialog opens (FP9). **Cancel** has the focus when the dialog opens.
  The Return key does not confirm.
- A delete with no mounted photo opens the dialog of today with no change.

Result messages, in the snackbar of the Library:

| Result | Message |
| --- | --- |
| Each file is gone | No message. The photos leave the grid. |
| Files stay after the trash command | `%1 files could not be moved to the Trash. Select "Delete permanently" to delete them.` |
| Files stay after the permanent delete | `%1 files could not be deleted. Another application uses them, or the folder is read-only.` |
| Files changed on the disk (FP4) | `%1 files changed on the disk. The folder is read again. Try the delete again.` |
| The mount is offline | `The folder is offline. No file was deleted.` |

A message gives the name of the trash of the platform. Several results give one message for each
result, in the order of the table.

### 2.2 Photo drag in the Library

The user drags photos from the Library grid and drops them on a folder. The Library has no photo
drag today. This plan adds it for each photo, ordinary and mounted (FD7).

**Start of a drag**

| Press | Pointer moves more than 8 px | Result |
| --- | --- | --- |
| On a photo tile, no selection modifier | yes | A photo drag starts |
| On a star, on the stack control of a tile | yes or no | As today: no drag |
| On the space between tiles, or outside the tiles | yes | The rubber band, as today |
| Anywhere, with a selection modifier (`library.extendSelection`, `library.toggleSelection`) | yes | The rubber band that adds to the selection, as today |

- The dragged photos are the selection when the selection holds the pressed photo. If not, the
  pressed photo becomes the selection and is the one dragged photo. This is the target rule of
  the image menu (`LibraryMutationOperations::ResolveTargets`).
- A drag does not start while an agent has control, or while the interaction policy refuses a
  change of the library.
- The drag image follows the pointer: the thumbnail of the pressed photo, 96 px on its long side.
  When the count of the dragged photos is more than 1, a text line below the photo gives the
  count. (FO4 changed the badge of the first plan to a text line: `DESIGN.md` prohibits a badge
  that the user did not request.)
- The Escape key and a release outside a drop target end the drag with no change.
- The drag is inside the AltRaw window. A drag to another application is not part of this plan.

**Drop targets**

The targets are the rows of the Collections panel and the folder tiles above the photos of a
folder view (`LibraryFolderSection`).

| Target | Condition | Result of the drop | Cursor |
| --- | --- | --- | --- |
| Ordinary collection | always | The dragged photos get a link to the collection. This is **Add to**. | Link |
| Mounted folder or mount root | The pressed photo is a present photo of the same mount, the folder is not the folder of the pressed photo, and the mount is online | The files of the dragged photos move to the directory of the folder (section 2.3) | Move |
| Mounted folder or mount root | Another condition | none | Not allowed |
| **All Photos**, **Library**, a section header, a volume row | always | none | Not allowed |

- The target under the pointer that takes the drop shows the drop highlight of the file drop.
- A collapsed row under the pointer for the spring delay (700 ms) expands.
- The tree scrolls while the pointer is in the top or the bottom 24 px of the list, as for the
  file drop.
- The target rule reads the pressed photo only. Each other dragged photo takes its own result: a
  photo that is not a present photo of the mount of the destination stays, and the result message
  gives the count.
- A drop that moves files has no confirmation dialog. A move replaces no file (FP5), stays inside
  the mount, and a drag back restores the first state.

### 2.3 Move a mounted photo

A drop on a mounted folder (section 2.2) and the automation command `library.mount.move` move
photos.

- The command applies to the dragged photos that are present photos of the mount of the
  destination.
- The file keeps its name. The photo keeps its element, its edit history, its Versions, its
  marks, and its links to ordinary collections. Its mounted folder becomes the destination.
- The destinations are the folders that the last scan stored. A directory with no supported image
  file has no folder and is no destination. The creation of a directory is not part of this plan.

Result messages, in the snackbar of the Library:

| Result | Message |
| --- | --- |
| Each file moved | `Moved %1 photos.` |
| A name is taken in the destination (FP5) | `%1 files stay: the folder has a file with the same name.` |
| Files changed on the disk (FP4) | `%1 files changed on the disk. The folder is read again. Try the move again.` |
| The destination is on another volume | `%1 files stay: the folder is on another volume.` |
| Another failure | `%1 files could not be moved. Another application uses them, or the folder is read-only.` |
| Photos of another mount, missing photos, ordinary photos | `%1 photos are not in this mounted folder and stay.` |

### 2.3a Move a folder of a mounted folder

A drag of a mounted row of the Collections panel and the automation command
`library.mount.move_folder` move a folder (FD8, FP18).

```text
Disk
  Trip 2026                 <- mount root: a destination, no source
    Day 1                   <- press and drag this row ...
    Day 2
      Selects               <- ... release on this row: Trip 2026/Day 2/Selects/Day 1
  Archive                   <- another mount: not a destination
Library
  Portfolio                 <- ordinary collection: not a destination
```

- **Source.** A mounted row that is not the root row of its mount. The mount is not offline. The
  press and the drag start distance are those of the collection drag today.
- **Destination.** The root row or a mounted row of the same mount. It is not the parent of the
  source, not the source, and not a row below the source.
- **Feedback.** The row drag of ordinary collections today gives it: the drag label with the name
  of the folder and the highlight of the destination row. A row that is no destination gets no
  highlight, and a release on it changes nothing. Escape cancels the drag.
- **No confirmation** (FP17): no entry is replaced, the folder stays in its mount, and a drag back
  restores the state.
- **Result in the tree.** The row of the moved folder is below the destination row, with its child
  rows and its photo counts. The destination row is expanded, and the moved row is shown. When
  the shown folder is the moved folder or a folder below it, it stays the shown folder.
- **Result for the photos.** Each photo of the folder keeps its element, its edit history, its
  Versions, its marks, and its links to ordinary collections. A missing photo of the folder stays
  missing, in the moved folder (FP21).
- **Rows that exist.** A directory with no supported image file at any depth has no row (Mounted
  Folder Plan, section 2.4). It is no source and no destination. It still moves as an entry of a
  moved directory.
- **Keyboard and accessibility.** The move has no key command, as the move of an ordinary
  collection has none today. `library.mount.move_folder` is the way to move a folder with no
  pointer.

The rows give no explanatory text. A refused start of the drag (agent control, an import that
runs, an offline mount) shows no drag label.

Result messages, in the snackbar of the Library. `%1` is the name of the folder:

| Result | Message |
| --- | --- |
| The folder moved | `Moved the folder "%1".` |
| The name is taken in the destination (FP20) | `The folder "%1" stays: the destination has a folder with the same name.` |
| The directory is not at its path, or the path is a link | `The folder "%1" changed on the disk. The mounted folder is read again. Try the move again.` |
| The destination is on another volume | `The folder "%1" stays: the destination is on another volume.` |
| A task locks a photo of the folder (FP24) | `The folder "%1" stays: a task uses a photo in it.` |
| Another failure | `The folder "%1" could not be moved. An application uses a file in it, or the folder is read-only.` |

Data rules of the folder move:

- **Identity.** The element id of the folder, of each child folder, and of each photo stays
  (FP21). The image ids stay.
- **Name.** The directory keeps its name in its spelling on the disk. The folder element keeps
  its name.
- **Recorded paths.** The new `Image.image_path` of a file is the path of the destination
  directory, the name of the moved directory, and the path elements of the file below the moved
  directory in their stored spelling. The source record of a file does not change.
- **Order of one operation.** Checks (FP23, FP20), command, read of the two paths, apply (FP22).
  The apply step writes the tree first and `Image.image_path` second, the order of the scan.
- **No new stored field.** The project file version stays.

Asynchronous behavior: the folder move runs on the worker of
`MountScanCoordinator::RunMountOperation`, after the running scan, as the photo move does
(section 2.5). It has no cancel: it is one call of the file system. The UI backend requests an
ordinary scan of the mount after it.

### 2.4 Data rules

- **Identity.** The element id and the image id of a moved photo stay. A deleted photo is
  removed as **Remove Missing Photos** removes a missing photo: the element, its links, its
  source record, its Image row, its pipelines, and its edit history.
- **Writers.** The comparison result is the only input of the library change. For a mounted file,
  `Image.image_path`, the home link, the element name, and the source record have the writers of
  the Mounted Folder Plan (P2): the apply step of the scan, and Locate. This plan adds the apply
  step of the operation, which runs the code of the scan.
- **No new stored field.** The project file version stays. No table and no column is added
  (FP3).
- **Order of one operation.** Check (FP4), command, read of the disk, comparison, apply. A file
  takes each step in this order. The operation does not apply a change for a file whose read
  failed.
- **File names.** The move keeps the name of the file on the disk, in its stored spelling. The
  comparison uses names in Unicode NFC, as the listing does.

### 2.5 Asynchronous behavior

- The delete of mounted photos runs in the delete worker of `ImageController`, in the
  `ImageDelete` background task of the whole delete. The worker starts when no scan worker writes
  the project (`MountScanHold::WhenReady`, #1016), as today.
- The move runs on the worker of `MountScanCoordinator::RunMountOperation`, as Locate and Remove
  Missing Photos do.
- `MountService` runs one mutating operation at a time (`operation_mutex_`). A file operation and
  a scan of any mount do not run together.
- The UI thread gives the command and takes the result in a callback. It does not wait.
- An operation has no cancel. The trash command of 200 files took 40 ms on APFS and about 4 s on
  exFAT (section 4.2). A project close waits for the worker, as it waits for a scan (#1014).
- After the operation, the UI backend requests an ordinary scan of each mount of the operation
  (`MountScanCoordinator::RequestScan` with `MountScanTrigger::kDirectoryChange`). That scan
  applies the folder rules: a mounted folder whose directory holds no supported image file is
  removed. The scan shows a task only when it changes the library (P12).
- This plan adds no version, token, or stale-result check. The existing mutex and the existing
  hold give the order.

---

## 3. Scope

### 3.1 Included work by module

| Module | Responsibility |
| --- | --- |
| Source file utilities (`utils/file`) | The three file commands: exclusive move in one volume, move to the trash, permanent delete. The directory command: exclusive move of a directory in one volume (FO6). |
| Image metadata (`image/metadata`) | The share mode of `ReadOnlyFileMapping` on Windows. |
| Mount service (`app`) | `DeleteFiles` and `MoveFiles`: check, command, read, comparison, apply. `MoveFolder`: checks, command, read, apply (FO6). |
| Mount tree (`app/mount_tree`) | The move of one mounted folder element to another folder of its mount (FO6). |
| Album backend (`ui/alcedo_main/album_backend`) | The mounted part of the delete job; the move command; the folder move command (FO7); the scan request after an operation. |
| QML (`ui/alcedo_main/qml`) | The delete dialog with the check box, the menu labels, the photo drag of the grid, the photo drop targets, the result messages. The drag of a mounted row of the Collections panel (FO7). |
| Automation | `library.delete` parameter `mounted_files`; command `library.mount.move`; command `library.mount.move_folder` (FO7). |
| Documents | `docs/mounted_folders.md`; the alcedo-skills command reference. |

### 3.2 Explicit exclusions

- Create, rename, or delete of a directory. The Mounted Folder Plan decision D6 stays for these
  operations. The move of a folder inside its mount is in the scope (FD8).
- A move of the root directory of a mount. **Locate** and **Unmount** own the root directory.
- A merge of two directories (FP20).
- A drag of a folder tile of the Library grid. The row of the Collections panel is the drag
  source of a folder.
- A move to another mount, to another volume, or out of the mounted directory (FP1). The rule
  applies to a photo and to a folder.
- The copy of a dropped file into a mounted directory (Mounted Folder Plan, P10).
- Companion files (FD4).
- A delete of the file of an ordinary photo. The library delete of an ordinary photo keeps the
  file, as today.
- A restore command for a file in the trash. The user restores it with the file manager, and the
  scan imports it as a new photo (FD3).
- A photo drag to another application, and a photo drag from the editor filmstrip (FP15).
- A new order of the photos of a collection by a drag inside the grid.

### 3.3 Related plans

| Plan | Relation |
| --- | --- |
| [Mounted Folder Plan](mounted_folder_plan.md) | Extends. Replaces D1 and P7 for delete and move. Replaces D6 for the move of a folder inside its mount. Uses the comparison, the apply step, the hold, and the mount operation worker. |
| [Storage Query Boundary Plan](storage_query_boundary_plan.md) | Depends on. This plan adds no SQL statement. |
| [CLI and MCP Automation Plan](../automation/cli_mcp_automation_plan.md) | Extends with one parameter and two commands. |

---

## 4. Current source audit

### 4.1 Source

| Area | Current owner and path | Current behavior | Required change |
| --- | --- | --- | --- |
| Mount service | `MountService`, `include/app/mount_service.hpp`, `app/mount_service.cpp` | Never writes to the directory. One `operation_mutex_`. `RemoveMissingPhotos` removes each missing photo of a mount through `SleeveServiceImpl::DeleteMissingMountedFiles(mount_id, file_ids)`, the `MountEditDataRemoval` callable, and `ImagePoolService::RemoveBatch`. | `DeleteFiles`, `MoveFiles`. |
| Apply step | `MountScanRun::ApplyFirstBatch`, `app/mount_service.cpp` | A private member of the scan. Writes the tree (`ApplyMountTreeChanges`), then `Image.image_path` (`WriteImageLocations`), then the source records (`UpsertSourceFiles`). | A function that the scan and the operations call. |
| Comparison | `BuildMountScanChangeList`, `include/app/mount_scan_change_list.hpp` | Takes `MountScanRecords` and a `MountDirectoryListing`. Reads the fingerprint of a new path only when a lost record has its byte size. | None. |
| One file read | `ReadMountDirectoryFile`, `include/utils/file/mount_directory_listing.hpp` | Gives the listing entry of one path, or nothing. | None. |
| Volume check | `MountService::ListRootOnRecordedVolume` | Compares the volume identity of the root with the record before a listing (#1021). | The operations call the identity check. |
| File commands | none | First-party code has no move or trash of a user file. `QFile::moveToTrash` is used once, for update backups (`ui/alcedo_main/main.cpp`). | New utilities. |
| File mapping | `ReadOnlyFileMapping`, `image/metadata/read_only_file_mapping.hpp` | `CreateFileW` with `FILE_SHARE_READ` only. | Add `FILE_SHARE_DELETE` (FP12). |
| Fingerprint read | `utils/file/source_file_fingerprint.cpp` | Opens with read, write, and delete sharing. | None. |
| Library delete | `ImageController::StartDeleteBatch`, `MakeDeleteJob`, `FinishDeleteBatch`, `ui/alcedo_main/album_backend/image_controller.cpp` | Registers an `ImageDelete` task, takes a `MountScanHold`, runs a worker. `AlbumBrowseService::DeleteFilesInFolderByElementIds` skips mounted photos at the root (`DeleteFilesEverywhereKeepingMounted`, `kept_mounted_element_ids_`) and refuses in a mounted folder (`kMountedFolderStructureIsReadOnly`). | The mounted part of the job. |
| Delete scope | `LibraryMutationOperations::DeleteScope`, `ui/alcedo_main/album_backend/library_mutation_operations.cpp` | `project` at folder id 0, else `album`. | `disk` in a mounted folder. |
| Delete menu | `AppDialogs.qml`, `clickedPhotoStaysMounted()` | Disables the item for a mounted photo at the root and in a mounted folder. | Labels and rules of section 2.1. |
| Delete dialog | `DeleteConfirmDialog.qml` | Fixed title `Confirm Deletion`, fixed label `Delete`, no check box. Used for photos, collections, and Remove Missing Photos. | Title, label, and check box properties. |
| Result to QML | `ImageActionsController.qml`, `handleDeleteFinished` | Shows a snackbar only when `success` is false. | The messages of section 2.1. |
| Photo drag | none | The Library grid has no photo drag. Photos reach a collection through **Add to** (`ImageContextMenu.qml`, `CollectionTree.ordinaryRows`), which calls `ImageController::AddImagesToFolder`. | The drag of section 2.2. |
| Grid input | `ThumbnailGridView.qml`, the `MouseArea` `overlay` (`thumbnailGridView_inputOverlay`) | One overlay takes each press for the classic and the justified layout. A left press that moves more than 8 px starts the rubber band at any point (`beginRubberBandDrag`). `cardIndexAt` gives the tile under a point. | The start rule of section 2.2. |
| Row drops | `CollectionsPanel.qml`: `fileDropArea` (keys `text/uri-list`), `canTakeFileDrop`, `updateFileDropTarget`, `autoScroll`; the collection row drag (`canDropOn`, `finishDrag`) | A local file drop imports into the row. A row drag moves a collection. Both refuse a mounted row through `structureEditable`. | A drop area for the photo drag. |
| Folder tiles | `LibraryFolderSection.qml` in `ThumbnailGridView.qml` | The child folders of the shown folder, above the photos; a click opens the folder. | The tiles take the photo drop. |
| Mount commands | `FolderController::Start*`, `ui/alcedo_main/album_backend/folder_controller_mount.cpp` | Each command checks `MountCommandRefusal`, runs through `RunMountOperation`, and reports through `ReportMountCommand`. | `StartMoveMountedPhotos`. |
| Automation | `library_commands.cpp` (`library.delete`), `mount_commands.cpp` | `library.delete` answers `skipped_ids` for mounted photos. | `mounted_files`; `library.mount.move`. |
| Tests | `MountServiceTest`, `AlbumBrowseServiceMountTest`, `AlbumBackendImageDeleteTest`, `FolderControllerMountTest`, `AutomationLibraryCommandsTest`, `SourceFileUtilsTest` | `AlbumBackendImageDeleteTest` has no mounted case. No test checks `skipped_ids` for a mounted photo. | New tests in each phase. |

The audit did not verify whether `QFile::moveToTrash` needs a COM apartment on the calling
thread on Windows. FO1 measured it: the caller initializes nothing (section 4.3).

### 4.2 Measured file system behavior on macOS

Source: a probe on macOS 27.0.1, on disk images of each file system, 2026-12-19. The probe is not
in the repository.

| Operation | APFS, HFS+, FAT32 | exFAT |
| --- | --- | --- |
| `rename()` to an existing name | Replaces the file, no error | Replaces the file, no error |
| `renamex_np(RENAME_EXCL)` to an existing name | `EEXIST`, both files stay | `EEXIST`, both files stay |
| `renamex_np(RENAME_EXCL)` to a name that differs in case only | `EEXIST` (not on case-sensitive APFS, where it is another name) | `EEXIST` |
| `renamex_np(RENAME_EXCL)` to a free name | Moves; inode and modification time stay | `ENOTSUP` |
| `rename()` or `renamex_np()` to another volume | `EXDEV` | `EXDEV` |
| `NSFileManager trashItemAtURL` | Moves to `.Trashes/<uid>` of the volume (`~/.Trash` on the boot volume); inode and modification time stay; a taken name gets a time suffix | The same |
| Trash of a file with the `uchg` flag | Error 513 | Error 513 |
| Trash on a read-only volume | Error 3328 | not measured |
| Trash of a file that a process has mapped | Succeeds | Succeeds |
| Trash of 200 files | 35 ms to 40 ms (APFS, HFS+); 4.2 s (FAT32) | 3.9 s |

A file that returns from the trash to its path has its inode, byte size, and modification time.

### 4.3 Measured platform commands on Windows and Linux

Source: FO1, 2026-12-19, with Qt 6.9.3. Windows: Windows Server 2022 (10.0.20348), MSVC 2022, on
the system drive and on virtual disks. Linux: Ubuntu 24.04.5, kernel 7.0.0, on loop volumes. The
probe and its workflow are not in the repository. The FO1 completion record has the run.

Exclusive move:

| Operation | Windows, `MoveFileExW` with no flag (NTFS, FAT32, exFAT, SMB share) | Linux, `renameat2` with `RENAME_NOREPLACE` |
| --- | --- | --- |
| To an existing name | `ERROR_ALREADY_EXISTS` (183), both files stay | `EEXIST` on ext4, tmpfs, vfat, exfat, and ntfs-3g |
| To a name that differs in case only | `ERROR_ALREADY_EXISTS` (183) | `EEXIST` on vfat and exfat. ext4 and tmpfs compare names with case: it is another name, and the file moves |
| To a free name | Moves | Moves on ext4, tmpfs, vfat, and exfat. `EINVAL` on ntfs-3g (FUSE): the read and `rename()` steps of FP6 run, and the file moves |
| To another volume | `ERROR_NOT_SAME_DEVICE` (17), the file stays | `EXDEV` |
| The file has an open handle without `FILE_SHARE_DELETE` (also a `std::ifstream`) | `ERROR_SHARING_VIOLATION` (32) | not applicable |
| The file has an open handle with `FILE_SHARE_DELETE`, or a mapped view whose handle has it | Moves | not applicable |
| `rename()` to an existing name | not used | Replaces the file, no error, on each file system |

The kernel drivers of FAT32 and exFAT on Linux have `RENAME_NOREPLACE`. The plan expected
`EINVAL` there; only the FUSE driver of NTFS gave it.

Trash (`QFile::moveToTrash`):

| Case | Windows (`IFileOperation` with the recycle flag) | Linux (XDG trash) |
| --- | --- | --- |
| Volume with a trash | NTFS, FAT32, and exFAT fixed disks: the item moves to `$Recycle.Bin` of the volume as `$R<id>` with a record `$I<id>`. 7 ms to 19 ms for one file | The home volume: `~/.local/share/Trash/files`, with a record in `info`. Another volume (ext4, vfat, exfat, ntfs-3g, tmpfs): `.Trash-<uid>/files` at its top directory. Under 2 ms |
| Volume with no trash | A network share by its UNC path, the same share as a mapped drive, a `subst` drive, and a removable FAT32 volume (ImDisk, drive type 2): the call reports a failure with the text `Unspecified error`, and the file stays. No case deleted a file | No case found. Qt creates `.Trash-<uid>` when the user can write the top directory |
| The user disabled the Recycle Bin of the volume (volume property "Don't move files to the Recycle Bin", registry value `NukeOnDelete` = 1) | Measured in FO2 on Windows 11 (10.0.22635), NTFS fixed disks: the call reports a failure with the text `Unspecified error`, and the file stays. The command does not delete the file, as Explorer does on such a volume | not applicable |
| The file has an open handle without `FILE_SHARE_DELETE` | Failure `0x80270027`, the file stays | not applicable |
| The file has a mapped view, each handle with `FILE_SHARE_DELETE` | Failure `0x80270028`, the file stays. The exclusive move of that file succeeds | not applicable |
| Calling thread | A `std::thread` with no COM call of the caller: success. The same result on a thread that the caller made a single-threaded or a multithreaded apartment. The command initializes nothing | A `std::thread`: success |

No call needed a `QCoreApplication`.

`QFile::rename` is not used: on Unix its last step is a plain `rename()`.

### 4.4 Source and measurements for the folder move (FO6, FO7)

Source at `ae694c97f`:

| Area | Current owner and path | Current behavior | Required change |
| --- | --- | --- | --- |
| File commands | `utils/file/source_file_commands.cpp` | Each command refuses a directory, a symbolic link, and an NTFS junction | A command for a directory: `MoveSourceDirectoryExclusive` |
| Command port | `MountFileCommands`, `app/mount_file_operation.hpp` | Three functions for files | A fourth member for the directory command |
| Folders of a mount | `BuildMountScanChangeList`, step 6 (`app/mount_scan_change_list.cpp`) | A directory with a listed file at any depth has a folder. A folder with no listed file, no missing photo, and no unverified record is removed. The folder of a moved directory is removed, and a new folder with a new element id is added | none. The operation moves the folder element before the scan runs |
| Directory moved outside AltRaw | The same comparison | Each file is a lost record and a new path. The comparison reads the fingerprint of each file with the byte size of a lost record | none |
| Tree writes of a mount | `ApplyMountTreeChanges`, `app/mount_tree.cpp` | Add folders, place files, remove folders. No operation moves a folder | `MoveMountFolder` in the same file |
| Move of a collection | `FileSystem::MoveFolder` (`sleeve/sleeve_filesystem.cpp`); `SleeveServiceImpl::MoveFolder` | The file system function moves a folder element with its subtree and refuses a move into the own subtree. The service function refuses a mounted folder and a mounted parent (`kMountedFolderStructureIsReadOnly`) | The service check stays. `MoveMountFolder` calls the file system function |
| Recorded paths | `WriteMountImageLocations`, `app/mount_change_apply.cpp` | Writes `Image.image_path` and the file name of a list of images in one pool sync | Called by the apply step of the folder move |
| Row drag | `ui/alcedo_main/qml/CollectionsPanel.qml`: the press handler, `canDropOn`, `finishDrag` | The drag starts only for a row with `structureEditable`. `canDropOn` refuses a mounted source and a mounted destination. `finishDrag` calls `FolderController::MoveFolder` and gets a boolean | A mounted row that is no mount root starts the drag. `canDropOn` gets the rule of section 2.3a. `finishDrag` calls the new command for a mounted source |
| Row fields | `FolderController::AddMountFields` | `mountId`, `mountRoot`, `mountOffline`, `structureEditable` | none |
| Locks | `InteractionPolicyController::DeleteImageRefusal(elementId)` | One answer for one element id, on the UI thread | none. The command reads it for each photo of the folder |
| Photos of one folder | `MountStore::ReadFileLocationsOfMount` | The location of each file of a mount. No function gives the files below one folder | `MountService::ReadFileIdsBelowFolder` |
| Automation | `library.folder.move` (`folder_commands.cpp`) | Answers `mounted_folder_structure_is_read_only` for a mounted folder | none. `library.mount.move_folder` is a new command in `mount_commands.cpp` |

Measured on Windows 11 (10.0.22635), NTFS fixed disks, with `MoveFileExW` and no flag, on
2026-12-20. The directory `A` held one file and one child directory with one file.

| Case | Result |
| --- | --- |
| Move to a free name in another directory of the volume | Moved |
| The destination is an empty directory, a directory with a file, or a file | Error 183 (`ERROR_ALREADY_EXISTS`). Each entry stays |
| The destination is inside the source | Error 5 (`ERROR_ACCESS_DENIED`) |
| The parent of the destination is absent | Error 3 (`ERROR_PATH_NOT_FOUND`) |
| The destination is on another volume | Error 17 (`ERROR_NOT_SAME_DEVICE`) |
| A file below the directory has an open handle with read, write, and delete sharing | Error 5. The directory stays. The same result for a file in the child directory, and for a file with a mapped view |
| A child directory has an open handle with read, write, and delete sharing | Error 5 |
| The moved directory itself, the root directory, or the parent of the destination has an open directory handle with read, write, and delete sharing | Moved |
| The moved directory has an open handle without delete sharing, or it is the current directory of a process | Error 32 (`ERROR_SHARING_VIOLATION`) |
| The source is an NTFS junction | The call moves the junction. The directory that it names stays |

Consequences:

- An open file below the directory blocks the move on Windows with each share mode. FP12 does not
  help here. The thumbnail read, the decode, and the fingerprint read of AltRaw are such handles
  while they run.
- Error 5 does not tell an open file from a directory that the user cannot write. One message
  covers both.
- The command must refuse a junction and a symbolic link before the call, as the file commands
  do.

Measured in FO6 step 1 on 2026-12-20, with the same directory `A`. macOS 27.0.1 (26A434),
`renamex_np` with `RENAME_EXCL`, on the APFS system volume and on disk images with APFS, HFS+,
exFAT, and FAT32. Ubuntu 24.04.5 (kernel 7.0.0-1020-azure, a GitHub runner), `renameat2` with
`RENAME_NOREPLACE`, on the ext4 runner disk, tmpfs, and loop volumes with ext4, FAT32 (vfat),
exFAT, and NTFS (the FUSE driver ntfs-3g).

| Case | macOS: APFS, HFS+, FAT32 | macOS: exFAT | Linux: ext4, tmpfs, FAT32, exFAT | Linux: NTFS (FUSE) |
| --- | --- | --- | --- | --- |
| Move to a free name in another directory of the volume | Moved | `ENOTSUP` (45). The directory stays | Moved | `EINVAL` (22). The directory stays |
| The destination is an empty directory, a directory with a file, or a file | `EEXIST` (17). Each entry stays | `EEXIST` | `EEXIST` | `EEXIST` |
| The destination has a name that differs in case only | `EEXIST` | `EEXIST` | Moved on ext4 and tmpfs (the names are two entries). `EEXIST` on FAT32 and exFAT | `EINVAL` |
| The destination is inside the source | `EINVAL` (22) | `EINVAL` | `EINVAL` | `EINVAL` |
| The parent of the destination is absent | `ENOENT` (2) | `ENOENT` | `ENOENT` | `ENOENT` |
| The destination is on another volume | `EXDEV` (18) | `EXDEV` | `EXDEV` | `EXDEV` |
| A file below the directory is open for read and write | Moved | `ENOTSUP`, as for each free name | Moved | `EINVAL`, as for each free name |
| The source is a symbolic link to a directory | The call moves the link. The directory that it names stays | `ENOTSUP` | The call moves the link on ext4 and tmpfs. FAT32 and exFAT hold no link | `EINVAL` |

The plain `rename()`, which the command calls only on a volume that refuses the exclusive call
and only after `lstat` found no entry at the destination (FP6). The results are equal on each
measured volume of macOS and Linux:

| Case | Result |
| --- | --- |
| The destination is an empty directory | `rename()` replaces it with no error. The source directory has the name |
| The destination is a directory with a file | `ENOTEMPTY` (66 on macOS, 39 on Linux). Each entry stays |
| The destination is a file | `ENOTDIR` (20). Each entry stays |

Consequences:

- No measured platform and no measured file system merges two directories or replaces an entry
  through the exclusive call. The stop condition of FO6 step 1 did not apply.
- An open file below the directory blocks the move on Windows only. FP24 keeps one rule for
  each platform.
- exFAT on macOS and NTFS through FUSE on Linux take the steps of FP6. There, an empty directory
  that another process creates between the `lstat` and the `rename()` is replaced. A directory
  with an entry and a file are not replaced.
- The platform call moves a symbolic link on macOS and Linux, as it moves a junction on Windows.
  `MoveSourceDirectoryExclusive` refuses a link before the call.

Not measured: a network share on Windows. No share was available (the Windows computer did not
run a part of FO6).

---

## 5. Target architecture

### 5.1 Owners

| Owner | Input | Output | Can change | Can only read |
| --- | --- | --- | --- | --- |
| Source file commands (proposed, `utils/file`) | Paths | The result of one command | The user file that the caller names | nothing |
| `MountService` | Element ids, a destination folder, the disposal | Removed or moved photos, a failure for each other photo | Files of the mounted directory through the commands; the tree, `Image.image_path`, and the source records through the apply step | The directory, through `ReadMountDirectoryFile` |
| `ImageController` | The delete request | The delete result | The `ImageDelete` task | mount list |
| `FolderController` | The move request | The move result | Folder rows and counts after the operation | mount list |
| `MountScanCoordinator` | Scan request after an operation | An ordinary scan | Its queue | none |

`MountService` takes the commands through a small port, so a test can make a command fail or
leave the file in place. The port has three functions and no state. FO6 added the fourth
function, the directory command.

### 5.2 New value types

| Type | Purpose | Fields |
| --- | --- | --- |
| `SourceFileMoveStatus` | The answer of the exclusive move. The service maps it to a failure reason. | `kMoved`, `kNameTaken`, `kOtherVolume`, `kFailed` |
| `MountFileDisposal` | The choice of FD5. | `kTrash`, `kPermanent` |
| `MountFileFailureReason` | Why one photo of a request kept its state. | `kFileChanged`, `kFileStays`, `kNameTaken`, `kOtherVolume`, `kNotInMount`, `kPhotoIsMissing`, `kAlreadyInFolder` |
| `MountFileOperationResult` | The result of one request. It lives until the caller reported it. | `element_ids` and `image_ids` of the photos that changed; `failures` (element id, reason) |

No existing type holds a result for each photo of a request: `MountMissingPhotoRemoval` has no
failure list.

FO2 added `MountFileFailure` (element id and reason) as the entry of `failures`, and
`MountFileDeletion`, the result of the delete run before the removal of the photos. `kFileChanged`
is also the reason of a missing photo whose file is at its path again, and of a move whose file
is not at its path.

Types of the folder move (FO6):

| Type | Purpose | Fields |
| --- | --- | --- |
| `MountFolderMoveStatus` | The result of one folder move. A file failure reason belongs to one photo; a folder move has one result for the folder. | `kMoved`, `kAlreadyInFolder`, `kIntoOwnSubtree`, `kNameTaken`, `kOtherVolume`, `kFolderChanged`, `kFolderStays` |
| `MountFolderMoveResult` | The status, and the count of the photos whose recorded path changed. It lives until the caller reported it. | `status`, `photo_count` |

`SourceFileMoveStatus` is the answer of the directory command too.

### 5.3 Data flow

```text
Delete (worker of ImageController, scans held)
  -> split the targets: ordinary ids, and mounted ids for each mount
  -> ordinary ids: AlbumBrowseService::DeleteFilesInFolderByElementIds   [as today]
  -> for each mount: MountService::DeleteFiles(mount, ids, disposal, remove_edit_data)
       -> volume identity check                                  [reads the disk]
       -> for each present photo: ReadMountDirectoryFile, compare with the source record (FP4)
       -> for each checked photo: trash or delete command        [writes the disk]
       -> for each checked photo: ReadMountDirectoryFile         [reads the disk]
       -> BuildMountScanChangeList(records of the request, entries of the read)
       -> apply the missing list: source records become missing
       -> SleeveServiceImpl::DeleteMissingMountedFiles(mount, missing ids of the request)
       -> remove_edit_data, ImagePoolService::RemoveBatch
  -> UI thread: FinishDeleteBatch, release the hold, RequestScan for each mount

Move (worker of MountScanCoordinator::RunMountOperation)
  -> MountService::MoveFiles(mount, ids, destination folder)
       -> volume identity check; the destination directory exists
       -> for each present photo: check (FP4), exclusive move command
       -> read the source path and the destination path of each photo
       -> BuildMountScanChangeList(records of the request and of the destination paths, entries)
       -> apply the moved list: tree placement, Image.image_path, source records
  -> UI thread: reload mounts and counts, refresh the content, save, RequestScan
```

### 5.4 Failure flow

```text
the root directory is unreachable or on another volume
  -> MountOperationError(kDirectoryUnreachable); no command ran; nothing changed

a file fails the check (FP4)
  -> no command for this file; failure kFileChanged; the other files continue

a command fails, or reports success and the file is still at its path
  -> the read finds the file; the comparison gives "unchanged"; failure kFileStays,
     kNameTaken, or kOtherVolume; no library change for this file

a storage write of the apply step fails
  -> MountOperationError(kStorageFailure)
  -> the files that the commands changed stay changed on the disk
  -> the next scan finds a deleted file missing and a moved file by its fingerprint (FP3)

AltRaw stops after a command and before the apply step
  -> the same result as a storage failure: the next scan reads the disk
```

### 5.5 Flow of a folder move (FO6, FO7)

Owners: `MountService::MoveFolder` owns the checks, the command, the read, and the apply step.
`MoveMountFolder` (mount tree) changes the tree in memory, and `SleeveServiceImpl` syncs it.
`FolderController` owns the refusals of the UI thread, the lock read, and the done step.

```text
FolderController::StartMoveMountedFolder (UI thread)
  -> refusals: agent control, import, offline mount, mount root, own subtree
  -> RunMountOperation: MountService::ReadFileIdsBelowFolder          (worker, reads only)
  -> UI thread: InteractionPolicyController::DeleteImageRefusal for each id (FP24)
  -> RunMountOperation: MountService::MoveFolder                      (worker)
       checks (FP23, FP20) -> MoveSourceDirectoryExclusive -> read of the two paths
       -> SleeveServiceImpl::MoveMountFolder -> WriteMountImageLocations
  -> UI thread: folder tree, counts, content refresh, SaveProjectState, RequestScan, message
```

Failure flow:

| Failure | State after it | Report |
| --- | --- | --- |
| A check fails | Nothing changed | The status (`kNameTaken`, `kFolderChanged`, `kAlreadyInFolder`, `kIntoOwnSubtree`) |
| The command fails | Nothing changed | `kNameTaken`, `kOtherVolume`, or `kFolderStays` from the answer |
| The command answers that it moved, and the read does not show the move | The library is unchanged | `kFolderStays`. The scan that follows reads the disk |
| The tree write fails after the command | The directory moved; the library has the old state | `MountOperationError` with `kStorageFailure`. The scan pairs each file by its fingerprint and applies its folder rules |
| The write of `Image.image_path` fails after the tree write | The folder element moved; a part of the paths is old | `kStorageFailure`. The scan pairs the files with an old path and places them in the folder of their directory |
| AltRaw stops between the command and the apply step | The directory moved; the library has the old state | none. The next scan pairs each file by its fingerprint. The folder gets a new element (FP3) |

The time between the lock read and the operation has no lock. A task that takes a photo of the
folder in that time meets the state of the photo move of FO5: on Windows the rename fails, on
macOS and Linux the path of the photo changes. This plan adds no mechanism for it.

---

## 6. File and API map

### 6.1 Proposed files

| File | Content |
| --- | --- |
| `include/utils/file/source_file_commands.hpp`, `utils/file/source_file_commands.cpp` | The three commands and their platform branches. |
| `tests/utils/source_file_commands_test.cpp` | `SourceFileCommandsTest`. |
| `ui/alcedo_main/qml/PhotoDragSource.qml` (added in FO4) | The item that carries the photo drag: the `Drag` attached properties, the drag image with the count, the cursor of the drag, and the Escape key. A drop area asks it for the action of a folder (`dropAction`, which calls `FolderController::PhotoDropAction`) and gives it the drop (`takeDrop`). |
| `ui/alcedo_main/qml/PhotoDropArea.qml` (added in FO4) | The `DropArea` for the key of the photo drag, shared by the Collections panel, the rail of the folded sidebar, and the folder tiles. Its owner gives `folderIdAt`. |
| `include/app/mount_change_apply.hpp`, `app/mount_change_apply.cpp` (added in FO2) | `ApplyMountChanges`, the apply step that the scan and the file operations call, and the path and record functions that it shares with `MountService`. |
| `include/app/mount_file_operation.hpp`, `app/mount_file_operation.cpp` (added in FO2) | The types of section 5.2, the port `MountFileCommands`, and `MountFileOperationRun`: the read of a request, the check, the commands, the read of the disk, and the comparison. |
| `tests/app/mount_service_file_delete_test.cpp`, `tests/app/mount_service_file_move_test.cpp`, `tests/support/mount_file_operation_fixture.hpp`, `tests/support/mount_service_fixture.hpp` (added in FO2) | The cases of FO2 and their fixture. The fixture of the scan cases moved from `mount_service_test.cpp` to a header. |

Each other change is in a current file of section 4.1.

### 6.2 Proposed APIs

```cpp
// utils/file/source_file_commands.hpp
enum class SourceFileMoveStatus : std::uint8_t { kMoved, kNameTaken, kOtherVolume, kFailed };

// Moves `source` to `destination` in one volume. Never replaces an entry. Changes one file.
auto MoveSourceFileExclusive(const std::filesystem::path& source,
                             const std::filesystem::path& destination) -> SourceFileMoveStatus;
// Gives `path` to the trash of the platform. True when the platform reported success.
auto MoveSourceFileToTrash(const std::filesystem::path& path) -> bool;
// Deletes the regular file `path`. True when the platform reported success.
auto DeleteSourceFilePermanently(const std::filesystem::path& path) -> bool;

// app/mount_service.hpp
struct MountFileCommands {  // The port. Empty members take the functions above.
  std::function<SourceFileMoveStatus(const std::filesystem::path&,
                                     const std::filesystem::path&)> move_exclusive;
  std::function<bool(const std::filesystem::path&)> move_to_trash;
  std::function<bool(const std::filesystem::path&)> delete_permanently;
};

struct MountFileDeleteRequest {
  mount_id_t                       mount_id = 0;
  std::span<const sl_element_id_t> element_ids;
  MountFileDisposal                disposal = MountFileDisposal::kTrash;
  MountEditDataRemoval             remove_edit_data;
};
struct MountFileMoveRequest {
  mount_id_t                       mount_id = 0;
  std::span<const sl_element_id_t> element_ids;
  sl_element_id_t                  destination_folder_id = 0;
};

auto MountService::DeleteFiles(const MountFileDeleteRequest& request) -> MountFileOperationResult;
auto MountService::MoveFiles(const MountFileMoveRequest& request) -> MountFileOperationResult;
```

Both service functions change state. They throw `MountOperationError` with `kUnknownMount`,
`kDirectoryUnreachable`, or `kStorageFailure`. A refused call (`kUnknownMount`,
`kDirectoryUnreachable`) changes nothing. The constructor of `MountService` takes the port as its
last parameter, with a default.

FO2 added `MountError::kFolderNotInMount`: `MoveFiles` throws it for a destination that is not
the root folder or a mounted folder of the mount. That call changes nothing. `MoveFiles` throws
`kDirectoryUnreachable` also when the directory of the destination folder does not exist.

The boolean of a command is for the log only. The service decides from the read of the disk
(FD2).

### 6.3 Proposed files and APIs of the folder move (FO6, FO7)

| File | Content |
| --- | --- |
| `tests/app/mount_service_folder_move_test.cpp` (proposed, FO6) | `MountServiceFolderMoveTest`, with the fixture `tests/support/mount_file_operation_fixture.hpp`, in the target `MountServiceTest`. |
| `include/ui/alcedo_main/album_backend/mounted_folder_move.hpp`, `ui/alcedo_main/album_backend/mounted_folder_move.cpp` (proposed, FO7) | The names of the statuses for automation and the message of each result (section 2.3a). |

Each other change is in a current file.

```cpp
// utils/file/source_file_commands.hpp
// Moves the directory `source` to `destination` in one volume. Never replaces an entry and never
// merges. Refuses a symbolic link and an NTFS junction. Changes one directory entry.
auto MoveSourceDirectoryExclusive(const std::filesystem::path& source,
                                  const std::filesystem::path& destination) -> SourceFileMoveStatus;

// app/mount_file_operation.hpp: the port gets one member.
std::function<SourceFileMoveStatus(const std::filesystem::path&,
                                   const std::filesystem::path&)> MountFileCommands::move_directory_exclusive;

// app/mount_tree.hpp
// Moves the mounted folder of `directory` below the folder of `destination_directory` (empty for
// the mount root) in memory. The folder keeps its element, its child folders, and its links.
// Throws std::runtime_error when a directory has no folder of the mount, or when the destination
// folder has a child folder with the name.
void MoveMountFolder(FileSystem& fs, sl_element_id_t root_folder_id, mount_id_t mount_id,
                     const std::wstring& directory, const std::wstring& destination_directory);

// app/sleeve_service.hpp: MoveMountFolder with the same parameters; it syncs and returns SyncResult.

// app/mount_service.hpp
struct MountFolderMoveRequest {
  mount_id_t      mount_id              = 0;
  sl_element_id_t folder_id             = 0;  // A mounted folder of the mount, not its root.
  sl_element_id_t destination_folder_id = 0;  // The root folder or a mounted folder of the mount.
};
auto MountService::MoveFolder(const MountFolderMoveRequest& request) -> MountFolderMoveResult;
// The element id of each mounted file whose home folder is `folder_id` or a folder below it.
// Reads only.
auto MountService::ReadFileIdsBelowFolder(mount_id_t mount_id, sl_element_id_t folder_id)
    -> std::vector<sl_element_id_t>;

// ui/alcedo_main/album_backend/folder_controller.hpp
using MountedFolderMoveDone = std::function<void(std::exception_ptr, const MountedFolderMove&)>;
auto FolderController::StartMoveMountedFolder(mount_id_t mount_id, sl_element_id_t folder_id,
                                              sl_element_id_t destination_folder_id,
                                              MountedFolderMoveDone done) -> QString;  // Refusal text.
Q_INVOKABLE QString FolderController::MoveMountedFolder(uint folderUiId, uint newParentFolderUiId);
```

`MoveFolder` changes state. It throws `MountOperationError` with `kUnknownMount`,
`kDirectoryUnreachable`, `kFolderNotInMount` (also for the root folder as the source), or
`kStorageFailure`. A refused call changes nothing. `ReadFileIdsBelowFolder` throws
`kUnknownMount` and `kFolderNotInMount`.

`MountedFolderMove` holds the `MountFolderMoveResult` and the flag `photo_locked` of FP24. No
existing type holds both.

---

## 7. Phase summary

| Phase | Result | Main modules | Dependency | Expected diff | Status |
| --- | --- | --- | --- | ---: | --- |
| FO1 | File commands on three platforms; share mode of the file mapping | `utils/file`, `image/metadata` | none | 500 to 800 | implemented, 2026-12-19 |
| FO2 | `MountService::DeleteFiles` and `MoveFiles` | `app` | FO1 | 900 to 1400 | implemented, 2026-12-19 |
| FO3 | Delete from Disk in the Library and in automation | album backend, QML, automation, documents | FO2 | 900 to 1500 | implemented, 2026-12-19; manual check open |
| FO4 | Photo drag in the Library; a drop on an ordinary collection links the photos | QML, album backend | none | 700 to 1200 | implemented, 2026-12-19; manual check open |
| FO5 | A drop on a mounted folder moves the files; `library.mount.move` | album backend, QML, automation, documents | FO2, FO4 | 700 to 1200 | implemented, 2026-12-20; manual check open |
| FO6 | The directory command on three platforms; `MountService::MoveFolder` | `utils/file`, `app` | FO2 | 900 to 1400 | implemented, 2026-12-20; Linux run open |
| FO7 | A drag of a mounted row moves the folder; `library.mount.move_folder` | album backend, QML, automation, documents | FO5, FO6 | 700 to 1200 | implemented, 2026-12-20; manual check open |

FO4 needs no other phase of this plan. FO3 and FO5 do not depend on each other. Each phase is one pull request, and FO2 is two: its diff passed the limit of its section, so the move is the second pull request. The drag is two phases because the link by a drop is complete without the file operations, and one phase could pass 2000 lines. FO2 is one phase because
the two operations share the check, the read, and the apply function. The folder move is two
phases because the service part is complete and testable without the drag, and one phase could
pass 2000 lines. FO7 needs FO5 for the fixture of the album backend tests and for the pattern of
the mount command with a result message.

---

## 8. Detailed phases

Read `AGENTS.md` and each skill that applies again before a phase starts. FO3, FO4, and FO5 need
`.agents/skills/alcedo-qml-ui/SKILL.md`.

### FO1. File commands and the share mode of the file mapping

**Objective and deliverables**

The library `SourceFileCommands` gives the three commands of section 6.2 on Windows, macOS, and
Linux. `ReadOnlyFileMapping` lets another handle delete or rename its file on Windows. A reviewer
can run `SourceFileCommandsTest` on each platform.

**Inputs and prerequisites**

`main` at or after `c12393a5b`. The measurements of section 4.2.

**Modules, files, and APIs**

- `include/utils/file/source_file_commands.hpp`, `utils/file/source_file_commands.cpp`
  (proposed): the commands. One source file with platform branches, as
  `source_file_fingerprint.cpp` has.
- `utils/CMakeLists.txt`: the library `SourceFileCommands`, with `Qt6::Core` as a private
  dependency.
- `image/metadata/read_only_file_mapping.hpp`: `FILE_SHARE_READ | FILE_SHARE_DELETE`.
- `tests/utils/source_file_commands_test.cpp` (proposed), registered with
  `alcedo_register_test_target(SourceFileCommandsTest core ci_core)`.

**Data rules and invariants**

- `MoveSourceFileExclusive` never replaces and never copies. After `kNameTaken`,
  `kOtherVolume`, or `kFailed`, the source and the destination are as they were.
- `MoveSourceFileExclusive` moves a regular file only. A directory or a link as the source gives
  `kFailed`.
- `MoveSourceFileToTrash` deletes no file permanently.
- `DeleteSourceFilePermanently` deletes a regular file only, with `std::filesystem::remove` after
  a check of the file type. It never deletes a directory.
- No command follows a symbolic link of the last path element.

**Implementation steps**

1. Add the header with the documentation of each command: the rule, the platform call, and the
   measured limits of section 4.2.
2. Windows: `MoveFileExW(source, destination, 0)`. Map `ERROR_ALREADY_EXISTS` and
   `ERROR_FILE_EXISTS` to `kNameTaken`, `ERROR_NOT_SAME_DEVICE` to `kOtherVolume`, each other
   error to `kFailed`. Use the `\\?\` path form that `source_file_fingerprint.cpp` uses.
3. macOS: `renamex_np(source, destination, RENAME_EXCL)`. Map `EEXIST` to `kNameTaken` and
   `EXDEV` to `kOtherVolume`. For `ENOTSUP`: read the destination with `lstat`; when an entry
   exists, return `kNameTaken`; else call `rename` (FP6).
4. Linux: `renameat2(AT_FDCWD, source, AT_FDCWD, destination, RENAME_NOREPLACE)`. Map the errors
   as on macOS. For `EINVAL`, use the `lstat` and `rename` steps of FP6.
5. `MoveSourceFileToTrash`: `QFile::moveToTrash(path)`. Log the error text of a failure.
6. Measure `QFile::moveToTrash` on a `std::thread` on Windows. When it needs COM on the thread,
   initialize and release COM inside the command. Record the result in the completion record.
7. Change the share mode of `ReadOnlyFileMapping`.
8. Record the measured Windows and Linux results for each row of section 4.3 in the completion
   record. When a result is different from the table, correct the table.

**Primary success call chain**

```text
MoveSourceFileExclusive(a/x.NEF, b/x.NEF)
  -> platform exclusive rename -> kMoved; the file has its byte size and modification time
```

**Primary failure and restore call chain**

```text
MoveSourceFileExclusive(a/x.NEF, b/x.NEF), b/x.NEF exists
  -> EEXIST / ERROR_ALREADY_EXISTS -> kNameTaken; both files have their content
```

**Tests and evidence**

`SourceFileCommandsTest`, with files in a temporary directory:

- `MoveKeepsSizeAndModificationTime`: after `kMoved`, the destination has the byte size and the
  modification time of the source, and the source path has no entry.
- `MoveToATakenNameKeepsBothFiles`: `kNameTaken`; each file has its content.
- `MoveToANameThatDiffersInCaseKeepsBothFiles`: on a volume that compares names without case
  (the test reads this from the volume), `kNameTaken`. Skipped with the reason on another volume.
- `MoveOfADirectoryIsRefused`: `kFailed`; the directory stays.
- `PermanentDeleteRemovesTheFile`, `PermanentDeleteOfADirectoryIsRefused`.
- `TrashRemovesTheFileFromItsPath`: after success, the path has no entry. The test deletes the
  item from the trash when the platform gives its new location, and records it when not.
- `MappedFileCanBeMovedOnWindows` (Windows only): a file with a live `ReadOnlyFileMapping` moves.

Manual evidence, in the completion record: the exclusive move on an exFAT volume on macOS and on
a FAT or exFAT volume on Linux and Windows; the trash on a network share and on a removable
drive on Windows.

**Build and run commands**

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target SourceFileCommandsTest
ctest --test-dir build/debug -R 'SourceFileCommandsTest' --output-on-failure
```

On macOS and Linux, build the test target of the debug preset and run the same `ctest` pattern.

**Exit criteria**

- [ ] `SourceFileCommandsTest` is discovered and passes on Windows, macOS, and Linux. Open: CTest
      discovered and passed it on macOS. On Windows and Linux the test passed in a separate build
      of the same sources; the project build of those platforms did not run.
- [x] The completion record has the measured Windows and Linux rows of section 4.3.
- [x] The completion record states the COM result of step 6.
- [x] No first-party code outside the commands moves or deletes a user file.

**Expected diff**

500 to 800 lines.

**Completion record**

##### Phase FO1 completion record (2026-12-19)

**Status:** partial. The commands, the share mode, and the test are implemented and measured on
the three platforms. The project build of Windows and of Linux did not run, and two manual checks
need hardware (see Residual gaps).

```text
Phase / date / status: FO1 / 2026-12-19 / partial
Source revision and branch: feat/source-file-commands, on docs/mounted-file-operations-plan
Actual changed modules: utils/file (SourceFileCommands), image/metadata (ReadOnlyFileMapping),
  tests/utils (SourceFileCommandsTest)
Explicitly unimplemented items: none
Evidence path: GitHub Actions runs 50569740324 and 50570232331 of the branch
  probe/source-file-commands-platforms (Windows and Linux); the macOS output is in this record
```

**Implemented behavior**

- `MoveSourceFileExclusive`, `MoveSourceFileToTrash`, and `DeleteSourceFilePermanently` in the
  library `SourceFileCommands`. Each command refuses an entry that is not a regular file
  (`std::filesystem::symlink_status`), so a directory, a symbolic link, and an NTFS junction stay.
- `ReadOnlyFileMapping` opens its file with `FILE_SHARE_READ | FILE_SHARE_DELETE` on Windows.

**Changes to the plan, with the reason**

- `MoveSourceFileToTrash` has a second parameter, `trash_location`, that receives the path of the
  item in the trash. The test needs it to remove its item, and FO2 can write it to the log. Each
  platform gave the location.
- The Windows move uses the path as it is, with no `\\?\` prefix. Step 2 named a prefix that
  `source_file_fingerprint.cpp` does not have; the command follows that file.
- The trash command uses a `QFile` object, not the static function: the object gives the error
  text for the log (step 5) and the location.
- COM (step 6): the command initializes nothing. See the measurement below.
- Tests added to the list of the plan: `MoveOfASymbolicLinkIsRefused`,
  `MoveToAMissingDirectoryFailsAndKeepsTheFile`,
  `PermanentDeleteOfASymbolicLinkKeepsTheLinkAndItsTarget`, `TrashOfADirectoryIsRefused`, and
  `EachCommandFailsForAMissingFile`.
- The test reads `ALTRAW_SOURCE_FILE_COMMANDS_TEST_ROOT`. When it is set, the files of the test
  are in that directory. This runs the suite on a volume of each file system.

**Primary success call chain**

```text
MoveSourceFileExclusive(a/x.NEF, b/x.NEF)
  -> symlink_status(a/x.NEF) is a regular file
  -> MoveFileExW(flag 0) / renamex_np(RENAME_EXCL) / renameat2(RENAME_NOREPLACE)
  -> kMoved; b/x.NEF has the byte size and the modification time, a/x.NEF has no entry
```

**Primary failure and restore call chain**

```text
MoveSourceFileExclusive(a/x.NEF, b/x.NEF), b/x.NEF exists
  -> ERROR_ALREADY_EXISTS / EEXIST -> kNameTaken; both files have their content

MoveSourceFileExclusive on a volume with no exclusive rename (exFAT on macOS, ntfs-3g on Linux)
  -> ENOTSUP / EINVAL -> lstat(b/x.NEF): an entry -> kNameTaken
                                          no entry -> rename() -> kMoved

MoveSourceFileToTrash(x.NEF) on a volume with no trash (Windows: share, subst, removable)
  -> QFile::moveToTrash reports a failure -> false, the error text is in the log, x.NEF stays
```

**What was proven (executed tests)**

| Platform and volume | Build | Result |
| --- | --- | --- |
| macOS 27.0.1, APFS boot volume | `macos_debug`, CTest | 12 discovered, 12 passed |
| macOS, disk images: APFS, HFS+, exFAT, FAT32 | the same binary | 12 passed on each |
| macOS, disk image: case-sensitive APFS | the same binary | 11 passed, 1 skipped (case test) |
| Windows Server 2022: temporary directory, NTFS system drive, NTFS virtual disk | separate build, MSVC 2022, Qt 6.9.3 | 13 passed on each |
| Windows: FAT32 and exFAT virtual disks | the same binary | 11 passed, 2 skipped (no symbolic link on the volume) |
| Windows: SMB share by UNC path, the share as a mapped drive, `subst` drive | the same binary | 12 passed, 1 failed: `TrashRemovesTheFileFromItsPath`, the volume has no trash |
| Windows: removable FAT32 volume (ImDisk) | the same binary | 10 passed, 2 skipped, 1 failed: the same trash test |
| Ubuntu 24.04: temporary directory, ext4 home, ext4 and ntfs-3g loop volumes | separate build, GCC, Qt 6.9.3 | 11 passed, 1 skipped (case test) |
| Ubuntu: vfat and exfat loop volumes | the same binary | 10 passed, 2 skipped (no symbolic link on the volume) |

The failed trash test on a volume with no trash is the expected measurement: the command reports
the failure, and the file stays. It is not a defect of the command.

The Windows suite has 13 tests: the 12 tests and `MappedFileCanBeMovedOnWindows`.

Commands on macOS:

```text
cmake --preset macos_debug -DALCEDO_BUILD_TESTS=ON                                   exit 0
cmake --build build/macos-debug --target SourceFileCommandsTest -j 4                 exit 0
ctest --test-dir build/macos-debug -R 'SourceFileCommandsTest' --output-on-failure   exit 0
ALTRAW_SOURCE_FILE_COMMANDS_TEST_ROOT=/Volumes/<image>/altraw_test SourceFileCommandsTest
```

The separate build of Windows and Linux compiled `source_file_commands.cpp`, `source_file.cpp`,
`log.cpp`, and the test file with Qt 6.9.3 and GoogleTest, with no other part of the project.

**Manual verification and measurements**

- Section 4.3 has the measured Windows and Linux rows. The table of the plan had one error: the
  kernel drivers of FAT32 and exFAT on Linux have `RENAME_NOREPLACE`.
- Exclusive move on exFAT on macOS: `renamex_np` gave `ENOTSUP` (45) for a free name and `EEXIST`
  for a taken name; the command moved the file and refused the taken name.
- Exclusive move on FAT32 and exFAT on Windows and Linux: section 4.3.
- COM on Windows: the trash command succeeded on a `std::thread` with no COM call of the caller,
  two times in sequence, and on threads that the caller made a single-threaded and a
  multithreaded apartment. `CoGetApartmentType` gave the implicit multithreaded apartment on
  each thread before the first call.
- Trash on a network share on Windows: failure, the file stays. The share was an SMB share of
  the same computer.
- Trash on a removable drive on Windows: failure, the file stays. The drive was an ImDisk volume
  that reports the removable drive type. The stop condition of section 12 (a permanent delete
  with no report) did not occur.
- A file with a mapped view moves on Windows, and the trash refuses it (`0x80270028`), also with
  `FILE_SHARE_DELETE` on each handle. The share mode of FP12 removes the block for the move. For
  the trash, a photo that a metadata read has mapped at that time stays, which is the case of the
  risk row "A handle of AltRaw without delete sharing" in section 12.

**Checklist / exit condition:** three of four boxes. The first box is open for the project build
of Windows and of Linux.

**LOC note:** 666 added lines in 6 files. The largest file is the test, 353 lines.

**Residual gaps**

- The project build of Linux did not run: CI builds macOS only. The project build of Windows
  (`win_debug`) ran with FO2 on 2026-12-19, on Windows 11 (10.0.22635):
  `SourceFileCommandsTest` had 13 discovered, 10 passed, and 3 recorded as skipped (the two
  symbolic link cases, and the trash case on a volume with a disabled Recycle Bin; see the FO2
  record).
- The trash on a physical removable drive (a USB drive or a card reader) on Windows is not
  measured. The emulated volume refused the trash.
- The trash on a share of another computer (a NAS) on Windows is not measured.

### FO2. Delete and move in the mount service

**Objective and deliverables**

`MountService::DeleteFiles` and `MountService::MoveFiles` run the flow of section 5.3 and the
failures of section 5.4. A reviewer can run `MountServiceTest` with real files in a temporary
directory and with a port that makes commands fail.

**Inputs and prerequisites**

FO1.

**Modules, files, and APIs**

- `include/app/mount_service.hpp`, `app/mount_service.cpp`: the types and functions of
  section 6.2; the port as the last constructor parameter; the class comment, which says today
  that the service never writes to the directory.
- `app/mount_service.cpp`: the apply step of `MountScanRun::ApplyFirstBatch` becomes a function
  that takes the mount, a `MountScanChangeList`, and the image id of each element. The scan and
  the two operations call it.
- `tests/app/mount_service_test.cpp`: new cases.

**Data rules and invariants**

- A request applies to live file elements whose `mount_id` is the mount of the request. Each
  other id gets `kNotInMount`.
- The check of FP4 compares `MountDirectoryFile::byte_size` and `modified_ns` with the source
  record. A path with no entry needs no check: the read gives the same answer.
- The comparison input of `DeleteFiles`: the file records of the checked photos; no folder
  record; a listing with the entries that the read found at their paths.
- The comparison input of `MoveFiles`: the file records of the checked photos, and the record of
  each other mounted file whose relative path is a destination path; no folder record; a listing
  with the entries that the read found at the source paths and the destination paths.
- The operations apply the `missing` list (`DeleteFiles`) or the `moved` list (`MoveFiles`) of
  the change list. They apply no other list. The ordinary scan that follows applies the rest.
- `DeleteFiles` removes the photos that are missing after the apply step and are in the request:
  the photos that the comparison lost, and the photos that were missing before (FP10).
- The destination of `MoveFiles` is a live folder of the mount. Its directory comes from
  `SleeveServiceImpl::ReadMountFolders`; the mount root has the empty relative path. The
  directory must exist on the disk.
- A photo whose file is in the destination directory already gets `kAlreadyInFolder` and no
  command. A missing photo gets `kPhotoIsMissing`.
- The destination path is the destination directory plus the last element of
  `Image.image_path`.
- Write order of the apply step: the tree, then `Image.image_path`, then the source records, as
  in the scan.

**Implementation steps**

1. Move the body of `ApplyFirstBatch` into the shared function. `MountScanRun` calls it. Run the
   current `MountServiceTest` cases; each must pass with no change.
2. Add the types and the port. Store the port in the service.
3. Add the private function that reads the request: the mount, the volume identity check, the
   elements, their source records, and their locations. It gives one entry for each id with its
   state or its `kNotInMount` failure.
4. `DeleteFiles`: check, command by disposal, read, comparison, apply of the missing list,
   `DeleteMissingMountedFiles`, `remove_edit_data`, `ImagePoolService::RemoveBatch` and
   `SyncWithStorage`, as `RemoveMissingPhotos` does. A photo whose file the read still finds
   gets `kFileStays`.
5. `MoveFiles`: destination check, check of each photo, command, read, comparison, apply of the
   moved list. Map `SourceFileMoveStatus` to the failure of a photo that the comparison did not
   move: `kNameTaken`, `kOtherVolume`, else `kFileStays`.
6. A photo that the comparison moved or lost is in `element_ids`, also when its command reported
   a failure. A photo whose command reported success and whose file did not change is a failure
   (FD2).
7. Wrap a storage failure of the apply step or of the removal in
   `MountOperationError(kStorageFailure)`.
8. Update the class comment and the documentation of `RemoveMissingPhotos` ("the only removal of
   mounted photos").

**Primary success call chain**

```text
MountService::MoveFiles
  -> volume identity equal, destination directory exists
  -> ReadMountDirectoryFile(source) equals the source record
  -> port.move_exclusive -> kMoved
  -> read: no entry at the source, an entry at the destination
  -> BuildMountScanChangeList -> moved{element, previous path, new path, values}
  -> apply: ApplyMountTreeChanges, WriteImageLocations, UpsertSourceFiles
  -> result.element_ids = {element}
```

**Primary failure and restore call chain**

```text
MountService::DeleteFiles, the trash refuses the file
  -> port.move_to_trash -> false
  -> read: the entry is at the path, with the recorded size and time
  -> BuildMountScanChangeList -> unchanged
  -> no apply, no removal; result.failures = {element, kFileStays}
```

**Tests and evidence**

`MountServiceTest`, with a mounted temporary directory:

- `DeleteFilesRemovesThePhotoWhoseFileIsGone`: the element, the Image row, and the source record
  are gone; the edit data callable got the id; another photo of the mount is unchanged.
- `DeleteFilesKeepsThePhotoWhoseFileStays`: a port whose trash returns true and leaves the file.
  The photo is present, and the failure is `kFileStays`.
- `DeleteFilesRemovesAPhotoWhoseCommandFailedButWhoseFileIsGone`: a port that deletes the file
  and returns false. The photo is removed.
- `DeleteFilesSkipsAFileThatChangedOnDisk`: the test rewrites the file with another size. No
  command runs (the port counts its calls); the failure is `kFileChanged`.
- `DeleteFilesRemovesAMissingPhotoWithoutACommand`.
- `DeleteFilesRefusesWhenTheRootIsOnAnotherVolume`: an injected volume identity. No command runs.
- `DeleteFilesWithThePermanentDisposalCallsThePermanentCommandOnly`.
- `MoveFilesKeepsTheElementAndItsEditData`: the element id, the image id, and the source
  fingerprint stay; `Image.image_path`, the home link, and the relative path are those of the
  destination.
- `MoveFilesToATakenNameKeepsBothPhotos`: both photos keep their paths; the failure is
  `kNameTaken`.
- `MoveFilesOfTwoPhotosWithOneFingerprintMovesTheRequestedPhoto`: two files with equal content
  in one folder; the request names one. That element moves, and the other stays.
- `MoveFilesToTheFolderOfThePhotoIsRefused`: `kAlreadyInFolder`, no command.
- `MoveFilesRefusesAFolderOfAnotherMount`.
- `ScanAfterDeleteFilesAndMoveFilesChangesNothing`: a `ScanMount` after each operation reports
  no moved, missing, or new file.
- `ScanFindsTheFilesOfAnOperationThatStoppedBeforeItsApplyStep`: the test runs the commands
  alone, then `ScanMount`. The deleted file is a missing photo with its data; the moved file is
  the same element at the new path.

**Build and run commands**

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target MountServiceTest MountScanChangeListTest
ctest --test-dir build/debug -R 'MountServiceTest|MountScanChangeListTest' --output-on-failure
```

**Exit criteria**

- [x] Each test above is discovered and passes. `ScanAfterDeleteFilesAndMoveFilesChangesNothing`
      is two cases (see the records).
- [x] The earlier `MountServiceTest` cases pass with no change to their assertions.
- [x] `MountService` reads the result of a command from the disk only: no branch of
      `DeleteFiles` or `MoveFiles` writes library data from a command return value. The answer
      of the move command selects only the reason of a photo that the comparison did not move.
- [x] No table, column, or project file version changed.

**Expected diff**

900 to 1400 lines. Split the move into a second pull request when the count passes 1600.

**Completion record**

##### Phase FO2 completion record, part 1: the delete (2026-12-19)

**Status:** partial. The shared apply step, the types, the port, and `DeleteFiles` are
implemented and tested. `MoveFiles` is the second pull request of the phase: the diff of the phase
passed 1600 lines, the limit of this section for one pull request.

```text
Phase / date / status: FO2, delete part / 2026-12-19 / partial
Source revision and branch: feat/mount-file-delete, on feat/source-file-commands (7d51e0474)
Actual changed modules: app (MountService, mount_change_apply, mount_file_operation),
  tests/app, tests/support, tests/utils
Explicitly unimplemented items: MoveFiles (the second pull request)
Evidence path: the test output of this record; build/tmp is not kept
```

**Implemented behavior**

- `ApplyMountChanges` (`app/mount_change_apply`) is the body of `MountScanRun::ApplyFirstBatch`.
  The scan passes its whole change list. `DeleteFiles` passes a list that holds the `missing`
  list only.
- `MountFileOperationRun` (`app/mount_file_operation`) owns the flow of one request: the read of
  the request, the check, the commands, the read of the disk, the comparison, and the apply step.
  `MountService::DeleteFiles` holds the operation lock, checks the root directory, runs the run,
  and removes the missing photos of the request.
- `RemoveMissingPhotos` and `DeleteFiles` share one removal (`RemoveMissingPhotosLocked`):
  `DeleteMissingMountedFiles`, the edit data callable, and the image pool.
- The constructor of `MountService` takes the port `MountFileCommands` as its last parameter. An
  empty member takes the platform command.

**Changes to the plan, with the reason**

- The run is a class in its own source file, not a private function of `MountService` (step 3).
  `mount_service.cpp` stays below 1000 lines, and the flow has one owner.
- The types and the port are in `app/mount_file_operation.hpp`, which `mount_service.hpp`
  includes. The two request types stay in `mount_service.hpp`: they use `MountEditDataRemoval`.
- A missing photo whose file is at its recorded path again keeps its state with `kFileChanged`,
  and gets no command (FP10 covers a missing photo whose file is gone). The library did not see
  the file (FP4). A removal of the photo would leave the file on the disk, and the next scan
  would import it as a new photo with no edit data. The scan after the operation makes the photo
  present.
- A photo with no source record (a scan batch that stopped before the record write) and a photo
  whose `Image.image_path` is not below the root directory get `kFileChanged` and no command.
- A request that names an id two times gives one result for the id.
- The cases of the phase are in the suite `MountServiceFileOperationTest` of the target
  `MountServiceTest`, in two new files. CTest names them
  `MountServiceTest.MountServiceFileOperationTest.<case>`, so the pattern of this section finds
  them. The fixture of the scan cases moved to `tests/support/mount_service_fixture.hpp` with no
  change; `mount_service_test.cpp` had 1299 lines.
- `ScanAfterDeleteFilesAndMoveFilesChangesNothing` is two cases, one for each operation:
  `ScanAfterDeleteFilesChangesNothing` here, `ScanAfterMoveFilesChangesNothing` in the move part.
- Cases added to the list of the plan: `DeleteFilesKeepsAMissingPhotoWhoseFileIsAtItsPathAgain`,
  `DeleteFilesReportsAnIdThatIsNotAPhotoOfTheMount`,
  `DeleteFilesWithThePlatformTrashRemovesThePhotoOnlyWhenTheFileIsGone`, and
  `StateAfterDeleteFilesIsEqualAfterProjectReopen`.
- The trash of the test port is a stand-in that removes the file, so the cases put nothing into
  the trash of the user. One case runs the trash of the platform and removes its item.
- `SourceFileCommandsTest.TrashRemovesTheFileFromItsPath` (FO1) now reads whether the Recycle Bin
  of the volume is disabled. On such a volume it checks that the command failed and that the file
  stays, and is recorded as skipped. See the measurement below.

**Primary success call chain**

```text
MountService::DeleteFiles(mount, ids, disposal, remove_edit_data)
  -> operation lock; FindMount; RequireReachableRoot (volume identity, root is a directory)
  -> MountFileOperationRun::Delete
       -> ReadRequest: ReadFileLocationsOfMount, ReadSourceFilesOfMount
       -> ReadMountDirectoryFile(path) equals the source record
       -> port.move_to_trash(path) or port.delete_permanently(path)   [the answer is not read]
       -> ReadMountDirectoryFile(path): no entry
       -> BuildMountScanChangeList(records of the request, entries) -> missing{element}
       -> ApplyMountChanges(missing only): UpsertSourceFiles(state missing)
  -> RemoveMissingPhotosLocked: DeleteMissingMountedFiles, remove_edit_data, RemoveBatch,
     SyncWithStorage
  -> result.element_ids = {element}, result.image_ids = {image}
```

**Primary failure and restore call chain**

```text
the trash does not take the file (a volume with no trash, or a disabled Recycle Bin)
  -> port.move_to_trash -> false (or true)
  -> ReadMountDirectoryFile(path): the entry, with the recorded size and time
  -> BuildMountScanChangeList -> unchanged
  -> no apply, no removal; result.failures = {element, kFileStays}; no permanent delete

the root directory is unreachable or on another volume
  -> MountOperationError(kDirectoryUnreachable) before the read of the request; no command

the file has another size or time than its record
  -> no command; result.failures = {element, kFileChanged}

a storage write of the apply step or of the removal fails
  -> MountOperationError(kStorageFailure); the deleted files stay deleted; the next scan finds
     each file missing
```

**What was proven (executed tests)**

| Case (`MountServiceFileOperationTest`) | Verifies | Result |
| --- | --- | --- |
| `DeleteFilesRemovesThePhotoWhoseFileIsGone` | The element, the Image binding, the source record, and the edit history are gone; the callable got the id; another photo of the mount is unchanged | PASS |
| `DeleteFilesKeepsThePhotoWhoseFileStays` | A trash that reports success and leaves the file: the photo stays with `kFileStays`, and the permanent command does not run | PASS |
| `DeleteFilesRemovesAPhotoWhoseCommandFailedButWhoseFileIsGone` | A command that deletes the file and reports a failure: the photo is removed | PASS |
| `DeleteFilesSkipsAFileThatChangedOnDisk` | A file with another byte size gets no command and `kFileChanged` | PASS |
| `DeleteFilesRemovesAMissingPhotoWithoutACommand` | A missing photo is removed, and no command runs | PASS |
| `DeleteFilesKeepsAMissingPhotoWhoseFileIsAtItsPathAgain` | The photo stays with `kFileChanged`; the next scan makes it present with its edit history | PASS |
| `DeleteFilesRefusesWhenTheRootIsOnAnotherVolume` | An injected volume identity (another volume, and none): `kDirectoryUnreachable`, no command, no change | PASS |
| `DeleteFilesWithThePermanentDisposalCallsThePermanentCommandOnly` | Each disposal calls its command only | PASS |
| `DeleteFilesReportsAnIdThatIsNotAPhotoOfTheMount` | A photo of another mount and an unknown id get `kNotInMount`; a repeated id has one result; an unknown mount gives `kUnknownMount` | PASS |
| `DeleteFilesWithThePlatformTrashRemovesThePhotoOnlyWhenTheFileIsGone` | With the trash of the platform: on this computer the Recycle Bin is disabled, the file stays, and the photo stays with `kFileStays` | PASS |
| `ScanAfterDeleteFilesChangesNothing` | A scan after the operation stores no change and reads no fingerprint | PASS |
| `StateAfterDeleteFilesIsEqualAfterProjectReopen` | Paths, source records, and counts are equal after a reopen, and each stored path has its file | PASS |

Commands (Windows 11, `win_debug`, exit code 0 for each):

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target MountServiceTest SourceFileCommandsTest MountScanChangeListTest
ctest --test-dir build/debug -R "MountServiceTest|MountScanChangeListTest|SourceFileCommandsTest" --output-on-failure
```

Suite totals: 80 discovered, 79 passed, 0 failed, 1 disabled.

- `MountServiceTest` target: 12 new cases passed; the 29 earlier cases passed with no change to
  an assertion; `ScanOfAnUnchangedDirectoryOfTenThousandFilesTakesUnderTwoSeconds` is disabled,
  as before.
- `MountScanChangeListTest`: 25 passed.
- `SourceFileCommandsTest`: 13 discovered, 10 passed, 3 recorded as skipped: the two symbolic
  link cases (the user of this computer cannot create a symbolic link) and
  `TrashRemovesTheFileFromItsPath` (the Recycle Bin is disabled).

**Manual verification and measurements**

- Windows, a volume whose Recycle Bin the user disabled (`NukeOnDelete` = 1, both NTFS volumes of
  the development computer): `QFile::moveToTrash` reports a failure with the text
  `Unspecified error`, and the file stays. Section 4.3 has the row. This is the "no trash" case
  of FD5 on a fixed disk: with the box **Delete permanently** clear, each delete reports that the
  file stays.
- This is the first project build of `SourceFileCommands` and its test on Windows (`win_debug`).
  It closes the Windows part of the open exit criterion of FO1.

**Checklist / exit condition:** open until the move part. The delete cases pass; no table,
column, or project file version changed; no branch of `DeleteFiles` reads the answer of a command.

**LOC note:** 1688 added and 452 removed lines in 14 files before this record. 455 of the added
lines are moved code: the fixture (308 lines) and the apply step (147 lines).
`mount_service.cpp` has 802 lines (863 before), `mount_file_operation.cpp` 228,
`mount_service_test.cpp` 1041 (1299 before).

**Residual gaps**

- No executed test makes a storage write of the apply step or of the removal fail. The wrap in
  `MountOperationError(kStorageFailure)` is verified by inspection: a failure of the run leaves
  as a `std::exception`, and `RemoveMissingPhotosLocked` is the tested removal of
  `RemoveMissingPhotos`.
- The cases ran on Windows only. macOS and Linux did not build this part.
- The trash of the platform took no file in a `MountServiceTest` case on this computer. The
  command itself is measured in FO1.

##### Phase FO2 completion record, part 2: the move (2026-12-19)

**Status:** complete. `MoveFiles` is implemented and tested. With part 1, each step of the phase
is done.

```text
Phase / date / status: FO2, move part / 2026-12-19 / complete
Source revision and branch: feat/mount-file-move, on feat/mount-file-delete
Actual changed modules: app (MountService, mount_file_operation), the mount error text of the
  album backend and of the automation commands, tests/app, tests/support, tests/ui
Explicitly unimplemented items: none
Evidence path: the test output of this record; build/tmp is not kept
```

**Implemented behavior**

- `MountService::MoveFiles` holds the operation lock, checks the root directory, reads the
  destination directory from the root folder or from `ReadMountFolders`, checks that the directory
  exists and is no link, and runs `MountFileOperationRun::Move`.
- The run gives each photo its result before a command: `kNotInMount`, `kPhotoIsMissing`,
  `kAlreadyInFolder`, `kNameTaken`, or `kFileChanged`. Each other photo gets the exclusive move
  command. The comparison reads the source path and the destination path of each command. The run
  applies the `moved` list only: the home link and the element name, `Image.image_path`, and the
  source record.

**Changes to the plan, with the reason**

- `MountError::kFolderNotInMount` is new. The plan named three errors, and none says that the
  destination is no folder of the mount. The error text of the album backend and the error name
  of the automation commands (`folder_not_in_mount`) have the value, so their `switch` statements
  stay complete. The Chinese text is one entry, edited by hand.
- A destination path that another photo of the mount has as its recorded path gives `kNameTaken`
  with no command, also when that photo is missing or its file is gone. The comparison of a scan
  gives a file at the recorded path of a record to that record (returned, or changed in place),
  and the moved photo would become missing. The data rule "the record of each other mounted file
  whose relative path is a destination path" is not needed: no command has such a path as its
  destination, so the comparison input is the records of the commanded photos only.
- A photo whose file is not at its recorded path gets `kFileChanged` and no command. A delete
  needs no file; a move has nothing to move.
- A source record of another fingerprint version gets `kFileChanged`: the comparison pairs it
  with no path, so a scan would make the moved photo missing. Only version 1 exists today.
- A move that the comparison pairs with another path than the destination of its command is not
  applied. The photo gets `kFileStays`, and the scan after the operation places it.
- `MoveFiles` calls no thumbnail function. The scan calls `invalidate_thumbnail` for a moved
  file; the caller of FO5 has the moved ids in the result.
- Cases added to the list of the plan: `MoveFilesToTheMountRootPlacesThePhotoInTheRootFolder`,
  `MoveFilesToANameOfAFileWithNoPhotoKeepsBothFiles`,
  `MoveFilesToTheRecordedPathOfAMissingPhotoRunsNoCommand`,
  `MoveFilesRefusesADestinationDirectoryThatIsGone`, `MoveFilesGivesEachPhotoThatStaysItsReason`,
  `MoveFilesKeepsThePhotoWhoseFileStays`,
  `MoveFilesMovesAPhotoWhoseCommandFailedButWhoseFileMoved`,
  `MoveFilesRefusesWhenTheRootIsOnAnotherVolume`, and
  `StateAfterMoveFilesIsEqualAfterProjectReopen`.

**Primary success call chain**

```text
MountService::MoveFiles(mount, ids, destination folder)
  -> operation lock; FindMount; RequireReachableRoot
  -> destination directory: the root folder, or ReadMountFolders; symlink_status is a directory
  -> MountFileOperationRun::Move
       -> ReadRequest: the photos, and the recorded paths of the other files of the mount
       -> the photo is present, not in the destination directory, and no record has the
          destination path
       -> ReadMountDirectoryFile(source) equals the source record
       -> port.move_exclusive(source, destination)
       -> ReadMountDirectoryFile(source): no entry; ReadMountDirectoryFile(destination): an entry
       -> BuildMountScanChangeList -> moved{element, previous path, new path, values}
       -> ApplyMountChanges(moved only): ApplyMountTreeChanges, WriteMountImageLocations,
          UpsertSourceFiles
  -> result.element_ids = {element}, result.image_ids = {image}
```

**Primary failure and restore call chain**

```text
the destination directory has a file with the name, and the library has no photo for it
  -> port.move_exclusive -> kNameTaken; both files are as they were
  -> the read finds the source entry; BuildMountScanChangeList -> unchanged
  -> no apply; result.failures = {element, kNameTaken}

the command reports kMoved, and the file did not move
  -> the read finds the source entry -> unchanged -> result.failures = {element, kFileStays}

the command reports kFailed, and the file moved
  -> the read finds the destination entry -> moved -> the photo is in result.element_ids

the destination is no folder of the mount -> MountOperationError(kFolderNotInMount); no command
the destination directory is gone -> MountOperationError(kDirectoryUnreachable); no command

a storage write of the apply step fails
  -> MountOperationError(kStorageFailure); the moved files stay moved; the next scan finds each
     photo at its new path by its fingerprint
```

**What was proven (executed tests)**

| Case (`MountServiceFileOperationTest`) | Verifies | Result |
| --- | --- | --- |
| `MoveFilesKeepsTheElementAndItsEditData` | With the platform command of the project service: the element id, the image id, the fingerprint, the edit history root, the rating, and the collection link stay; `Image.image_path`, the home link, and the relative path are those of the destination; the file has its bytes | PASS |
| `MoveFilesToTheMountRootPlacesThePhotoInTheRootFolder` | The root folder as the destination: the file is in the root directory, and the home link is the root folder | PASS |
| `MoveFilesToATakenNameKeepsBothPhotos` | Two photos with one file name: `kNameTaken`; both photos and the directory are unchanged | PASS |
| `MoveFilesToANameOfAFileWithNoPhotoKeepsBothFiles` | A file that no scan saw has the name: the platform command refuses, `kNameTaken`, and both files have their bytes | PASS |
| `MoveFilesToTheRecordedPathOfAMissingPhotoRunsNoCommand` | The recorded path of a missing photo is taken: `kNameTaken`, no command | PASS |
| `MoveFilesOfTwoPhotosWithOneFingerprintMovesTheRequestedPhoto` | Two files with equal content: the requested element moves, and the other is unchanged | PASS |
| `MoveFilesToTheFolderOfThePhotoIsRefused` | `kAlreadyInFolder` for a mounted folder and for the root folder; no command | PASS |
| `MoveFilesRefusesAFolderOfAnotherMount` | A folder and the root folder of another mount, and an ordinary collection: `kFolderNotInMount`; no command | PASS |
| `MoveFilesRefusesADestinationDirectoryThatIsGone` | A stored folder whose directory is gone: `kDirectoryUnreachable`; no command | PASS |
| `MoveFilesGivesEachPhotoThatStaysItsReason` | A changed file and a file that is gone get `kFileChanged`, a missing photo `kPhotoIsMissing`, a photo of another mount `kNotInMount`; no command | PASS |
| `MoveFilesKeepsThePhotoWhoseFileStays` | Commands that report `kMoved` and `kOtherVolume` and move no file: `kFileStays` and `kOtherVolume`; the photos are unchanged | PASS |
| `MoveFilesMovesAPhotoWhoseCommandFailedButWhoseFileMoved` | A command that moves the file and reports `kFailed`: the photo is moved | PASS |
| `MoveFilesRefusesWhenTheRootIsOnAnotherVolume` | An injected volume identity: `kDirectoryUnreachable`, no command, no change | PASS |
| `ScanAfterMoveFilesChangesNothing` | A scan after the operation stores no change and reads no fingerprint | PASS |
| `StateAfterMoveFilesIsEqualAfterProjectReopen` | Paths, the state of the moved photo, and source records are equal after a reopen, and each stored path has its file | PASS |
| `ScanFindsTheFilesOfAnOperationThatStoppedBeforeItsApplyStep` | The commands alone, then a scan: the deleted file is a missing photo with its rating and edit history; the moved file is the same element with its edit history root | PASS |

`MountCommandErrorRecordTest.CategoryFollowsTheMountError` has the new error value: its category
is `mount_operation_refused`.

Commands (Windows 11, `win_debug`, exit code 0 for each):

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target MountServiceTest FolderControllerMountTest AutomationLibraryCommandsTest
ctest --test-dir build/debug -R "MountServiceTest|MountScanChangeListTest|SourceFileCommandsTest|FolderControllerMountTest|MountCommandErrorRecordTest|AutomationLibraryCommandsTest.*Mount" --output-on-failure
```

Suite totals: 112 discovered, 108 passed, 0 failed, 3 recorded as skipped, 1 disabled. `MountServiceTest` has 57 cases that ran (29 earlier, 12 of the delete, 16 of the move) and 1 disabled case. `MountScanChangeListTest` has 25. `SourceFileCommandsTest` has 13 (10 passed, 3 recorded as skipped, as in part 1). The caller suites have 16: `FolderControllerMountTest` 11, `MountCommandErrorRecordTest` 1, and the mount cases of `AutomationLibraryCommandsTest` 4.

**Checklist / exit condition:** four of four boxes.

**LOC note:** the move part is 628 added lines and 11 removed lines in 11 files, without this record. The two parts of the phase are over the estimate of 900 to 1400 lines, so the phase is two pull requests, as the plan rules for a count over 1600.

**Residual gaps**

- No executed test makes a storage write of the apply step fail (see part 1).
- The cases ran on Windows only. macOS and Linux did not build the phase.
- `kOtherVolume` comes from a command of the test port. The exclusive move to another volume is
  measured in FO1 (section 4.3).
- The full suites `AlbumBackend*` and `Automation*` did not run. The callers of `MountService`
  that changed are two `switch` cases.

### FO3. Delete from Disk in the Library and in automation

**Objective and deliverables**

The Library deletes the file of a mounted photo through the dialog of section 2.1. `library.delete`
takes `mounted_files`. `docs/mounted_folders.md` describes the delete.

**Inputs and prerequisites**

FO2. `.agents/skills/alcedo-qml-ui/SKILL.md`.

**Modules, files, and APIs**

- `ui/alcedo_main/album_backend/image_controller.cpp` and its header: the delete request takes
  the mounted file rule (`keep`, `trash`, `permanent`). `MakeDeleteJob` splits the targets and
  calls `MountService::DeleteFiles` for each mount. `FinishDeleteBatch` builds the messages of
  section 2.1. The result map gets `fileFailures`: a list of element id and reason name.
- `ui/alcedo_main/album_backend/library_mutation_operations.cpp`: `DeleteScope` gives `disk` in
  a mounted folder. `StartDeleteTargetsAsUser` takes the rule from QML.
- `ui/alcedo_main/album_backend/folder_controller_mount.cpp`: a count function for the dialog,
  `CountMountedPhotos(targets)`, which reads the id sets of `ApplyMountSummaries` in C++ (#1132:
  no list read in a QML binding).
- `ui/alcedo_main/qml/DeleteConfirmDialog.qml`: properties `title`, `confirmLabel`,
  `checkBoxText`, `checkBoxChecked`, `dangerText`. The defaults give the dialog of today.
- `ui/alcedo_main/qml/AppDialogs.qml`, `ImageActionsController.qml`: the labels and the enabled
  rule of section 2.1; the dialog text; the messages.
- `ui/alcedo_main/automation/commands/library_commands.cpp`: `mounted_files`.
- `ui/alcedo_main/i18n/alcedo_main_en.ts`, `alcedo_main_zh_CN.ts`: the new strings, edited by
  hand.
- `docs/mounted_folders.md`: a section "Delete a photo from the disk"; the rule "Delete at the
  library root applies to ordinary photos" changes; the sentence "the files stay as they are" in
  the introduction changes.

**Data rules and invariants**

- The rule `keep` gives the behavior of today for each caller that does not pass a rule: mounted
  photos are in `keptMountedElementIds`.
- QML passes `trash` or `permanent` only from the confirmed dialog of section 2.1.
- In a mounted folder, the delete is a library delete (`delete_from_library_` is true) with the
  rule of the request.
- The delete job runs the ordinary part first, then the mounts in ascending mount id order.
- The removal of export tasks and of thumbnail state covers each removed photo, ordinary and
  mounted.
- A `MountOperationError` of one mount ends that mount only. `kDirectoryUnreachable` gives the
  offline message; `kStorageFailure` gives the error text and an error record (#1304).
- After `FinishDeleteBatch` released the hold, the controller requests a scan of each mount of
  the request.
- `library.delete`: `mounted_files` is `keep` (default) or `trash`. With `trash`, the removed
  mounted photos are in `deleted_ids`, and each failure is in `failed_ids` with its reason in
  the new result field `file_failures`.

**Implementation steps**

1. Add the rule to the delete request and to `PrepareDeleteBatch`. Keep the default `keep`.
2. Split the targets in `MakeDeleteJob` with the element `mount_id`. Call `DeleteFiles` with the
   `DeletePipelines` callable that `StartRemoveMissingPhotos` builds.
3. Extend the outcome and `DeleteResultMap` with the failures. Build the messages.
4. Request the scans after the hold release.
5. `DeleteScope` and the QML rules: labels, enabled state, target count for the dialog.
6. Extend `DeleteConfirmDialog`. The check box is a `ThemeCheckBox`. Set the initial focus to
   **Cancel** when `checkBoxText` is set.
7. Show the messages in `handleDeleteFinished`, also when `success` is true and a failure list
   is not empty.
8. Add `mounted_files` to the schema and to `AnswerDelete`.
9. Update the translations and the user document. Open the pull request for the command
   reference of alcedo-skills.

**Primary success call chain**

```text
ImageContextMenu "Delete from Disk..." -> ImageActionsController.requestDeleteConfirmation
  -> DeleteConfirmDialog (title, check box) -> confirmed
  -> LibraryMutationOperations::StartDeleteTargetsAsUser(targets, rule)
  -> ImageController::StartDeleteBatch: ImageDelete task, MountScanHold
  -> worker: ordinary delete; MountService::DeleteFiles for each mount
  -> UI thread: FinishDeleteBatch -> hold release -> RequestScan -> DeleteImagesFinished
  -> ElementsDeleted -> the tiles leave the grid
```

**Primary failure and restore call chain**

```text
MountService::DeleteFiles -> failures {kFileStays x 3}
  -> FinishDeleteBatch: the three photos are in failedElementIds and fileFailures
  -> ImageActionsController: snackbar "3 files could not be moved to the Trash. ..."
  -> the three photos stay in the grid, present, with their data
```

**Tests and evidence**

- `AlbumBackendImageDeleteTest`:
  - `DeleteFromDiskRemovesTheMountedPhotoAndItsFile`.
  - `DeleteWithTheKeepRuleLeavesTheMountedPhotoAndItsFile`: `keptMountedElementIds` holds the
    id, and the file exists.
  - `DeleteOfAMixedSelectionKeepsTheFileOfTheOrdinaryPhoto`.
  - `DeleteInAMountedFolderIsALibraryDelete`.
  - `AFileThatStaysIsReportedAndItsPhotoStays`: with a read-only file or an injected port.
  - `DeleteFromDiskRequestsAScanOfTheMount`.
- `AutomationLibraryCommandsTest`:
  - `DeleteWithoutMountedFilesSkipsTheMountedPhoto`: `skipped_ids` holds the id.
  - `DeleteWithMountedFilesTrashRemovesThePhoto`.
  - `DeleteRejectsAnUnknownMountedFilesValue`.
- `FolderControllerMountTest`: `CountMountedPhotosCountsPresentAndMissingTargets`.
- No QML input test (the dialog is pure UI). The user checks the dialog, the labels, and the
  messages in the application on Windows and macOS; the completion record names the check as
  manual.

**Build and run commands**

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target AlbumBackendImageDeleteTest AutomationLibraryCommandsTest FolderControllerMountTest
ctest --test-dir build/debug -R 'AlbumBackendImageDeleteTest|AutomationLibraryCommandsTest|FolderControllerMountTest' --output-on-failure
```

**Exit criteria**

- [x] Each test above is discovered and passes.
- [x] A caller with no rule deletes no file (the `keep` tests).
- [ ] The user confirmed the dialog and the messages in the application.
- [x] `docs/mounted_folders.md` describes the delete, the check box, and the trash rule.

**Expected diff**

900 to 1500 lines.

**Completion record**

##### Phase FO3 completion record (2026-12-19)

**Status:** partial. The code, the tests, and the documents are complete. The check of the dialog,
the labels, and the messages in the application by the user is open.

```text
Phase / date / status: FO3 / 2026-12-19 / partial (the manual check by the user is open)
Source revision and branch: feat/library-delete-from-disk, on feat/mount-file-move
Actual changed modules: album backend (ImageController, LibraryMutationOperations,
  FolderController, the new unit mounted_photo_delete), QML (DeleteConfirmDialog, AppDialogs,
  ImageActionsController), automation (library.delete), i18n, app (one test function of
  MountService), tests/ui, tests/automation, docs/mounted_folders.md
Explicitly unimplemented items: none
Manual verification: not done. The user checks the dialog, the labels, and the messages on
  Windows and macOS.
Evidence path: the test output of this record; build/tmp is not kept
```

**Implemented behavior**

- The delete request of `ImageController` has a mounted file rule (`MountedFileRule`: `kKeep`,
  `kTrash`, `kPermanent`). `StartDeleteImages` and each other caller of today use `kKeep`.
  `StartDeleteImagesWithMountedFiles` takes the rule.
- The delete job runs the ordinary delete, then `DeleteMountedPhotoFiles` on the mounted photos
  that the ordinary delete kept: one `MountService::DeleteFiles` for each mount, in ascending
  mount id order. Removed mounted photos join `deletedElementIds`. A photo whose file stays is in
  `failedElementIds` and in `fileFailures` (`elementId`, `reason`). The result has `fileMessages`,
  the messages of section 2.1.
- With a rule that is not `kKeep`, a delete in a mounted folder is a library delete.
- After the release of the scan hold, the controller requests a scan (`kDirectoryChange`) of each
  mount that got a command.
- `LibraryMutationOperations::DeleteScope` gives `disk` in a mounted folder.
  `StartDeleteTargetsAsUser(targets, mountedFiles)` takes the rule name from QML.
  `FolderController::CountMountedPhotos` counts the mounted targets for the dialog.
- `DeleteConfirmDialog` has the title, the confirm label, the check box **Delete permanently**
  (clear at each open, **Cancel** has the focus), and the texts. The menu label is
  **Delete from Disk...** when the clicked photo is mounted, and the item is enabled.
- `library.delete` has `mounted_files` (`keep`, `trash`) and the result field `file_failures`.

**Changes to the plan, with the reason**

- New unit `album_backend/mounted_photo_delete` (header and source). It holds the rule, the
  per-mount delete, the reason names, and the messages. `image_controller.cpp` has 2522 lines, so
  the new logic is not in it.
- The mount of a photo comes from the id lists of `MountService::ListMounts`, not from an element
  `mount_id`: the service has no read function for the mount of one element.
- `DeleteConfirmDialog` has two more properties than the plan lists: `detailText` and `noteText`.
  The dialog of section 2.1 has three texts.
- The messages have a singular form and a plural form.
- Two reason names are new in `fileFailures`: `mount_offline` and `storage_failure`. They are the
  results of a `MountOperationError`, which names no single photo.
- A caller with the rule `kKeep` in a mounted folder gets the refusal of today
  (`mounted_folder_structure_is_read_only`). The change to a library delete applies to `kTrash`
  and `kPermanent` only, so each caller with no rule is unchanged.
- An unknown rule name from QML gives `kKeep`. No new text for an invalid request.
- `library.delete`: `trash` needs the scope `project`. In a mounted current folder the scope of
  the folder is `project` with `trash`, and `album` without it. With `trash` and no deleted photo,
  the answer is -32007 with `data.file_failures`.
- `MountService::SetFileCommandsForTesting` is new. The development computer has no Recycle Bin
  (FO2), so the tests of the trash rule replace the trash command.
- `FolderController::ReportMountRecord` is public: the delete reports a storage failure of the
  mount service through it (#1304).
- The fixture of `FolderControllerMountTest` moved to `tests/ui/mounted_library_fixture.hpp`. The
  new cases are in `tests/ui/album_backend_mounted_delete_test.cpp`, a source of the target
  `AlbumBackendImageDeleteTest`.
- Cases added to the list of the plan: `DeleteWithTheTrashRuleGivesTheFileToTheTrashCommandOnly`,
  `AFileThatChangedOnTheDiskGetsNoCommandAndItsPhotoStays`,
  `DeleteOfAMissingMountedPhotoRemovesThePhotoWithNoCommand`,
  `DeleteWhileTheMountIsOfflineGivesNoCommandAndKeepsThePhotos`,
  `MountedFileStayMessagesTest.GivesOneMessageForEachResultInTheOrderOfThePlan`,
  `MountedFileRuleTest.OnlyTheThreeRuleNamesGiveARule`, and
  `DeleteWithMountedFilesTrashReportsTheFileThatStays`.

**Primary success call chain**

```text
ImageContextMenu "Delete from Disk..." -> ImageActionsController.requestDeleteConfirmation
  -> FolderController::CountMountedPhotos(targets)
  -> DeleteConfirmDialog.openWith (box clear, Cancel focused) -> confirmed
  -> LibraryMutationOperations::StartDeleteTargetsAsUser(targets, "trash" or "permanent")
  -> ImageController::StartDeleteImagesWithMountedFiles -> StartDeleteBatch
       -> PrepareDeleteBatch (a mounted folder becomes a library delete); ImageDelete task;
          MountScanHold
  -> worker (MakeDeleteJob): ordinary delete -> kept mounted ids
       -> DeleteMountedPhotoFiles: ListMounts; MountService::DeleteFiles for each mount
       -> RemoveExportTasks for each removed photo
  -> UI thread: FinishDeleteBatch (fileFailures, fileMessages) -> hold release
       -> MountScanCoordinator::RequestScan(mount, kDirectoryChange) -> DeleteImagesFinished
  -> ElementsDeleted -> the tiles leave the grid

alcedo-cli library.delete {scope: project, mounted_files: trash}
  -> LibraryMutationOperations::StartDeleteTargetsWithMountedFiles(targets, kTrash)
  -> the chain above -> AnswerDelete: deleted_ids, failed_ids, skipped_ids, file_failures
```

**Primary failure and restore call chain**

```text
MountService::DeleteFiles -> failures {kFileStays}
  -> MountedPhotoDeletion.stays -> FinishDeleteBatch: failedElementIds, fileFailures
  -> fileMessages: "... could not be moved to the Recycle Bin. ..."
  -> ImageActionsController.handleDeleteFinished shows the message, also on a partial success
  -> the photo stays in the grid, present, with its data

the mount is offline -> MountOperationError(kDirectoryUnreachable); no command
  -> each photo of the mount: mount_offline; the other mounts of the request run

a storage write fails -> MountOperationError(kStorageFailure)
  -> each photo of the mount: storage_failure; FolderController::ReportMountRecord

a caller with no rule -> kKeep -> no DeleteFiles call; keptMountedElementIds has the id
```

**What was proven (executed tests)**

| Case | Verifies | Result |
| --- | --- | --- |
| `MountedPhotoDeleteTest.DeleteFromDiskRemovesTheMountedPhotoAndItsFile` | Rule `kPermanent` with the platform command: the file is gone, the photo is in `deletedElementIds`, and the project has no photo | PASS |
| `MountedPhotoDeleteTest.DeleteWithTheTrashRuleGivesTheFileToTheTrashCommandOnly` | Rule `kTrash`: one trash command with the path of the photo, no permanent delete | PASS |
| `MountedPhotoDeleteTest.DeleteWithTheKeepRuleLeavesTheMountedPhotoAndItsFile` | `keptMountedElementIds` has the id; the file and the photo stay; no command | PASS |
| `MountedPhotoDeleteTest.DeleteOfAMixedSelectionKeepsTheFileOfTheOrdinaryPhoto` | Both photos leave the project; the mounted file is gone; the ordinary file stays | PASS |
| `MountedPhotoDeleteTest.DeleteInAMountedFolderIsALibraryDelete` | The current folder is the mounted folder: the photo and its file are deleted, and the result has no refusal | PASS |
| `MountedPhotoDeleteTest.AFileThatStaysIsReportedAndItsPhotoStays` | A trash command that fails: `failedElementIds`, `fileFailures` with `file_stays`, one message; the photo is present | PASS |
| `MountedPhotoDeleteTest.AFileThatChangedOnTheDiskGetsNoCommandAndItsPhotoStays` | `file_changed`; no command | PASS |
| `MountedPhotoDeleteTest.DeleteOfAMissingMountedPhotoRemovesThePhotoWithNoCommand` | A missing photo leaves the project; no command | PASS |
| `MountedPhotoDeleteTest.DeleteWhileTheMountIsOfflineGivesNoCommandAndKeepsThePhotos` | `mount_offline` for each photo; no command | PASS |
| `MountedPhotoDeleteTest.DeleteFromDiskRequestsAScanOfTheMount` | The mount has scan activity when `DeleteImagesFinished` arrives; the row of the emptied folder leaves the sidebar | PASS |
| `MountedFileStayMessagesTest.GivesOneMessageForEachResultInTheOrderOfThePlan` | The texts and their order, singular and plural, trash and permanent | PASS |
| `MountedFileRuleTest.OnlyTheThreeRuleNamesGiveARule` | `keep`, `trash`, `permanent`; each other text gives no rule | PASS |
| `FolderControllerMountTest.CountMountedPhotosCountsPresentAndMissingTargets` | Present and missing mounted targets count once each; an ordinary target does not count | PASS |
| `AutomationLibraryCommandsTest.DeleteWithoutMountedFilesSkipsTheMountedPhoto` | `skipped_ids` has the id; no command; the file stays | PASS |
| `AutomationLibraryCommandsTest.DeleteWithMountedFilesTrashRemovesThePhoto` | `deleted_ids` has the mounted photos; the trash command got each file; the ordinary file stays | PASS |
| `AutomationLibraryCommandsTest.DeleteWithMountedFilesTrashReportsTheFileThatStays` | `failed_ids` and `file_failures` with `file_stays`; with no deleted photo, -32007 with `data.file_failures` | PASS |
| `AutomationLibraryCommandsTest.DeleteRejectsAnUnknownMountedFilesValue` | `permanent`, `Trash`, and the empty text give -32602; `trash` with the scope `album` gives -32602; no command | PASS |

Commands (Windows 11, `win_debug`, exit code 0 for each):

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target AlbumBackendImageDeleteTest AutomationLibraryCommandsTest FolderControllerMountTest LibraryMutationOperationsTest
ctest --test-dir build/debug -R "AlbumBackendImageDeleteTest|AutomationLibraryCommandsTest|FolderControllerMountTest|LibraryMutationOperationsTest" --output-on-failure
```

Suite totals: 72 discovered, 72 passed, 0 failed, 0 skipped. `AlbumBackendImageDeleteTest` has 25
(13 earlier, 12 new), `AutomationLibraryCommandsTest` 29 (4 new), `FolderControllerMountTest` 13
(1 new), and the caller suite `LibraryMutationOperationsTest` 5.

`qmllint` of Qt 6.9.3 reads the three changed QML files with no syntax error.

**Checklist / exit condition:** three of four boxes. The check by the user is open.

**LOC note:** 1750 added lines and 156 removed lines in 23 files, without this record. The count
is over the estimate of 900 to 1500 lines and under the stop limit of 2000 lines (section 12):
192 lines are translation entries, and 250 lines are the fixture that moved to its header.
`image_controller.cpp` has 2522 lines (110 changed lines); `library_commands.cpp` has 1662. Both
were over 1000 lines before the phase.

**Residual gaps**

- The dialog, the labels, and the messages have no executed check: pure UI has no test. The user
  checks them on Windows and macOS.
- The trash rule ran with a replaced trash command only: the development computer has no Recycle
  Bin. The platform trash command is measured in FO1.
- No executed test makes a storage write of `DeleteFiles` fail, so the `storage_failure` path and
  its error record ran in no test.
- The cases ran on Windows only. macOS and Linux did not build the phase.
- The full suites `AlbumBackend*` and `Automation*` did not run.
- The command reference of alcedo-skills has its own pull request (zidage/alcedo-skills#39).

### FO4. Photo drag in the Library and the link by a drop

**Objective and deliverables**

The user drags photos from the Library grid (section 2.2). A drop on an ordinary collection row
or on an ordinary folder tile links the photos. A mounted target shows the "not allowed" cursor
in this phase; FO5 gives it the move. A reviewer can drag photos in the application and can run
the test of the target rule.

**Inputs and prerequisites**

`main` at or after `c12393a5b`. `.agents/skills/alcedo-qml-ui/SKILL.md`. No other phase.

**Modules, files, and APIs**

- `ui/alcedo_main/qml/ThumbnailGridView.qml`: the start rule in the `overlay` `MouseArea`; the
  signals `photoDragStarted(item)`, `photoDragMoved(sceneX, sceneY)`, and `photoDragEnded(drop)`.
- `ui/alcedo_main/qml/PhotoDragSource.qml` (proposed): one instance in the window overlay.
  `Drag.dragType: Drag.Internal`, `Drag.keys: ["application/x-altraw-photos"]`, the hot spot at
  the pointer, the drag image, and the badge.
- `ui/alcedo_main/qml/PhotoDropArea.qml` (proposed): a `DropArea` with the key of the photo
  drag. It asks its owner for the action of the target under the pointer, sets the cursor and
  the highlight, and gives `photosDropped(folderId, action)`.
- `ui/alcedo_main/qml/ImageActionsController.qml`: `dragTargets` (resolved once at the start of
  the drag with `resolveTargets`), `dragPressedItem`, `runPhotoDrop(folderId, action)`.
- `ui/alcedo_main/qml/CollectionsPanel.qml`: a `PhotoDropArea` over `folderList`, beside
  `fileDropArea`; `photoDropFolderId` for the highlight; the spring expand timer; `autoScroll`
  also runs for the photo drag.
- `ui/alcedo_main/qml/LibraryFolderSection.qml`: each folder tile takes the photo drop.
- `include/ui/alcedo_main/album_backend/folder_controller.hpp`, `folder_controller_mount.cpp`:
  `Q_INVOKABLE PhotoDropAction(elementId, folderUiId) -> QString`, the target rule of
  section 2.2. It answers `link`, `move`, or an empty string. In this phase it answers `link` or
  an empty string.
- `ui/alcedo_main/i18n/*.ts`: no new string in this phase when the link uses the messages of
  **Add to**.

**Data rules and invariants**

- The overlay decides at the press: a tile under the pointer (`cardIndexAt`), no star, no stack
  control, no selection modifier. Only then a move of more than the drag start distance starts
  the photo drag. In each other case the code of the rubber band runs with no change.
- A press on a tile that ends without a drag is the click of today: the release selects.
- At the start of a drag on a photo that the selection does not hold, the photo becomes the
  selection before the drag image shows.
- The dragged photo list is read once, in C++ (`ResolveTargets`). No QML binding reads the list
  (#1132). The badge shows its count.
- The drag carries no id list in the drag data. The drop handler reads `dragTargets` of
  `ImageActionsController`, which clears the list when the drag ends.
- `PhotoDropAction` is the only place of the target rule. The QML drop areas call it; they hold
  no copy of the rule. It reads the row of the folder and the mount id sets of
  `ApplyMountSummaries`.
- A drop with the action `link` calls `appModules.images.AddImagesToFolder(dragTargets,
  folderId)`, the call of **Add to**, and shows its message.
- The local file drop areas keep their key (`text/uri-list`). A photo drag does not enter them,
  and a file drag does not enter a `PhotoDropArea`.
- While a photo drag is active, the hover state of the grid (stars, edit mark) does not change,
  and the wheel scrolls the grid.

**Implementation steps**

1. Add `PhotoDropAction` with the ordinary rule: `link` for an ordinary collection row that is
   not the library root, else empty.
2. Add `PhotoDragSource` to the window overlay of `Main.qml`. It is invisible while no drag is
   active.
3. Change `overlay.onPressed`, `onPositionChanged`, and `onReleased`: store whether the press
   can start a photo drag; start the drag at the distance; move the drag source with the pointer
   in scene coordinates; on release call `Drag.drop()`; on Escape call `Drag.cancel()`.
4. Add `PhotoDropArea`. Put one over the tree of `CollectionsPanel` and use it in the folder
   tiles of `LibraryFolderSection`.
5. Add the highlight, the spring expand, and the scroll at the list edges for the photo drag.
6. Wire `photosDropped` to `ImageActionsController.runPhotoDrop`.
7. Refuse the start of a drag while `appModules.interactionPolicy` refuses a library change or an
   agent has control.

**Primary success call chain**

```text
overlay press on a tile -> move > 8 px
  -> ImageActionsController: dragTargets = libraryMutations.ResolveTargets(pressed item)
  -> PhotoDragSource: Drag.active = true, follows the pointer
  -> PhotoDropArea (Collections panel): folders.PhotoDropAction(pressed id, row) -> "link"
       -> row highlight, link cursor
  -> release -> Drag.drop() -> photosDropped(folderId, "link")
  -> ImageActionsController.runPhotoDrop -> images.AddImagesToFolder -> snackbar of Add to
```

**Primary failure and restore call chain**

```text
release over a row whose PhotoDropAction is empty, or outside each drop area, or Escape
  -> Drag.drop() returns Qt.IgnoreAction / Drag.cancel()
  -> dragTargets cleared; the selection stays; no backend call
```

**Tests and evidence**

- `FolderControllerMountTest`:
  - `PhotoDropActionLinksToAnOrdinaryCollection`.
  - `PhotoDropActionRefusesTheLibraryRootAndAMountedFolder` (the mounted answer changes in FO5).
- `CollectionsPanelQmlTest`: `AFileDragDoesNotEnterThePhotoDropArea`, with the keys of the two
  areas, when the offscreen platform delivers the drag; recorded as skipped with the reason when
  not.
- The drag input itself is pure UI and gets no automated input test (`AGENTS.md`, Qt UI/QML
  tests). The user checks in the application on Windows and macOS: the start from a tile, the
  rubber band from a gap and with a modifier, the drag image and the badge, the highlight, the
  spring expand, the edge scroll, Escape, the link result, and a click and a double click on a
  tile with no drag. The check uses the classic and the justified layout.

**Build and run commands**

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target FolderControllerMountTest CollectionsPanelQmlTest alcedo_main
ctest --test-dir build/debug -R 'FolderControllerMountTest|CollectionsPanelQmlTest' --output-on-failure
```

**Exit criteria**

- [x] The tests above are discovered and pass, or are recorded as skipped with the reason.
- [ ] The user confirmed the drag behavior in the application in both layouts.
- [ ] The rubber band from a gap and with a selection modifier works as before the phase. (The
      code of the rubber band is unchanged; the check in the application is the user check.)
- [x] No file of a photo changed in this phase: the drop calls `AddImagesToFolder` only.

**Expected diff**

700 to 1200 lines.

**Completion record**

##### Phase FO4 completion record (2026-12-19)

**Status:** partial. The code, the tests, and the design document are complete. The check of the
drag in the application by the user is open.

```text
Phase / date / status: FO4 / 2026-12-19 / partial (the manual check by the user is open)
Source revision and branch: feat/library-photo-drag, on feat/library-delete-from-disk
Actual changed modules: album backend (FolderController), QML (PhotoDragSource and PhotoDropArea,
  new; ThumbnailGridView, AlbumSectionView, LibraryFolderSection, CollectionsPanel,
  CollectionsRail, LibraryWorkspace, Main, ImageActionsController), DESIGN.md, tests/ui
Explicitly unimplemented items: none
Manual verification: not done. The user checks the drag on Windows and macOS, in the classic
  layout, the justified layout, and the grouped view.
Evidence path: the test output of this record; build/tmp is not kept
```

**Implemented behavior**

- `FolderController::PhotoDropAction(elementId, folderUiId)` answers `link` for an ordinary
  collection row that is not the library root. It answers an empty text for the library root, a
  mounted row, a row id of no row, and an element id of 0.
- `PhotoDragSource` is one item of `Main.qml`, above the workspace. `begin` starts a drag inside
  the window (`Drag.Internal`) with the key `application/x-altraw-photos`; `moveTo` moves it;
  `finish` drops or cancels. It shows the drag image and sets the cursor: the link cursor over a
  folder that takes the drop, the forbidden cursor over a row or a tile that takes none, and the
  closed hand outside each drop area. The Escape key ends the drag with no drop.
- The input overlay of `ThumbnailGridView` arms a photo drag at a left press on a tile with no
  star under the pointer and no selection modifier. A move of more than 8 px starts the drag. The
  pressed photo becomes the selection when the selection does not hold it. Each other press runs
  the code of the rubber band with no change. During a drag the hover state of the tiles stays,
  and the wheel scrolls the grid.
- `AlbumSectionView` (the grouped view) starts the same drag from a photo cell.
- `ImageActionsController` reads `dragTargets` once at the start (`ResolveTargets`) and clears
  the list when the drag ends. `runPhotoDrop` with the action `link` calls `AddImagesToFolder`
  and shows its message.
- `PhotoDropArea` is over the tree of `CollectionsPanel`, on the row **All Photos**, on the rail
  of the folded sidebar, and in each folder tile of `LibraryFolderSection`. The row or the tile
  that takes the drop shows the drop highlight. A collapsed row under the drag expands after
  700 ms. The tree scrolls while the pointer is in its top or bottom 24 px.
- A drag does not start while the project service is not ready or the interaction policy refuses
  a state change of the user (`canChangeStateAsUser`). A running drag ends with no drop when the
  policy changes to a refusal.

**Changes to the plan, with the reason**

- The drop area does not give `photosDropped` to its owner. It reads the `PhotoDragSource` as
  the source of the drag (`drag.source`), asks it for the action (`dropAction`), and gives it the
  drop (`takeDrop`). The source emits `photosDropped(folderId, action)`, and `Main.qml` connects
  it to `runPhotoDrop`. Reason: the folder tiles are in three views; a signal through each owner
  needs the same wiring three times. The target rule stays in `PhotoDropAction` only.
- The count of the dragged photos is a text line below the photo, not a badge: `DESIGN.md`
  prohibits a badge that the user did not request. Section 2.2 has the new text.
- The grouped view (`AlbumSectionView`) has the photo drag too. The plan named
  `ThumbnailGridView` only, but FD7 gives the Library a photo drag for each photo. A press on a
  photo cell with no selection modifier no longer scrolls the list of the grouped view with a
  mouse drag; the wheel, the scroll bar, and a drag from a header or a gap scroll as before.
- `photoDragStarted` has the tile layer, the rectangle of the photo, and the scene point as
  parameters. The drag image is a `ShaderEffectSource` of that rectangle of the tile layer,
  read once at the start: the Library has no image provider for thumbnails.
- The rail of the folded sidebar takes the photo drag and shows the sidebar. Without this, a
  folded sidebar has no drop target in the tree.
- The cursor outside each drop area is the closed hand. The plan gave a cursor for the rows only.
- `CollectionsPanel.busy` is true while a photo drag is over the tree, so the sidebar that shows
  over the workspace stays during the drag.
- A tile whose photo is not loaded starts no photo drag; the press starts the rubber band.
- Cases added to the list of the plan:
  `CollectionsPanelQmlTest.APhotoDragDropsOnACollectionRowAndNotOnTheLibraryRow` and
  `CollectionsPanelQmlTest.APhotoDragExpandsTheCollapsedRowUnderIt`. They run the production
  `PhotoDragSource` and `PhotoDropArea` in the offscreen window; the internal drag needs no
  platform drag.
- The harness of `CollectionsPanelQmlTest` got the color `colTextMuted`. FO3 added a read of it
  to `DeleteConfirmDialog`, and 13 cases of the suite failed with the warning
  `Unable to assign [undefined] to QColor`. FO3 did not run this suite.

**Primary success call chain**

```text
ThumbnailGridView overlay: left press on a tile -> photoDragArmed -> move > 8 px
  -> beginPhotoDrag: imageFocused; replaceSelection when the photo is not selected
  -> photoDragStarted(item, tileLayer, photoRect, scene point)
  -> LibraryWorkspace -> Main.beginPhotoDrag
       -> ImageActionsController.beginPhotoDrag: dragTargets = ResolveTargets(pressed item)
       -> PhotoDragSource.begin: Drag.active = true
  -> photoDragMoved -> PhotoDragSource.moveTo
  -> PhotoDropArea (Collections tree): folderIdAt -> source.dropAction
       -> FolderController::PhotoDropAction(pressed id, row) -> "link"
       -> row highlight; source.showTarget -> link cursor
  -> release -> photoDragEnded(true) -> PhotoDragSource.finish(true) -> Drag.drop()
  -> PhotoDropArea.onDropped -> source.takeDrop -> photosDropped(folderId, "link")
  -> ImageActionsController.runPhotoDrop -> ImageController::AddImagesToFolder -> snackbar
  -> PhotoDragSource.ended -> ImageActionsController.endPhotoDrag: dragTargets cleared
```

**Primary failure and restore call chain**

```text
release over a row whose PhotoDropAction is empty, or outside each drop area
  -> Drag.drop(): no area accepts -> no photosDropped -> dragTargets cleared; the selection stays

Escape -> PhotoDragSource.finish(false) -> Drag.cancel() -> dragTargets cleared
  -> the later release of the button ends the press with no click and no drop

the interaction policy refuses a state change during a drag
  -> Main.onPhotoDragAllowedChanged -> PhotoDragSource.finish(false)

a press with a selection modifier, on a star, on a stack control, or between the tiles
  -> photoDragArmed stays false -> the rubber band and the controls run as before
```

**What was proven (executed tests)**

| Case | Verifies | Result |
| --- | --- | --- |
| `FolderControllerMountTest.PhotoDropActionLinksToAnOrdinaryCollection` | `link` for a collection of the library root and for a collection below it, for a mounted photo and for an id of no photo | PASS |
| `FolderControllerMountTest.PhotoDropActionRefusesTheLibraryRootAndAMountedFolder` | An empty text for the library root, the mount root, a mounted folder, a row id of no row, and the element id 0 | PASS |
| `CollectionsPanelQmlTest.AFileDragDoesNotEnterThePhotoDropArea` | A drag of a local file enters the file drop area only; a photo drag enters the photo drop area only | PASS |
| `CollectionsPanelQmlTest.APhotoDragDropsOnACollectionRowAndNotOnTheLibraryRow` | The highlight and the state `link` on a collection row; `refused` on the Library row and on All Photos; a drop there and a cancelled drag name no folder; a drop on a collection row gives its folder id and `link` | PASS |
| `CollectionsPanelQmlTest.APhotoDragExpandsTheCollapsedRowUnderIt` | A collapsed row under the drag shows its child row after the delay | PASS |

Commands (Windows 11, `win_debug`, exit code 0 for each):

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target FolderControllerMountTest CollectionsPanelQmlTest LibraryFolderSectionQmlTest AlbumSectionQmlTest MainQmlWorkflowTest alcedo_main
ctest --test-dir build/debug -R "FolderControllerMountTest|CollectionsPanelQmlTest|LibraryFolderSectionQmlTest"
ctest --test-dir build/debug -R "MainQmlWorkflowTest|AlbumSectionQmlTest"
```

Results: the first `ctest` command ran 56 cases and 56 passed (`CollectionsPanelQmlTest` 33,
`FolderControllerMountTest` 15, `LibraryFolderSectionQmlTest` 8), also after the last change of the
QML files. The second command ran 43 cases and 41 passed. The two failures exist without this
phase:

- `MainQmlWorkflowTests.ProductionWindowLoadsAndRoutesCoreWorkspaceActions`:
  `invokeMethod(task_bar, "toggleByUser")` returns false (#722).
- `AlbumSectionQmlTests.FourteenColumnScrollMakesNoDelegateAndPinsOnlyTheRowsNearTheView`: photos
  outside the rows near the view are pinned. The case fails the same way with the
  `ThumbnailGridView.qml` and `LibraryFolderSection.qml` of the commit before this phase. The
  Backlog section of #1544 lists it.

13 cases of `CollectionsPanelQmlTest` failed before this phase on the branch of FO3: the test
window had no `colTextMuted` color, and `DeleteConfirmDialog.qml` reads it. This phase adds the
color to the test window.

**Checklist / exit condition:** two of four boxes. The two checks in the application by the user
are open.

**Diff size:** about 1050 lines with this record (758 added and 21 removed in 15 changed files,
and 287 lines in the two new QML files). The expected range was 700 to 1200 lines.

**Residual gaps**

- The drag input has no executed test: the start distance, the selection at the start, the drag
  image, the cursor, the Escape key, the edge scroll, and the photo drag of the grouped view. Pure
  UI input has no automated test (`AGENTS.md`). The user checks them on Windows and macOS.
- No executed test drops on a folder tile of `LibraryFolderSection`. The tile uses the
  `PhotoDropArea` that the cases of the Collections tree run.
- No executed test runs `runPhotoDrop` with a real project. `AddImagesToFolder` has the tests of
  **Add to**.
- The cases ran on Windows only. macOS and Linux did not build the phase.
- The full suite did not run.

### FO5. Move by a drop on a mounted folder, and `library.mount.move`

**Objective and deliverables**

A drop of photos on a mounted folder moves their files (sections 2.2 and 2.3).
`library.mount.move` moves photos. `docs/mounted_folders.md` describes the photo drag and the
move.

**Inputs and prerequisites**

FO2 and FO4. `.agents/skills/alcedo-qml-ui/SKILL.md`. FO3 is not needed.

**Modules, files, and APIs**

- `include/ui/alcedo_main/album_backend/folder_controller.hpp`,
  `folder_controller_mount.cpp`:
  `StartMoveMountedPhotos(element_ids, folder_ui_id, done) -> refusal text`, and the
  `Q_INVOKABLE MoveMountedPhotos(targets, folderUiId)`. `PhotoDropAction` gets the mounted rule
  of section 2.2.
- `ui/alcedo_main/qml/ImageActionsController.qml`: `runPhotoDrop` calls `MoveMountedPhotos` for
  the action `move` and shows the messages of section 2.3.
- `ui/alcedo_main/automation/commands/mount_commands.cpp`: `library.mount.move`.
- Translations and `docs/mounted_folders.md`: a section "Drag photos to a folder"; the rule list
  of mounted collections; the sentence in the Mounted Folder Plan, section 2.3, about a drag to
  an ordinary row is now true.

**Data rules and invariants**

- `PhotoDropAction` answers `move` when the photo is in the present id set of a mount, the row
  has that mount id, the row is not the home folder of the photo, and the mount is not offline.
- `StartMoveMountedPhotos` uses `MountCommandRefusal`, `RunMountOperation`, and
  `ReportMountCommand`, as the other mount commands do.
- The UI entry refuses while an agent has control (`UserStateChangeRefusal`), as the delete does.
- The command drops each target that a task locks (`InteractionPolicyController`, the capability
  that the delete reads) and gives their count in the result.
- The mount of the request is the mount of the destination folder. Each target that is not a
  present photo of that mount is a failure of `MountService::MoveFiles` (`kNotInMount`,
  `kPhotoIsMissing`).
- The done step on the UI thread: reload the mounts and the folder counts, refresh the library
  content, save the project state, request a scan of the mount. It runs also when the result has
  failures.
- The selection after a move keeps the photos that are still in the shown folder.
- `library.mount.move` parameters: `element_ids` (required), `folder_id` (required). Result:
  `moved_ids`, `failed` (a list of `element_id` and `reason`), `message`.

**Implementation steps**

1. Add `StartMoveMountedPhotos` with the worker lambda that calls `MoveFiles` and the done
   lambda of the rules above.
2. Add `MoveMountedPhotos` and the message builder for section 2.3.
3. Extend `PhotoDropAction` and its tests.
4. Extend `runPhotoDrop` for the action `move`. The move cursor and the highlight come from
   `PhotoDropArea` of FO4 with no change.
5. Add the automation command with its schemas.
6. Update the translations and the user document. Open the pull request for the command
   reference of alcedo-skills.

**Primary success call chain**

```text
photo drag -> PhotoDropArea: folders.PhotoDropAction -> "move" -> release
  -> ImageActionsController.runPhotoDrop -> FolderController::MoveMountedPhotos
  -> StartMoveMountedPhotos -> MountScanCoordinator::RunMountOperation
  -> worker: MountService::MoveFiles
  -> UI thread: ReloadMounts, folder counts, content refresh, SaveProjectState, RequestScan
  -> snackbar "Moved 12 photos."
```

**Primary failure and restore call chain**

```text
MountService::MoveFiles -> failures {kNameTaken x 2}, element_ids {10 photos}
  -> the done step runs for the 10 photos
  -> snackbar "Moved 10 photos." and "2 files stay: the folder has a file with the same name."
  -> the two photos stay in their folder, present
```

**Tests and evidence**

- `FolderControllerMountTest`:
  - `PhotoDropActionMovesToAnotherFolderOfTheMountOfThePhoto`.
  - `PhotoDropActionRefusesTheHomeFolderAnotherMountAnOfflineMountAndAnOrdinaryPhoto`.
  - `MoveMountedPhotosMovesTheFileAndKeepsThePhoto`: the file is in the destination directory;
    the element id is equal; the row counts of both folders changed.
  - `MoveToATakenNameReportsTheFileAndKeepsBothPhotos`.
  - `MoveIsRefusedWhileAnImportRuns`.
  - `MoveRequestsAScanOfTheMount`.
- `AutomationLibraryCommandsTest`:
  - `MountMoveReturnsTheMovedIdsAndTheFailureReasons`.
  - `MountMoveRejectsAFolderThatIsNotMounted`.
- `MountScanCoordinatorTest`: `AMoveOperationWaitsForARunningScan`, when no current case covers
  the order of an operation and a scan.
- The user checks the move by a drop and the messages in the application on Windows and macOS.

**Build and run commands**

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target FolderControllerMountTest AutomationLibraryCommandsTest MountScanCoordinatorTest
ctest --test-dir build/debug -R 'FolderControllerMountTest|AutomationLibraryCommandsTest|MountScanCoordinatorTest' --output-on-failure
```

**Exit criteria**

- [x] Each test above is discovered and passes.
- [ ] The user confirmed the move by a drop and the messages in the application.
- [x] `docs/mounted_folders.md` describes the photo drag, the move, and its limits (one mount,
      no replace).

**Expected diff**

700 to 1200 lines.

**Completion record**

##### Phase FO5 completion record (2026-12-20)

**Status:** partial. The code, the tests, and the user document are complete. The check of the
move by a drop in the application by the user is open.

```text
Phase / date / status: FO5 / 2026-12-20 / partial (the manual check by the user is open)
Source revision and branch: feat/mounted-photo-move, on feat/library-photo-drag
Actual changed modules: album backend (FolderController; mounted_photo_move, new), QML
  (ImageActionsController), automation (mount_commands), translations, docs/mounted_folders.md,
  tests/ui, tests/automation
Explicitly unimplemented items: none
Manual verification: not done. The user checks the move by a drop and the messages on Windows
  and macOS.
Evidence path: the test output of this record; build/tmp is not kept
```

**Implemented behavior**

- `FolderController::PhotoDropAction` answers `move` for a mount root or a mounted folder when
  the pressed photo is a present photo of the mount of the row, the mount is not offline, and
  the row is not the folder that the Library shows the photo in.
- `FolderController::StartMoveMountedPhotos(mount_id, element_ids, destination_folder_id, done)`
  runs `MountService::MoveFiles` through `MountScanCoordinator::RunMountOperation`. A photo
  that a task locks (`InteractionPolicyController::DeleteImageRefusal`, the capability of the
  delete) gets no command. After the worker, on the UI thread: when a photo moved, the selection
  loses the moved photos that left the shown mounted folder, the Library content and the folder
  counts are read again, and the project is saved. A scan of the mount is requested then, also
  after a failure.
- `FolderController::MoveMountedPhotos(targets, folderUiId)` is the entry of QML. It refuses
  while an agent has control (`UserStateChangeRefusal`) and returns the refusal text. The end of
  the move emits `MountedPhotoMoveFinished(message)` with the messages of section 2.3.
- `mounted_photo_move` has the result type `MountedPhotoMove`, the reason names of automation,
  and the message builder `MountedPhotoMoveMessages`.
- `ImageActionsController.runPhotoDrop` calls `MoveMountedPhotos` for the action `move`, with no
  confirmation. It shows a refusal and the message of the end in the snackbar of the Library.
- `library.mount.move` (`element_ids`, `folder_id`) answers `moved_ids`, `failed` (`element_id`
  and `reason`), and `message`. A folder that is not mounted answers -32002 with `data.error`
  `folder_not_mounted`.
- `docs/mounted_folders.md` has the section "Drag photos to a folder" and the command.
  The command reference is a pull request of alcedo-skills.

**Changes to the plan and details that the plan did not give**

- `StartMoveMountedPhotos` takes the mount id and the element id of the destination folder, not
  a row id. Automation has a folder id of `library.folders` and no row id. The entry of QML
  reads both values from the row. The automation command reads the mount of the folder from
  `AlbumBrowseService::ListFolderTree`.
- The rule "the row is not the home folder of the photo" reads the folder of the loaded Library
  row of the photo (`AlbumItem::folder_id`). The controller has no read of the home folder on the
  UI thread, and a storage read for each row under the pointer can wait for a scan. In the view
  of a mounted folder, that folder is the home folder. In a view of more than one folder (All
  Photos, a collection), the home folder also answers `move`; the drop there changes nothing
  (`kAlreadyInFolder`) and shows no message.
- A photo with the reason `kAlreadyInFolder` has no message: it is in the folder that the user
  chose.
- A locked photo has the message `%1 photos stay while a task changes them.` and the reason
  `locked` in automation. Section 2.3 had no row for it.
- Each message has a form for one file or photo, as the messages of the delete have.
- The done step calls no `MountScanCoordinator::ReloadMounts`: a move adds and removes no mount.
  `RefreshImageCounts` reads the mount states and the counts.
- `library.mount.move` answers a result also when no photo moved. `failed` gives each reason.
- The new case of `MountScanCoordinatorTest` has the name `AMountOperationWaitsForTheRunningScan`:
  the coordinator runs each mount operation the same way, and the case runs no move.
- The helpers `MountTripAndFindPhotos` and `ImportOrdinaryPhoto` moved from the delete cases to
  `tests/ui/mounted_library_fixture.hpp`.

**Primary success call chain**

```text
photo drag -> PhotoDropArea: folders.PhotoDropAction -> "move" -> release
  -> ImageActionsController.runPhotoDrop -> FolderController::MoveMountedPhotos
  -> StartMoveMountedPhotos -> MountScanCoordinator::RunMountOperation
  -> worker: MountService::MoveFiles
  -> UI thread: selection prune, RequestLibraryContentRefresh, RefreshImageCounts,
     SaveProjectState, RequestScan(kDirectoryChange)
  -> MountedPhotoMoveFinished("Moved 12 photos.") -> snackbar
```

**Primary failure call chain**

```text
MountService::MoveFiles -> failures {kNameTaken x 2}, element_ids {10 photos}
  -> the done step runs for the 10 photos; the scan is requested
  -> MountedPhotoMoveFinished("Moved 10 photos. 2 files stay: the folder has a file with the
     same name.")
  -> the two photos stay in their folder, present

MountService::MoveFiles throws MountOperationError (offline mount, removed folder, storage)
  -> no Library refresh; the scan is requested
  -> ReportMountCommand: status line and error record; MountedPhotoMoveFinished(error text)
```

**What was proven (executed tests)**

| Case | Verifies | Result |
| --- | --- | --- |
| `FolderControllerMountTest.PhotoDropActionMovesToAnotherFolderOfTheMountOfThePhoto` | `move` for the mount root and a mounted folder; an empty text for the folder that shows the photo | PASS |
| `FolderControllerMountTest.PhotoDropActionRefusesTheHomeFolderAnotherMountAnOfflineMountAndAnOrdinaryPhoto` | An empty text for the library root, a row id of no row, the element id 0, a folder of another mount, an ordinary photo, the shown folder, and an offline mount | PASS |
| `FolderControllerMountTest.MoveMountedPhotosMovesTheFileAndKeepsThePhoto` | The file is in the destination directory; the element ids of the mount are equal; the row count of the destination changed; a scan changes nothing | PASS |
| `FolderControllerMountTest.MoveToATakenNameReportsTheFileAndKeepsBothPhotos` | The message of a taken name; both files and both photos stay | PASS |
| `FolderControllerMountTest.MoveIsRefusedWhileAnImportRuns` | The refusal text; no file moved; no end signal | PASS |
| `FolderControllerMountTest.MoveRequestsAScanOfTheMount` | The scan after the move of the last photo of a folder removes the mounted folder | PASS |
| `FolderControllerMountTest.MoveTakesThePhotoOutOfTheSelectionOfItsMountedFolderOnly` | The selection of All Photos keeps a moved photo; the selection of a mounted folder loses it | PASS |
| `MountedPhotoMoveMessagesTest.EachResultOfAMoveHasItsMessage` | Each message of section 2.3, its order, the form for one, and no message for `kAlreadyInFolder` | PASS |
| `AutomationLibraryCommandsTest.MountMoveReturnsTheMovedIdsAndTheFailureReasons` | `moved_ids`; `already_in_folder` and `not_in_mount` in `failed`; the files; the counts after the scan | PASS |
| `AutomationLibraryCommandsTest.MountMoveRejectsAFolderThatIsNotMounted` | `folder_not_mounted`, `unknown_folder`, and the parameter error of the folder id 0; no file moved | PASS |
| `MountScanCoordinatorTest.AMountOperationWaitsForTheRunningScan` | An operation that is given during a scan starts after that scan | PASS |

Commands (Windows 11, `win_debug`, exit code 0 for each):

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target FolderControllerMountTest AutomationLibraryCommandsTest MountScanCoordinatorTest AlbumBackendImageDeleteTest
ctest --test-dir build/debug -R "FolderControllerMountTest|MountScanCoordinatorTest|AlbumBackendImageDeleteTest" -j 2
ctest --test-dir build/debug -R "FolderControllerMountTest|AutomationLibraryCommandsTest" -j 2
```

Results: the first `ctest` command ran 83 cases. 81 passed; the two failures were wrong
expectations of two new cases (the row of a mount root counts each photo of the mount). After
the correction, the second command ran 53 cases and 53 passed (the binary `FolderControllerMountTest` 22
with the two corrected cases, `AutomationLibraryCommandsTest` 31).
`AlbumBackendImageDeleteTest` ran because its helpers moved to the shared fixture.

**Checklist / exit condition:** two of three boxes. The check in the application by the user is
open.

**Diff size:** about 1250 lines with this record (1031 added and 72 removed in 17 files, of
which 112 lines are translation entries and 42 removed lines are the moved test helpers). The
expected range was 700 to 1200 lines.

**Residual gaps**

- The drop itself has no executed test: `runPhotoDrop` with the action `move`, the move cursor,
  and the snackbar. Pure UI input has no automated test (`AGENTS.md`). The user checks them.
- No executed test locks a photo with a task, and no test gives the entry of QML an agent that
  has control. `MountedPhotoMoveMessagesTest` covers the message of a locked photo.
- No executed test makes `MoveFiles` throw in the controller. The error cases of the service are
  in `MountServiceFileOperationTest` (FO2).
- A moved photo that the editor has open was not checked in the application.
- The cases ran on Windows only. macOS and Linux did not build the phase.
- The full suite did not run.

---

### FO6. The directory command and the folder move in the mount service

**Objective and deliverables**

`MoveSourceDirectoryExclusive` moves a directory on Windows, macOS, and Linux and never replaces
or merges. `MountService::MoveFolder` moves a mounted folder to another folder of its mount: the
directory on the disk, the folder element, and the recorded path of each photo of the folder
(section 2.3a). A reviewer can observe both through the named tests. No user interface changes.

**Inputs and prerequisites**

FO2 (the port, `MountFileOperationRun`, the fixtures). The measurements of section 4.4.
`.agents/skills/alcedo-storage` when the work reads or changes a store.

**Modules, files, and APIs**

- `include/utils/file/source_file_commands.hpp`, `utils/file/source_file_commands.cpp`:
  `MoveSourceDirectoryExclusive`, with the platform branches of the file move.
- `include/app/mount_file_operation.hpp`, `app/mount_file_operation.cpp`: the port member
  `move_directory_exclusive`, the types of section 5.2, and `MountFileOperationRun::MoveFolder`.
- `include/app/mount_tree.hpp`, `app/mount_tree.cpp`: `MoveMountFolder`.
- `include/app/sleeve_service.hpp`, `app/sleeve_service.cpp`: `MoveMountFolder` with the sync.
- `include/app/mount_service.hpp`, `app/mount_service.cpp`: `MoveFolder` and
  `ReadFileIdsBelowFolder`, with the operation lock, the mount read, and the volume check of
  `MoveFiles`.
- `tests/utils/source_file_commands_test.cpp`, `tests/app/mount_tree_test.cpp`,
  `tests/app/mount_service_folder_move_test.cpp`
  (proposed).

**Data rules and invariants**

- The command runs only for a path below the root directory of the mount, and the destination is
  below the same root directory.
- `kAlreadyInFolder`: the destination folder is the parent of the folder. `kIntoOwnSubtree`: the
  destination is the folder or a folder below it. Both come before each read of the disk.
- `kFolderChanged`: the path of the folder is absent, is no directory, or is a link.
- `kNameTaken` with no command: the destination folder of the library has a child folder with the
  name of the folder (FP20). The comparison of the names is the comparison of the folder names of
  the tree.
- The directory of the destination folder must exist: else `kDirectoryUnreachable`, as
  `MoveFiles` answers.
- The apply step runs only for the answer `kMoved` with a read that shows no entry at the old
  path and a directory at the new path (FP22). Each other combination gives `kFolderStays`, or the
  status of the answer (`kNameTaken`, `kOtherVolume`), and changes no library data.
- The apply step moves the folder element first. Then it writes `Image.image_path` of each file of
  `ReadFileLocationsOfMount` whose path is below the old directory, present or missing, with
  `WriteMountImageLocations`. It writes no source record and reads no file.
- A file of the mount whose recorded path is not below the root directory keeps its path. The
  scan places it.
- `MoveFolder` requests no scan and invalidates no thumbnail. The caller requests the scan, as
  for `MoveFiles`.
- No stored intent (FP3). No new table, column, or project file version.

**Implementation steps**

1. Measure the exclusive rename of a directory on macOS (APFS, exFAT, FAT32) and on Linux (ext4)
   with the cases of section 4.4, and on one network share on Windows when one is available.
   Record each result in section 4.4. Record an unavailable volume as unavailable. Stop when a
   platform merges or replaces a directory through the exclusive call.
2. Add `MoveSourceDirectoryExclusive`. It refuses a path that is no directory and a path that is
   a link, and it writes the platform error of a failure to the log. On a volume that refuses the
   exclusive rename (`ENOTSUP`, `EINVAL`), it follows FP6: read the destination name, then the
   plain rename. Record in the header comment what the plain rename does for an existing empty
   directory on that platform.
3. Add the port member and its default.
4. Add `MoveMountFolder` and the service function with the sync. The function reads the folders
   with `ReadMountFolders` and calls `FileSystem::MoveFolder`.
5. Add `MountFileOperationRun::MoveFolder` with the order of section 2.3a, and
   `MountService::MoveFolder`.
6. Add `MountService::ReadFileIdsBelowFolder`.
7. Measure `MoveFolder` for a folder with 5000 photos in a debug build and record the time of the
   apply step in the completion record. The value is evidence; this plan sets no limit for it.

The step must not change the comparison of the scan, `ApplyMountChanges`, or the checks of
`SleeveServiceImpl::MoveFolder`.

**Primary success call chain**

```text
MountService::MoveFolder (operation lock)
  -> mount record, volume check, folders of the mount
  -> MountFileOperationRun::MoveFolder
       checks: own subtree, parent, name in the destination folder, directory and no link
       -> commands.move_directory_exclusive(old path, new path) -> kMoved
       -> read: no entry at the old path, a directory at the new path
       -> SleeveServiceImpl::MoveMountFolder -> sync
       -> WriteMountImageLocations for each file below the old directory
  -> MountFolderMoveResult {kMoved, photo_count}
```

**Primary failure and restore call chain**

```text
commands.move_directory_exclusive -> kFailed (an open file below the directory, Windows error 5)
  -> read: a directory at the old path
  -> no tree write, no path write
  -> MountFolderMoveResult {kFolderStays, 0}; the folder, its photos, and the disk are unchanged
```

**Tests and evidence**

- `SourceFileCommandsTest`:
  - `DirectoryMoveTakesEachEntryToTheNewPath`.
  - `DirectoryMoveRefusesATakenName`: an empty directory, a directory with a file, and a file as
    the destination; each entry stays.
  - `DirectoryMoveRefusesALink`: a symbolic link, and a junction on Windows; the named directory
    stays.
  - `DirectoryMoveReportsAnOpenFileBelowTheDirectory` (Windows): `kFailed`, the directory stays.
  - `DirectoryMoveRefusesAFile`.
- `MountTreeTest`: `MoveMountFolderKeepsTheElementItsChildFoldersAndItsLinks`;
  `MoveMountFolderRefusesANameOfTheDestinationFolder`.
- `MountServiceFolderMoveTest`:
  - `MoveFolderMovesTheDirectoryAndKeepsTheFolderAndThePhotos`: the files are at the new path;
    the element ids of the folder, of a child folder, and of the photos are equal;
    `Image.image_path` has the new directory; the source records are equal.
  - `MoveFolderTakesTheMissingPhotosOfTheFolder`: the photo stays missing, with the new path.
  - `MoveFolderTakesTheFilesThatAreNoPhotos`.
  - `MoveFolderToTheMountRoot`.
  - `MoveFolderRefusesATakenDirectoryName`: no merge; each file stays.
  - `MoveFolderRefusesANameOfAFolderWithOnlyMissingPhotos`: no command runs.
  - `MoveFolderRefusesItsOwnSubtreeAndItsParent`.
  - `MoveFolderRefusesTheMountRootAndAFolderOfAnotherMount`: `kFolderNotInMount`.
  - `MoveFolderLeavesTheLibraryWhenTheCommandFails`: a port that fails.
  - `MoveFolderLeavesTheLibraryWhenTheCommandAnswersMovedAndTheDirectoryStays`: a port that
    answers `kMoved` and moves nothing.
  - `MoveFolderReportsADirectoryThatIsGone`: `kFolderChanged`, no command.
  - `AScanAfterAFolderMoveChangesNothing`: the change list is empty and reads no fingerprint.
  - `AScanCompletesAFolderMoveWhoseApplyStepDidNotRun`: a port that moves the directory, and an
    apply step that the test does not run through `MoveFolder`; the photos keep their element
    ids after the scan.
  - `MoveFolderWithAChangedFileKeepsThePhotoAndTheScanReportsTheChange`.
  - `ReopenAfterAFolderMoveShowsTheNewPaths`.
  - `ReadFileIdsBelowFolderGivesThePhotosOfTheFolderAndOfItsChildFolders`.

**Build and run commands**

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target SourceFileCommandsTest MountTreeTest MountServiceTest
ctest --test-dir build/debug -R 'SourceFileCommandsTest|MountServiceFolderMoveTest|MountTreeTest' --output-on-failure
```

The macOS and Linux runs of `SourceFileCommandsTest` use the wrappers of FO1.

**Exit criteria**

- [x] Section 4.4 has the measured results of macOS and Linux, or the record "unavailable".
- [x] Each test above is discovered and passes on Windows.
- [x] `SourceFileCommandsTest` passes on macOS and Linux, or the platform is recorded as
      unavailable.
- [x] The completion record has the time of the apply step for 5000 photos.

**Expected diff**

900 to 1400 lines.

##### Phase FO6 completion record (2026-12-20)

**Status:** partial. The directory command, the port member, `MoveMountFolder`,
`MountService::MoveFolder`, and `MountService::ReadFileIdsBelowFolder` are implemented, and each
named test passes on macOS. The phase did not build and did not run on Windows: the user gave the
work to the Mac on 2026-12-20. Linux is recorded as unavailable for the project build; the
platform calls of Linux are measured (section 4.4).

Issue: #1635. Branch `feat/mount-folder-move`, on `docs/mounted-folder-move-plan` (`09b7a4e97`).

**Changed modules**

- `utils/file/source_file_commands`: `MoveSourceDirectoryExclusive`. The exclusive rename of the
  file command now takes the name of its command for the log line; the two commands share it.
- `app/mount_file_operation`: the port member `move_directory_exclusive`,
  `MountFolderMoveStatus`, `MountFolderMoveResult`, `MountFolderMoveRefusal`, and
  `MountFileOperationRun::MoveFolder`.
- `app/mount_tree`, `app/sleeve_service`: `MoveMountFolder`.
- `app/mount_service`: `MountFolderMoveRequest`, `MoveFolder`, `ReadFileIdsBelowFolder`, and the
  default of the port member.
- Tests: `tests/app/mount_service_folder_move_test.cpp` (new), cases in
  `tests/utils/source_file_commands_test.cpp` and `tests/app/mount_tree_test.cpp`, the directory
  command in `MountFileCommandProbe`. The directory link of the listing test (an NTFS junction
  on Windows, a symbolic link elsewhere) moved to `tests/support/directory_link.hpp`, because the
  command cases and the folder move cases need it too.

**Details that the phase decided**

- The two refusals `kIntoOwnSubtree` and `kAlreadyInFolder` are the function
  `MountFolderMoveRefusal` of the two relative paths. `MountService::MoveFolder` calls it before
  the volume check, so both come before each read of the disk, as the data rules of this phase
  require. The call chain of this section had them inside the run, after the volume check.
- The name check of FP20 reads `SleeveFolder::Contains` of the destination folder element: the
  comparison that `FileSystem::MoveFolder` runs in the apply step.
- `MoveFolder` throws `kDirectoryUnreachable` when the directory of the destination folder does
  not exist, as `MoveFiles` does. The service checks it before the run.
- A path that cannot be read counts neither as a directory nor as absent in the read of the two
  paths: the result is `kFolderStays`.
- `MoveMountFolder` builds the two sleeve paths as text (`/<root folder name>/<relative path>`).
  `operator/` of `std::filesystem::path` would read a root folder name such as `D:` as a drive
  on Windows.
- `ReadFileIdsBelowFolder` accepts the root folder and gives each photo that a folder of the
  mount holds. It takes no operation lock: it reads the tree only.
- The directory gets the name of the folder element below the destination directory. The folder
  name comes from the listing of the scan (Unicode NFC). A directory whose name on the disk has
  another normalization form gets the NFC form on a volume that keeps the bytes of a name. No
  test covers this case.
- The new recorded path of a file is the new directory plus the part of the listing form of its
  old path below the old directory, written by `WriteMountImageLocations`, as the scan writes a
  moved file.

**Primary success call chain**

```text
MountService::MoveFolder (operation lock)
  -> FindMount -> SleeveServiceImpl::ReadMountFolders: the two relative paths
  -> MountFolderMoveRefusal: not the folder, not below it, not its parent
  -> RequireReachableRoot (volume check) -> the directory of the destination folder exists
  -> MountFileOperationRun::MoveFolder
       -> SleeveFolder::Contains of the destination folder: the name is free
       -> the old path is a directory and no link
       -> commands.move_directory_exclusive(old path, new path) -> kMoved
       -> read: no entry at the old path, a directory at the new path
       -> SleeveServiceImpl::MoveMountFolder -> FileSystem::MoveFolder -> sync
       -> MountStore::ReadFileLocationsOfMount -> WriteMountImageLocations (one pool sync)
  -> MountFolderMoveResult {kMoved, photo_count}
```

**Primary failure call chain**

```text
commands.move_directory_exclusive -> kFailed, kNameTaken, or kOtherVolume
  -> read of the two paths
  -> no tree write, no path write
  -> MountFolderMoveResult {kFolderStays, kNameTaken, or kOtherVolume; 0}

commands.move_directory_exclusive -> kMoved, and the directory is at the old path
  -> MountFolderMoveResult {kFolderStays, 0}; the library is unchanged

a command that moved the directory, with no apply step (the application stopped)
  -> the next scan pairs each file by its fingerprint: each photo keeps its element;
     the folder gets a new element

SleeveServiceImpl::MoveMountFolder or WriteMountImageLocations fails
  -> MountOperationError(kStorageFailure); the directory stays moved; the scan reads the disk
```

**What was proven (executed tests, macOS)**

| Case | Verifies | Result |
| --- | --- | --- |
| `SourceFileCommandsTest.DirectoryMoveTakesEachEntryToTheNewPath` | Each file, the child directory, and an empty child directory are at the new path; the modification time of a file is equal | PASS |
| `SourceFileCommandsTest.DirectoryMoveRefusesATakenName` | `kNameTaken` for an empty directory, a directory with a file, and a file; each entry stays; no merge | PASS |
| `SourceFileCommandsTest.DirectoryMoveRefusesALink` | `kFailed` for a symbolic link; the link and the named directory stay | PASS |
| `SourceFileCommandsTest.DirectoryMoveRefusesAFile` | `kFailed` for a file and for a missing path | PASS |
| `SourceFileCommandsTest.DirectoryMoveIntoItselfOrToAMissingDirectoryFailsAndKeepsIt` | `kFailed`; the directory stays; no directory is created (added case) | PASS |
| `SourceFileCommandsTest.DirectoryMoveReportsAnOpenFileBelowTheDirectory` | Windows only | not run |
| `MountTreeTest.MoveMountFolderKeepsTheElementItsChildFoldersAndItsLinks` | The element ids of the folder and of its child folder, the home link of each file, and the link of an ordinary collection, before and after a reopen; a move to the mount root | PASS |
| `MountTreeTest.MoveMountFolderRefusesANameOfTheDestinationFolder` | A throw for a held name, the own subtree, a directory with no folder, the mount root, and another mount id; the tree is unchanged after a reopen | PASS |
| `MountServiceFolderMoveTest.MoveFolderMovesTheDirectoryAndKeepsTheFolderAndThePhotos` | The files; the element ids of the folder, the child folder, and the photos; `Image.image_path`; equal source records; edit history, mark, and link; one directory command and no file command | PASS |
| `MountServiceFolderMoveTest.MoveFolderWithThePlatformCommandMovesTheDirectory` | The default of the port member is the platform command (added case) | PASS |
| `MountServiceFolderMoveTest.MoveFolderTakesTheMissingPhotosOfTheFolder` | The missing photo has the new path and stays missing; the scan after it reads no fingerprint | PASS |
| `MountServiceFolderMoveTest.MoveFolderTakesTheFilesThatAreNoPhotos` | A text file and a child directory with no image file are at the new path | PASS |
| `MountServiceFolderMoveTest.MoveFolderToTheMountRoot` | The folder is a child of the root folder with its element; a scan changes nothing | PASS |
| `MountServiceFolderMoveTest.MoveFolderRefusesATakenDirectoryName` | `kNameTaken` for an empty directory and for a directory with a file; the disk and the library are equal | PASS |
| `MountServiceFolderMoveTest.MoveFolderRefusesANameOfAFolderWithOnlyMissingPhotos` | `kNameTaken` with no command | PASS |
| `MountServiceFolderMoveTest.MoveFolderRefusesItsOwnSubtreeAndItsParent` | `kIntoOwnSubtree` and `kAlreadyInFolder`, also while the root directory is on another volume; no command | PASS |
| `MountServiceFolderMoveTest.MoveFolderRefusesTheMountRootAndAFolderOfAnotherMount` | `kFolderNotInMount` for three sources and three destinations; `kUnknownMount` | PASS |
| `MountServiceFolderMoveTest.MoveFolderRefusesAnUnreachableRootOrDestinationDirectory` | `kDirectoryUnreachable`; no command (added case) | PASS |
| `MountServiceFolderMoveTest.MoveFolderLeavesTheLibraryWhenTheCommandFails` | `kFolderStays`, `kNameTaken`, and `kOtherVolume` from the answer of a port that fails | PASS |
| `MountServiceFolderMoveTest.MoveFolderLeavesTheLibraryWhenTheCommandAnswersMovedAndTheDirectoryStays` | `kFolderStays`; also for an answer `kMoved` with a file at the new path | PASS |
| `MountServiceFolderMoveTest.MoveFolderReportsADirectoryThatIsGone` | `kFolderChanged` with no command for an absent path, a file, and a link | PASS |
| `MountServiceFolderMoveTest.AScanAfterAFolderMoveChangesNothing` | Each count of the scan is zero, and it reads no fingerprint | PASS |
| `MountServiceFolderMoveTest.AScanCompletesAFolderMoveWhoseApplyStepDidNotRun` | The scan reports two moved photos; the element ids, the edit history, and the mark are equal | PASS |
| `MountServiceFolderMoveTest.MoveFolderWithAChangedFileKeepsThePhotoAndTheScanReportsTheChange` | The photo moves with its element; the scan reports one file changed in place | PASS |
| `MountServiceFolderMoveTest.ReopenAfterAFolderMoveShowsTheNewPaths` | The folders, the photo states, and the source records after a reopen; each path has its file and each folder its directory | PASS |
| `MountServiceFolderMoveTest.ReadFileIdsBelowFolderGivesThePhotosOfTheFolderAndOfItsChildFolders` | A folder, a child folder, and the root folder, with a missing photo; `kFolderNotInMount`; `kUnknownMount` | PASS |

Commands (macOS 27.0.1, Apple Silicon, `build/macos-debug`, on the Mac of the user through SSH;
exit code 0 for each):

```text
cmake --build build/macos-debug -j 6 --target SourceFileCommandsTest SourceFileUtilsTest MountTreeTest MountServiceTest
build/macos-debug/altraw/tests/utils/SourceFileCommandsTest
build/macos-debug/altraw/tests/utils/SourceFileUtilsTest
build/macos-debug/altraw/tests/app/MountTreeTest
build/macos-debug/altraw/tests/app/MountServiceTest
ALTRAW_SOURCE_FILE_COMMANDS_TEST_ROOT=/Volumes/<image> SourceFileCommandsTest --gtest_filter='*Directory*:*Move*'
MountServiceTest --gtest_also_run_disabled_tests --gtest_filter='*DISABLED_ReportsTheTimeOfAFolderMoveWith5000Photos'
```

Results: `SourceFileCommandsTest` 17 of 17, `SourceFileUtilsTest` 22 of 22 (the listing cases
use the moved link function), `MountTreeTest` 16 of 16, `MountServiceTest` 75 of 75 (the scan
cases, the file operation cases of FO2, and 18 cases of `MountServiceFolderMoveTest`). The
directory command cases and the move cases of `SourceFileCommandsTest` also ran on disk images
with exFAT, FAT32, and HFS+: 13 of 13 on each. On exFAT the directory command takes the
`lstat` and `rename()` steps.

**Performance evidence (step 7)**

`MountServiceFolderMoveTest.DISABLED_ReportsTheTimeOfAFolderMoveWith5000Photos`, debug build,
APFS, one run: `MoveFolder` for a folder with 5000 photos took 7562 ms, of which the directory
command took 0.8 ms. The apply step, the tree write and the write of 5000 `Image.image_path`
values, is the rest. The scan after it changed nothing. The operation lock holds the scans of
the mount for that time. This is the risk of section 12: a storage function that writes the
paths in one statement is not part of FO6 (the finding is in the backlog of #1620).

**Checklist / exit condition:** three of four boxes. The Windows run is open.

**Diff size:** 1445 added and 91 removed lines in 17 files without this record, of which 55
removed lines are the moved link function. 951 added lines are tests. The count is over
the estimate of 900 to 1400 lines and under the stop limit of 2000 lines (section 12).

**Residual gaps**

- The phase did not build and did not run on Windows. Open there: the build of the four
  targets, each case above, `DirectoryMoveReportsAnOpenFileBelowTheDirectory`, and the junction
  branch of `DirectoryMoveRefusesALink` and of `MoveFolderReportsADirectoryThatIsGone`.
- Linux did not build the phase. The platform calls of Linux are measured with a separate
  program (section 4.4).
- A network share on Windows is not measured.
- No executed test makes the tree write or the path write fail after the command
  (`kStorageFailure`). `AScanCompletesAFolderMoveWhoseApplyStepDidNotRun` covers the state that
  such a failure leaves before the tree write.
- No test covers a directory whose name on the disk is not in Unicode NFC.
- The time for 5000 photos is one run of a debug build.
- The full suite did not run.

**Windows run (2026-12-20, after the record above)**

The four targets built in `build/debug` (`win_debug`, MSVC) from the branch of FO7, which has
the commits of this phase. Results: `SourceFileCommandsTest` 16 pass and 3 are skipped,
`SourceFileUtilsTest` 21 pass and 1 is skipped, `MountTreeTest` 16 of 16, `MountServiceTest` 75
of 75. `DirectoryMoveReportsAnOpenFileBelowTheDirectory` passes: `MoveFileExW` answers error 5
while a file below the directory is open. `DirectoryMoveRefusesALink` and
`MoveFolderReportsADirectoryThatIsGone` pass with their junction branch. The skipped cases are
no cases of this phase: three need a symbolic link, which the account cannot create, and one
needs the Recycle Bin, which is disabled on the volume. The exit box of the Windows run is
ticked. The first residual gap above is closed. The other gaps stay.

---

### FO7. Move a folder by a drag of its row, and `library.mount.move_folder`

**Objective and deliverables**

A drag of a mounted row of the Collections panel to another row of its mount moves the folder
(section 2.3a). `library.mount.move_folder` moves a folder. `docs/mounted_folders.md` describes
the folder move and its limits.

**Inputs and prerequisites**

FO5 and FO6. `.agents/skills/alcedo-qml-ui/SKILL.md`.

**Modules, files, and APIs**

- `include/ui/alcedo_main/album_backend/folder_controller.hpp`, `folder_controller_mount.cpp`:
  `StartMoveMountedFolder`, `MoveMountedFolder`, and the signal `MountedFolderMoveFinished` with
  its lower-case twin, as the photo move has.
- `mounted_folder_move.hpp`, `mounted_folder_move.cpp` (proposed): `MountFolderMoveStatusName`
  and `MountedFolderMoveMessage`.
- `ui/alcedo_main/qml/CollectionsPanel.qml`: the press handler, `canDropOn`, and `finishDrag`.
- `ui/alcedo_main/qml/ImageActionsController.qml`: the `Connections` of the photo move shows the
  message of the folder move too.
- `ui/alcedo_main/automation/commands/mount_commands.cpp`: `library.mount.move_folder`.
- `ui/alcedo_main/i18n/alcedo_main_zh_CN.ts`, `alcedo_main_en.ts`: the six messages, by hand.
- `docs/mounted_folders.md`; the command reference of alcedo-skills.

**Data rules and invariants**

- The drag starts for a row with a mount id that is no mount root and whose mount is not offline,
  and for each row that starts it today.
- `canDropOn` for a mounted source: the destination has the mount id of the source; it is not the
  parent of the source; it is not the source or a row below it. For an ordinary source the rule of
  today stays, so an ordinary collection does not move into a mount and a mounted folder does not
  move into a collection.
- `StartMoveMountedFolder` uses `MountCommandRefusal` and `UserStateChangeRefusal`, as
  `StartMoveMountedPhotos` does. It answers a refusal text for the mount root, an offline mount,
  and a folder of another mount.
- The lock read runs on the UI thread between the two operations of section 5.5. One locked
  photo refuses the move, and no command runs.
- The done step on the UI thread, when the folder moved: reload the folder tree and the counts,
  refresh the library content, save the project state. It requests a scan of the mount for each
  result, also for a failure. Then it emits the message.
- The shown folder stays the shown folder: its element id did not change.
- `finishDrag` expands the destination row and shows the moved row after the message of a move
  arrived. The command is asynchronous, so the boolean result of today is not used for a mounted
  source.
- `library.mount.move_folder` parameters: `folder_id` (required), `parent_folder_id` (required).
  Result: `moved` (boolean), `reason` (`already_in_folder`, `into_own_subtree`, `name_taken`,
  `other_volume`, `folder_changed`, `folder_stays`, `photo_locked`; absent when `moved` is true),
  `folder_id`, `photo_count`, `message`. Error -32002 with `folder_not_mounted`,
  `unknown_folder`, or `folder_not_in_mount`.

**Implementation steps**

1. Add `StartMoveMountedFolder` with the two operations and the lock read between them.
2. Add `MoveMountedFolder`, the status names, and the messages.
3. Change the press handler, `canDropOn`, and `finishDrag` of the Collections panel.
4. Show the message in the Library.
5. Add the automation command with its schemas.
6. Update the translations and the user document: a section "Move a folder", the rule list of
   mounted collections, and the command in the Automation section. Open the pull request for the
   command reference of alcedo-skills.

The step must not change the drag of ordinary collections, the photo drag, or
`library.folder.move`.

**Primary success call chain**

```text
press and drag of a mounted row -> CollectionsPanel.canDropOn -> release on a row of the mount
  -> finishDrag -> FolderController::MoveMountedFolder -> StartMoveMountedFolder
  -> worker: MountService::ReadFileIdsBelowFolder
  -> UI thread: no lock
  -> worker: MountService::MoveFolder -> kMoved
  -> UI thread: folder tree, counts, content refresh, SaveProjectState, RequestScan
  -> snackbar "Moved the folder "Day 1"."; the destination row is expanded
```

**Primary failure and restore call chain**

```text
MountService::MoveFolder -> kNameTaken
  -> UI thread: RequestScan
  -> snackbar "The folder "Day 1" stays: the destination has a folder with the same name."
  -> the tree, the photos, and the disk are unchanged
```

**Tests and evidence**

- `FolderControllerMountTest`, with `tests/ui/mounted_library_fixture.hpp`:
  - `MoveMountedFolderMovesTheDirectoryAndKeepsTheRowId`: the directory is at the new path; the
    row of the folder has the destination as its parent and its element id; the photo counts of
    the rows are equal.
  - `MoveMountedFolderKeepsTheShownFolder`.
  - `MoveMountedFolderToATakenNameReportsTheFolderAndChangesNothing`.
  - `MoveMountedFolderIsRefusedForAMountRootAnotherMountAndAnOfflineMount`.
  - `MoveMountedFolderIsRefusedWhileAnImportRuns`.
  - `MoveMountedFolderIsRefusedWhileATaskLocksAPhotoOfTheFolder`: no command runs.
  - `MoveMountedFolderRequestsAScanOfTheMount`.
- `MountedFolderMoveMessagesTest`: `EachResultOfAFolderMoveHasItsMessage`.
- `AutomationLibraryCommandsTest`:
  - `MountMoveFolderReturnsTheFolderAndThePhotoCount`.
  - `MountMoveFolderReturnsTheReasonOfAFolderThatStays`.
  - `MountMoveFolderRejectsAFolderThatIsNotMounted`.
  - `FolderMoveStillRefusesAMountedFolder`, when no current case states it.
- The rules of `canDropOn` are QML with no backend call; they get no test (no test for a pure UI
  change). The user checks them in the application.
- The user checks on Windows and macOS: the drag of a folder, the messages, a move while the
  Library shows the folder, and a move of a folder with a photo that is open in the editor.

**Build and run commands**

```text
cmd /c scripts\msvc_env.cmd --build --preset win_debug --parallel 4 --target FolderControllerMountTest AutomationLibraryCommandsTest
ctest --test-dir build/debug -R 'FolderControllerMountTest|MountedFolderMoveMessagesTest|AutomationLibraryCommandsTest' --output-on-failure
```

**Exit criteria**

- [x] Each test above is discovered and passes.
- [ ] The user confirmed the drag of a folder and the messages in the application.
- [x] `docs/mounted_folders.md` describes the folder move and its limits (one mount, no merge, no
      move while a file of the folder is open).

**Expected diff**

700 to 1200 lines.

**Completion record**

**Status:** implemented on 2026-12-20 (issue #1637), built and tested on macOS only. The
Windows build, the Windows run, and the check by the user in the application are open.

**What changed**

- `include/ui/alcedo_main/album_backend/mounted_folder_move.hpp`,
  `ui/alcedo_main/album_backend/mounted_folder_move.cpp` (new): `MountedFolderMove` (the result of
  the service plus `photo_locked`), `MountedFolderMoveReasonName`, `MountedFolderMoveMessage`.
- `folder_controller.hpp`, `folder_controller_mount.cpp`: `StartMoveMountedFolder`,
  `RunMountedFolderMove`, `MoveMountedFolder`, the signal `MountedFolderMoveFinished` with its
  lower-case twin.
- `folder_controller.cpp`: `ReloadTreeOfMovedFolder` and `FolderPathOfElement`. The rename and
  the move of an ordinary folder call `ReloadTreeOfMovedFolder` too; their behavior is equal.
- `ui/alcedo_main/qml/CollectionsPanel.qml`: `canDragRow`, the mounted branch of `canDropOn` and
  of `finishDrag`, `revealMovedFolder`.
- `ui/alcedo_main/qml/ImageActionsController.qml`: the message of the folder move.
- `ui/alcedo_main/automation/commands/mount_commands.cpp`: `library.mount.move_folder`.
- `ui/alcedo_main/i18n/alcedo_main_zh_CN.ts`, `alcedo_main_en.ts`: six messages, by hand.
- `docs/mounted_folders.md`: the section "Move a folder", the rule list, the Automation section.
- The command reference: a pull request of alcedo-skills on the branch of the reference of
  `library.mount.move`.

**Decisions made in the implementation**

- The reason names are a function of the UI result: `MountedFolderMoveReasonName(move)`, not
  `MountFolderMoveStatusName(status)`. `photo_locked` is a reason and no status of the service.
- `UserStateChangeRefusal` is read in `MoveMountedFolder`, the command of the user, as
  `MoveMountedPhotos` does. `StartMoveMountedFolder` reads `MountCommandRefusal`, so the
  automation command is refused for the same states as the other mount commands.
- `StartMoveMountedFolder` answers a refusal text from the mount summary and the folder tree with
  no worker operation: an offline mount ("The folder cannot be reached."), the root folder as the
  source, and a folder of no mount ("The folder is not in this mounted folder."). A destination of
  another mount passes to the service, which answers `kFolderNotInMount`.
- The scan of the mount is requested when `MoveFolder` ran, for each result. A refusal before it
  (a task lock, a refusal text) ran no command and requests no scan.
- The message is empty for `kAlreadyInFolder` and `kIntoOwnSubtree`: the panel gives no drop
  target for the two cases. The automation result has the reason and an empty message.
- `MountedFolderMoveFinished(message, moved, folderElementId, destinationElementId)` carries the
  two element ids. The panel expands the destination row and scrolls to the moved row when the
  next list of rows has the row below the destination.
- `library.mount.move_folder` reads the folder tree before the command: `folder_not_mounted` for
  a folder of no mount; `folder_not_in_mount` for a mount root as `folder_id` and for a
  `parent_folder_id` of another mount or of no mount. Equal ids pass to the service
  (`into_own_subtree`).
- The case `FolderMoveStillRefusesAMountedFolder` is no separate case:
  `MountMoveFolderRejectsAFolderThatIsNotMounted` also asserts that `library.folder.move` answers
  `mounted_folder_structure_is_read_only` and that the directory stays.
- A mounted row counts the photos of its folder and of the folders below it. After the move, the
  count of the destination row is larger by the count of the moved row. The planned text "the
  photo counts of the rows are equal" applies to the moved row and to the root row.

**Primary success call chain**

```text
press and drag of a mounted row (CollectionsPanel.canDragRow) -> canDropOn: a row of the mount
  -> release -> finishDrag -> FolderController::MoveMountedFolder
  -> UserStateChangeRefusal: none -> StartMoveMountedFolder -> MountCommandRefusal: none
  -> MountScanCoordinator::RunMountOperation
       worker: MountService::ReadFileIdsBelowFolder
       UI thread: InteractionPolicyController::DeleteImageRefusal of each photo: none
  -> RunMountedFolderMove -> MountScanCoordinator::RunMountOperation
       worker: MountService::MoveFolder -> kMoved
       UI thread: ReloadTreeOfMovedFolder (the shown path is mapped to the new path)
         -> RequestLibraryContentRefresh -> SaveProjectState -> RequestScan(kDirectoryChange)
  -> MountedFolderMoveFinished("Moved the folder "Day1".", true, folder element, destination)
  -> ImageActionsController: snackbar; CollectionsPanel.revealMovedFolder
```

**Primary failure call chain**

```text
MountService::MoveFolder -> kNameTaken
  -> UI thread: RequestScan(kDirectoryChange); no tree read, no save
  -> MountedFolderMoveFinished("The folder "Day1" stays: the destination has a folder with the
     same name.", false, ...)

DeleteImageRefusal of one photo below the folder -> photo_locked
  -> no MoveFolder, no scan request
  -> "The folder "Day1" stays while a task changes its photos."
```

**What was proven (executed tests, macOS)**

| Case | Verifies | Result |
| --- | --- | --- |
| `MountedFolderMoveMessagesTest.EachResultOfAFolderMoveHasItsMessage` | The message and the reason name of each result; the empty message of two results | PASS |
| `FolderControllerMountTest.MoveMountedFolderMovesTheDirectoryAndKeepsTheRowId` | The directory with a file that is no photo is at the new path; the element ids of the rows; the parent of the moved row; the counts; the element ids of the photos; the Library shows the photo; a scan changes nothing | PASS |
| `FolderControllerMountTest.MoveMountedFolderKeepsTheShownFolder` | The shown folder and its photo after the tree read | PASS |
| `FolderControllerMountTest.MoveMountedFolderToATakenNameReportsTheFolderAndChangesNothing` | The message; the rows and the disk are equal | PASS |
| `FolderControllerMountTest.MoveMountedFolderIsRefusedForAMountRootAnotherMountAndAnOfflineMount` | Three refusals; the disk is equal | PASS |
| `FolderControllerMountTest.MoveMountedFolderIsRefusedWhileAnImportRuns` | The refusal of `UserStateChangeRefusal` | PASS |
| `FolderControllerMountTest.MoveMountedFolderIsRefusedWhileATaskLocksAPhotoOfTheFolder` | The message; no directory command ran | PASS |
| `FolderControllerMountTest.MoveMountedFolderRequestsAScanOfTheMount` | A command that puts the directory elsewhere: the scan after the move finds the photos | PASS |
| `AutomationLibraryCommandsTest.MountMoveFolderReturnsTheFolderAndThePhotoCount` | `moved`, `folder_id`, `photo_count`, `message`; the directory | PASS |
| `AutomationLibraryCommandsTest.MountMoveFolderReturnsTheReasonOfAFolderThatStays` | `reason` for a taken name, the parent of the folder, and the own subtree; the empty message of the last two | PASS |
| `AutomationLibraryCommandsTest.MountMoveFolderRejectsAFolderThatIsNotMounted` | `folder_not_mounted`, `folder_not_in_mount`, `unknown_folder`; the refusal of `library.folder.move` | PASS |

Commands (macOS 27.0.1, Apple Silicon, `build/macos-debug`, on the Mac of the user through SSH):

```text
cmake --build build/macos-debug -j 6 --target FolderControllerMountTest AutomationLibraryCommandsTest
QT_QPA_PLATFORM=offscreen FolderControllerMountTest --gtest_filter='FolderControllerMountTest.*:MountedFolderMoveMessagesTest.*:MountedPhotoMoveMessagesTest.*:MountCommandErrorRecordTest.*'
QT_QPA_PLATFORM=offscreen AutomationLibraryCommandsTest --gtest_filter='AutomationLibraryCommandsTest.*'
```

Results: the build has exit code 0. `FolderControllerMountTest` binary: 29 of 30 pass.
`AutomationLibraryCommandsTest`: 33 of 34 pass. The two cases that fail are no cases of this
phase: `FolderControllerMountTest.ScanThatOnlyRenamesTheVolumeSavesTheProjectFile` and
`AutomationLibraryCommandsTest.MountAndSyncWithoutWaitReturnTheTaskOfTheScan`. Each needs a
project save that passes. The debug build of the Mac links Homebrew DuckDB 1.4.0, and each
project save fails there ("The version string 'v1.5.0' is not a known DuckDB version", #1609).
The two cases did not run on a build with DuckDB 1.5.0 in this phase.

**Checklist / exit condition:** one of three boxes. The tests passed on macOS only, and the user
check is open.

**Diff size:** 1117 added and 19 removed lines in 15 files without this record, of which 508
added lines are tests. The count is in the estimate of 700 to 1200 lines.

**Residual gaps**

- The phase did not build and did not run on Windows or Linux.
- No executed test covers the QML of the Collections panel: the start of the drag, `canDropOn`,
  and the reveal of the moved row. The user checks them in the application.
- The user check is open: the drag of a folder, the messages, a move while the Library shows the
  folder, and a move of a folder with a photo that is open in the editor (the stop condition of
  section 12 for Windows).
- `kOtherVolume`, `kFolderChanged`, and `kFolderStays` have a message test and the service tests
  of FO6; no album backend case makes the service answer them.
- The two cases that need a project save did not pass on the Mac (DuckDB 1.4.0).
- `AutomationReferenceDocsTest` and the full suite did not run.

**Windows run (2026-12-20, after the record above)**

`FolderControllerMountTest` and `AutomationLibraryCommandsTest` built in `build/debug`
(`win_debug`, MSVC). With the filters of the macOS run: `FolderControllerMountTest` binary 30 of
30, `AutomationLibraryCommandsTest` 34 of 34. Each of the eleven cases of the phase passes. The
two cases that fail on the Mac for the DuckDB version pass on Windows. Two of three exit boxes
are ticked: the user check is open. Linux did not build the phase.

---

## 9. Cross-phase acceptance matrix

| Behavior | Expected result | Phase |
| --- | --- | --- |
| Delete a mounted photo, box clear | The file is in the trash; the photo and its edit data are gone | FO2, FO3 |
| Delete a mounted photo, box checked | The file is gone from the disk; the photo and its edit data are gone | FO2, FO3 |
| Delete on a drive with no trash, box clear | The file and the photo stay; the message names the check box | FO1, FO3 |
| Delete a file that another application changed | No command; the photo stays; the scan reads the file | FO2 |
| Delete a missing mounted photo | The photo is gone; no command | FO2, FO3 |
| Delete a selection with ordinary and mounted photos | The ordinary files stay; the mounted files are deleted | FO3 |
| Delete while the mount is offline | No command; the photos stay | FO2, FO3 |
| `library.delete` with no `mounted_files` | The mounted photo is in `skipped_ids`; the file stays | FO3 |
| Drag photos to an ordinary collection | The photos have a link to the collection; no file changed | FO4 |
| Drag from the space between tiles, or with a selection modifier | The rubber band selects, as before the plan | FO4 |
| Drag a photo to a mounted folder of another mount, or an ordinary photo to a mounted folder | The cursor shows "not allowed"; the drop changes nothing | FO4, FO5 |
| Drag a photo to another folder of its mount | The file is in the directory; the photo keeps its edits, marks, and links | FO2, FO5 |
| Drag to a folder that has the file name | The file stays; both photos are unchanged | FO1, FO2, FO5 |
| Move one of two files with equal content | The requested photo moves | FO2 |
| Move the last photo out of a folder | The scan after the move removes the mounted folder | FO5 |
| AltRaw stops between the command and the apply step | The next scan: a deleted file is a missing photo, a moved file is the same photo | FO2 |
| A scan after an operation | No change | FO2 |
| Reopen the project after an operation | Paths, states, and counts are equal to the disk | FO2 |
| A restored file from the trash | The scan imports it as a new photo with no edits | FO3, user document |
| Drag a mounted folder to another folder of its mount | The directory is at the new path with each entry; the folder, its child folders, and its photos keep their ids, edits, marks, and links | FO6, FO7 |
| Drag a mounted folder to the root row of its mount | The directory is in the root directory | FO6, FO7 |
| Drag a mounted folder to a folder that has a directory with the name | The folder stays; no file moved; no directory is merged | FO6, FO7 |
| Drag a mounted folder to a folder of the library that has a child folder with only missing photos and the name | The folder stays; no command ran | FO6 |
| Drag a mounted folder to another mount, to an ordinary collection, or below itself; drag a mount root | No destination highlight; the release changes nothing | FO7 |
| Move a folder with a missing photo | The photo stays missing in the moved folder | FO6 |
| Move a folder while a file of it is open (Windows) | The folder stays; the message names the two causes | FO6, FO7 |
| Move a folder while a task locks a photo of it | The folder stays; no command ran | FO7 |
| Move the shown folder | The Library still shows the folder and its photos | FO7 |
| A scan after a folder move | No change, and no fingerprint read | FO6 |
| AltRaw stops between the directory command and the apply step | The next scan pairs each photo by its fingerprint; each photo keeps its element and its edits | FO6 |
| Reopen the project after a folder move | The tree and the paths are equal to the disk | FO6 |
| `library.folder.move` for a mounted folder | The refusal of today; the directory stays | FO7 |

---

## 10. Repository rules that apply

- No fallback without authorization: the permanent delete runs only with the checked box (FD5,
  FP8). The steps of FP6 are a decision of this plan with its evidence.
- No new consistency mechanism: the plan adds no version, token, or stale-result check
  (section 2.5).
- Data updates go through the owner: `MountService` for mounted files, `SleeveServiceImpl` for
  the tree, `MountStore` for the source records.
- No duplicate data model: no stored intent, no copy of the mount state (FP3).
- SQL goes through duckorm inside storage. This plan adds no statement.
- Tests state the behavior that they verify. No test for a pure UI change.
- An agent runs targeted tests only, in `build/debug`, with `--parallel 4`.
- QML text follows `alcedo-qml-ui`. The warning text of section 2.1 is an approved exception to
  the rule against explanatory text (FD6).
- Translations are edited by hand. `lupdate` is not run.
- A problem found during the work becomes a GitHub issue.

---

## 11. Build and evidence rules

- Configure: `cmd /c scripts\msvc_env.cmd --preset win_debug -DCMAKE_PREFIX_PATH="D:/Qt/6.9.3/msvc2022_64/lib/cmake"`
  in PowerShell.
- Build: the named test targets of the phase, with `--parallel 4`.
- Tests: `ctest --test-dir build/debug -R '<pattern>'`. Confirm that CTest discovered the tests
  before a pass is reported.
- Register each new test with `alcedo_register_test_target`.
- A test writes its files to a temporary directory that it removes. A test that uses the real
  trash removes its item when the platform gives the location.
- FO1 runs on Windows, macOS, and Linux. Record an unavailable platform as unavailable. The same
  rule applies to the directory command of FO6.
- Temporary logs and scripts go to `build/tmp/<task_name>/`.

---

## 12. Risks and stop conditions

| Risk | Detection signal | Response |
| --- | --- | --- |
| `QFile::moveToTrash` reports success on Windows and the shell did not move the file | `DeleteFilesKeepsThePhotoWhoseFileStays`; the manual check on a network share | No library change (FD2). The message names the check box. |
| The trash of a removable drive on Windows deletes permanently without a report | The manual check of FO1 on a removable drive | Stop. Record the result. The trash command for that drive type needs a decision of the user. |
| The exclusive rename is unsupported on a volume, and another process creates the name between the read and the rename (FP6) | Cannot be detected | Accepted limit for exFAT on macOS and for a Linux file system without `RENAME_NOREPLACE`. Record it in the user document. |
| A handle of AltRaw without delete sharing blocks the command on Windows (`std::ifstream` of a decoder or a metadata read) | `kFileStays` for a photo that AltRaw reads at that time | The file stays, and the message is given. When the user check shows this for an idle photo, open an issue for the reader. |
| The modification time has a coarse resolution (FAT), so a changed file passes the check of FP4 | Cannot be detected | Accepted limit of the Mounted Folder Plan. |
| The comparison with the records of the request pairs a wrong record | `MoveFilesOfTwoPhotosWithOneFingerprintMovesTheRequestedPhoto` fails | Stop. Correct the comparison input before the phase continues. |
| A network volume delays the visibility of a change | A file that the read still finds after a successful command | The photo stays (`kFileStays`); the ordinary scan that follows reads the final state. |
| A phase passes 2000 lines | The diff count during the work | Stop. Split the phase. Update this plan. |
| A read of AltRaw (thumbnail, decode, fingerprint) holds a file of the folder open, and the folder move fails on Windows (section 4.4) | The user check of FO7: a move of a folder that the Library shows, with no task running | The folder stays, and the message is given. When the check shows the failure for an idle Library, stop: the release of the handles needs a design in this plan before FO7 ends. |
| The exclusive rename of a directory merges or replaces on a platform or a file system | The measurement of FO6 step 1; `DirectoryMoveRefusesATakenName` | Stop. The folder move is refused on that file system until the user decides. |
| The write of `Image.image_path` for a large folder takes long, and the operation lock holds the scans | The measurement of FO6 step 7 | Record the time. A storage function that writes the paths in one statement needs the Storage Query Boundary Plan; it is not part of FO6. |
| A task takes a photo of the folder between the lock read and the operation | Cannot be detected by the operation | The accepted limit of section 5.5, as for the photo move. |
| A folder element of the mount has a name that differs from its directory name (a state that no rule of the scan produces) | `MoveMountFolder` or the name check throws | Stop. Record the state. The scan owns the folder names. |

Stop implementation also when the source audit of section 4 no longer matches the branch, when an
operation needs a stored intent, or when a file command would run for a file outside the root
directory of its mount.

---

## 13. Completion record template

```text
Phase / date / status:
Source revision and branch:
Actual changed modules:
Implemented behavior:
Explicitly unimplemented items:
Primary success call chain:
Primary failure and restore call chain:
Build and test commands with exit codes:
Discovered / passed / failed / skipped counts:
Manual verification:
Performance or resource evidence, if required:
Evidence path:
Remaining defects or unavailable platforms:
```

---

## 14. Terms and parameters

| Term or parameter | Definition |
| --- | --- |
| File command | One call that changes a user file: the exclusive move, the move to the trash, or the permanent delete. |
| Exclusive move | A move in one volume that fails when the destination name exists. |
| Trash | The Recycle Bin of Windows, the Trash of macOS, or the XDG trash of Linux. |
| Disposal | The way a delete removes the file: trash or permanent. |
| Check | The comparison of the file at the recorded path with its source record before a command (FP4). |
| Read of the disk | The `ReadMountDirectoryFile` calls for the paths of an operation after its commands. |
| Mounted file rule | The delete request value `keep`, `trash`, or `permanent` for the mounted photos of the request. |
| `mounted_files` | The parameter of `library.delete`: `keep` (default) or `trash`. |
| Photo drag | A drag of photos from the Library grid inside the AltRaw window, with the key `application/x-altraw-photos`. |
| Pressed photo | The photo under the pointer at the press that starts a photo drag. |
| Drag start distance | 8 px, the distance of the rubber band today. |
| Spring delay | 700 ms over a collapsed row before it expands. |
| Directory command | The exclusive move of a directory in one volume: one rename of the directory entry (FP19). |
| Folder move | The move of a mounted folder, with its directory, to another folder of its mount (FD8). |
| Read of the two paths | The reads after the directory command: is an entry at the old path, and is a directory at the new path (FP22). |
| Mount root | The folder of the root directory of a mount. It is a destination of a folder move and no source. |
