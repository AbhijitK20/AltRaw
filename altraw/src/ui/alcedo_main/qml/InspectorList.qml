//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

import QtQuick
import QtQuick.Controls

Rectangle {
    id: root

    property alias model: view.model
    property alias delegate: view.delegate
    property alias listObjectName: view.objectName

    radius: appTheme.controlRadiusSmall
    color: appTheme.bgBaseColor
    border.width: 1
    border.color: appTheme.cardBorderColor
    clip: true

    ListView {
        id: view
        anchors.fill: parent
        anchors.margins: appTheme.spaceXs
        clip: true
        spacing: appTheme.spaceXs
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {
            policy: view.contentHeight > view.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            contentItem: Rectangle {
                implicitWidth: appTheme.spaceXs + 1
                radius: appTheme.badgeRadius
                readonly property color ink: appTheme.textMutedColor
                color: Qt.rgba(ink.r, ink.g, ink.b, 0.45)
            }
            background: Item {}
        }
    }
}
