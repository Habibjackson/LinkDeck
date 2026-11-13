pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as C

Rectangle {
    id: preview
    required property string deviceId
    required property string deviceName
    property url wallpaperSource: ""
    property string wallpaperState: "off"
    readonly property string description: wallpaperState === "ready" && wallpaperImage.status === Image.Ready
        ? qsTr("%1 · current phone wallpaper").arg(deviceName)
        : wallpaperState === "permission" ? qsTr("Allow wallpaper access in LinkDeck on your phone.")
        : wallpaperState === "live" ? qsTr("Live wallpaper previews are unavailable.")
        : wallpaperState === "off" ? qsTr("Enable wallpaper sync in LinkDeck on your phone.")
        : qsTr("Phone wallpaper is unavailable.")
    implicitWidth: 50
    implicitHeight: 96
    radius: 5
    color: Theme.phoneFrame
    border.color: Theme.phoneFrameEdge
    border.width: 1
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("%1 phone preview").arg(deviceName)
    Accessible.description: description
    HoverHandler { id: hover }
    C.ToolTip.visible: hover.hovered
    C.ToolTip.delay: 500
    C.ToolTip.text: description
    Rectangle {
        anchors.fill: parent
        anchors.margins: 3
        radius: 3
        clip: true
        color: Theme.phoneScreen
        Image {
            id: wallpaperImage
            anchors.fill: parent
            source: preview.wallpaperState === "ready" ? preview.wallpaperSource : ""
            sourceSize: Qt.size(160, 320)
            asynchronous: true
            fillMode: Image.PreserveAspectCrop
        }
        LineIcon {
            anchors.centerIn: parent
            visible: wallpaperImage.status !== Image.Ready
            name: "phone"
            color: Theme.mutedText
            width: 20
            height: 20
        }
    }
    Rectangle {
        anchors.top: parent.top
        anchors.topMargin: 5
        anchors.horizontalCenter: parent.horizontalCenter
        width: 3; height: 3; radius: 3
        color: Theme.phoneFrame
    }
    Rectangle {
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        anchors.horizontalCenter: parent.horizontalCenter
        width: 20; height: 2; radius: 1
        color: Theme.phoneHomeIndicator
    }
}
