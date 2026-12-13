pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

C.Popup {
    id: dialog
    parent: C.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(540, parent.width - 32)
    height: Math.min(parent.height - 32, body.implicitHeight + header.height + footer.height + 2 * Theme.space2 + verticalPadding * 2)
    padding: Theme.space3
    modal: true
    focus: true
    readonly property bool listening: Service.available && Service.listeningPort > 0
    readonly property bool current: listening && Service.devicesCurrent
    readonly property bool offline: Service.deviceInfo.some(phone => !phone.online)
    property string checked: ""
    function check(): void {
        checked = "";
        Service.checkConnection();
    }
    onOpened: {
        view.contentItem.contentY = 0;
        check();
        dismiss.forceActiveFocus();
    }
    Connections {
        target: Service
        function onConnectionChecked(): void {
            dialog.checked = Qt.formatTime(new Date(), "hh:mm:ss");
        }
    }

    component Label: Text {
        font.family: Theme.fontFamily
        font.pixelSize: 14
        color: Theme.text
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    component CheckRow: RowLayout {
        id: row
        required property string title
        required property string status
        required property bool ok
        property bool unknown: false
        property string note: ""
        Layout.fillWidth: true
        spacing: 12
        Layout.minimumHeight: 44
        Rectangle {
            Layout.preferredWidth: 10
            Layout.preferredHeight: 10
            radius: 5
            color: row.unknown ? Theme.mutedText : row.ok ? Theme.success : Theme.warning
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            Label {
                Layout.fillWidth: true
                text: row.title
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                visible: text !== ""
                text: row.note
                font.pixelSize: 12
                color: Theme.secondaryText
            }
        }
        Label {
            text: row.status
            font.weight: Font.DemiBold
        }
    }

    background: Rectangle {
        color: Theme.surfaceRaised
        radius: Theme.panelRadius
        border.color: Theme.outline
    }
    contentItem: ColumnLayout {
        spacing: Theme.space2
        RowLayout {
            id: header
            Label {
                Layout.fillWidth: true
                text: qsTr("Connection check")
                font.pixelSize: Theme.titleSize
                font.weight: Font.DemiBold
            }
            NavButton {
                id: dismiss
                compact: true
                label: qsTr("Close")
                symbol: "close"
                onClicked: dialog.close()
            }
        }
        C.ScrollView {
            id: view
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: body
                width: view.availableWidth - 10
                spacing: 8
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: advice.implicitHeight + 32
                    color: Theme.accentSoft
                    radius: Theme.radius
                    Label {
                        id: advice
                        objectName: "connectionAdvice"
                        anchors.fill: parent
                        anchors.margins: 16
                        lineHeight: 1.2
                        text: {
                            if (!Service.available)
                                return qsTr("Start the LinkDeck background service on this PC. If you installed the desktop package, run systemctl --user start linkdeckd.service in a terminal.");
                            if (!dialog.listening) {
                                switch (Service.networkIssue) {
                                case "listener":
                                    return qsTr("LinkDeck couldn’t open its network port. Close any other running copy of linkdeckd. The service retries automatically.");
                                case "identity":
                                    return qsTr("This PC’s saved identity is missing. Unlock or restore the original keyring so paired phones can recognize this PC.");
                                case "keyring":
                                    return qsTr("Unlock your desktop keyring so LinkDeck can load its credentials. The service retries automatically.");
                                default:
                                    return Service.detail || qsTr("Waiting for the secure connection to start.");
                                }
                            }
                            if (!Service.devicesCurrent)
                                return qsTr("Phone status is unavailable. Check again to refresh your paired devices.");
                            if (!Service.deviceCount)
                                return qsTr("This PC is ready. Close this check and choose your phone type to begin pairing.");
                            if (dialog.offline)
                                return qsTr("Use the same local network on both devices. Keep LinkDeck open on the offline phone and select Check again.");
                            return qsTr("All paired phones are connected. Calls and messages use a separate Bluetooth connection.");
                        }
                    }
                }
                CheckRow {
                    title: qsTr("Desktop service")
                    ok: Service.available
                    status: ok ? qsTr("Running") : qsTr("Unavailable")
                }
                CheckRow {
                    title: qsTr("Secure connection on this PC")
                    ok: dialog.listening
                    unknown: !Service.available || Service.listeningPort < 0
                    status: unknown ? qsTr("Unknown") : ok ? qsTr("Port %1").arg(Service.listeningPort) : qsTr("Not ready")
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: Theme.outline
                    visible: Service.deviceCount > 0
                }
                Repeater {
                    model: dialog.visible ? Service.deviceInfo : []
                    delegate: CheckRow {
                        required property var modelData
                        title: String(modelData.name || qsTr("Phone"))
                        unknown: !dialog.current
                        ok: !!modelData.online
                        status: unknown ? qsTr("Unknown") : ok ? qsTr("Connected") : qsTr("Offline")
                        note: {
                            if (!modelData.lastSeen || (ok && !unknown))
                                return "";
                            const date = new Date(modelData.lastSeen);
                            return isNaN(date.getTime()) ? "" : qsTr("Last connected %1").arg(date.toLocaleString(Qt.locale(), "d MMM yyyy, hh:mm"));
                        }
                    }
                }
            }
        }
        RowLayout {
            id: footer
            Label {
                Layout.fillWidth: true
                color: Theme.secondaryText
                text: dialog.checked ? qsTr("Checked at %1").arg(dialog.checked) : qsTr("Checking…")
            }
            NavButton {
                id: retry
                objectName: "checkAgain"
                label: qsTr("Check again")
                symbol: "refresh"
                current: true
                enabled: dialog.checked !== ""
                onClicked: dialog.check()
            }
        }
    }
}
