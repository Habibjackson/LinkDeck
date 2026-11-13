pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Window {
    id: callWindow
    title: qsTr("LinkDeck · Call")
    width: 380
    height: content.implicitHeight + 32
    minimumWidth: 380
    maximumWidth: 380
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    transientParent: null
    visible: liveCalls.length > 0
    x: Screen.virtualX + Screen.desktopAvailableWidth - width - 24
    y: Screen.virtualY + 80
    readonly property var liveCalls: Communication.calls.length ? Communication.calls
        : Communication.pendingCall.number ? [Communication.pendingCall] : []
    property string selectedPath: ""
    property double now: Date.now()
    readonly property var call: {
        for (let entry of liveCalls) if (entry.path === selectedPath) return entry
        for (let entry of liveCalls) if (entry.state === "incoming" || entry.state === "waiting") return entry
        return liveCalls.length ? liveCalls[0] : ({})
    }
    readonly property string state: String(call.state || "")
    readonly property bool ringing: state === "incoming" || state === "waiting"
    readonly property string callerName: String(call.name || call.number || qsTr("Unknown caller"))
    readonly property string elapsed: {
        const seconds = Math.max(0, Math.floor((now - Number(call.connectedAt || now)) / 1000))
        return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0")
    }
    readonly property string status: state === "active" ? elapsed
        : state === "held" ? qsTr("On hold · %1").arg(elapsed)
        : state === "incoming" ? qsTr("Incoming call")
        : state === "waiting" ? qsTr("Call waiting")
        : state === "connecting" ? qsTr("Connecting your phone…")
        : state === "alerting" ? qsTr("Ringing…") : qsTr("Calling…")
    onVisibleChanged: if (visible) { now = Date.now(); raise() }
    onClosing: function(event) { event.accepted = liveCalls.length === 0 }
    Timer { interval: 1000; repeat: true; running: callWindow.visible; onTriggered: callWindow.now = Date.now() }
    Rectangle {
        anchors.fill: parent
        radius: 22
        color: Theme.surface
        border.color: Theme.outline
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.rail }
            GradientStop { position: 0.55; color: Theme.surface }
        }
    }
    ColumnLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 16
        spacing: 20
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 32
            DragHandler {
                target: null
                onActiveChanged: if (active) callWindow.startSystemMove()
            }
            RowLayout {
                anchors.fill: parent
                spacing: 8
                LineIcon { name: "calls"; Layout.preferredWidth: 16; Layout.preferredHeight: 16; color: Theme.accent }
                Text { text: qsTr("LinkDeck call"); color: Theme.secondaryText; font.pixelSize: 12; font.weight: Font.Medium }
                Item { Layout.fillWidth: true }
                LineIcon { name: "pin"; Layout.preferredWidth: 14; Layout.preferredHeight: 14; color: Theme.mutedText }
                Text { text: qsTr("Always on top"); color: Theme.mutedText; font.pixelSize: 11 }
            }
        }
        C.ComboBox {
            visible: callWindow.liveCalls.length > 1
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            model: callWindow.liveCalls.map(function(entry) { return String(entry.name || entry.number || qsTr("Unknown caller")) })
            onActivated: callWindow.selectedPath = String(callWindow.liveCalls[currentIndex].path)
            Accessible.name: qsTr("Select call to control")
            palette.text: Theme.text
            palette.buttonText: Theme.text
            background: Rectangle { color: Theme.surfaceRaised; radius: Theme.radius }
        }
        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 116
            Layout.preferredHeight: 116
            Rectangle {
                anchors.fill: parent
                radius: 58
                color: Theme.accentSoft
                opacity: callWindow.ringing ? 0.8 : 0.4
                SequentialAnimation on scale {
                    running: callWindow.visible && callWindow.ringing && !Theme.reducedMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 0.93; to: 1.04; duration: 1200; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 1.04; to: 0.93; duration: 1200; easing.type: Easing.InOutSine }
                }
            }
            PersonAvatar {
                anchors.centerIn: parent
                name: callWindow.callerName
                source: String(callWindow.call.photoUrl || "")
                size: 96
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Text {
                Layout.fillWidth: true
                text: callWindow.callerName
                textFormat: Text.PlainText
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: 25
                font.weight: Font.DemiBold
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                visible: String(callWindow.call.name || "") !== "" && String(callWindow.call.number || "") !== ""
                text: String(callWindow.call.number || "")
                textFormat: Text.PlainText
                color: Theme.secondaryText
                font.pixelSize: 14
                horizontalAlignment: Text.AlignHCenter
            }
            Text {
                Layout.fillWidth: true
                text: callWindow.status
                color: Theme.accent
                font.pixelSize: 14
                font.weight: Font.Medium
                horizontalAlignment: Text.AlignHCenter
                Accessible.name: text
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 10
            CallControl {
                visible: !callWindow.ringing
                label: Communication.microphoneMuted ? qsTr("Unmute PC mic") : qsTr("Mute PC mic")
                iconName: Communication.microphoneMuted ? "micOff" : "mic"
                checked: Communication.microphoneMuted
                enabled: callWindow.state === "active" && Communication.audioEnabled && !Communication.audioSwitching
                onClicked: Communication.setMicrophoneMuted(!Communication.microphoneMuted)
            }
            CallControl {
                visible: callWindow.ringing
                label: qsTr("Answer")
                iconName: "calls"
                tone: "answer"
                enabled: !Communication.callBusy
                onClicked: Communication.answer(String(callWindow.call.path))
            }
            CallControl {
                label: callWindow.ringing ? qsTr("Decline") : callWindow.state === "connecting" ? qsTr("Cancel") : qsTr("End call")
                iconName: "hangup"
                tone: "danger"
                enabled: callWindow.state === "connecting" || (!Communication.callBusy && !!callWindow.call.path)
                onClicked: {
                    if (callWindow.state === "connecting") Communication.cancelPendingCall()
                    else Communication.hangup(String(callWindow.call.path))
                }
            }
            CallControl {
                visible: !callWindow.ringing
                label: Communication.audioEnabled ? qsTr("Call on phone") : qsTr("Call on PC")
                iconName: Communication.audioEnabled ? "phone" : "computer"
                enabled: callWindow.state === "active" && !Communication.audioSwitching
                onClicked: Communication.setComputerAudio(!Communication.audioEnabled)
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            visible: Communication.callError || (callWindow.state === "active" && Communication.audioStatus !== "")
            text: Communication.callError ? Communication.callStatus : Communication.audioStatus
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            color: Communication.callError ? Theme.danger : Theme.secondaryText
            font.pixelSize: 12
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 4
            spacing: 6
            LineIcon { name: "phone"; Layout.preferredWidth: 14; Layout.preferredHeight: 14; color: Theme.mutedText }
            Text {
                text: Communication.phoneName || qsTr("Your phone")
                textFormat: Text.PlainText
                color: Theme.mutedText
                font.pixelSize: 11
            }
        }
    }
}
