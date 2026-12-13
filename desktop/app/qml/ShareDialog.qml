pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

C.Popup {
    id: dialog
    parent: C.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(560, parent.width - 32)
    height: Math.min(540, parent.height - 32)
    modal: true
    focus: true
    padding: Theme.space3
    property bool clipboardMode: false
    onClosed: clipboardMode = false
    property bool sending: false
    property bool pending: false
    property bool confirming: false
    property string feedback: ""
    onOpened: {
        confirming = false;
        feedback = "";
        Service.refresh();
        if (!clipboardMode) draft.forceActiveFocus();
    }

    Connections {
        target: Service
        function onShareQueued(success: bool): void {
            dialog.sending = false;
            if (success) {
                draft.clear();
                dialog.pending = true;
            }
            dialog.feedback = Service.shareStatus;
        }
    }

    background: Rectangle {
        color: Theme.surfaceRaised
        radius: Theme.radius
        border.color: Theme.outline
    }

    contentItem: StackLayout {
        currentIndex: dialog.clipboardMode ? 1 : 0
        ColumnLayout {
            spacing: Theme.space2
            RowLayout {
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Text and links")
                    font.family: Theme.fontFamily
                    font.pointSize: Theme.titleSize
                    color: Theme.text
                }
                NavButton {
                    objectName: "openClipboard"
                    label: qsTr("Clipboard")
                    symbol: "copy"
                    enabled: !dialog.sending
                    onClicked: dialog.clipboardMode = true
                }
                NavButton {
                    compact: true
                    label: qsTr("Close")
                    symbol: "close"
                    onClicked: dialog.close()
                }
            }
            C.ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 88
                contentWidth: availableWidth
                clip: true
                C.TextArea {
                    id: draft
                    objectName: "shareDraft"
                    Accessible.name: qsTr("Text or link to send")
                    placeholderText: qsTr("Type or paste text or a link")
                    placeholderTextColor: Theme.secondaryText
                    color: Theme.text
                    font.family: Theme.fontFamily
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    readOnly: dialog.sending
                    onTextChanged: dialog.feedback = ""
                    Keys.onReturnPressed: event => {
                        if (event.modifiers & Qt.ControlModifier) {
                            if (send.enabled) send.click();
                        } else {
                            event.accepted = false;
                        }
                    }
                    background: Rectangle {
                        color: Theme.canvas
                        radius: Theme.radius
                        border.color: draft.activeFocus ? Theme.accent : Theme.outline
                    }
                }
            }
            RowLayout {
                C.ComboBox {
                    id: phone
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Destination phone")
                    property string targetId: ""
                    model: Service.devices
                    currentIndex: {
                        if (!targetId)
                            return Service.deviceCount === 1 ? 0 : -1;
                        return Service.deviceInfo.findIndex(device => device.id === targetId);
                    }
                    onActivated: targetId = String(currentValue)
                    palette.text: Theme.text
                    palette.buttonText: Theme.text
                    palette.window: Theme.surface
                    background: Rectangle {
                        color: Theme.canvas
                        radius: Theme.radius
                        border.color: phone.activeFocus ? Theme.accent : Theme.outline
                    }
                    textRole: "deviceName"
                    valueRole: "deviceId"
                    enabled: !dialog.sending
                    displayText: !count ? qsTr("No paired phone")
                                        : currentIndex < 0 ? qsTr("Choose a phone") : currentText
                }
                NavButton {
                    id: send
                    objectName: "sendShare"
                    label: dialog.sending ? qsTr("Sending…") : qsTr("Send")
                    symbol: "send"
                    current: true
                    enabled: !dialog.sending && Service.available && !!phone.currentValue
                             && draft.text.trim().length > 0
                    onClicked: {
                        dialog.sending = true;
                        Service.queueShare(String(phone.currentValue), draft.text);
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                text: !Service.available ? qsTr("Desktop service unavailable")
                                         : dialog.feedback || qsTr("On Android, open Transfers → Receive and check for text and links.")
                color: Theme.secondaryText
                wrapMode: Text.Wrap
            }
            RowLayout {
                NavButton {
                    label: qsTr("Received")
                    symbol: "copy"
                    current: !dialog.pending
                    onClicked: dialog.pending = false
                }
                NavButton {
                    label: qsTr("Pending")
                    symbol: "send"
                    current: dialog.pending
                    onClicked: dialog.pending = true
                }
                Item { Layout.fillWidth: true }
                NavButton {
                    objectName: "clearShares"
                    visible: items.count > 0 && !dialog.confirming
                    enabled: Service.available
                    label: qsTr("Clear all")
                    symbol: "close"
                    onClicked: dialog.confirming = true
                }
            }
            RowLayout {
                visible: dialog.confirming
                Text {
                    Layout.fillWidth: true
                    text: dialog.pending ? qsTr("Cancel all pending shares for all phones?")
                                         : qsTr("Clear received history for all phones?")
                    color: Theme.text
                    wrapMode: Text.Wrap
                }
                NavButton {
                    label: qsTr("Cancel")
                    symbol: "close"
                    onClicked: dialog.confirming = false
                }
                NavButton {
                    objectName: "confirmClearShares"
                    label: qsTr("Clear")
                    symbol: "check"
                    enabled: Service.available
                    onClicked: {
                        if (dialog.pending)
                            Service.clearOutgoingShares();
                        else
                            Service.clearSharedItems();
                        dialog.confirming = false;
                        dialog.feedback = "";
                    }
                }
            }
            ListView {
                id: items
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: dialog.pending ? Service.outgoingShares : Service.sharedItems
                C.ScrollBar.vertical: C.ScrollBar {}
                Text {
                    anchors.centerIn: parent
                    visible: items.count === 0
                    text: dialog.pending ? qsTr("No pending shares") : qsTr("No text received yet")
                    color: Theme.secondaryText
                }
                delegate: RowLayout {
                    id: row
                    required property var modelData
                    width: items.width - 12
                    height: 70
                    ColumnLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: row.modelData.deviceName
                            textFormat: Text.PlainText
                            color: Theme.secondaryText
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: row.modelData.text
                            textFormat: Text.PlainText
                            color: Theme.text
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                            elide: Text.ElideRight
                        }
                    }
                    NavButton {
                        objectName: "copyShare"
                        label: qsTr("Copy")
                        symbol: "copy"
                        onClicked: {
                            Service.copyText(String(row.modelData.text));
                            dialog.feedback = qsTr("Copied to clipboard");
                        }
                    }
                }
            }
        }
        ClipboardPane {
            onBackRequested: {
                dialog.clipboardMode = false;
                draft.forceActiveFocus();
            }
            onPasteRequested: {
                dialog.clipboardMode = false;
                draft.forceActiveFocus();
                draft.paste();
            }
            onCloseRequested: dialog.close()
        }
    }
    onPendingChanged: confirming = false
}
