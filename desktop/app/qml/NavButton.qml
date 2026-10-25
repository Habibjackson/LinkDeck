import QtQuick
import QtQuick.Templates as T

T.AbstractButton {
    id: control
    required property string label
    required property string symbol
    property bool current: false
    property bool compact: false

    implicitHeight: 48
    implicitWidth: compact ? 52 : 198
    text: label
    Accessible.name: label
    activeFocusOnTab: true

    background: Rectangle {
        radius: 12
        color: control.current ? Theme.accentSoft
            : control.pressed ? Theme.surfaceRaised
            : control.hovered ? Theme.surface : "transparent"
        border.width: control.activeFocus ? 2 : 0
        border.color: Theme.accent
    }

    contentItem: Row {
        spacing: Theme.space2
        anchors.fill: parent
        anchors.leftMargin: control.compact ? 11 : Theme.space2

        Rectangle {
            width: 30
            height: 30
            radius: 9
            color: control.current ? Theme.accent : Theme.surfaceRaised
            anchors.verticalCenter: parent.verticalCenter
            Accessible.ignored: true

            Text {
                anchors.centerIn: parent
                text: control.symbol
                color: control.current ? Theme.canvas : Theme.secondaryText
                font.family: Theme.fontFamily
                font.pointSize: 10
                font.weight: Font.DemiBold
            }
        }

        Text {
            visible: !control.compact
            anchors.verticalCenter: parent.verticalCenter
            text: control.label
            color: control.current ? Theme.text : Theme.secondaryText
            font.family: Theme.fontFamily
            font.pointSize: 11
            font.weight: control.current ? Font.DemiBold : Font.Normal
        }
    }
}
