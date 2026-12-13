pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: dialog
    objectName: "pairingDialog"

    signal diagnosticsRequested()
    signal closed()
    property bool onboarding: false
    property Item backdropSource: null
    property string platform: ""
    readonly property bool requestPending: Service.pendingPairing.requestId !== undefined
    readonly property bool showingInvitation: platform !== "" && Service.invitation !== "" && !requestPending

    color: onboarding ? Theme.canvas : Theme.scrim
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Pair a phone")
    Keys.onEscapePressed: {
        if (!dialog.onboarding)
            dialog.closed();
        else if (!dialog.requestPending)
            dialog.platform = "";
    }

    onVisibleChanged: {
        if (visible) {
            if (!requestPending)
                platform = "";
            forceActiveFocus();
            if (!Theme.reducedMotion)
                openAnimation.restart();
        } else {
            openAnimation.stop();
            pairingPanel.opacity = 1;
        }
    }

    function selectPlatform(selected: string): void {
        platform = selected;
        Service.beginPairing("");
    }

    NumberAnimation {
        id: openAnimation
        target: pairingPanel
        property: "opacity"
        from: 0
        to: 1
        duration: Theme.motionNormal
    }

    Item {
        id: pairingPanel
        width: Math.min(660, dialog.width - Theme.space4 * 2)
        height: Math.min(dialog.height - Theme.space4 * 2, content.implicitHeight + Theme.space4 * 2)
        anchors.centerIn: parent

        GlassSurface {
            anchors.fill: parent
            backdrop: dialog.onboarding ? null : dialog.backdropSource
            sampleRect: Qt.rect(pairingPanel.x, pairingPanel.y, pairingPanel.width, pairingPanel.height)
            elevated: true
        }

        Flickable {
            id: scroller
            anchors.fill: parent
            anchors.margins: Theme.space4
            contentWidth: width
            contentHeight: content.implicitHeight
            clip: true

            ColumnLayout {
                id: content
                width: scroller.width
                spacing: Theme.space3

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: dialog.requestPending ? qsTr("Approve this phone?")
                            : dialog.platform === "android" ? qsTr("Pair your Android phone")
                            : dialog.platform === "ios" ? qsTr("Pair your iPhone") : qsTr("Pair a phone")
                        color: Theme.text
                        wrapMode: Text.WordWrap
                        font.family: Theme.fontFamily
                        font.pointSize: 21
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    NavButton {
                        visible: dialog.platform !== "" && !dialog.requestPending
                        label: qsTr("Back")
                        symbol: "‹"
                        onClicked: {
                            dialog.platform = "";
                            Service.clearInvitation();
                        }
                    }
                    NavButton {
                        visible: !dialog.onboarding
                        label: qsTr("Close")
                        symbol: "×"
                        onClicked: dialog.closed()
                    }
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: dialog.requestPending
                        ? qsTr("Approve only if you started pairing on this phone.")
                        : dialog.platform === "ios"
                        ? qsTr("Use a compatible LinkDeck iOS companion to continue. The Android app is available in this release.")
                        : dialog.platform === "android"
                        ? qsTr("Open LinkDeck on your phone. Scan the QR code from the app or enter the pairing code.")
                        : qsTr("Choose the phone you want to connect. Keep your phone and this PC on the same local network.")
                    color: Theme.secondaryText
                    font.family: Theme.fontFamily
                    font.pointSize: 12
                }

                RowLayout {
                    visible: dialog.platform === "" && !dialog.requestPending
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    NavButton {
                        Layout.fillWidth: true
                        Layout.minimumHeight: 44
                        label: qsTr("Android")
                        symbol: "phone"
                        current: true
                        onClicked: dialog.selectPlatform("android")
                    }
                    NavButton {
                        Layout.fillWidth: true
                        Layout.minimumHeight: 44
                        label: qsTr("iPhone (iOS)")
                        symbol: "phone"
                        onClicked: dialog.selectPlatform("ios")
                    }
                }

                Text {
                    visible: !Service.available || Service.pairingError !== ""
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: Service.available ? Service.pairingError : Service.detail
                    color: Theme.warning
                    font.family: Theme.fontFamily
                    font.pointSize: 11
                }

                NavButton {
                    objectName: "pairingDiagnostics"
                    visible: !Service.available || Service.listeningPort === 0 || Service.pairingError !== ""
                    label: qsTr("Troubleshoot connection")
                    symbol: "wifi"
                    onClicked: dialog.diagnosticsRequested()
                }

                GridLayout {
                    visible: dialog.showingInvitation
                    Layout.fillWidth: true
                    columns: width >= 500 ? 2 : 1
                    columnSpacing: Theme.space4
                    rowSpacing: Theme.space3

                    PairingQr {
                        objectName: "pairingQr"
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 220
                        Layout.preferredHeight: 220
                        payload: Service.invitation
                        Accessible.name: qsTr("Pairing QR code")
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: Theme.space2
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Pairing code")
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 12
                            font.weight: Font.DemiBold
                        }
                        Text {
                            objectName: "manualPairingCode"
                            Layout.fillWidth: true
                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            text: Service.manualPairingCode
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 16
                            Accessible.name: qsTr("Pairing code")
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            NavButton {
                                Layout.minimumHeight: 44
                                label: qsTr("Copy code")
                                symbol: "copy"
                                visible: Service.manualPairingCode !== ""
                                onClicked: Service.copyPairingCode()
                            }
                            NavButton {
                                Layout.minimumHeight: 44
                                label: qsTr("New code")
                                symbol: "+"
                                enabled: Service.available
                                onClicked: Service.beginPairing("")
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: qsTr("Expires in two minutes. Approve on this PC.")
                            color: Theme.secondaryText
                            font.family: Theme.fontFamily
                            font.pointSize: 11
                        }
                    }
                }

                NavButton {
                    visible: dialog.platform !== "" && !dialog.requestPending && !dialog.showingInvitation
                    enabled: Service.available
                    Layout.minimumHeight: 44
                    label: qsTr("Create new code")
                    symbol: "+"
                    current: true
                    onClicked: Service.beginPairing("")
                }

                ColumnLayout {
                    visible: dialog.requestPending
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    Text {
                        Layout.fillWidth: true
                        text: String(Service.pendingPairing.name ?? "") + " · "
                            + (Service.pendingPairing.platform === "ios" ? qsTr("iPhone") : qsTr("Android"))
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pointSize: 15
                        wrapMode: Text.WordWrap
                    }
                    RowLayout {
                        NavButton {
                            Layout.minimumHeight: 44
                            label: qsTr("Reject")
                            symbol: "×"
                            onClicked: Service.rejectPairing()
                        }
                        NavButton {
                            Layout.minimumHeight: 44
                            label: qsTr("Approve")
                            symbol: "✓"
                            current: true
                            onClicked: Service.approvePairing()
                        }
                    }
                }
            }
        }
    }
}
