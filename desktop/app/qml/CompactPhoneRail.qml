pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import QtQuick.Controls.Basic as C

Item {
    id: rail
    objectName: "compactPhoneRail"
    property bool expanded: false
    property int notificationCount: 0
    readonly property var phone: Service.deviceInfo.length ? Service.deviceInfo[0] : ({})
    readonly property var phoneState: phone.phoneState || ({})
    readonly property bool online: Service.available && !!phone.online
    readonly property string connectionLabel: online ? qsTr("Connected") : qsTr("Offline")
    signal phoneRequested
    signal notificationsRequested
    implicitWidth: 76

    GlassSurface {
        anchors.fill: parent
        radius: 0
        topColor: Theme.sidebarGlassTop
        bottomColor: Theme.sidebarGlassBottom
        edgeColor: "transparent"
    }
    Rectangle {
        anchors.right: parent.right
        height: parent.height
        width: 1
        color: Theme.divider
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 12
        T.AbstractButton {
            id: phoneButton
            objectName: "phoneDrawerButton"
            Layout.fillWidth: true
            Layout.preferredHeight: 84
            hoverEnabled: true
            activeFocusOnTab: true
            Accessible.name: rail.phone.name ? qsTr("%1 · %2. Open phone controls.").arg(rail.phone.name).arg(rail.connectionLabel) : qsTr("Pair a phone")
            C.ToolTip.visible: hovered || visualFocus
            C.ToolTip.text: Accessible.name
            C.ToolTip.delay: 500
            onClicked: rail.phoneRequested()
            background: Rectangle {
                radius: Theme.radius
                color: phoneButton.hovered || rail.expanded ? Theme.accentSoft : "transparent"
                border.color: phoneButton.visualFocus ? Theme.accent : "transparent"
            }
            contentItem: Item {
                PhonePreview {
                    anchors.centerIn: parent
                    width: 34
                    height: 66
                    deviceId: String(rail.phone.id || "")
                    deviceName: String(rail.phone.name || qsTr("Your phone"))
                    wallpaperSource: String(rail.phoneState.wallpaperUrl || "")
                    wallpaperState: String(rail.phoneState.wallpaperState || "off")
                    enabled: false
                    Accessible.ignored: true
                }
                Rectangle {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 3
                    width: 18
                    height: 18
                    radius: 9
                    color: rail.online ? Theme.success : Theme.surfaceRaised
                    border.color: Theme.rail
                    border.width: 2
                    LineIcon {
                        anchors.centerIn: parent
                        width: 12
                        height: 12
                        name: rail.online ? "check" : "minus"
                        color: rail.online ? Theme.canvas : Theme.secondaryText
                    }
                }
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.preferredHeight: 16
            text: rail.phoneState.battery >= 0 ? qsTr("%1%").arg(rail.phoneState.battery) : "—"
            horizontalAlignment: Text.AlignHCenter
            color: Theme.secondaryText
            font.pixelSize: 12
            Accessible.name: rail.phoneState.battery >= 0 ? qsTr("Phone battery: %1 percent").arg(rail.phoneState.battery) : qsTr("Phone battery unavailable")
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.divider
        }
        IconButton {
            objectName: "railNotificationsButton"
            Layout.alignment: Qt.AlignHCenter
            hoverEnabled: true
            label: qsTr("Notifications (%1)").arg(rail.notificationCount)
            iconName: "notifications"
            onClicked: rail.notificationsRequested()
            Rectangle {
                anchors.top: parent.top
                anchors.right: parent.right
                width: badge.implicitWidth + 8
                height: 18
                radius: 9
                visible: rail.notificationCount > 0
                color: Theme.accent
                Text {
                    id: badge
                    anchors.centerIn: parent
                    text: rail.notificationCount > 99 ? "99+" : String(rail.notificationCount)
                    color: Theme.accentText
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }
            }
        }
        IconButton {
            Layout.alignment: Qt.AlignHCenter
            hoverEnabled: true
            label: qsTr("Sync phone")
            iconName: "refresh"
            enabled: Service.available && !!rail.phone.id
            onClicked: Service.syncPhone(String(rail.phone.id))
        }
        Item {
            Layout.fillHeight: true
        }
        IconButton {
            Layout.alignment: Qt.AlignHCenter
            hoverEnabled: true
            label: qsTr("Open phone controls")
            iconName: "more"
            selected: rail.expanded
            onClicked: rail.phoneRequested()
        }
    }
}
