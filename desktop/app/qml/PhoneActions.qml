pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import QtQuick.Controls.Basic as C

Item {
    id: root
    objectName: "phoneActions"
    required property string deviceId
    required property bool online
    required property var phoneState
    property bool soundOpen: false
    readonly property bool ready: online && Service.available && !!phoneState.controlsReady
    readonly property bool busy: !!phoneState.pending
    readonly property string statusText: Service.phoneControlStatus || String(phoneState.controlError || "")
    implicitHeight: actions.implicitHeight

    ColumnLayout {
        id: actions
        anchors.fill: parent
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Repeater {
                model: ["dnd", "sound", "media", "ring"]
                delegate: T.AbstractButton {
                    id: actionButton
                    required property string modelData
                    objectName: "phoneAction_" + modelData
                    readonly property bool actionActive: modelData === "dnd" ? !!root.phoneState.dndOwned : modelData === "sound" ? root.phoneState.sound === "normal" : modelData === "media" ? !!root.phoneState.mediaEnabled : !!root.phoneState.ringing
                    readonly property string actionLabel: modelData === "dnd" ? qsTr("Do Not Disturb") : modelData === "sound" ? qsTr("Sound profile") : modelData === "media" ? qsTr("Playback controls") : root.phoneState.ringing ? qsTr("Stop ringing") : qsTr("Ring my phone")
                    readonly property string actionIcon: modelData === "sound" ? (root.phoneState.sound === "vibrate" ? "vibrate" : root.phoneState.sound === "silent" ? "silent" : "sound") : modelData === "media" ? "music" : modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 44
                    Layout.minimumWidth: 44
                    Layout.preferredHeight: 44
                    hoverEnabled: true
                    enabled: root.ready && !root.busy
                    activeFocusOnTab: true
                    Accessible.name: actionLabel
                    Accessible.description: modelData === "media" ? qsTr("Control phone playback without streaming audio to this PC.") : ""
                    Accessible.checkable: modelData !== "sound"
                    Accessible.checked: !!actionActive && root.ready
                    C.ToolTip.visible: hovered
                    C.ToolTip.text: modelData === "media" ? qsTr("Playback controls\nControl music on your phone. Audio stays there.") : actionLabel
                    C.ToolTip.delay: 400
                    onClicked: {
                        if (modelData === "sound")
                            root.soundOpen = !root.soundOpen;
                        else
                            Service.controlPhone(root.deviceId, modelData, actionActive ? "off" : "on");
                    }
                    background: Rectangle {
                        radius: Theme.radius
                        color: !actionButton.enabled ? Theme.surfaceRaised : actionButton.pressed ? Theme.selectedRow : actionButton.actionActive ? Theme.accent : actionButton.hovered ? Theme.outline : Theme.surfaceRaised
                        border.color: actionButton.visualFocus ? Theme.accent : Theme.glassBorder
                        border.width: actionButton.visualFocus ? 2 : 1
                        Behavior on color {
                            ColorAnimation {
                                duration: Theme.motionFast
                            }
                        }
                    }
                    contentItem: LineIcon {
                        name: actionButton.actionIcon
                        color: !actionButton.enabled ? Theme.mutedText : actionButton.actionActive ? Theme.accentText : Theme.text
                    }
                    padding: 12
                }
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.preferredHeight: 32
            Layout.minimumHeight: 32
            Layout.maximumHeight: 32
            maximumLineCount: 2
            elide: Text.ElideRight
            text: root.statusText || (root.busy ? qsTr("Waiting for your phone…") : !root.online ? qsTr("Last synced information · phone offline") : !root.ready ? qsTr("Open the updated LinkDeck app on your phone to enable controls.") : root.phoneState.mediaEnabled && !root.phoneState.mediaAccess ? qsTr("Allow notification access in LinkDeck on your phone to control media.") : root.phoneState.ringing ? qsTr("Ringing for up to 30 seconds. Tap again to stop.") : root.phoneState.dnd && !root.phoneState.dndOwned ? qsTr("Do Not Disturb is enabled by another phone setting.") : "")
            color: root.statusText ? Theme.danger : Theme.secondaryText
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }
        ColumnLayout {
            visible: !!root.phoneState.mediaEnabled
            Layout.fillWidth: true
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.bottomMargin: Theme.space1
                spacing: Theme.space1
                LineIcon {
                    name: "phone"
                    color: Theme.mutedText
                    Layout.preferredWidth: 14
                    Layout.preferredHeight: 14
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Phone playback")
                    color: Theme.secondaryText
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }
            Text {
                Layout.fillWidth: true
                text: root.phoneState.mediaTitle || qsTr("Start media on your phone")
                textFormat: Text.PlainText
                color: Theme.text
                font.pixelSize: 13
                maximumLineCount: 1
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                Layout.preferredHeight: 16
                text: root.phoneState.mediaArtist || ""
                textFormat: Text.PlainText
                color: Theme.secondaryText
                font.pixelSize: 12
                maximumLineCount: 1
                elide: Text.ElideRight
            }
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                enabled: root.ready && !root.busy && !!root.phoneState.mediaActive
                IconButton {
                    label: qsTr("Previous track")
                    iconName: "previous"
                    onClicked: Service.controlPhone(root.deviceId, "playback", "previous")
                }
                IconButton {
                    label: root.phoneState.mediaPlaying ? qsTr("Pause") : qsTr("Play")
                    iconName: root.phoneState.mediaPlaying ? "pause" : "play"
                    onClicked: Service.controlPhone(root.deviceId, "playback", root.phoneState.mediaPlaying ? "pause" : "play")
                }
                IconButton {
                    label: qsTr("Next track")
                    iconName: "next"
                    onClicked: Service.controlPhone(root.deviceId, "playback", "next")
                }
            }
        }
    }
    C.Popup {
        id: soundPopup
        parent: root
        y: 48
        width: root.width
        padding: 8
        visible: root.soundOpen && root.ready
        onClosed: root.soundOpen = false
        closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.surfaceRaised
            radius: Theme.radius
            border.color: Theme.outline
        }
        contentItem: ColumnLayout {
            spacing: 4
            Repeater {
                model: [
                    {
                        value: "normal",
                        label: qsTr("Sound")
                    },
                    {
                        value: "vibrate",
                        label: qsTr("Vibrate")
                    },
                    {
                        value: "silent",
                        label: qsTr("Silent")
                    }
                ]
                delegate: NavButton {
                    required property var modelData
                    Layout.fillWidth: true
                    label: modelData.label
                    symbol: ""
                    current: root.phoneState.sound === modelData.value
                    enabled: !root.busy
                    onClicked: {
                        Service.controlPhone(root.deviceId, "sound", modelData.value);
                        root.soundOpen = false;
                    }
                }
            }
        }
    }
}
