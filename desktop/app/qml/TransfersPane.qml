pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Sends a file to a phone and lists queued, active and past transfers.
ColumnLayout {
    id: pane
    property bool fileSendOpen: false

    function revealTransfer(fileId: string): void {
        fileSendOpen = false;
        Qt.callLater(function () {
            const index = Service.transfers.findIndex(entry => entry.id === fileId);
            if (index >= 0) {
                history.currentIndex = index;
                history.positionViewAtIndex(index, ListView.Beginning);
            }
        });
    }

    spacing: Theme.space2
    RowLayout {
        Layout.fillWidth: true
        Text {
            Layout.fillWidth: true
            text: qsTr("Send to phone")
            color: Theme.text
            font.family: Theme.fontFamily
            font.pointSize: 17
            font.weight: Font.DemiBold
        }
        NavButton {
            label: pane.fileSendOpen ? qsTr("Hide") : qsTr("Choose file")
            symbol: pane.fileSendOpen ? "−" : "+"
            onClicked: pane.fileSendOpen = !pane.fileSendOpen
        }
    }
    Text {
        visible: pane.fileSendOpen
        Layout.fillWidth: true
        text: qsTr("Choose a target phone, then a local file. The phone must open LinkDeck and save it.")
        color: Theme.secondaryText
        wrapMode: Text.WordWrap
    }
    ListView {
        visible: pane.fileSendOpen && Service.deviceCount > 0
        Layout.fillWidth: true
        Layout.preferredHeight: visible ? Math.min(Service.deviceCount * 52, 104) : 0
        model: Service.devices
        clip: true
        delegate: RowLayout {
            id: sendTarget
            required property string deviceId
            required property string deviceName
            width: ListView.view.width
            height: 52
            Text {
                Layout.fillWidth: true
                text: sendTarget.deviceName
                textFormat: Text.PlainText
                color: Theme.secondaryText
                elide: Text.ElideRight
            }
            NavButton {
                label: qsTr("Select file")
                symbol: "→"
                onClicked: Service.chooseFile(sendTarget.deviceId)
            }
        }
    }
    Text {
        visible: Service.fileStatus.length > 0
        Layout.fillWidth: true
        text: Service.fileStatus
        color: Theme.accent
        wrapMode: Text.WordWrap
    }
    Text {
        visible: Service.outgoingFiles.length > 0
        text: qsTr("Waiting on phones: %1").arg(Service.outgoingFiles.length)
        color: Theme.secondaryText
        font.pointSize: 9
    }
    ListView {
        visible: Service.outgoingFiles.length > 0
        Layout.fillWidth: true
        Layout.preferredHeight: visible ? Math.min(Service.outgoingFiles.length * 62, 124) : 0
        model: Service.outgoingFiles
        clip: true
        delegate: RowLayout {
            id: outboundDelegate
            required property var modelData
            width: ListView.view.width
            height: 62
            Text {
                Layout.fillWidth: true
                text: String(outboundDelegate.modelData.fileName) + " · " + String(outboundDelegate.modelData.deviceName)
                textFormat: Text.PlainText
                color: Theme.text
                elide: Text.ElideRight
            }
            NavButton {
                label: qsTr("Cancel")
                symbol: "×"
                onClicked: Service.cancelOutgoingFile(String(outboundDelegate.modelData.deviceId), String(outboundDelegate.modelData.id))
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Text {
            Layout.fillWidth: true
            text: qsTr("Transfer history")
            color: Theme.text
            font.family: Theme.fontFamily
            font.pointSize: 17
            font.weight: Font.DemiBold
        }
        NavButton {
            visible: Service.transfers.length > 0
            label: qsTr("Clear history")
            symbol: "×"
            onClicked: Service.clearTransferHistory()
        }
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("Approved incoming files go to %1; selected media goes to Pictures/LinkDeck by date. Existing files receive a safe new name.").arg(Service.transferInbox || qsTr("your Downloads folder"))
        color: Theme.secondaryText
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
    }
    Text {
        visible: Service.transfers.length === 0
        text: qsTr("No transfers yet. Choose files in the Android app or send one from here.")
        color: Theme.mutedText
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
    }
    ListView {
        id: history
        objectName: "transferHistory"
        currentIndex: -1
        Layout.fillWidth: true
        Layout.fillHeight: true
        visible: Service.transfers.length > 0
        model: Service.transfers
        spacing: Theme.space1
        clip: true
        delegate: Rectangle {
            id: transferDelegate
            required property var modelData
            width: ListView.view.width
            height: 110
            radius: Theme.radius
            color: Theme.surfaceRaised
            RowLayout {
                anchors.fill: parent
                anchors.margins: Theme.space2
                spacing: Theme.space2
                ColumnLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: String(transferDelegate.modelData.fileName) + " · " + String(transferDelegate.modelData.deviceName)
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.pointSize: 11
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Text {
                        text: transferDelegate.modelData.state === "queued" ? qsTr("Waiting on phone") : transferDelegate.modelData.state === "awaiting_approval" ? qsTr("Waiting for your approval") : transferDelegate.modelData.state === "completed" ? transferDelegate.modelData.direction === "outgoing" ? qsTr("Saved on phone") : qsTr("Completed") : transferDelegate.modelData.state === "interrupted" ? qsTr("Interrupted — retry on phone") : transferDelegate.modelData.state === "declined" ? transferDelegate.modelData.direction === "outgoing" ? qsTr("Canceled") : qsTr("Declined") : transferDelegate.modelData.state === "failed" ? transferDelegate.modelData.errorCode === "CONFLICT" ? qsTr("Already imported") : transferDelegate.modelData.errorCode === "SIZE_LIMIT" ? qsTr("Not enough space") : transferDelegate.modelData.errorCode === "HASH_MISMATCH" ? qsTr("Failed verification") : qsTr("Transfer failed") : qsTr("%1 / %2 bytes received").arg(transferDelegate.modelData.confirmedBytes).arg(transferDelegate.modelData.size)
                        color: Theme.secondaryText
                        font.pointSize: 9
                    }
                }
                NavButton {
                    visible: transferDelegate.modelData.state === "awaiting_approval"
                    label: qsTr("Decline")
                    symbol: "×"
                    onClicked: Service.rejectTransfer(String(transferDelegate.modelData.id))
                }
                NavButton {
                    visible: transferDelegate.modelData.state === "awaiting_approval"
                    label: transferDelegate.modelData.purpose === "photo" ? qsTr("Import") : qsTr("Accept")
                    symbol: "↓"
                    current: true
                    onClicked: Service.approveTransfer(String(transferDelegate.modelData.id))
                }
            }
        }
    }
}
