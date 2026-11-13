import QtQuick

Item {
    id: icon
    required property string appName
    property string source: ""
    implicitWidth: 28
    implicitHeight: 28
    Accessible.ignored: true
    Image {
        id: appImage
        anchors.fill: parent
        source: icon.source
        sourceSize: Qt.size(64, 64)
        fillMode: Image.PreserveAspectFit
    }
    Rectangle {
        anchors.fill: parent
        visible: appImage.status !== Image.Ready
        radius: Theme.radius / 2
        color: Theme.accentSoft
        Text {
            anchors.centerIn: parent
            text: icon.appName.slice(0, 1).toUpperCase()
            color: Theme.accent
            font.family: Theme.fontFamily
            font.pixelSize: Math.round(icon.height * 0.55)
            font.weight: Font.DemiBold
        }
    }
}
