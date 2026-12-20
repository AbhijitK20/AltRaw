import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Effects

// Delete-from-project / remove-from-album confirmation popup. The host
// builds the confirm text and calls openWith(); acceptance is signalled
// back so the host can run the delete and clear pending targets.
//
// The defaults of title, confirmLabel, detailText, dangerText, noteText, and checkBoxText give
// the dialog with the title "Confirm Deletion" and the button "Delete". The delete of mounted
// photo files sets them (Mounted File Operations Plan, section 2.1): a check box, a paragraph
// that states the loss, and Cancel as the focused button.
Popup {
    id: root
    property var theme: null
    property var host: null
    property Item blurSource: null
    property string confirmText: ""
    // Empty: "Confirm Deletion".
    property string title: ""
    // Empty: "Delete".
    property string confirmLabel: ""
    // A paragraph below the confirm text, in the text color.
    property string detailText: ""
    // A paragraph below the confirm text, in the danger color: a loss that cannot be restored.
    property string dangerText: ""
    // A last line, for the part of the request that the paragraphs do not describe.
    property string noteText: ""
    // Not empty: the dialog shows a check box with this label, clear at each open, and Cancel
    // has the focus when the dialog opens. The host reads checkBoxChecked when it confirms.
    property string checkBoxText: ""
    property bool checkBoxChecked: false
    // Image deletes add the note about source files; a collection delete writes its own text.
    property bool appendSourceFilesNote: true
    // Image deletes stay disabled while a task locks the clicked image; the delete skips each
    // other locked image (#1135). Other hosts bind their own.
    property bool confirmEnabled: appModules.interactionPolicy.canDeleteFocused
    signal cancelled()
    signal confirmed()
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    width: host ? Math.min(host.width - 36, 520) : 520
    height: deleteConfirmContent.implicitHeight + 36
    x: host ? Math.round((host.width - width) / 2) : 0
    y: host ? Math.round((host.height - height) / 2) : 0

    Overlay.modal: Item {
        anchors.fill: parent

        MultiEffect {
            anchors.fill: parent
            source: root.blurSource
            blurEnabled: true
            blur: 0.6
            blurMax: 64
            saturation: -0.2
        }

        Rectangle {
            anchors.fill: parent
            color: root.theme ? root.theme.colOverlay : Qt.rgba(0, 0, 0, 0.5)
        }

        MouseArea { anchors.fill: parent; hoverEnabled: true }
    }

    background: Rectangle {
        radius: 14
        color: root.theme ? root.theme.colBgPanel : "#1C1C1D"
        border.width: 0
    }

    onClosed: {
        root.confirmText = ""
    }

    // The box is clear at each open: no state of an earlier dialog selects a permanent delete.
    // It keeps its value after the close, so the host reads it in onConfirmed.
    function openWith(text) {
        root.confirmText = text
        root.checkBoxChecked = false
        root.open()
    }

    onOpened: {
        if (root.checkBoxText.length > 0) {
            deleteCancelButton.forceActiveFocus()
        }
    }

    contentItem: ColumnLayout {
        id: deleteConfirmContent
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 18
        spacing: 12

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: root.title.length > 0 ? root.title : qsTr("Confirm Deletion")
            font.family: root.theme ? root.theme.headlineFontFamily : appTheme.headlineFontFamily
            font.pixelSize: 24
            font.weight: 700
            color: root.theme ? root.theme.colText : appTheme.textColor
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: root.confirmText.length === 0
                  ? ""
                  : root.appendSourceFilesNote
                    ? qsTr("%1\nOriginal source files on disk will be kept.")
                          .arg(root.confirmText)
                    : root.confirmText
            color: root.theme ? root.theme.colText : appTheme.textColor
        }

        Label {
            objectName: "deleteConfirmDetail"
            Layout.fillWidth: true
            visible: root.detailText.length > 0
            wrapMode: Text.WordWrap
            text: root.detailText
            color: root.theme ? root.theme.colText : appTheme.textColor
        }

        Label {
            objectName: "deleteConfirmDanger"
            Layout.fillWidth: true
            visible: root.dangerText.length > 0
            wrapMode: Text.WordWrap
            text: root.dangerText
            color: root.theme ? root.theme.colDanger : appTheme.dangerColor
        }

        Label {
            objectName: "deleteConfirmNote"
            Layout.fillWidth: true
            visible: root.noteText.length > 0
            wrapMode: Text.WordWrap
            text: root.noteText
            color: root.theme ? root.theme.colTextMuted : appTheme.textMutedColor
        }

        ThemeCheckBox {
            objectName: "deleteConfirmCheckBox"
            visible: root.checkBoxText.length > 0
            text: root.checkBoxText
            checked: root.checkBoxChecked
            alwaysPrimaryText: true
            onToggled: function(checked) { root.checkBoxChecked = checked }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Item { Layout.fillWidth: true }

            Button {
                id: deleteCancelButton
                text: qsTr("Cancel")
                Material.background: root.theme ? root.theme.colButtonSecondary : "#3A3F44"
                Material.foreground: root.theme ? root.theme.colText : appTheme.textColor
                onClicked: {
                    root.cancelled()
                    root.close()
                }
            }

            Button {
                id: deleteConfirmButton
                text: root.confirmLabel.length > 0 ? root.confirmLabel : qsTr("Delete")
                enabled: root.confirmEnabled
                Material.background: root.theme ? root.theme.colDanger : appTheme.dangerColor
                Material.foreground: root.theme ? root.theme.colText : appTheme.textColor
                onClicked: {
                    root.close()
                    root.confirmed()
                }
            }
        }
    }
}