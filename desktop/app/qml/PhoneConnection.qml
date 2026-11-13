pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

ColumnLayout {
    id: connection
    property bool showStatus: true
    property bool centered: false
    property string connectLabel: ""
    property bool messageMode: false
    readonly property bool ready: messageMode ? Communication.messageReady : Communication.callReady
    readonly property bool busy: messageMode ? Communication.messageBusy : Communication.callBusy
    spacing: 8
    C.ComboBox {
        id: picker
        visible: Communication.phones.length > 1 || (Communication.phones.length === 1 && Communication.phoneAddress === "")
        Layout.fillWidth: true
        Layout.preferredHeight: 44
        model: Communication.phones
        textRole: "name"
        valueRole: "address"
        currentIndex: {
            for (let i = 0; i < Communication.phones.length; ++i)
                if (Communication.phones[i].address === Communication.phoneAddress)
                    return i;
            return -1;
        }
        enabled: !Communication.callBusy && !Communication.messageBusy && Communication.calls.length === 0 && !Communication.pendingCall.number
        onActivated: {
            Communication.selectPhone(String(currentValue));
            if (connection.messageMode)
                Communication.connectMessages();
        }
        Accessible.name: qsTr("Bluetooth phone")
        palette.text: Theme.text
        palette.buttonText: Theme.text
        palette.window: Theme.surface
        background: Rectangle {
            color: Theme.surfaceRaised
            radius: Theme.radius
            border.color: Theme.outline
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.preferredHeight: 44
        Layout.minimumHeight: 44
        Layout.maximumHeight: 44
        spacing: 8
        Text {
            visible: connection.showStatus
            Layout.fillWidth: true
            text: connection.messageMode ? Communication.messageStatus : Communication.callError || Communication.callBusy ? Communication.callStatus : Communication.mediaAudioStatus || (Communication.callReady ? qsTr("Ready for calls · other audio stays on your phone") : Communication.callStatus)
            textFormat: Text.PlainText
            color: !connection.messageMode && Communication.callError ? Theme.danger : !connection.messageMode && Communication.mediaAudioStatus !== "" ? Theme.warning : Theme.secondaryText
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        IconButton {
            opacity: connection.ready ? 0 : 1
            Layout.preferredWidth: 44
            Layout.preferredHeight: 44
            label: connection.busy ? qsTr("Connecting…") : connection.connectLabel || qsTr("Connect phone")
            iconName: "refresh"
            enabled: !connection.ready && !connection.busy && Communication.phoneAddress !== ""
            activeFocusOnTab: enabled
            onClicked: connection.messageMode ? Communication.connectMessages() : Communication.connectCalls()
        }
    }
}
