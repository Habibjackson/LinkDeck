import QtQuick
import QtQuick.Templates as T

T.Switch {
    id: control
    required property string label
    property string description: ""
    implicitWidth: 570
    implicitHeight: 64
    rightPadding: 64
    text: label
    activeFocusOnTab: true
    Accessible.name: label
    Accessible.description: description
    background: Rectangle {
        radius: Theme.radius
        color: control.hovered ? Theme.surfaceRaised : "transparent"
        border.color: Theme.accent
        border.width: control.visualFocus ? 2 : 0
        Behavior on color { ColorAnimation { duration: Theme.motionFast } }
    }
    contentItem: Column {
        spacing: 5
        topPadding: 10
        leftPadding: 10
        Text {
            text: control.label
            color: Theme.text
            font.family: Theme.fontFamily
            font.pointSize: 11
            font.weight: Font.Medium
        }
        Text {
            text: control.description
            color: Theme.secondaryText
            font.family: Theme.fontFamily
            font.pointSize: 9
        }
    }
    indicator: Rectangle {
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 44
        height: 26
        radius: 13
        color: control.checked ? Theme.accent : Theme.outline
        Behavior on color { ColorAnimation { duration: Theme.motionFast } }
        Rectangle {
            x: control.checked ? 21 : 3
            y: 3
            width: 20
            height: 20
            radius: 10
            color: control.checked ? Theme.accentText : Theme.surface
            Behavior on x { NumberAnimation { duration: Theme.motionNormal; easing.type: Easing.OutCubic } }
            Behavior on color { ColorAnimation { duration: Theme.motionFast } }
        }
    }
}
