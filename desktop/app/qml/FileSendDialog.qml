pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

C.Popup {
    id: dialog
    parent: C.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(600, parent.width - 32)
    height: Math.min(568, parent.height - 32)
    padding: height < 540 ? 16 : Theme.space3
    modal: true
    focus: true
    closePolicy: Service.preparingFiles ? C.Popup.NoAutoClose : C.Popup.CloseOnEscape
    property string retryDevice: ""
    property string retryName: ""
    property string targetId: ""
    readonly property var target: Service.deviceInfo.find(phone => phone.id === targetId)
    readonly property int count: Service.selectedFiles.length
    readonly property int freeSlots: 20 - Service.outgoingFiles.filter(file => file.deviceId === targetId).length
    readonly property double total: Service.selectedFiles.reduce((sum, file) => sum + Number(file.size), 0)
    signal queued()
    onOpened: {
        targetId = retryDevice || (Service.deviceCount === 1 ? String(Service.deviceInfo[0].id) : "");
        Service.refresh();
        if (!target)
            picker.forceActiveFocus();
        else
            add.forceActiveFocus();
    }
    onClosed: {
        retryDevice = "";
        retryName = "";
        Service.resetFiles();
    }
    Connections {
        target: Service
        function onFilesQueued(): void {
            dialog.close();
            dialog.queued();
        }
    }
    component Label: Text {
        font.family: Theme.fontFamily
        font.pixelSize: 14
        color: Theme.text
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }
    background: Rectangle {
        color: Theme.surfaceRaised
        radius: Theme.panelRadius
        border.color: Theme.outline
    }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Label {
                Layout.fillWidth: true
                font.pixelSize: Theme.titleSize
                font.weight: Font.DemiBold
                text: dialog.retryName ? qsTr("Retry transfer") : qsTr("Send files")
            }
            NavButton {
                id: add
                objectName: "addFiles"
                label: dialog.count ? qsTr("Add files") : qsTr("Choose files")
                symbol: "+"
                enabled: !Service.preparingFiles && dialog.count < 20
                onClicked: Service.chooseFiles()
            }
        }
        RowLayout {
            spacing: 14
            Label { text: qsTr("To") }
            C.ComboBox {
                id: picker
                objectName: "fileDestination"
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                Accessible.name: qsTr("Destination phone")
                model: Service.deviceInfo
                textRole: "name"
                currentIndex: Service.deviceInfo.findIndex(phone => phone.id === dialog.targetId)
                displayText: dialog.target ? String(dialog.target.name) : qsTr("Choose a phone")
                enabled: !Service.preparingFiles
                onActivated: index => dialog.targetId = String(Service.deviceInfo[index].id)
                palette.text: Theme.text
                palette.buttonText: Theme.text
                palette.windowText: Theme.text
                palette.window: Theme.surfaceRaised
                palette.base: Theme.surfaceRaised
                palette.highlight: Theme.accent
                palette.highlightedText: Theme.accentText
                indicator: LineIcon {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    name: "forward"
                    rotation: 90
                    color: Theme.text
                }
                background: Rectangle {
                    color: Theme.contentSurface
                    radius: Theme.radius
                    border.color: picker.visualFocus ? Theme.accent : Theme.outline
                }
            }
            ColumnLayout {
                visible: !!dialog.target && Service.available
                spacing: 2
                Label {
                    text: dialog.target?.online ? qsTr("Connected") : qsTr("Offline")
                    color: dialog.target?.online ? Theme.success : Theme.warning
                }
                Label {
                    text: qsTr("%1 of 20 queued").arg(20 - dialog.freeSlots)
                    color: Theme.secondaryText
                    font.pixelSize: 12
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Theme.radius
            color: fileDrop.containsDrag ? Theme.accentSoft : Theme.contentSurface
            border.color: fileDrop.containsDrag ? Theme.accent : Theme.glassBorder
            ColumnLayout {
                anchors.centerIn: parent
                visible: !dialog.count || fileDrop.containsDrag
                spacing: 12
                LineIcon {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 36
                    name: "files"
                    color: Theme.accent
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Drop files here")
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: Math.max(0, dialog.width - 96)
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideMiddle
                    text: dialog.retryName ? qsTr("Choose %1 again to retry.").arg(dialog.retryName)
                                           : qsTr("Review your selection before sending.")
                    color: Theme.secondaryText
                }
            }
            ListView {
                id: files
                objectName: "selectedFileList"
                anchors.fill: parent
                anchors.margins: 8
                visible: !fileDrop.containsDrag && dialog.count > 0
                clip: true
                model: Service.selectedFiles
                C.ScrollBar.vertical: C.ScrollBar {}
                delegate: RowLayout {
                    id: row
                    required property int index
                    required property var modelData
                    width: ListView.view.width - 10
                    height: 56
                    spacing: 10
                    LineIcon { name: "files"; color: Theme.accent }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.name
                            elide: Text.ElideMiddle
                            font.weight: Font.DemiBold
                        }
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.path
                            elide: Text.ElideMiddle
                            font.pixelSize: 12
                            color: Theme.secondaryText
                        }
                    }
                    Label { text: Theme.fileSize(row.modelData.size) }
                    IconButton {
                        objectName: "removeFile" + row.index
                        iconName: "close"
                        label: qsTr("Remove %1").arg(row.modelData.name)
                        enabled: !Service.preparingFiles
                        onClicked: Service.removeFile(row.index)
                    }
                }
            }
            DropArea {
                id: fileDrop
                anchors.fill: parent
                enabled: !Service.preparingFiles
                onEntered: drag => drag.accepted = drag.hasUrls && !!(drag.supportedActions & Qt.CopyAction)
                onDropped: drop => {
                    Service.addFiles(drop.urls);
                    drop.accept(Qt.CopyAction);
                }
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: !Service.available ? qsTr("Desktop service unavailable. Keep this window open to try again.")
                : Service.preparingFiles ? qsTr("%1 · %2%").arg(Service.selectionMessage).arg(Service.fileProgress)
                : dialog.target && dialog.count > dialog.freeSlots ? qsTr("Only %1 queue slots left on this phone. Remove files or free up space in Transfers.").arg(dialog.freeSlots)
                : Service.selectionMessage || (dialog.target && !dialog.target.online
                    ? qsTr("Files will wait on this PC until your phone reconnects.")
                    : qsTr("Open LinkDeck on your phone to save the files."))
            color: Service.preparingFiles ? Theme.accent : !Service.available || Service.selectionMessage || dialog.count > dialog.freeSlots ? Theme.warning : Theme.secondaryText
        }
        C.ProgressBar {
            Layout.fillWidth: true
            visible: Service.preparingFiles
            to: 100
            value: Service.fileProgress
            palette.highlight: Theme.accent
        }
        RowLayout {
            Label {
                Layout.fillWidth: true
                text: dialog.count === 1 ? qsTr("1 file · %1").arg(Theme.fileSize(dialog.total))
                    : qsTr("%1 files · %2").arg(dialog.count).arg(Theme.fileSize(dialog.total))
                color: Theme.secondaryText
            }
            NavButton {
                label: Service.preparingFiles ? qsTr("Stop") : qsTr("Cancel")
                symbol: "close"
                onClicked: Service.preparingFiles ? Service.stopPreparingFiles() : dialog.close()
            }
            NavButton {
                objectName: "queueFiles"
                current: true
                label: dialog.target && !dialog.target.online ? qsTr("Queue files") : qsTr("Send files")
                symbol: "send"
                enabled: !!dialog.target && dialog.count > 0 && dialog.count <= dialog.freeSlots && Service.available && !Service.preparingFiles
                onClicked: Service.queueFiles(dialog.targetId)
            }
        }
    }
}
