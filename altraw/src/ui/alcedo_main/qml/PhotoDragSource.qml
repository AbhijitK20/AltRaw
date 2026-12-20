import QtQuick
import QtQuick.Controls

// The carrier of a photo drag of the Library (Mounted File Operations Plan, section 2.2): one
// instance in the window, above the workspace. A photo view starts the drag after a press on a
// photo, moves it with the pointer, and ends it on the release.
//
// The drag stays inside the window (Drag.Internal) and has the key dragKey. It carries no file
// URL and no photo list: the owner keeps the dragged photos and reads them in photosDropped.
//
// A PhotoDropArea reads this item as the source of the drag. It asks dropAction for the folder
// under the pointer, reports the state of that folder with showTarget and leaveTarget, and gives
// a drop with takeDrop.
//
// While a drag runs, the item covers the window and sets the cursor of the drag. It takes no
// pointer event. The Escape key ends the drag with no drop.
Item {
    id: root
    objectName: "photoDragSource"
    anchors.fill: parent
    visible: active

    // FolderController: the target rule (PhotoDropAction).
    property var folders: null

    readonly property string dragKey: "application/x-altraw-photos"
    readonly property bool active: carrier.Drag.active
    // The photo under the pointer at the press that started the drag, 0 with no drag.
    property int pressedElementId: 0
    // The count of the dragged photos.
    property int photoCount: 0
    // What the folder under the pointer does with a drop: "link" or "move", "refused" for a
    // folder or a row that takes no drop, and "" outside each PhotoDropArea.
    property string targetState: ""
    // The PhotoDropArea that reported targetState.
    property Item targetArea: null

    // Long side of the drag image.
    readonly property real imageEdge: 96
    // Width / height of the photo of the drag image.
    property real imageAspect: 1.5

    // A PhotoDropArea took the drop for the folder @p folderId (ui id of FolderController) with
    // the action @p action of dropAction. Emitted before the drag ends.
    signal photosDropped(int folderId, string action)
    // The drag ended, with or without a drop.
    signal ended()

    // Starts the drag of @p count photos at the scene point. @p pressedId is the pressed photo.
    // The drag image shows the part @p imageRect of @p imageSource (the photo of the pressed
    // tile in its tile layer); a null rectangle gives an image with no photo.
    function begin(pressedId, count, imageSource, imageRect, sceneX, sceneY) {
        if (active || Number(pressedId) <= 0 || Number(count) <= 0) {
            return false
        }
        pressedElementId = Number(pressedId)
        photoCount = Number(count)
        targetState = ""
        targetArea = null
        const hasPhoto = !!imageSource && !!imageRect && imageRect.width > 0
                         && imageRect.height > 0
        imageAspect = hasPhoto ? imageRect.width / imageRect.height : 1.5
        image.sourceItem = hasPhoto ? imageSource : null
        if (hasPhoto) {
            image.sourceRect = imageRect
            image.scheduleUpdate()
        }
        moveTo(sceneX, sceneY)
        carrier.Drag.active = true
        return true
    }

    function moveTo(sceneX, sceneY) {
        const point = root.mapFromItem(null, sceneX, sceneY)
        carrier.x = point.x
        carrier.y = point.y
    }

    // Ends the drag. With @p drop the drop area under the pointer gets the drop.
    function finish(drop) {
        if (!active) {
            return
        }
        if (drop) {
            carrier.Drag.drop()
        } else {
            carrier.Drag.cancel()
        }
        targetState = ""
        targetArea = null
        image.sourceItem = null
        pressedElementId = 0
        photoCount = 0
        ended()
    }

    // ── Calls of PhotoDropArea ──

    // The action of a drop on the folder @p folderId: "link", "move", or "" (FolderController
    // PhotoDropAction, the only place of the target rule).
    function dropAction(folderId) {
        if (!folders || pressedElementId <= 0 || Number(folderId) < 0) {
            return ""
        }
        return String(folders.PhotoDropAction(pressedElementId, Number(folderId)) || "")
    }

    function showTarget(area, action) {
        targetArea = area
        targetState = action.length > 0 ? action : "refused"
    }

    function leaveTarget(area) {
        if (targetArea === area) {
            targetArea = null
            targetState = ""
        }
    }

    function takeDrop(folderId, action) {
        photosDropped(Number(folderId), String(action))
    }

    // The cursor of the drag, above each other cursor of the window.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        cursorShape: root.targetState === "link" ? Qt.DragLinkCursor
                   : root.targetState === "move" ? Qt.DragMoveCursor
                   : root.targetState === "refused" ? Qt.ForbiddenCursor
                   : Qt.ClosedHandCursor
    }

    Shortcut {
        sequences: ["Escape"]
        context: Qt.ApplicationShortcut
        enabled: root.active
        onActivated: root.finish(false)
    }

    // The point of the drag: its position is the pointer.
    Item {
        id: carrier
        objectName: "photoDragCarrier"

        Drag.dragType: Drag.Internal
        Drag.keys: [root.dragKey]
        Drag.source: root
        Drag.hotSpot: Qt.point(0, 0)
        Drag.supportedActions: Qt.LinkAction | Qt.MoveAction
        Drag.proposedAction: Qt.LinkAction

        // The drag image: the photo of the pressed tile on a bgBaseColor label, as the label of
        // a collection drag. For more than one photo, the count is a text line below the photo.
        Rectangle {
            id: frame
            objectName: "photoDragImage"
            readonly property real photoWidth: Math.round(
                root.imageAspect >= 1 ? root.imageEdge : root.imageEdge * root.imageAspect)
            readonly property real photoHeight: Math.round(
                root.imageAspect >= 1 ? root.imageEdge / root.imageAspect : root.imageEdge)
            x: appTheme.spaceMd
            y: appTheme.spaceMd
            width: photoWidth + 2
            height: photoHeight + 2 + (countLabel.visible ? countLabel.height : 0)
            radius: appTheme.controlRadiusSmall
            color: appTheme.bgBaseColor
            border.width: 1
            border.color: appTheme.dividerColor
            opacity: 0.92

            ShaderEffectSource {
                id: image
                x: 1
                y: 1
                width: frame.photoWidth
                height: frame.photoHeight
                visible: sourceItem !== null
                live: false
            }

            Label {
                id: countLabel
                objectName: "photoDragCount"
                visible: root.photoCount > 1
                x: 1
                y: 1 + frame.photoHeight
                width: frame.photoWidth
                height: implicitHeight + appTheme.spaceXs * 2
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: root.photoCount.toLocaleString(Qt.locale(), "f", 0)
                color: appTheme.textColor
                font.family: appTheme.dataFontFamily
                font.pixelSize: appTheme.fontSizeCaption
                font.weight: appTheme.fontWeightStrong
            }
        }
    }
}
