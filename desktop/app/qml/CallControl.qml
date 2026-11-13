import QtQuick
import QtQuick.Templates as T

T.AbstractButton {
    id: control
    required property string label
    required property string iconName
    property string tone: "neutral"
    implicitWidth: 100
    implicitHeight: 92
    activeFocusOnTab: true
    Accessible.name: label
    Accessible.checkable: checkable
    Accessible.checked: checked
    background: Item {}
    contentItem: Column {
        spacing: 8
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 56
            height: 56
            radius: 28
            color: control.tone === "danger" ? Theme.callEnd
                : control.tone === "answer" ? Theme.callAnswer
                : control.checked ? Theme.accent
                : control.hovered ? Theme.selectedRow : Theme.surfaceRaised
            opacity: control.enabled ? 1 : 0.4
            border.width: control.visualFocus ? 2 : 0
            border.color: Theme.accent
            scale: control.pressed ? 0.93 : 1
            Behavior on scale { NumberAnimation { duration: Theme.motionFast } }
            Behavior on color { ColorAnimation { duration: Theme.motionFast } }
            LineIcon {
                anchors.centerIn: parent
                width: 23
                height: 23
                name: control.iconName
                color: control.tone !== "neutral" ? "white" : control.checked ? Theme.accentText : Theme.text
            }
        }
        Text {
            width: parent.width
            text: control.label
            color: control.enabled ? Theme.text : Theme.mutedText
            font.family: Theme.fontFamily
            font.pixelSize: 12
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }
    }
}
