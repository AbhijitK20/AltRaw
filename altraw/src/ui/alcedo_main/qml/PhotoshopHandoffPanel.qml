//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs

ColumnLayout {
    id: root
    spacing: appTheme.spaceMd

    readonly property var handoff: appModules.photoshop
    readonly property var run: appModules.importExport
    readonly property bool busy: run.exportInFlight

    property var targets: []
    readonly property bool multiple: targets.length > 1
    property var profiles: []
    readonly property var singleProfile: !multiple && profiles.length ? profiles[0] : null
    function refreshProfiles() {
        profiles = visible && targets.length ? handoff.colorProfiles(targets) : []
    }
    onTargetsChanged: refreshProfiles()
    onVisibleChanged: refreshProfiles()
    property string depth
    property string compression
    property string folder
    property string failure
    property bool started: false
    Connections {
        target: root.run
        function onExportStateChanged() {
            if (!root.run.exportRunIsHandoff)
                root.started = false
        }
    }

    function loadTargets(items) {
        targets = items
        const saved = handoff.options()
        depth = String(saved.bit_depth)
        compression = saved.tiff_compression
        folder = saved.out_dir
        fileName.savedPattern = saved.file_name_pattern
        fileName.text = fileName.initialName
        fileName.cursorPosition = 0
        failure = ""
        started = false
        scroll.contentY = 0
    }

    Connections {
        target: root.handoff
        function onColorProfilesChanged() { root.refreshProfiles() }
        function onLaunchFailed(detail) {
            root.failure = qsTr("Could not open the files in Photoshop.") + "\n" + detail
        }
    }

    FolderDialog {
        id: destination
        onAccepted: root.folder = root.handoff.localFolder(selectedFolder)
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        font.family: appTheme.uiFontFamily
        font.pixelSize: appTheme.fontSizeBody
        textFormat: Text.PlainText
        color: appTheme.textMutedColor
        wrapMode: Text.Wrap
    }

    component HeaderValue: Caption {
        color: appTheme.textColor
        font.family: appTheme.headlineFontFamily
        font.features: { "tnum": 1 }
    }

    component Action: IconActionButton {
        compact: true
        iconColorDefault: appTheme.textColor
    }

    Flickable {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        contentWidth: width
        contentHeight: form.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AlcedoScrollBar {}

        ColumnLayout {
            id: form
            width: scroll.width - appTheme.spaceSm
            spacing: appTheme.spaceSm
            enabled: !root.busy && appModules.interactionPolicy.canChangeStateAsUser

            HeaderValue {
                Layout.topMargin: 24
                color: root.singleProfile?.hdr ? appTheme.textMutedColor : appTheme.textColor
                text: root.multiple ? qsTr("%1 photos").arg(root.targets.length)
                      : root.targets.length ? String(root.targets[0].fileName) : ""
                font.weight: appTheme.fontWeightStrong
            }
            RowLayout {
                Layout.fillWidth: true
                HeaderValue {
                    text: root.handoff.applicationName
                }
                Action {
                    iconSrc: "qrc:/panel_icons/edit.svg"
                    actionName: qsTr("Change Photoshop application")
                    onClicked: root.handoff.chooseApplication()
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.topMargin: appTheme.spaceSm
                Layout.bottomMargin: appTheme.spaceSm
                height: 1
                color: appTheme.dividerColor
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: appTheme.spaceSm
                Caption {
                    Layout.fillWidth: root.multiple
                    Layout.preferredWidth: 76
                    text: qsTr("Color profile")
                }
                HeaderValue {
                    objectName: "photoshopColorProfile"
                    horizontalAlignment: Text.AlignRight
                    visible: !root.multiple
                    text: root.singleProfile?.text ?? ""
                    color: root.singleProfile?.hdr ? appTheme.textMutedColor : appTheme.textColor
                }
            }
            InspectorList {
                id: profileList
                listObjectName: "photoshopProfileList"
                visible: root.multiple
                Layout.fillWidth: true
                readonly property int rowHeight: appTheme.fontSizeBody + 2 * appTheme.spaceSm
                Layout.preferredHeight: Math.min(root.targets.length, 4)
                                        * (rowHeight + appTheme.spaceXs) + appTheme.spaceXs
                model: root.multiple ? root.targets : []

                delegate: RowLayout {
                    id: photoRow
                    required property var modelData
                    required property int index
                    readonly property var profile: root.profiles[index]
                    readonly property color ink: profile?.hdr ? appTheme.textMutedColor
                                                               : appTheme.textColor
                    width: ListView.view ? ListView.view.width : 0
                    height: profileList.rowHeight
                    spacing: appTheme.spaceSm

                    HeaderValue {
                        Layout.leftMargin: appTheme.spaceXs
                        text: String(photoRow.modelData.fileName)
                        color: photoRow.ink
                        font.pixelSize: appTheme.fontSizeCaption
                        font.weight: appTheme.fontWeightStrong
                        maximumLineCount: 1
                        elide: Text.ElideMiddle
                        ToolTip.visible: truncated && fileHover.hovered
                        ToolTip.text: text
                        HoverHandler { id: fileHover }
                    }
                    HeaderValue {
                        Layout.fillWidth: false
                        Layout.rightMargin: appTheme.spaceSm
                        Layout.maximumWidth: photoRow.width * 0.58
                        text: photoRow.profile?.text ?? ""
                        color: photoRow.ink
                        font.pixelSize: appTheme.fontSizeCaption
                        maximumLineCount: 1
                        elide: Text.ElideRight
                        ToolTip.visible: truncated && profileHover.hovered
                        ToolTip.text: text
                        HoverHandler { id: profileHover }
                    }
                }
            }
            Caption { text: qsTr("Bit depth") }
            SegmentedCardSwitcher {
                Layout.fillWidth: true
                entries: [{ label: qsTr("8 Bit"), value: "8" },
                          { label: qsTr("16 Bit"), value: "16" }]
                currentValue: root.depth
                onSelected: (index, value) => root.depth = value
            }
            Caption { text: qsTr("TIFF compression") }
            SegmentedCardSwitcher {
                Layout.fillWidth: true
                entries: [{ label: qsTr("None"), value: "NONE" },
                          { label: "LZW", value: "LZW" }, { label: "ZIP", value: "ZIP" }]
                currentValue: root.compression
                onSelected: (index, value) => root.compression = value
            }
            Caption {
                Layout.topMargin: appTheme.spaceSm
                text: qsTr("Destination")
            }
            RowLayout {
                Layout.fillWidth: true
                Caption {
                    text: root.folder
                    color: appTheme.textColor
                }
                Action {
                    iconSrc: "qrc:/panel_icons/folder-open.svg"
                    actionName: qsTr("Choose destination folder")
                    onClicked: {
                        destination.currentFolder = root.run.ExportFolderUrl(root.folder)
                        destination.open()
                    }
                }
            }
            Caption { text: qsTr("File name") }
            TextField {
                id: fileName
                objectName: "photoshopFileName"
                Layout.fillWidth: true
                Layout.preferredHeight: appTheme.iconButtonHitSizeCompact
                property string savedPattern
                readonly property string sourceStem: root.targets.length
                    ? String(root.targets[0].fileName).replace(/\.[^.]+$/, "") : ""
                readonly property string initialName: savedPattern.replace(/\{source\}/g,
                    () => sourceStem)
                readonly property string stem: text.trim().replace(/\.tiff?$/i, "").trim()
                // An unchanged name must still expand for each photo of the selection.
                readonly property string pattern: text === initialName ? savedPattern : stem
                readonly property bool valid: stem.length > 0 && !/[<>:"\/\\|?*\x00-\x1f]|\.$/.test(stem)
                    && appModules.exportRecipe.IsFileNamePatternValid(pattern)

                Accessible.name: qsTr("File name")
                selectByMouse: true
                font.family: appTheme.uiFontFamily
                font.pixelSize: appTheme.fontSizeBody
                color: appTheme.textColor
                leftPadding: appTheme.spaceMd
                rightPadding: suffix.implicitWidth + 2 * appTheme.spaceMd
                onEditingFinished: {
                    if (text !== initialName)
                        text = stem
                }
                background: Rectangle {
                    radius: appTheme.controlRadiusSmall
                    color: appTheme.controlFillColor
                    border.color: !fileName.valid ? appTheme.dangerColor
                                  : fileName.activeFocus ? appTheme.textColor
                                                         : appTheme.controlBorderColor
                }
                Label {
                    id: suffix
                    anchors.right: parent.right
                    anchors.rightMargin: appTheme.spaceMd
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !/\.tiff?$/i.test(fileName.text.trim())
                    text: ".tif"
                    font: fileName.font
                    color: appTheme.textMutedColor
                }
            }
        }
    }

    Caption {
        visible: text.length > 0
        text: root.failure || (root.started
              ? [root.run.exportStatus, root.run.exportErrorSummary].filter(Boolean).join("\n")
              : "")
        ToolTip.visible: detailHover.hovered && truncated
        ToolTip.text: text
        HoverHandler { id: detailHover }
        color: root.failure ? appTheme.dangerColor : appTheme.textMutedColor
        maximumLineCount: 5
        elide: Text.ElideRight
    }
    ThemedProgressBar {
        visible: root.busy && root.started
        active: visible
        indeterminate: root.run.exportTotal <= 0
        progressValue: root.run.exportCompleted * 100 / Math.max(1, root.run.exportTotal)
    }
    DialogActionButton {
        Layout.fillWidth: true
        kind: "light"
        text: qsTr("Open in Photoshop")
        enabled: form.enabled && root.handoff.available && root.targets.length > 0
                 && fileName.valid
        onClicked: {
            root.failure = root.handoff.start({
                bit_depth: Number(root.depth),
                tiff_compression: root.compression,
                out_dir: root.folder,
                file_name_pattern: fileName.pattern
            }, root.targets)
            root.started = !root.failure
        }
    }
}
