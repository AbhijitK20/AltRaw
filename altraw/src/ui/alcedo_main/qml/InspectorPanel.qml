import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

// The Photoshop command adds a temporary tab beside the three permanent tabs.
// `focusedImage` is the compact focused-image inspection DTO supplied by Main.qml.
// The shell owns only navigation; ImageInspectorPanel / ExportInspectorPanel own
// page layout and edit state.
//
// Top inset: the shell is placed with a 10px outer margin in Main.qml; the tab
// strip's topMargin of 4 lands it at 14px from the panel-card top — matching
// the CollectionsPanel search row so the two side panels read as a symmetric
// pair, with the center viewport header sitting slightly higher.
Item {
    id: root

    property var focusedImage: ({})
    // Phase 2: the interaction-policy controller (forwarded to ImageInspectorPanel
    // so its edit controls can bind enabled to the focused-image policy rules).
    property var interactionPolicy: null
    property var selectionState: null
    property int selectedCount: 0
    property int currentPage: 0  // 0 = Album, 1 = Image, 2 = Export, 3 = Photoshop
    signal ratingRequested(int rating)
    signal descriptionSaveRequested(string caption)
    signal ratingReasonSaveRequested(string reasons)
    signal contextMenuRequested(var item, real sceneX, real sceneY)
    signal colorLabelSettingsRequested()
    signal aiModelsPageRequested()
    signal messageRequested(string message)

    readonly property color textColor: appTheme.textColor
    readonly property color mutedTextColor: appTheme.textMutedColor
    readonly property color dividerColor: appTheme.dividerColor

    function withAlpha(color, alpha) {
        return Qt.rgba(color.r, color.g, color.b, alpha)
    }

    readonly property bool handoffActive: currentPage === 3
    property bool handoffOpen: false
    property int returnPage: 0
    onCurrentPageChanged: {
        if (currentPage !== 3)
            returnPage = currentPage
    }

    function openPhotoshop(targets) {
        handoff.loadTargets(targets)
        handoffOpen = true
        currentPage = 3
    }

    function closePhotoshop() {
        if (handoffActive)
            currentPage = returnPage
        handoffOpen = false
        handoff.targets = []
    }

    Connections {
        target: appModules.project
        function onProjectChanged() {
            root.closePhotoshop()
        }
    }

    function openExportPage() {
        currentPage = 2
    }

    function startExport() {
        if (exportInspectorPage)
            exportInspectorPage.startExport()
    }

    readonly property bool exportPageActive: currentPage === 2
    readonly property bool exportBusy: exportInspectorPage ? exportInspectorPage.exportBusy : false
    readonly property int exportQueueCount: exportInspectorPage
                                            ? exportInspectorPage.exportQueueCount
                                            : appModules.exportQueue.count
    readonly property bool exportSettingsValid: exportInspectorPage
                                                 ? exportInspectorPage.settingsValid : true

    // Nested inline component (matches the Main.qml CaptionButton pattern;
    // file-level inline components are rejected by this qmlcachegen).
    component InspectorTab: Item {
        id: tab
        property string label: ""
        property url iconSource
        readonly property bool hasIcon: iconSource.toString().length > 0
        property bool active: false
        property bool compact: false
        property bool closable: false
        signal clicked()
        signal closeRequested()

        implicitWidth: titleRow.implicitWidth + (compact ? 6 : 28)
        implicitHeight: 36
        Accessible.role: Accessible.PageTab
        Accessible.name: label
        Accessible.selected: active
        Accessible.onPressAction: clicked()

        MouseArea {
            id: tabMouseArea
            anchors.fill: parent
            enabled: !tab.active || tab.hasIcon
            cursorShape: Qt.PointingHandCursor
            hoverEnabled: true
            onClicked: tab.clicked()
        }

        Row {
            id: titleRow
            anchors.centerIn: parent
            spacing: appTheme.spaceXs

            ColorImage {
                anchors.verticalCenter: parent.verticalCenter
                visible: tab.hasIcon
                source: tab.iconSource
                width: appTheme.iconOpticalSizeCompact
                height: width
                sourceSize: Qt.size(width, height)
                color: tabLabel.color
                ToolTip.visible: iconHover.hovered
                ToolTip.text: tab.label
                HoverHandler { id: iconHover }
            }

            Label {
                id: tabLabel
                visible: !tab.hasIcon
                anchors.verticalCenter: parent.verticalCenter
                text: tab.label
                color: tab.active || tabMouseArea.containsMouse
                       ? appTheme.textColor : appTheme.textMutedColor
                font.family: appTheme.uiFontFamily
                font.pixelSize: appTheme.fontSizeCaption
                font.weight: tab.active ? 700 : 600
                font.letterSpacing: tab.compact ? 0.5 : 1.4
                font.capitalization: Font.AllUppercase
            }

            IconActionButton {
                anchors.verticalCenter: parent.verticalCenter
                visible: tab.closable
                width: appTheme.inspectorHeaderActionSize
                height: width
                compact: true
                glyphSizeOverride: 12
                fillIdle: "transparent"
                iconColorDefault: appTheme.textMutedColor
                iconSrc: "qrc:/panel_icons/close.svg"
                actionName: qsTr("Close Photoshop tab")
                onClicked: tab.closeRequested()
            }
        }

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 2
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width, titleRow.implicitWidth + (tab.compact ? 6 : 24))
            height: 2
            color: appTheme.textColor
            visible: tab.active
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ── Horizontal tab strip: permanent tabs share the remaining space ──
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: root.handoffOpen ? appTheme.spaceXs : 16
            Layout.rightMargin: root.handoffOpen ? appTheme.spaceXs : 16
            Layout.topMargin: 4
            Layout.bottomMargin: 4
            spacing: 0

            InspectorTab {
                compact: root.handoffOpen
                Layout.fillWidth: true
                label: qsTr("Album")
                active: root.currentPage === 0
                onClicked: root.currentPage = 0
            }

            InspectorTab {
                compact: root.handoffOpen
                Layout.fillWidth: true
                label: qsTr("Image")
                active: root.currentPage === 1
                onClicked: root.currentPage = 1
            }

            InspectorTab {
                compact: root.handoffOpen
                Layout.fillWidth: true
                label: qsTr("Export")
                active: root.currentPage === 2
                onClicked: root.currentPage = 2
            }

            InspectorTab {
                visible: root.handoffOpen
                compact: true
                closable: true
                label: "Photoshop"
                iconSource: "qrc:/panel_icons/brand-adobe-photoshop.svg"
                active: root.handoffActive
                onClicked: root.currentPage = 3
                onCloseRequested: root.closePhotoshop()
            }
        }

        // ── Page stack: the whole content tree swaps with the tab ──
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.currentPage

            AlbumInspectorPanel {
                Layout.fillWidth: true
                Layout.fillHeight: true
                onColorLabelSettingsRequested: root.colorLabelSettingsRequested()
            }

            ImageInspectorPanel {
                Layout.fillWidth: true
                Layout.fillHeight: true
                focusedImage: root.focusedImage
                interactionPolicy: root.interactionPolicy
                onRatingRequested: function(rating) {
                    root.ratingRequested(rating)
                }
                onDescriptionSaveRequested: function(caption) {
                    root.descriptionSaveRequested(caption)
                }
                onRatingReasonSaveRequested: function(reasons) {
                    root.ratingReasonSaveRequested(reasons)
                }
                onContextMenuRequested: function(item, sceneX, sceneY) {
                    root.contextMenuRequested(item, sceneX, sceneY)
                }
            }

            ExportInspectorPanel {
                id: exportInspectorPage
                Layout.fillWidth: true
                Layout.fillHeight: true
                selectionState: root.selectionState
                selectedCount: root.selectedCount
                pageActive: root.currentPage === 2
                onAiModelsPageRequested: root.aiModelsPageRequested()
                onMessageRequested: function(message) { root.messageRequested(message) }
            }

            PhotoshopHandoffPanel {
                id: handoff
                Layout.bottomMargin: 10 + appTheme.spaceMd
                Layout.leftMargin: appTheme.spaceMd
                Layout.rightMargin: appTheme.spaceMd
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }
}
