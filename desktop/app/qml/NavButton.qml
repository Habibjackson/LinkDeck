import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import QtQuick.Controls.Basic as C

T.AbstractButton {
    id: control
    required property string label
    required property string symbol
    property bool current: false
    property bool compact: false
    readonly property string iconName: Theme.symbolIcons[symbol] || (Theme.iconPaths[symbol] ? symbol : "")
    readonly property color foreground: !enabled ? Theme.mutedText
        : current ? Theme.accentText : Theme.secondaryText

    implicitHeight: 44
    implicitWidth: compact ? 44 : Math.max(104, implicitContentWidth + 28)
    leftPadding: compact ? 12 : 14
    rightPadding: leftPadding
    text: label
    Accessible.name: label
    activeFocusOnTab: true
    C.ToolTip.visible: compact && hovered
    C.ToolTip.delay: 550
    C.ToolTip.text: label
    scale: pressed ? 0.97 : 1
    Behavior on scale {
        NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
    }
    background: GlassSurface {
        radius: Theme.radius
        topColor: control.current
            ? control.hovered ? Theme.accentHover : Theme.accent
            : control.pressed ? Theme.selectedRow
            : control.hovered ? Theme.surfaceRaised : "transparent"
        bottomColor: control.current ? Theme.accentHover : topColor
        edgeColor: control.visualFocus ? Theme.accent : "transparent"
        elevated: control.current && control.hovered
        opacity: control.enabled ? 1 : 0.5
    }
    contentItem: RowLayout {
        spacing: 9
        LineIcon {
            visible: control.iconName !== ""
            Layout.preferredWidth: 18
            Layout.preferredHeight: 18
            name: control.iconName
            color: control.foreground
        }
        Text {
            visible: control.iconName === "" && control.compact
            text: control.symbol
            color: control.foreground
            font.family: Theme.fontFamily
            font.pointSize: 10
        }
        Text {
            visible: !control.compact
            Layout.fillWidth: true
            text: control.label
            color: control.foreground
            elide: Text.ElideRight
            font.family: Theme.fontFamily
            font.pointSize: 10
            font.weight: control.current ? Font.DemiBold : Font.Normal
            verticalAlignment: Text.AlignVCenter
        }
    }
}
