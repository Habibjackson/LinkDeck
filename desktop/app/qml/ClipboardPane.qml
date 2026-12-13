pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

ColumnLayout {
    id: pane
    objectName: "clipboardPane"
    signal backRequested()
    signal pasteRequested()
    signal closeRequested()
    property string targetId: ""
    readonly property var phone: Service.deviceInfo.find(device => device.id === targetId)
    spacing: 10
    LiveClipboard { id: sync }
    onVisibleChanged: {
        if (!visible) {
            sync.stop();
        } else {
            targetId = Service.deviceCount === 1 ? String(Service.deviceInfo[0].id) : "";
            back.forceActiveFocus();
        }
    }
    onPhoneChanged: if (!phone && sync.active) sync.stop()
    component Label: Text {
        font.family: Theme.fontFamily
        font.pixelSize: 14
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: Theme.text
        Layout.fillWidth: true
    }
    RowLayout {
        IconButton {
            id: back
            label: qsTr("Text and links")
            iconName: "back"
            onClicked: pane.backRequested()
        }
        Label {
            text: qsTr("Clipboard")
            font.pixelSize: Theme.titleSize
            font.weight: Font.DemiBold
        }
        IconButton {
            label: qsTr("Close")
            iconName: "close"
            onClicked: pane.closeRequested()
        }
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: instructions.implicitHeight + 28
        radius: Theme.radius
        color: Theme.accentSoft
        ColumnLayout {
            id: instructions
            anchors.fill: parent
            anchors.margins: 14
            spacing: 6
            Label {
                objectName: "clipboardState"
                font.weight: Font.DemiBold
                text: !sync.active ? qsTr("Automatic sync is off")
                    : (sync.connected ? qsTr("Syncing with %1") : qsTr("Waiting for %1")).arg(pane.phone?.name || "")
                        + " · " + Math.floor(sync.secondsLeft / 60) + ":" + String(sync.secondsLeft % 60).padStart(2, "0")
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Label {
                text: sync.active && !sync.connected
                    ? qsTr("On your phone, open Transfers → Send and tap Start clipboard sync. Keep that screen open.")
                    : qsTr("New text copied on either device replaces the other clipboard. Avoid passwords and codes. Closing this panel stops sync and clears its history.")
            }
        }
    }
    RowLayout {
        C.ComboBox {
            id: picker
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            model: Service.deviceInfo
            currentIndex: Service.deviceInfo.findIndex(device => device.id === pane.targetId)
            textRole: "name"
            displayText: pane.phone ? String(pane.phone.name) : qsTr("Choose a phone")
            enabled: !sync.active
            Accessible.name: qsTr("Clipboard phone")
            onActivated: index => pane.targetId = String(Service.deviceInfo[index].id)
            palette.text: Theme.text
            palette.buttonText: Theme.text
            palette.window: Theme.surfaceRaised
            palette.windowText: Theme.text
            palette.base: Theme.surfaceRaised
            indicator: LineIcon {
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                name: "forward"
                rotation: 90
                color: Theme.text
            }
            background: Rectangle {
                color: Theme.canvas
                radius: Theme.radius
                border.color: picker.visualFocus ? Theme.accent : Theme.outline
            }
        }
        NavButton {
            objectName: "clipboardToggle"
            current: true
            label: sync.active ? qsTr("Stop sync") : qsTr("Sync for 5 min")
            symbol: sync.active ? "close" : "refresh"
            enabled: sync.active || (Service.available && !!pane.phone)
            onClicked: sync.active ? sync.stop() : sync.start(pane.targetId)
        }
    }
    Label {
        visible: text.length > 0
        color: Theme.secondaryText
        text: sync.status
    }
    Label {
        visible: !sync.active
        text: qsTr("Prefer to share once? Paste into your draft, review it, then press Ctrl+Enter to send.")
        color: Theme.secondaryText
    }
    NavButton {
        objectName: "pasteToDraft"
        visible: !sync.active
        label: qsTr("Paste into draft")
        symbol: "copy"
        onClicked: pane.pasteRequested()
    }
    RowLayout {
        visible: sync.active
        Label {
            text: qsTr("Session history")
            font.weight: Font.DemiBold
        }
        NavButton {
            objectName: "clearClipboardHistory"
            visible: sync.history.length > 0
            label: qsTr("Clear")
            symbol: "close"
            onClicked: sync.clearHistory()
        }
    }
    ListView {
        objectName: "clipboardHistory"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        model: sync.history
        C.ScrollBar.vertical: C.ScrollBar {}
        delegate: RowLayout {
            id: row
            required property string modelData
            required property int index
            width: ListView.view.width - 10
            height: 56
            Label {
                text: row.modelData
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            NavButton {
                label: qsTr("Copy")
                symbol: "copy"
                onClicked: sync.copy(row.index)
            }
        }
    }
}
