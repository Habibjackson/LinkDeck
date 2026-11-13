pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Item {
    id: details
    property var entry: null
    readonly property var history: entry ? Service.recentPhoneCalls.filter(function(call) {
        return String(call.deviceId) === String(details.entry.deviceId)
            && String(call.number) === String(details.entry.number)
    }) : []
    signal callRequested()
    signal messageRequested()

    ColumnLayout {
        anchors.centerIn: parent
        width: parent.width
        spacing: 24
        visible: !Communication.callReady
        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 100
            Layout.preferredHeight: 118
            Rectangle {
                anchors.centerIn: parent
                width: 46
                height: 84
                radius: 5
                color: "transparent"
                border.width: 3
                border.color: Theme.outline
                Rectangle {
                    anchors.centerIn: parent
                    width: 30
                    height: 30
                    radius: 15
                    color: Theme.surfaceRaised
                    LineIcon { anchors.centerIn: parent; name: "bluetooth"; width: 22; height: 22; color: Theme.secondaryText }
                }
            }
            Rectangle {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 7
                anchors.rightMargin: 15
                width: 26
                height: 26
                radius: 13
                color: Communication.callError ? Theme.callEnd : Theme.accent
                Text {
                    anchors.centerIn: parent
                    text: Communication.callError ? "!" : "+"
                    color: Communication.callError ? "white" : Theme.accentText
                    font.pixelSize: 20
                    font.weight: Font.Bold
                    Accessible.ignored: true
                }
            }
        }
        Text {
            Layout.fillWidth: true
            text: Communication.callError ? qsTr("We couldn't connect to your phone") : qsTr("Make calls from your PC")
            color: Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: 20
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }
        Text {
            Layout.fillWidth: true
            text: Communication.phones.length === 0
                ? qsTr("Pair your phone in your PC's Bluetooth settings. Then come back here to connect calls.")
                : Communication.callError ? qsTr("Check that Bluetooth is on and your phone is nearby, then try again.")
                : qsTr("Connect your phone over Bluetooth to make and receive calls with your PC's microphone and speakers.")
            color: Theme.text
            font.pixelSize: 14
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }
        PhoneConnection {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: 300
            centered: true
            showStatus: false
            connectLabel: Communication.callError ? qsTr("Try again") : qsTr("Connect calls")
        }

    }
    ColumnLayout {
        anchors.fill: parent
        visible: Communication.callReady
        spacing: 20
        PhoneConnection { Layout.fillWidth: true }
        Item { visible: !details.entry; Layout.fillHeight: true }
        Text {
            visible: !details.entry
            Layout.fillWidth: true
            text: qsTr("Ready when you are")
            color: Theme.text
            font.pixelSize: 22
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
        }
        Text {
            visible: !details.entry
            Layout.fillWidth: true
            text: qsTr("Choose a recent call to see details, or open Contacts to dial a number.")
            color: Theme.secondaryText
            font.pixelSize: 14
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }
        RowLayout {
            visible: !!details.entry
            Layout.fillWidth: true
            spacing: 12
            PersonAvatar {
                name: details.entry ? String(details.entry.name || details.entry.number || "") : ""
                source: details.entry ? String(details.entry.photoUrl || "") : ""
                size: 48
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5
                Text {
                    Layout.fillWidth: true
                    text: details.entry ? String(details.entry.name || details.entry.number || "") : ""
                    textFormat: Text.PlainText
                    color: Theme.text
                    font.family: Theme.fontFamily
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: details.entry ? String(details.entry.number || "") : ""
                    textFormat: Text.PlainText
                    color: Theme.secondaryText
                    font.pixelSize: 14
                    elide: Text.ElideRight
                }
            }
        }
        RowLayout {
            visible: !!details.entry
            Layout.fillWidth: true
            spacing: 8
            NavButton { label: qsTr("Call"); symbol: "↗"; current: true; onClicked: details.callRequested() }
            NavButton { label: qsTr("Message"); symbol: "→"; onClicked: details.messageRequested() }
            Item { Layout.fillWidth: true }
        }
        Rectangle { visible: !!details.entry; Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.divider }
        Text { visible: !!details.entry; text: qsTr("Call history"); color: Theme.secondaryText; font.pixelSize: 13 }
        ListView {
            visible: !!details.entry
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            reuseItems: true
            model: details.history
            delegate: RowLayout {
                id: historyRow
                required property var modelData
                width: ListView.view.width
                height: 60
                spacing: 12
                LineIcon {
                    name: historyRow.modelData.type === "outgoing" ? "outgoing" : "incoming"
                    color: historyRow.modelData.type === "missed" ? Theme.danger : Theme.secondaryText
                }
                Text {
                    Layout.fillWidth: true
                    text: Theme.shortCallLabel(String(historyRow.modelData.type))
                    color: historyRow.modelData.type === "missed" ? Theme.danger : Theme.text
                    font.pixelSize: 14
                    elide: Text.ElideRight
                }
                Text { text: Theme.shortDate(historyRow.modelData.atMs); color: Theme.secondaryText; font.pixelSize: 12 }
            }
        }
        Item { visible: !details.entry; Layout.fillHeight: true }
    }
}
