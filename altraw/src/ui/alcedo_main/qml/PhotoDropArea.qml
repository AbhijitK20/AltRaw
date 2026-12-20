import QtQuick

// A drop area for the photo drag of the Library (PhotoDragSource). Only a drag with the key of
// the photo drag enters it: a drag of local files (text/uri-list) does not, and a photo drag
// does not enter the drop areas of local files.
//
// The owner gives folderIdAt, which names the folder at a point of the area. The area asks the
// drag source for the action of that folder (FolderController.PhotoDropAction through
// PhotoDragSource.dropAction); it holds no copy of the target rule. The source sets the cursor
// and takes the drop.
DropArea {
    id: area

    keys: ["application/x-altraw-photos"]

    // function(x, y): the folder (ui id of FolderController) at the point of the area, or -1
    // for no folder.
    property var folderIdAt: function(x, y) { return -1 }

    // The folder under the pointer of the drag, -1 for none.
    property int pointFolderId: -1
    // The folder under the pointer when it takes the drop, -1 when it takes none: the owner
    // shows the drop highlight on it.
    property int targetFolderId: -1
    // The last point of the drag in the area.
    property point point: Qt.point(0, 0)
    // The PhotoDragSource of the drag in the area.
    property Item source: null

    function track(x, y) {
        point = Qt.point(x, y)
        refresh()
    }

    // Reads the folder at the last point again: the owner calls it after its content moved
    // under a pointer that stayed (a scroll, an expanded row).
    function refresh() {
        if (!source) {
            return ""
        }
        const folderId = Number(folderIdAt(point.x, point.y))
        const action = folderId >= 0 ? source.dropAction(folderId) : ""
        pointFolderId = folderId >= 0 ? folderId : -1
        targetFolderId = action.length > 0 ? folderId : -1
        source.showTarget(area, action)
        return action
    }

    function clear() {
        if (source) {
            source.leaveTarget(area)
        }
        source = null
        pointFolderId = -1
        targetFolderId = -1
    }

    // Entering takes each photo drag, so the moves keep arriving while the pointer crosses the
    // parts of the area that take no drop.
    onEntered: function(drag) {
        const dragSource = drag.source
        if (!dragSource || typeof dragSource.dropAction !== "function") {
            drag.accepted = false
            return
        }
        source = dragSource
        track(drag.x, drag.y)
        drag.accepted = true
    }
    onPositionChanged: function(drag) {
        track(drag.x, drag.y)
    }
    onExited: clear()
    onDropped: function(drop) {
        point = Qt.point(drop.x, drop.y)
        const action = refresh()
        const folderId = targetFolderId
        const dragSource = source
        clear()
        if (!dragSource || action.length === 0 || folderId < 0) {
            drop.accepted = false
            return
        }
        drop.accept(action === "move" ? Qt.MoveAction : Qt.LinkAction)
        dragSource.takeDrop(folderId, action)
    }
}
