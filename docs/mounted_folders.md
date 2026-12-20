# Mounted folders

A mounted folder is a collection that follows a directory on a disk. Its subdirectories are its
collections, and its supported image files are its photos. AltRaw reads the directory
and keeps the collection equal to it. The direction is always from the disk to the library: a
scan only reads the directory. Three commands change the directory: **Delete from Disk...**
deletes the file of a photo, a drag of photos to a folder of their mount moves their files, and
a drag of a folder row moves the directory of the folder inside its mount. After each command,
AltRaw reads the disk again and makes the library equal to it.

The project database is the only store of the edit history, the Versions, the ratings, the
color labels, the Delete mark, and the collection links of each photo.

The product plans are the [Mounted Folder Plan](roadmap/altraw/storage/mounted_folder_plan.md)
and the [Mounted File Operations Plan](roadmap/altraw/storage/mounted_file_operations_plan.md).
The parameters are in the table at the end.

## The Collections panel

Below **All Photos**, the Collections panel has two sections:

- **Collections**: the **Library** row and the ordinary collections below it. The Library row is
  the library root. You arrange these rows.
- **Disk**: the mounts, grouped by volume. Each volume has a header row with its name and its
  mount point (`D:`), or **Offline**; its mounts follow below it. These rows follow the disk.

The parent of a mount is always the library root, so an ordinary collection never holds a mount.
**All Photos** shows every photo of the project. The **Library** row shows the photos directly in
the library root, with its collections as tiles above them.

## Mount a folder

1. In the Collections panel, click **+** on the **Disk** header. You can also click **Import** at
   the foot of the panel, choose **Import Folder...**, and choose **Mount Folder** in the dialog.
2. Choose the directory in the system folder dialog.
3. The **Import Folder** dialog opens with **Mount Folder** selected. It shows the photo count,
   the subfolder count, and the volume of the directory. Click **Mount N photos**.
4. The mount appears in the Disk section, below the row of its volume. Its first scan runs as a
   background task, and the photos appear while the scan imports them.

## Import or mount

The **Import** menu at the foot of the panel has two items:

- **Import Images...** imports the files that you choose into the selected collection.
- **Import Folder...** opens the **Import Folder** dialog after the system folder dialog.

Both choices of the dialog keep the files where they are. The difference is who owns the
structure:

| Choice | Arrange freely | Sync folder structure |
| --- | --- | --- |
| **Import into Collection** | Yes | No |
| **Mount Folder** | No | Yes |

- **Import into Collection** puts the photos into the collection that you pick in the tree once.
  The photos are then yours to arrange, and later changes on the disk do not reach the library.
  The type chips of the count line choose the file types. **Search collections** filters the
  tree, and **New collection** adds a collection inside the picked one.
- **Mount Folder** mounts the directory: its subdirectories are collections, and the collection
  follows the disk. The dialog shows the volume of the mount.

**Remember my choice** stores the choice as the default action of Import Folder (Settings,
Default Behavior, Import). With a stored choice, **Import Folder...** runs it after the system
folder dialog:

- Import imports into the selected collection, with the file types of the last dialog. While **All Photos** or a
  mounted row is selected, the photos go into **Library**.
- Mount mounts the directory.

The **+** of the Disk header always mounts. **Ask every time** in Settings shows the dialog again.

A folder that you drop on the grid or on a collection row opens the dialog with that collection
as the destination. While a mounted row is selected, **Import Images...** is disabled: a mount
cannot hold imported photos.

When a volume without a mount arrives, for example a camera card, a card at the top of the Disk
section shows its name, its mount point, and `DCIM` when the volume holds one. **Import...** and
**Mount...** open the Import Folder dialog for the `DCIM` directory, or the system folder dialog
at the root of the volume.

Each mount has its own directory tree, separate from the trees of the other mounts.
AltRaw records the display name of the volume of each mount when you mount the folder and
at each scan that reaches the volume. An offline mount keeps the last recorded name.

The root row of a mount shows a folder icon with an arrow; the folders below it show the folder
icon. The count of a mounted row counts its present and missing photos, in the folder and in all folders below it, as for every collection. The
Library view of a folder shows its child folders as tiles above its photos; a click on a tile
shows that folder.

## Scans

A scan compares the directory with the collection and applies the changes:

| Change on the disk | Result in the library |
| --- | --- |
| New file | A new photo |
| File renamed or moved inside the mounted directory | The same photo, with its new name and collection; the edits stay |
| Directory renamed | Each photo keeps its edits; the collection takes the new name |
| File copied inside the mounted directory | A second photo |
| File changed in place | The same photo; the thumbnail renders again |
| File deleted | The photo is missing; its edits stay |
| File returns | The photo is present again |

A scan runs at these times:

- when the project opens;
- when AltRaw becomes active after the activation interval or more in the background;
- the watcher delay after the last change in a mounted directory;
- when you choose **Synchronize** in the menu of the mount root;
- after **Delete from Disk...**, for each mount of the deleted photos.

A scan that changes the library shows a task with its counts, for example `12 new, 3 moved,
1 missing`. At its end, the scan saves the project file once, as an import does. A scan that
changes nothing leaves the project file as it is. When the save fails, the task shows
`The project could not be saved.`; the changes stay in the library, and the next save writes them.

**Synchronize** shows its task at once. When the scan waits (for the scan of another mount, for
the end of the running scan of the same mount, or for an import or a delete), the task is queued
with `Waiting`, and the scan runs in that task when its turn comes. The cancel of a queued task
drops that scan, and a running scan continues. The cancel of a running scan keeps a queued
**Synchronize** of the same mount.

Imports and deletes take turns with the scans. While an import or a delete runs, the scans wait.
A scan that runs when an import or a delete starts completes the batch in work first; its task
shows `Paused`, and the scan runs again when the import or the delete has ended. An import of a
file inside a mounted directory leaves that file to the scan of the mount, so the file stays one
photo, in its mounted collection; a message gives the count of these files.

AltRaw recognizes a moved file by its source fingerprint: a hash of the first and the last
block of the file, with its byte size. A file that another application rewrites at its start or
end and also moves gets a new fingerprint: the scan shows the old photo missing and the file as a
new photo. Use **Locate Photo...** on the missing photo to join them.

On a FAT or exFAT volume, the modification time has a resolution of two seconds. A file that
changes in place within that time and keeps its byte size counts as unchanged until its next
change.

## Offline mounts

When the directory of a mount is unreachable, for example on an unplugged drive, the mount is
offline. Its rows are dimmed, and the root row shows **Offline** in the count position. An
offline mount keeps every photo present: the library stays as it was until the directory
returns.

When the project opens and the directory of a mount is unreachable, AltRaw looks for the
volume of the mount by its volume identity. A drive that has a new drive letter or mount point
is found, and the mount uses the same directory on it.

To bind a mount to a directory that moved, choose **Locate Folder...** in the menu of the offline
mount root and choose the new location. Each photo keeps its edits, and the next scan compares
the new location.

## Missing photos

A photo whose file is gone at the last scan shows a crossed photo icon on its tile. Its rating,
color labels, and Delete mark stay editable, and its edits stay.

- **Locate Photo...** in the menu of a missing photo takes a file you choose as its source. The
  file is inside the mounted directory, is a supported image file, and is free: another photo
  of the mount uses a different file.
  The photo moves to the collection of the file's directory and keeps its edit history.
- **Remove Missing Photos** in the menu of the mount root removes the missing photos of the mount
  from the project, with their edit history and Versions, after you confirm the count.
- **Delete from Disk...** in the menu of a missing photo removes that photo from the project. Its
  file is gone already, so no file is deleted.

## Delete a photo from the disk

**Delete from Disk...** in the image menu deletes the file of a mounted photo and removes the
photo from the project. The menu shows it for a mounted photo in a mounted folder, in
**All Photos**, and in the **Library** row. In an ordinary collection, **Remove from Album**
removes only the link of the photo to that collection.

1. Right-click the photo. To delete more than one photo, select them first and right-click one of
   them.
2. Choose **Delete from Disk...**. The dialog **Delete Files from Disk** gives the count of the
   mounted photos.
3. Click **Delete Files**. Each file moves to the trash of the operating system: the Recycle Bin
   on Windows, the Trash on macOS and Linux.

The photo leaves the project with its edit history and its Versions. A file that you restore
from the trash is a new photo with no edits at the next scan.

To delete the files permanently, select the check box **Delete permanently** in the dialog and
click **Delete Permanently**. These files cannot be restored. The check box is clear each time
the dialog opens.

Rules of the delete:

- The command deletes the file of the photo only. A file with the same base name, for example a
  sidecar file of another application or the JPEG of a RAW and JPEG pair, stays.
- When the selection also holds ordinary photos, they leave the project and their files stay on
  the disk. The dialog gives their count.
- A file moves to the trash only on a volume that has one. Some volumes have no trash, for
  example a network share, a removable drive, or a Windows volume whose Recycle Bin is disabled.
  The file and the photo stay there, and a message names the check box **Delete permanently**.
- A file that another application uses, or a file in a read-only folder, stays with its photo.
- AltRaw deletes only the file that the last scan read. A file with another byte size or
  modification time stays; the scan reads it, and you can delete it then.
- While the mount is offline, the command deletes no file, and the photos stay.
- After the delete, a scan of the mount removes a mounted collection whose directory holds no
  supported image file.

## Drag photos to a folder

You can drag photos from the Library grid to a row of the Collections panel or to a folder tile
above the photos.

1. Press a photo and move the pointer. To drag more than one photo, select them first and press
   one of them. A press on the space between the photos starts the selection rectangle.
2. Move the pointer to a row or a folder tile. A collapsed row opens after a short time.
3. Release the button. The Escape key stops the drag with no change.

The cursor shows what the drop does:

| Target | Result |
| --- | --- |
| An ordinary collection | The photos get a link to the collection, as **Add to** does. No file changes. |
| A mounted folder of the same mount as the pressed photo | The files move to the directory of that folder. |
| Another row | The "not allowed" cursor. The drop changes nothing. |

A move has no confirmation dialog. To move the photos back, drag them to their first folder.

A moved file keeps its name. The photo keeps its edit history, its Versions, its marks, and its
links to ordinary collections.

Rules of the move:

- A move stays in one mount. A photo of another mount, an ordinary photo, and a missing photo
  stay, and a message gives their count.
- A move replaces no file. When the folder has a file with the same name, the file and the photo
  stay in their folder.
- The move applies to the file of the photo only. A file with the same base name, for example a
  sidecar file of another application or the JPEG of a RAW and JPEG pair, stays in its directory.
- The targets are the folders that the last scan found. A directory with no supported image file
  has no folder. Make the directory and put one image file into it with the file manager first.
- A file that another application uses, or a file in a read-only folder, stays with its photo.
- AltRaw moves only the file that the last scan read. A file with another byte size or
  modification time stays; the scan reads it, and you can move it then.
- While the mount is offline, its rows take no drop.
- After the move, a scan of the mount removes a mounted collection whose directory holds no
  supported image file.
- On an exFAT volume on macOS, and on a Linux file system without an exclusive rename, AltRaw
  reads the folder for the file name and then moves the file. A file that another application
  makes with the same name between these two steps is replaced.

## Move a folder

You can move a folder of a mounted folder to another folder of the same mount. AltRaw moves the
directory on the disk, with each entry that it holds.

1. Press the row of the folder in the Collections panel and move the pointer. A label with the
   name of the folder follows the pointer.
2. Move the pointer to the root row of the mount or to another row of the mount. A row that can
   take the folder is highlighted.
3. Release the button. The Escape key stops the drag with no change.

A move has no confirmation dialog. To move the folder back, drag it to its first folder.

The directory keeps its name. The folder, its child folders, and its photos stay the same items
in the library: each photo keeps its edit history, its Versions, its marks, and its links to
ordinary collections. A missing photo of the folder stays missing, in the moved folder. When the
Library shows the moved folder, it shows that folder after the move too.

Rules of the folder move:

- A folder stays in its mount. The rows of another mount and the ordinary collections are not
  highlighted, and a release on them changes nothing.
- The root row of a mount stays in the Disk section. To bind a mount to a directory that moved,
  use **Locate Folder...**.
- A move joins no directories and replaces no entry. When the destination has a directory or a
  file with the same name, the folder stays.
- Close the files of the folder in other applications first. On Windows, a file of the folder
  that an application has open keeps the folder in its place.
- A folder stays while a task uses a photo in it, for example an export or a paste of
  adjustments. Move the folder after the task.
- The rows are the folders that the last scan found. A directory with no supported image file
  has no row. It still moves as an entry of a moved directory.
- While the mount is offline, its rows start no drag.
- After the move, a scan of the mount reads the directory at its new path.
- On an exFAT volume on macOS, and on a Linux file system without an exclusive rename, AltRaw
  reads the destination for the name and then moves the directory. An empty directory that
  another application makes with the same name between these two steps is replaced.

The Library shows one message for the result:

| Result | Message |
| --- | --- |
| The folder moved | `Moved the folder "Day 1".` |
| The destination has the name | `The folder "Day 1" stays: the destination has a folder with the same name.` |
| The directory is not at its path | `The folder "Day 1" changed on the disk. The mounted folder is read again. Try the move again.` |
| The destination is on another volume | `The folder "Day 1" stays: the destination is on another volume.` |
| A task uses a photo of the folder | `The folder "Day 1" stays: a task uses a photo in it.` |
| Another failure | `The folder "Day 1" could not be moved. An application uses a file in it, or the folder is read-only.` |

## Photos of the library root

The **Library** row lists the photos that no collection holds. Its count counts those photos and
the photos of the ordinary collections. A mounted photo counts there only when you added it to an
ordinary collection. **All Photos** lists and counts every photo of the project, the mounted
photos included.

## Rules for mounted collections

- **New Collection**, **Rename**, and **Delete collection** apply to ordinary rows; a mounted
  row follows its directory.
- A drag of an ordinary row moves the collection in the library only. A drag of a mounted row
  moves its directory inside its mount (see "Move a folder").
- A file drop on a mounted row or on the grid of a mounted folder shows the "not allowed"
  cursor; the files stay outside the library. Copy them into the directory instead.
- **Add to** lists the library root and the ordinary collections; a mounted folder is not in
  the list. **Add to** and a drag to an ordinary collection link a mounted photo into that
  collection.
- A drag of a mounted photo to another folder of its mount moves the file (see "Drag photos to
  a folder").
- **Delete** at the library root removes an ordinary photo from the project and keeps its file.
  For a mounted photo, the item is **Delete from Disk...**, which deletes the file (see
  "Delete a photo from the disk"). Use the Delete mark to mark photos for review.
- **Show in File Manager** opens the directory of a mounted row.
- **Unmount** in the menu of the mount root keeps every photo as an ordinary photo, with its
  edits, marks, and collection links, and removes the mounted collections.

## Automation

The `alcedo-cli` commands `library.mounts`, `library.mount`, `library.sync`, `library.unmount`,
`library.mount.locate` (Locate Folder), `library.mount.locate_photo` (Locate),
`library.mount.remove_missing` (Remove Missing Photos), and `tasks.cancel` run the same
operations as the Collections panel, the image menu, and the task list.
`library.mounts.wait_idle` waits until no scan runs or waits, and `library.volumes.arrived`
returns the card of an arrived volume.

`library.delete` keeps each mounted photo and its file by default and lists it in `skipped_ids`.
With `mounted_files: "trash"` and the scope `project`, it moves the file of each mounted photo to
the trash and removes the photo from the project. A photo whose file stays is in `failed_ids`,
and `file_failures` gives its reason (`file_stays`, `file_changed`, `mount_offline`, or
`storage_failure`). The command has no permanent delete.

`library.mount.move` moves the files of the mounted photos `element_ids` to the directory of the
mounted folder `folder_id`, with the rules of "Drag photos to a folder". It returns `moved_ids`
and `failed`: each photo that stays, with its reason (`name_taken`, `file_changed`,
`file_stays`, `other_volume`, `not_in_mount`, `photo_is_missing`, `already_in_folder`, or
`locked`).

`library.mount.move_folder` moves the mounted folder `folder_id`, with its directory, below the
folder `parent_folder_id` of the same mount, with the rules of "Move a folder". It returns
`moved`, `folder_id`, `photo_count`, and `message`. When the folder stays, `reason` gives the
cause: `name_taken`, `folder_changed`, `folder_stays`, `other_volume`, `photo_locked`,
`already_in_folder`, or `into_own_subtree`. `library.folder.move` moves ordinary collections
only. The
[alcedo-skills command reference](https://github.com/zidage/alcedo-skills/blob/main/skills/alcedo/references/reference/library.md)
describes them.

## Parameters

| Parameter | Meaning | Value | Source |
| --- | --- | --- | --- |
| Activation interval | Time in the background before an activation of the application scans each mount | 60 s | Plan, section 14 |
| Watcher delay | Time after the last change notification of a mount before its scan starts | 5 s | Plan, section 14 |
| Fingerprint block | Bytes that the fingerprint reads at the start and at the end of a file | 128 KiB each | Plan, section 14 |
| New file batch | New files that one stored batch of a scan imports | 500 | Plan, section 14 |
| Mounted file rule of `library.delete` | What the command does with the file of a mounted photo: `keep` or `trash` | `keep` | Parameter `mounted_files` |
| Import Folder action | Default action of Import Folder: `ask`, `import`, or `mount` | `ask` | Preference `library/importFolderAction` |
| Volume identity | Identity of the volume that holds the directory: the volume GUID path (Windows), the volume UUID (macOS), or the file system UUID (Linux); `\\server\share` for a network share | Read when the mount is created or located | `ReadVolumeIdentity` |
