pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import QtQuick.Controls.Basic as C

// Phone status, quick actions and the notification list. Shown beside the
// workspace, or inside a drawer on narrow windows.
Item {
    id: sidebar
    // True on short windows, where the phone header scrolls with the list.
    property bool shortLayout: false
    property int notificationCount: 0
    property bool initialLoading: false
    // Unsent notification replies, keyed by notification; owned by the window.
    property var drafts: ({})
    required property SnapshotListModel notifications
    signal pairRequested

    function showTop() {
        notificationList.positionViewAtBeginning();
    }
    function showFirstNotification() {
        notificationList.positionViewAtIndex(0, ListView.Beginning);
    }
    // Keeps a list that was resting at the top there when the header moves
    // into or out of the scrolling area.
    function keepTopAnchored() {
        if (notificationList.contentY <= notificationList.originY + 1)
            Qt.callLater(function () {
                notificationList.positionViewAtBeginning();
            });
    }

    objectName: "phoneSidebar"

    GlassSurface {
        anchors.fill: parent
        radius: 0
        topColor: Theme.sidebarGlassTop
        bottomColor: Theme.sidebarGlassBottom
        edgeColor: "transparent"
    }

    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: Theme.divider
        Accessible.ignored: true
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.sidebarInset
        spacing: 12

        Item {
            id: phoneHeaderSlot
            visible: !sidebar.shortLayout
            Layout.fillWidth: true
            Layout.preferredHeight: phoneHeader.implicitHeight
            ColumnLayout {
                id: phoneHeader
                parent: sidebar.shortLayout && notificationList.headerItem ? notificationList.headerItem : phoneHeaderSlot
                width: parent.width
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 0
                    spacing: 4
                    Text {
                        visible: Service.deviceCount === 0
                        Layout.fillWidth: true
                        text: qsTr("Your phone")
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pointSize: 17
                        font.weight: Font.DemiBold
                    }
                    Text {
                        visible: Service.deviceCount === 0
                        Layout.fillWidth: true
                        text: qsTr("Pair a phone to get started")
                        color: Theme.secondaryText
                        font.family: Theme.fontFamily
                        font.pointSize: 10
                    }
                    ListView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(Service.deviceCount * 104, 208)
                        visible: Service.deviceCount > 0
                        model: Service.devices
                        clip: true
                        reuseItems: true
                        delegate: RowLayout {
                            id: phoneStatus
                            required property string deviceId
                            required property string deviceName
                            required property bool online
                            required property string lastSeen
                            required property var phoneState
                            width: ListView.view.width
                            height: 104
                            spacing: Theme.space2
                            Accessible.name: qsTr("%1, %2").arg(deviceName).arg(online ? qsTr("connected") : qsTr("offline"))
                            PhonePreview {
                                Layout.preferredWidth: 50
                                Layout.preferredHeight: 96
                                deviceId: phoneStatus.deviceId
                                deviceName: phoneStatus.deviceName
                                wallpaperSource: String(phoneStatus.phoneState.wallpaperUrl || "")
                                wallpaperState: String(phoneStatus.phoneState.wallpaperState || "off")
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Text {
                                    Layout.fillWidth: true
                                    text: phoneStatus.deviceName
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: Theme.text
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                }
                                RowLayout {
                                    spacing: 8
                                    LineIcon {
                                        name: "wifi"
                                        color: phoneStatus.online ? Theme.secondaryText : Theme.outline
                                        Layout.preferredWidth: 16
                                        Layout.preferredHeight: 16
                                    }
                                    LineIcon {
                                        name: "bluetooth"
                                        color: Communication.callReady ? Theme.secondaryText : Theme.outline
                                        Layout.preferredWidth: 16
                                        Layout.preferredHeight: 16
                                    }
                                    Text {
                                        text: phoneStatus.phoneState.battery >= 0 ? qsTr("%1% battery").arg(phoneStatus.phoneState.battery) : qsTr("Android")
                                        color: Theme.secondaryText
                                        font.pixelSize: 12
                                    }
                                }
                                T.AbstractButton {
                                    id: connectionPill
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    Layout.preferredWidth: 172
                                    Layout.preferredHeight: 44
                                    padding: 10
                                    activeFocusOnTab: true
                                    Accessible.name: qsTr("Refresh connection to %1").arg(phoneStatus.deviceName)
                                    onClicked: {
                                        Service.syncPhone(phoneStatus.deviceId);
                                        Communication.refresh();
                                    }
                                    background: Rectangle {
                                        radius: Theme.radius
                                        color: connectionPill.hovered ? Theme.outline : Theme.surfaceRaised
                                        border.color: connectionPill.visualFocus ? Theme.accent : "transparent"
                                    }
                                    contentItem: RowLayout {
                                        spacing: 7
                                        Rectangle {
                                            Layout.preferredWidth: 16
                                            Layout.preferredHeight: 16
                                            radius: 8
                                            color: phoneStatus.online ? Theme.success : Theme.mutedText
                                            LineIcon {
                                                anchors.centerIn: parent
                                                name: phoneStatus.online ? "check" : "minus"
                                                width: 12
                                                height: 12
                                                color: Theme.canvas
                                            }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: !Service.available ? qsTr("Reconnecting…") : phoneStatus.online ? (phoneStatus.phoneState.syncing ? qsTr("Syncing…") : qsTr("Connected")) : phoneStatus.phoneState.connection === "reconnecting" ? qsTr("Reconnecting…") : qsTr("Offline")
                                            color: Theme.text
                                            font.pixelSize: 13
                                            elide: Text.ElideRight
                                        }
                                        LineIcon {
                                            name: "refresh"
                                            Layout.preferredWidth: 16
                                            Layout.preferredHeight: 16
                                            color: Theme.secondaryText
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Text {
                    objectName: "phoneSyncStatus"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    Layout.minimumHeight: 32
                    Layout.maximumHeight: 32
                    text: Service.syncStatus || (Service.deviceInfo.length && !Service.deviceInfo[0].online && Service.deviceInfo[0].lastSeen ? qsTr("Last connected %1").arg(new Date(Service.deviceInfo[0].lastSeen).toLocaleString(Qt.locale(), Locale.ShortFormat)) : "")
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    color: Theme.secondaryText
                    font.pixelSize: 12
                }
                NavButton {
                    visible: Service.deviceCount === 0
                    label: qsTr("Pair a phone")
                    symbol: "+"
                    current: true
                    onClicked: sidebar.pairRequested()
                }
                PhoneActions {
                    Layout.fillWidth: true
                    visible: Service.deviceInfo.length > 0
                    readonly property var phone: Service.deviceInfo.length ? Service.deviceInfo[0] : ({})
                    deviceId: String(phone.id || "")
                    online: !!phone.online
                    phoneState: phone.phoneState || ({})
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.divider
                    Accessible.ignored: true
                }

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Notifications")
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pointSize: 15
                        font.weight: Font.DemiBold
                    }
                    T.AbstractButton {
                        id: clearNotices
                        enabled: Service.available
                        visible: sidebar.notificationCount > 0
                        Layout.preferredWidth: 64
                        Layout.preferredHeight: 44
                        text: qsTr("Clear all")
                        Accessible.name: text
                        onClicked: Service.clearNotifications()
                        activeFocusOnTab: true
                        background: Rectangle {
                            radius: Theme.radius
                            color: clearNotices.hovered ? Theme.rowHover : "transparent"
                            border.color: clearNotices.visualFocus ? Theme.accent : "transparent"
                        }
                        contentItem: Text {
                            text: clearNotices.text
                            color: Theme.accent
                            font.pointSize: 9
                            horizontalAlignment: Text.AlignRight
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                Text {
                    visible: sidebar.notificationCount === 0
                    Layout.fillWidth: true
                    text: sidebar.initialLoading && Service.deviceCount > 0 ? qsTr("Loading notifications…") : qsTr("Notifications from your chosen Android apps appear here.")
                    color: Theme.secondaryText
                    wrapMode: Text.WordWrap
                    font.pointSize: 10
                }
            }
        }

        ListView {
            id: notificationList
            objectName: "notificationList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: sidebar.notifications
            boundsBehavior: Flickable.StopAtBounds
            C.ScrollBar.vertical: C.ScrollBar {
                policy: C.ScrollBar.AsNeeded
            }
            header: Item {
                id: notificationHeader
                width: notificationList.width
                height: sidebar.shortLayout ? phoneHeader.implicitHeight + 12 : 0
            }
            add: Transition {
                NumberAnimation {
                    property: "opacity"
                    from: 0
                    to: 1
                    duration: Theme.motionNormal
                }
            }
            spacing: 10
            clip: true
            reuseItems: false
            delegate: NotificationCard {
                required property var modelData
                width: ListView.view.width
                height: implicitHeight
                notice: modelData
                drafts: sidebar.drafts
            }
        }
    }
}
