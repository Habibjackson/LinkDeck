pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import QtQuick.Templates as T

C.ScrollView {
    id: home
    objectName: "homePane"
    contentWidth: availableWidth
    clip: true
    signal diagnosticsRequested()
    signal pageRequested(int target)
    signal shareRequested()
    signal fileRequested()
    signal photoRequested(var entry)
    signal callRequested(var entry)
    signal transferRequested(string fileId)

    readonly property var phone: Service.deviceInfo[0] || ({})
    readonly property var status: phone.phoneState || ({})
    readonly property int onlineCount: Service.deviceInfo.filter(device => device.online).length
    readonly property bool ready: Service.available && Service.devicesCurrent && Service.listeningPort !== 0
    readonly property bool online: ready && onlineCount > 0
    readonly property bool single: Service.deviceCount === 1
    readonly property int tileCount: Math.max(3, Math.min(8, Math.floor(availableWidth / 137)))
    readonly property var transfers: {
        const entries = Service.transfers;
        const priority = ["awaiting_approval", "receiving", "queued"];
        const visibleItems = [];
        for (const state of priority)
            visibleItems.push(...entries.filter(entry => entry.state === state));
        return visibleItems.concat(entries.filter(entry => !priority.includes(entry.state))).slice(0, 3);
    }

    component Label: Text {
        font.family: Theme.fontFamily
        font.pixelSize: 14
        color: Theme.text
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }

    component Heading: T.AbstractButton {
        id: heading
        required property int targetPage
        objectName: "homeSection" + targetPage
        Layout.fillWidth: true
        implicitHeight: 44
        activeFocusOnTab: true
        Accessible.name: text
        onClicked: home.pageRequested(targetPage)
        background: Rectangle {
            radius: Theme.radius
            color: heading.hovered ? Theme.accentSoft : "transparent"
            border.color: heading.visualFocus ? Theme.accent : "transparent"
        }
        contentItem: RowLayout {
            Label {
                Layout.fillWidth: true
                text: heading.text
                font.pixelSize: 19
                font.weight: Font.DemiBold
            }
            Label {
                text: qsTr("View all")
                color: Theme.accent
            }
            LineIcon {
                name: "forward"
                color: Theme.accent
                Layout.preferredWidth: 16
                Layout.preferredHeight: 16
            }
        }
    }

    component QuickAction: NavButton {
        id: quick
        background: Rectangle {
            radius: Theme.radius
            color: quick.pressed ? Theme.selectedRow : quick.hovered ? Theme.surfaceRaised : Theme.contentSurface
            border.color: quick.visualFocus ? Theme.accent : Theme.glassBorder
            border.width: quick.visualFocus ? 2 : 1
        }
    }

    component Empty: Rectangle {
        id: empty
        required property string icon
        required property string message
        Layout.fillWidth: true
        Layout.preferredHeight: 96
        color: Theme.notificationCard
        radius: Theme.panelRadius
        RowLayout {
            anchors.fill: parent
            anchors.margins: Theme.space2
            spacing: 12
            LineIcon { name: empty.icon; color: Theme.accent }
            Label {
                Layout.fillWidth: true
                color: Theme.secondaryText
                text: empty.message
                wrapMode: Text.Wrap
            }
        }
    }

    ColumnLayout {
        width: home.availableWidth - 8
        spacing: Theme.space2
        Rectangle {
            id: hero
            Layout.fillWidth: true
            Layout.preferredHeight: 184
            radius: Theme.panelRadius
            color: Theme.accentSoft
            Image {
                anchors.right: parent.right
                height: parent.height
                width: Math.min(hero.width - Theme.space2, height * 3)
                source: "assets/home-landscape.svg"
                sourceSize: Qt.size(1200, 400)
                Accessible.ignored: true
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: hero.color }
                        GradientStop { position: hero.width < 720 ? 0.46 : 0.14; color: hero.color }
                        GradientStop { position: hero.width < 720 ? 0.77 : 0.65; color: "transparent" }
                    }
                }
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.space3
                spacing: 6
                Label {
                    Layout.fillWidth: true
                    Layout.maximumWidth: hero.width * 0.68
                    text: home.single ? String(home.phone.name || qsTr("Your phone")) : qsTr("Your devices")
                    font.pixelSize: 28
                    font.weight: Font.DemiBold
                }
                RowLayout {
                    spacing: 8
                    Rectangle {
                        Layout.preferredWidth: 9
                        Layout.preferredHeight: 9
                        radius: 5
                        color: home.online ? Theme.success : Theme.warning
                    }
                    Label {
                        objectName: "homeStatus"
                        text: !Service.available ? qsTr("Desktop service unavailable")
                            : !home.ready ? qsTr("Connection needs attention")
                            : !home.single ? qsTr("%1 of %2 connected").arg(home.onlineCount).arg(Service.deviceCount)
                            : !home.online ? qsTr("Offline · Files and text can still be queued")
                            : home.status.battery >= 0 ? qsTr("Connected · %1% battery").arg(home.status.battery)
                            : qsTr("Connected")
                    }
                }
                Item { Layout.fillHeight: true }
                RowLayout {
                    spacing: 8
                    NavButton {
                        objectName: "homeSend"
                        label: qsTr("Send file")
                        symbol: "send"
                        current: true
                        enabled: Service.available
                        onClicked: home.fileRequested()
                    }
                    QuickAction {
                        objectName: "homeShare"
                        label: qsTr("Text and links")
                        symbol: "copy"
                        onClicked: home.shareRequested()
                    }
                    QuickAction {
                        objectName: "homeDiagnostics"
                        visible: !home.ready || home.onlineCount < Service.deviceCount
                        label: qsTr("Troubleshoot")
                        symbol: "wifi"
                        onClicked: home.diagnosticsRequested()
                    }
                    QuickAction {
                        objectName: "homeRing"
                        visible: home.single && home.online
                        label: home.status.ringing ? qsTr("Stop ringing") : qsTr("Ring phone")
                        symbol: "ring"
                        enabled: home.online && !!home.status.controlsReady && !home.status.pending
                        onClicked: Service.controlPhone(String(home.phone.id), "ring", home.status.ringing ? "off" : "on")
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: [Service.fileStatus, Service.phoneControlStatus || home.status.controlError].filter(value => !!value).join("  ·  ")
            wrapMode: Text.Wrap
            color: Theme.secondaryText
        }

        NavButton {
            objectName: "homeReview"
            visible: home.availableWidth < 710 && home.transfers[0]?.state === "awaiting_approval"
            label: qsTr("Review incoming file")
            symbol: "incoming"
            onClicked: home.transferRequested(String(home.transfers[0].id))
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Heading { text: qsTr("Recent photos"); targetPage: 3 }
            Empty {
                visible: !Service.selectedMedia.length
                icon: "photos"
                message: qsTr("Allow photo access in LinkDeck on your phone to see recent photos here.")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: Service.selectedMedia.length > 0
                Repeater {
                    model: Service.selectedMedia.slice(0, home.tileCount)
                    delegate: T.AbstractButton {
                        id: photo
                        required property var modelData
                        required property int index
                        objectName: "homePhoto" + index
                        Layout.preferredWidth: Math.floor((home.availableWidth - 8 - (home.tileCount - 1) * 10) / home.tileCount)
                        Layout.preferredHeight: Math.min(160, width * 0.84)
                        activeFocusOnTab: true
                        Accessible.name: qsTr("Open %1").arg(String(modelData.fileName))
                        C.ToolTip.visible: hovered || visualFocus
                        C.ToolTip.text: String(modelData.fileName)
                        C.ToolTip.delay: 500
                        onClicked: home.photoRequested(modelData)
                        background: Rectangle {
                            radius: Theme.radius
                            color: Theme.surfaceRaised
                            LineIcon { anchors.centerIn: parent; name: "photos" }
                            Image {
                                anchors.fill: parent
                                source: String(photo.modelData.thumbnailUrl || "")
                                sourceSize: Qt.size(384, 384)
                                asynchronous: true
                                fillMode: Image.PreserveAspectCrop
                                clip: true
                            }
                            Rectangle {
                                anchors.fill: parent
                                color: "transparent"
                                border.width: photo.visualFocus || photo.hovered ? 3 : 0
                                border.color: Theme.accent
                            }
                        }
                    }
                }
                Item { Layout.fillWidth: true }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: home.availableWidth >= 710 ? 2 : 1
            columnSpacing: Theme.space3
            rowSpacing: Theme.space2
            Repeater {
                model: [2, 5]
                delegate: ColumnLayout {
                    id: group
                    required property int modelData
                    readonly property bool calls: modelData === 5
                    readonly property var entries: calls ? Service.recentPhoneCalls.slice(0, 3) : home.transfers
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 6
                    Heading {
                        text: group.calls ? qsTr("Recent calls") : qsTr("Transfers")
                        targetPage: group.modelData
                    }
                    Empty {
                        visible: !group.entries.length
                        icon: group.calls ? "calls" : "files"
                        message: group.calls ? qsTr("Allow recent calls on your phone to see your call history.")
                                             : qsTr("Files you send and receive will appear here.")
                    }
                    Repeater {
                        model: group.entries
                        delegate: T.AbstractButton {
                            id: activity
                            required property var modelData
                            required property int index
                            readonly property var entry: modelData
                            readonly property bool receiving: !group.calls && entry.state === "receiving"
                            readonly property real fraction: entry.size > 0 ? Math.min(1, Number(entry.confirmedBytes || 0) / entry.size) : 0
                            objectName: (group.calls ? "homeCall" : "homeTransfer") + index
                            Layout.fillWidth: true
                            Layout.preferredHeight: 66
                            activeFocusOnTab: true
                            Accessible.name: title.text + ", " + subtitle.text
                            onClicked: group.calls ? home.callRequested(entry) : home.transferRequested(String(entry.id))
                            background: Rectangle {
                                radius: Theme.panelRadius
                                color: activity.hovered ? Theme.selectedRow : Theme.notificationCard
                                border.color: activity.visualFocus ? Theme.accent : Theme.glassBorder
                            }
                            contentItem: RowLayout {
                                spacing: 12
                                PersonAvatar {
                                    Layout.leftMargin: 14
                                    visible: group.calls
                                    size: 36
                                    name: title.text
                                    source: String(activity.entry.photoUrl || "")
                                }
                                LineIcon {
                                    Layout.leftMargin: 16
                                    visible: !group.calls
                                    name: activity.entry.direction === "outgoing" ? "outgoing" : "incoming"
                                    color: Theme.accent
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3
                                    Label {
                                        id: title
                                        Layout.fillWidth: true
                                        font.weight: Font.DemiBold
                                        text: group.calls ? String(activity.entry.name || activity.entry.number || qsTr("Unknown caller"))
                                                          : String(activity.entry.fileName || "")
                                    }
                                    Label {
                                        id: subtitle
                                        Layout.fillWidth: true
                                        color: activity.entry.state === "awaiting_approval" ? Theme.warning : Theme.secondaryText
                                        font.pixelSize: 13
                                        text: group.calls ? Theme.shortCallLabel(String(activity.entry.type))
                                                          : home.transferLabel(activity.entry)
                                    }
                                    Rectangle {
                                        visible: activity.receiving
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 3
                                        color: Theme.outline
                                        Rectangle { width: parent.width * activity.fraction; height: parent.height; color: Theme.accent }
                                    }
                                }
                                Label {
                                    Layout.rightMargin: 14
                                    color: Theme.secondaryText
                                    font.pixelSize: 13
                                    text: group.calls ? Theme.recentDate(activity.entry.atMs) : Theme.fileSize(activity.entry.size)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    function transferLabel(entry: var): string {
        switch (entry.state) {
        case "awaiting_approval": return qsTr("Review transfer")
        case "receiving": return qsTr("Receiving · %1%").arg(Math.floor(100 * Number(entry.confirmedBytes || 0) / Math.max(1, entry.size)))
        case "queued": return qsTr("Waiting on phone")
        case "completed": return entry.direction === "outgoing" ? qsTr("Saved on phone") : qsTr("Received")
        case "interrupted": return qsTr("Interrupted")
        case "declined": return entry.direction === "outgoing" ? qsTr("Canceled") : qsTr("Declined")
        default: return qsTr("Transfer failed")
        }
    }
}
