pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Modal confirmation shown before a paired device is revoked.
Rectangle {
    id: dialog
    signal cancelled
    signal confirmed

    color: "#b0101c23"
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Unpair device confirmation")

    Rectangle {
        width: 390
        height: 188
        anchors.centerIn: parent
        radius: Theme.radius
        color: Theme.surfaceRaised
        border.color: Theme.outline

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.space3
            Text {
                text: qsTr("Unpair this device?")
                color: Theme.text
                font.family: Theme.fontFamily
                font.pointSize: 17
                font.weight: Font.DemiBold
            }
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("The device will lose access and must pair again to reconnect.")
                color: Theme.secondaryText
                font.family: Theme.fontFamily
                font.pointSize: 10
            }
            Item {
                Layout.fillHeight: true
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                NavButton {
                    label: qsTr("Cancel")
                    symbol: "×"
                    onClicked: dialog.cancelled()
                }
                NavButton {
                    label: qsTr("Unpair")
                    symbol: "−"
                    current: true
                    onClicked: dialog.confirmed()
                }
            }
        }
    }
}
