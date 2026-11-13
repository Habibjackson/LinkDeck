pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects

Item {
    id: glass
    property Item backdrop: null
    property rect sampleRect: Qt.rect(0, 0, width, height)
    property real radius: Theme.panelRadius
    property bool elevated: false
    property color topColor: Theme.glassTop
    property color bottomColor: Theme.glassBottom
    property color edgeColor: Theme.glassBorder
    readonly property bool opaqueFallback: backdrop !== null && !Theme.useEffects
    Accessible.ignored: true

    Loader {
        anchors.fill: parent
        active: glass.visible && glass.elevated && Theme.useEffects
        sourceComponent: Component {
            RectangularShadow {
                radius: glass.radius
                blur: 28
                offset: Qt.vector2d(0, 8)
                color: Theme.shadow
            }
        }
    }
    Loader {
        anchors.fill: parent
        active: glass.visible && glass.backdrop !== null
            && Theme.transparencyEnabled && Theme.useEffects
        sourceComponent: Component {
            Item {
                ShaderEffectSource {
                    id: capturedBackdrop
                    anchors.fill: parent
                    sourceItem: glass.backdrop
                    sourceRect: glass.sampleRect
                    textureSize: Qt.size(Math.max(1, glass.width), Math.max(1, glass.height))
                    live: glass.visible
                    visible: false
                }
                Rectangle {
                    id: roundedMask
                    anchors.fill: parent
                    radius: glass.radius
                    color: "white"
                    layer.enabled: true
                    visible: false
                }
                MultiEffect {
                    anchors.fill: parent
                    source: capturedBackdrop
                    blurEnabled: true
                    blur: 0.8
                    blurMax: 32
                    saturation: -0.15
                    maskEnabled: true
                    maskSource: roundedMask
                    autoPaddingEnabled: false
                }
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: glass.radius
        border.color: glass.edgeColor
        gradient: Gradient {
            GradientStop {
                position: 0
                color: glass.opaqueFallback
                    ? Qt.rgba(glass.topColor.r, glass.topColor.g, glass.topColor.b, 1)
                    : glass.topColor
                Behavior on color { ColorAnimation { duration: Theme.motionNormal } }
            }
            GradientStop {
                position: 1
                color: glass.opaqueFallback
                    ? Qt.rgba(glass.bottomColor.r, glass.bottomColor.g, glass.bottomColor.b, 1)
                    : glass.bottomColor
                Behavior on color { ColorAnimation { duration: Theme.motionNormal } }
            }
        }
    }
    Rectangle {
        visible: glass.topColor.a > 0 && Theme.transparencyEnabled
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: glass.radius
        anchors.rightMargin: glass.radius
        height: 1
        color: Theme.sheen
    }
}
