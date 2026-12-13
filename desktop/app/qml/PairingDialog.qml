pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Rectangle {
    id: dialog
    objectName: "pairingDialog"

    signal diagnosticsRequested()
    signal closed()
    property bool onboarding: false
    property int previousCount: -1
    property bool creating: false
    property bool approving: false
    property bool scanning: false
    property bool copied: false
    property double deadline: 0
    property int remaining: 0
    readonly property bool ready: Service.available && Service.listeningPort > 0 && Service.devicesCurrent
    readonly property bool pending: !!Service.pendingPairing.requestId
    readonly property bool invitation: scanning && Service.invitation !== "" && !pending
    readonly property int step: pending ? 3 : scanning ? 2 : 1
    readonly property bool compact: height < 600 || width < 720
    color: onboarding ? Theme.canvas : Theme.scrim
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Pair a phone")
    focus: true
    function back(): void {
        if (pending || creating) return;
        if (scanning) {
            scanning = false;
            Service.clearInvitation();
            start.forceActiveFocus();
        } else if (!onboarding) closed();
    }
    function createCode(): void {
        if (creating || !ready || pending) return;
        creating = true;
        scanning = true;
        copied = false;
        Service.beginPairing("");
    }
    Keys.onEscapePressed: back()
    onStepChanged: scroller.contentY = 0
    onPendingChanged: {
        if (!pending) approving = false;
        else reject.forceActiveFocus();
    }
    Connections {
        target: Service
        function onPairingChanged(): void {
            if (dialog.creating) {
                dialog.creating = false;
                if (Service.invitation) {
                    let expires = NaN;
                    try { expires = Date.parse(JSON.parse(Service.invitation).expiresAt || ""); }
                    catch (error) { expires = NaN; }
                    dialog.deadline = Number.isFinite(expires) ? expires : Date.now() + 120000;
                    countdown.update();
                    copy.forceActiveFocus();
                }
            }
            if (Service.pairingError) dialog.approving = false;
        }
        function onStateChanged(): void {
            if (dialog.previousCount > 0 && Service.deviceCount > dialog.previousCount)
                dialog.closed();
        }
    }
    Timer {
        id: countdown
        function update(): void {
            dialog.remaining = Math.max(0, Math.ceil((dialog.deadline - Date.now()) / 1000));
        }
        interval: 1000
        running: dialog.invitation
        repeat: true
        onTriggered: update()
    }
    Timer {
        id: copyFeedback
        interval: 2000
        onTriggered: dialog.copied = false
    }
    component Label: Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        font.family: Theme.fontFamily
        font.pixelSize: 15
        wrapMode: Text.Wrap
        color: Theme.secondaryText
    }
    component Instruction: RowLayout {
        id: line
        required property string icon
        required property string title
        required property string detail
        spacing: 14
        Rectangle {
            implicitWidth: 44
            implicitHeight: 44
            radius: 14
            color: Theme.accentSoft
            LineIcon { anchors.centerIn: parent; name: line.icon; color: Theme.accent }
        }
        ColumnLayout {
            spacing: 3
            Label { text: line.title; font.weight: Font.DemiBold; color: Theme.text }
            Label { text: line.detail; font.pixelSize: 14 }
        }
    }
    Rectangle {
        id: panel
        readonly property int inset: dialog.compact ? 20 : 32
        width: Math.min(700, dialog.width - 32)
        height: Math.min(dialog.height - 24, content.implicitHeight + 2 * inset)
        anchors.centerIn: parent
        radius: Theme.panelRadius
        color: Theme.surface
        border.color: Theme.outline
        Flickable {
            id: scroller
            anchors.fill: parent
            anchors.margins: panel.inset
            contentWidth: width
            contentHeight: content.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            C.ScrollBar.vertical: C.ScrollBar {}
            ColumnLayout {
                id: content
                width: scroller.width
                spacing: dialog.compact ? 12 : 20
                RowLayout {
                    spacing: 10
                    Repeater {
                        model: [qsTr("Prepare"), qsTr("Connect"), qsTr("Approve")]
                        delegate: RowLayout {
                            id: stage
                            required property int index
                            required property string modelData
                            spacing: 8
                            Rectangle {
                                implicitWidth: 26
                                implicitHeight: 26
                                radius: 13
                                color: stage.index + 1 <= dialog.step ? Theme.accentSoft : Theme.surfaceRaised
                                Text {
                                    anchors.centerIn: parent
                                    text: stage.index + 1 < dialog.step ? "✓" : String(stage.index + 1)
                                    color: stage.index + 1 <= dialog.step ? Theme.accent : Theme.secondaryText
                                    font.weight: Font.DemiBold
                                }
                            }
                            Label {
                                text: stage.modelData
                                color: dialog.step === stage.index + 1 ? Theme.accent : Theme.secondaryText
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                        }
                    }
                    IconButton {
                        visible: !dialog.onboarding && !dialog.pending
                        enabled: !dialog.creating
                        label: qsTr("Close")
                        iconName: "close"
                        onClicked: {
                            Service.clearInvitation();
                            dialog.closed();
                        }
                    }
                }
                Label {
                    text: dialog.pending ? qsTr("Approve this phone?")
                        : dialog.scanning ? qsTr("Scan with LinkDeck on your phone")
                        : dialog.onboarding ? qsTr("Welcome to LinkDeck") : qsTr("Connect another phone")
                    font.pixelSize: dialog.compact ? 24 : 29
                    font.weight: Font.DemiBold
                    color: Theme.text
                    Accessible.role: Accessible.Heading
                }
                ColumnLayout {
                    visible: dialog.step === 1
                    spacing: dialog.compact ? 14 : 20
                    Instruction {
                        icon: "phone"
                        title: qsTr("Open LinkDeck on Android")
                        detail: qsTr("Install the companion APK on your phone, then open the app.")
                    }
                    Instruction {
                        icon: "wifi"
                        title: qsTr("Use the same Wi-Fi network")
                        detail: qsTr("Bluetooth is only needed later for calls and SMS.")
                    }
                    Instruction {
                        icon: "check"
                        title: qsTr("You choose what to share")
                        detail: qsTr("Approve the phone on this PC. You can enable photos, contacts and notifications later.")
                    }
                }
                RowLayout {
                    visible: dialog.invitation
                    spacing: dialog.compact ? 18 : 28
                    PairingQr {
                        objectName: "pairingQr"
                        Layout.preferredWidth: dialog.compact ? 224 : 256
                        Layout.preferredHeight: Layout.preferredWidth
                        payload: dialog.invitation ? Service.invitation : ""
                        Accessible.name: qsTr("Pairing QR code")
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 12
                        Label {
                            text: qsTr("Tap Scan QR code in the Android app. Keep both devices on the same network.")
                            color: Theme.text
                        }
                        Label {
                            text: qsTr("No camera? Tap Enter pairing code.")
                            font.pixelSize: 14
                        }
                        Label {
                            objectName: "manualPairingCode"
                            text: Service.manualPairingCode
                            font.pixelSize: dialog.compact ? 17 : 20
                            font.weight: Font.DemiBold
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            color: Theme.text
                            Accessible.name: qsTr("Pairing code")
                        }
                        RowLayout {
                            NavButton {
                                id: copy
                                objectName: "copyPairingCode"
                                label: dialog.copied ? qsTr("Copied") : qsTr("Copy code")
                                symbol: dialog.copied ? "check" : "copy"
                                enabled: !dialog.creating && !!Service.manualPairingCode
                                onClicked: {
                                    Service.copyPairingCode();
                                    dialog.copied = true;
                                    copyFeedback.restart();
                                }
                            }
                            NavButton {
                                objectName: "renewPairingCode"
                                label: qsTr("New code")
                                symbol: "refresh"
                                enabled: dialog.ready && !dialog.creating
                                onClicked: dialog.createCode()
                            }
                        }
                    }
                }
                Instruction {
                    visible: dialog.pending
                    icon: "phone"
                    title: String(Service.pendingPairing.name || qsTr("Phone"))
                    detail: qsTr("Approve only if you just requested this connection on that phone.")
                }
                Label {
                    visible: dialog.creating || (!dialog.ready && !dialog.pending) || !!Service.pairingError
                    color: dialog.creating ? Theme.secondaryText : Theme.warning
                    text: dialog.creating ? qsTr("Creating your one-time code…")
                        : Service.pairingError || (Service.networkIssue === "keyring"
                            ? qsTr("Unlock your desktop keyring so LinkDeck can start the connection.")
                            : !Service.available ? qsTr("Choose Check connection for help starting LinkDeck’s background service.")
                            : Service.networkIssue ? qsTr("Choose Check connection to see what’s blocking setup.")
                            : qsTr("Waiting for this PC to be ready for pairing."))
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.outline }
                RowLayout {
                    visible: !dialog.pending
                    NavButton {
                        visible: dialog.scanning
                        objectName: "pairingBack"
                        label: qsTr("Back")
                        symbol: "back"
                        enabled: !dialog.creating
                        onClicked: dialog.back()
                    }
                    Label {
                        visible: dialog.invitation
                        objectName: "pairingCountdown"
                        text: qsTr("Expires in %1:%2").arg(Math.floor(dialog.remaining / 60))
                            .arg(String(dialog.remaining % 60).padStart(2, "0"))
                        color: dialog.remaining <= 30 ? Theme.warning : Theme.secondaryText
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: 14
                    }
                    Item { visible: !dialog.invitation; Layout.fillWidth: true }
                    NavButton {
                        objectName: "pairingDiagnostics"
                        label: dialog.ready ? qsTr("Connection help") : qsTr("Check connection")
                        symbol: "wifi"
                        current: !dialog.ready
                        onClicked: dialog.diagnosticsRequested()
                    }
                    NavButton {
                        id: start
                        objectName: "startPairing"
                        visible: !dialog.invitation
                        enabled: dialog.ready && !dialog.creating
                        label: dialog.scanning ? qsTr("New code") : qsTr("Show QR code")
                        symbol: "forward"
                        current: dialog.ready
                        onClicked: dialog.createCode()
                    }
                }
                RowLayout {
                    visible: dialog.pending
                    Item { Layout.fillWidth: true }
                    NavButton {
                        id: reject
                        label: qsTr("Reject")
                        symbol: "close"
                        enabled: !dialog.approving
                        onClicked: Service.rejectPairing()
                    }
                    NavButton {
                        objectName: "approvePhone"
                        label: dialog.approving ? qsTr("Connecting…") : qsTr("Approve")
                        symbol: "check"
                        current: true
                        enabled: !dialog.approving && Service.available
                        onClicked: {
                            dialog.previousCount = Service.deviceCount;
                            dialog.approving = true;
                            Service.approvePairing();
                        }
                    }
                }
            }
        }
    }
}
