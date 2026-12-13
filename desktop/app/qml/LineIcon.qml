import QtQuick

Item {
    id: icon
    required property string name
    property color color: Theme.secondaryText
    readonly property string path: Theme.iconPaths[name] || ""
    implicitWidth: 20
    implicitHeight: 20
    Accessible.ignored: true
    Image {
        anchors.fill: parent
        sourceSize: Qt.size(48, 48)
        fillMode: Image.PreserveAspectFit
        source: icon.path === "" ? "" : "data:image/svg+xml;utf8," + encodeURIComponent(
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none"'
            + ' stroke="' + icon.color + '" stroke-width="1.85" stroke-linecap="round"'
            + ' stroke-linejoin="round"><path d="' + icon.path + '"/></svg>')
    }
}
