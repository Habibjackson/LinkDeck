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
    readonly property bool compact: parent.height < 600
    padding: compact ? Theme.space2 : Theme.space3
    modal: true
    focus: true
    readonly property bool listening: Service.available && Service.listeningPort > 0
    readonly property bool current: listening && Service.devicesCurrent
    readonly property bool offline: Service.deviceInfo.some(phone => !phone.online)
    readonly property bool ready: current && !offline
    readonly property bool canStart: !Service.available && Service.startupAvailable
    readonly property bool blocked: Service.available && !listening && Service.networkIssue !== ""
    readonly property bool busy: checked === ""
    property string checked: ""
    property string attempt: ""
    function check(recover: bool): void {
        attempt = recover && canStart ? "service" : recover && Service.canRetryNetwork ? Service.networkIssue : "";
        checked = "";
        if (attempt)
            Service.recoverConnection();
        else
            Service.checkConnection();
    }
    onOpened: {
        view.contentItem.contentY = 0;
        if (!Service.available)
            Service.refreshStartup();
        check(false);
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
        Layout.minimumHeight: dialog.compact ? 40 : 44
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
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Connection check")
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
            objectName: "connectionResults"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: body
                width: view.availableWidth - 10
                spacing: dialog.compact ? 6 : 8
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: guidance.implicitHeight + 28
                    color: Theme.accentSoft
                    radius: Theme.radius
                    ColumnLayout {
                        id: guidance
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 5
                        RowLayout {
                            spacing: 8
                            LineIcon {
                                name: dialog.busy ? "refresh" : dialog.ready ? "check"
                                    : dialog.current ? "phone" : "computer"
                                color: Theme.accent
                                Layout.preferredWidth: 18
                                Layout.preferredHeight: 18
                            }
                            Label {
                                objectName: "connectionSummary"
                                Layout.fillWidth: true
                                font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                                text: {
                                    if (dialog.busy)
                                        return dialog.attempt === "service" ? qsTr("Starting the service…")
                                            : dialog.attempt ? qsTr("Retrying the connection…") : qsTr("Checking the connection…");
                                    if (!Service.available)
                                        return dialog.attempt === "service" ? qsTr("The service didn’t respond") : qsTr("Desktop service unavailable");
                                    if (dialog.blocked)
                                        return dialog.attempt === Service.networkIssue ? qsTr("Still unable to connect") : qsTr("This PC needs attention");
                                    if (!dialog.listening) return qsTr("Preparing this PC");
                                    if (!Service.devicesCurrent) return qsTr("Phone status unavailable");
                                    if (!Service.deviceCount) return qsTr("Ready to pair");
                                    return dialog.offline ? qsTr("Check the connection on your phone") : qsTr("Connected");
                                }
                            }
                        }
                        Label {
                            objectName: "connectionAdvice"
                            Layout.fillWidth: true
                            lineHeight: 1.15
                            text: {
                                if (!Service.available) {
                                    if (dialog.canStart && (dialog.busy || dialog.attempt !== "service"))
                                        return qsTr("Start LinkDeck’s background service for this session. Your login settings stay the same.");
                                    if (dialog.canStart)
                                        return qsTr("Try again or check the service in a terminal with systemctl --user status linkdeckd.service.");
                                    return qsTr("Check that the LinkDeck desktop package is installed. If you built LinkDeck from source, start linkdeckd and check again.");
                                }
                                if (!dialog.listening) {
                                    switch (Service.networkIssue) {
                                    case "listener":
                                        return qsTr("LinkDeck couldn’t open its network port. Close any other running copy of linkdeckd.");
                                    case "identity":
                                        return qsTr("This PC’s saved identity is missing. Unlock or restore the original keyring so paired phones can recognize this PC.");
                                    case "keyring":
                                        return qsTr("Unlock your desktop keyring so LinkDeck can load this PC’s saved credentials.");
                                    default:
                                        return Service.detail || qsTr("Waiting for the secure connection to start.");
                                    }
                                }
                                if (!Service.devicesCurrent)
                                    return qsTr("Phone status is unavailable. Check again to refresh your paired devices.");
                                if (!Service.deviceCount)
                                    return qsTr("Select Show QR code in setup to pair your phone.");
                                if (dialog.offline)
                                    return qsTr("Use the same local network. In LinkDeck on Android, tap Settings → Connection → Check connection. Turn on Keep connected to reconnect automatically.");
                                return qsTr("All paired phones are connected. Calls and messages use a separate Bluetooth connection.");
                            }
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
                text: dialog.busy ? qsTr("Checking…") : dialog.blocked ? qsTr("LinkDeck retries automatically")
                    : qsTr("Checked at %1").arg(dialog.checked)
            }
            NavButton {
                objectName: "checkAgain"
                label: dialog.canStart ? qsTr("Start service") : Service.canRetryNetwork ? qsTr("Retry now") : qsTr("Check again")
                symbol: dialog.canStart ? "play" : "refresh"
                current: !dialog.ready
                enabled: !dialog.busy
                onClicked: dialog.check(true)
            }
            NavButton {
                objectName: "connectionDone"
                visible: dialog.ready && !dialog.busy
                label: Service.deviceCount ? qsTr("Done") : qsTr("Back to setup")
                symbol: Service.deviceCount ? "check" : "back"
                current: true
                onClicked: dialog.close()
            }
        }
    }
}
