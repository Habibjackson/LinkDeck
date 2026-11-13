import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.Basic as C

T.AbstractButton {
    id: control
    required property string label
    required property string iconName
    property bool selected: false
    implicitWidth: 44
    implicitHeight: 44
    padding: 12
    text: label
    activeFocusOnTab: true
    Accessible.name: label
    C.ToolTip.visible: hovered
    C.ToolTip.text: label
    C.ToolTip.delay: 550
    scale: pressed ? 0.92 : 1
    Behavior on scale {
        NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
    }
    background: Rectangle {
        radius: Theme.radius
        color: control.pressed ? Theme.selectedRow
            : control.hovered || control.selected ? Theme.accentSoft : "transparent"
        border.width: control.visualFocus ? 2 : 0
        border.color: Theme.accent
        Behavior on color { ColorAnimation { duration: Theme.motionFast } }
    }
    contentItem: LineIcon {
        id: buttonIcon
        name: control.iconName
        color: !control.enabled ? Theme.mutedText
            : control.selected ? Theme.accent : Theme.text
    }
    NumberAnimation {
        id: refreshSpin
        target: buttonIcon
        property: "rotation"
        from: 0
        to: 360
        duration: Theme.reducedMotion ? 0 : 420
        easing.type: Easing.OutCubic
    }
    Connections {
        target: control
        function onClicked() {
            if (control.iconName === "refresh" && !Theme.reducedMotion) refreshSpin.restart()
        }
    }
}
