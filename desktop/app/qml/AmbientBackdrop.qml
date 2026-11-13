pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects

Item {
    id: backdrop
    property int scene: 0
    property url wallpaper: ""
    Accessible.ignored: true
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop {
                position: 0
                color: Theme.canvas
            }
            GradientStop {
                position: 1
                color: Theme.backdropEnd
            }
        }
    }
    Image {
        id: phoneWallpaper
        anchors.fill: parent
        anchors.margins: -40
        source: Theme.transparencyEnabled ? backdrop.wallpaper : ""
        sourceSize: Qt.size(512, 1024)
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
        verticalAlignment: Image.AlignVCenter
        visible: !Theme.useEffects
        opacity: Theme.dark ? 0.28 : 0.18
    }
    Loader {
        anchors.fill: parent
        active: Theme.transparencyEnabled && Theme.useEffects && phoneWallpaper.status === Image.Ready
        sourceComponent: MultiEffect {
            source: phoneWallpaper
            blurEnabled: true
            blurMax: 64
            blur: 1
            saturation: -0.2
            autoPaddingEnabled: false
        }
    }
    Rectangle {
        anchors.fill: parent
        color: Theme.wallpaperVeil
    }
}
