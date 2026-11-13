import QtQuick

Rectangle {
    id: avatar
    required property string name
    property url source: ""
    property bool hasPhoto: picture.status === Image.Ready
    property int size: 48
    readonly property string initials: Theme.initials(name)
    implicitWidth: size
    implicitHeight: size
    radius: size / 2
    color: Theme.avatarFill(name)
    border.color: Theme.glassBorder
    Behavior on color { ColorAnimation { duration: Theme.motionNormal } }
    Accessible.ignored: true
    Image {
        id: picture
        anchors.fill: parent
        source: avatar.source
        sourceSize: Qt.size(Math.min(192, avatar.size * Screen.devicePixelRatio), Math.min(192, avatar.size * Screen.devicePixelRatio))
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        visible: status === Image.Ready
    }
    Text {
        anchors.centerIn: parent
        visible: !avatar.hasPhoto && avatar.initials !== "#"
        text: avatar.initials
        color: Theme.avatarInk(avatar.name)
        font.family: Theme.fontFamily
        font.pixelSize: Math.round(avatar.size * 0.34)
        font.weight: Font.DemiBold
    }
    LineIcon {
        anchors.centerIn: parent
        visible: !avatar.hasPhoto && avatar.initials === "#"
        width: avatar.size * 0.44
        height: width
        name: "contacts"
        color: Theme.avatarInk(avatar.name)
    }
}
