pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

Rectangle {
    id: dialog
    signal closed()
    property Item backdropSource: null
    color: Theme.scrim
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Pair a phone")

    onVisibleChanged: {
        if (visible && !Theme.reducedMotion) {
            openAnimation.restart()
        } else {
            openAnimation.stop()
            pairingPanel.opacity = 1
            pairingPanel.scale = 1
        }
    }
    ParallelAnimation {
        id: openAnimation
        NumberAnimation { target: pairingPanel; property: "opacity"; from: 0; to: 1; duration: Theme.motionNormal }
        NumberAnimation {
            target: pairingPanel
            property: "scale"
            from: 0.96
            to: 1
            duration: Theme.motionSlow
            easing.type: Easing.OutCubic
        }
    }

    Item {
        id: pairingPanel
        width: Math.min(540, parent.width - 40)
        height: Math.min(610, parent.height - 40)
        anchors.centerIn: parent
        GlassSurface {
            anchors.fill: parent
            backdrop: dialog.backdropSource
            sampleRect: Qt.rect((dialog.width - pairingPanel.width) / 2,
                (dialog.height - pairingPanel.height) / 2,
                pairingPanel.width, pairingPanel.height)
            elevated: true
        }

        Flickable {
            id: scroller
            anchors.fill: parent
            anchors.margins: Theme.space3
            contentWidth: width
            contentHeight: content.implicitHeight
            clip: true

            ColumnLayout {
                id: content
                width: scroller.width
                spacing: Theme.space2

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Pair a phone")
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pointSize: 18
                        font.weight: Font.DemiBold
                    }
                    NavButton {
                        label: qsTr("Close")
                        symbol: "×"
                        onClicked: dialog.closed()
                    }
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: qsTr("Scan this code with the phone camera to open LinkDeck, or copy the invitation text into the phone app. Approve the phone here when its name appears.")
                    color: Theme.secondaryText
                    font.family: Theme.fontFamily
                    font.pointSize: 10
                }

                T.TextField {
                    id: endpointField
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    placeholderText: qsTr("Optional desktop IP address")
                    Accessible.name: placeholderText
                    color: Theme.text
                    selectionColor: Theme.accent
                    background: Rectangle {
                        radius: 8
                        color: Theme.surface
                        border.color: Theme.outline
                    }
                }

                NavButton {
                    label: Service.invitation === "" ? qsTr("Create invitation")
                        : qsTr("Create new invitation")
                    symbol: "+"
                    current: true
                    onClicked: Service.beginPairing(endpointField.text.trim())
                }

                Text {
                    visible: Service.pairingError !== ""
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: Service.pairingError
                    color: Theme.warning
                }

                PairingQr {
                    visible: Service.invitation !== ""
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 225
                    Layout.preferredHeight: 225
                    payload: Service.invitation
                    Accessible.name: qsTr("Pairing invitation QR code")
                }

                T.TextField {
                    visible: Service.invitation !== ""
                    Layout.fillWidth: true
                    Layout.preferredHeight: 68
                    readOnly: true
                    selectByMouse: true
                    text: Service.invitation
                    Accessible.name: qsTr("Pairing invitation text, select to copy")
                    color: Theme.secondaryText
                    background: Rectangle {
                        radius: 8
                        color: Theme.surface
                        border.color: Theme.outline
                    }
                }

                Text {
                    visible: Service.invitation !== ""
                    text: qsTr("Invitation expires after two minutes and can be used once.")
                    color: Theme.mutedText
                    font.pointSize: 9
                }

                Rectangle {
                    visible: Service.pendingPairing.requestId !== undefined
                    Layout.fillWidth: true
                    implicitHeight: pendingContent.implicitHeight + Theme.space2 * 2
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: Theme.accent

                    ColumnLayout {
                        id: pendingContent
                        anchors.fill: parent
                        anchors.margins: Theme.space2
                        spacing: Theme.space1
                        Text {
                            text: qsTr("Approve this phone?")
                            color: Theme.text
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: String(Service.pendingPairing.name ?? "") + " · "
                                + String(Service.pendingPairing.platform ?? "")
                            color: Theme.secondaryText
                        }
                        RowLayout {
                            NavButton {
                                label: qsTr("Reject")
                                symbol: "×"
                                onClicked: Service.rejectPairing()
                            }
                            NavButton {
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
}
