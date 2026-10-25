pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

Window {
    id: root
    width: 1180
    height: 760
    minimumWidth: 740
    minimumHeight: 560
    visible: true
    title: qsTr("LinkDeck")
    color: Theme.canvas

    property int page: 0
    property bool trayAvailable: false
    property string pendingRevokeId: ""
    property bool pairingOpen: false
    property bool fileSendOpen: false
    readonly property bool compact: width < 960
    readonly property var sections: [
        { label: qsTr("Home"), symbol: "H" },
        { label: qsTr("Devices"), symbol: "D" },
        { label: qsTr("Transfers"), symbol: "T" },
        { label: qsTr("Photos"), symbol: "P" },
        { label: qsTr("Notifications"), symbol: "N" },
        { label: qsTr("Messages"), symbol: "M" },
        { label: qsTr("Calls"), symbol: "C" },
        { label: qsTr("Settings"), symbol: "S" }
    ]

    onClosing: function(close) {
        close.accepted = false
        if (root.trayAvailable)
            root.hide()
        else
            Qt.quit()
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: root.compact ? 76 : 238
            color: Theme.rail

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: root.compact ? Theme.space1 : Theme.space2
                spacing: Theme.space1

                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 70
                    spacing: Theme.space1

                    Rectangle {
                        Layout.preferredWidth: 38
                        Layout.preferredHeight: 38
                        radius: 11
                        color: Theme.accent
                        Accessible.ignored: true

                        Text {
                            anchors.centerIn: parent
                            text: "L"
                            color: Theme.canvas
                            font.family: Theme.fontFamily
                            font.pointSize: 19
                            font.weight: Font.Bold
                        }
                    }
                    Column {
                        visible: !root.compact
                        spacing: 2
                        Text {
                            text: qsTr("LINKDECK")
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 12
                            font.letterSpacing: 1.5
                            font.weight: Font.DemiBold
                        }
                        Text {
                            text: qsTr("YOUR PHONE, NEARBY")
                            color: Theme.mutedText
                            font.family: Theme.fontFamily
                            font.pointSize: 7
                            font.letterSpacing: 1.2
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.outline
                    Accessible.ignored: true
                }

                Repeater {
                    model: root.sections
                    delegate: NavButton {
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true
                        label: modelData.label
                        symbol: modelData.symbol
                        compact: root.compact
                        current: root.page === index
                        onClicked: root.page = index
                    }
                }

                Item { Layout.fillHeight: true }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.compact ? 54 : 92
                    radius: Theme.radius
                    color: Theme.surface

                    Column {
                        anchors.fill: parent
                        anchors.margins: Theme.space1
                        spacing: 4
                        Text {
                            text: Service.available ? qsTr("SERVICE RUNNING") : qsTr("SERVICE OFFLINE")
                            color: Service.available ? Theme.accent : Theme.warning
                            font.family: Theme.fontFamily
                            font.pointSize: 8
                            font.weight: Font.DemiBold
                        }
                        Text {
                            visible: !root.compact
                            text: Service.available ? qsTr("%1 trusted devices").arg(Service.deviceCount)
                                : qsTr("Open the background service")
                            color: Theme.secondaryText
                            font.family: Theme.fontFamily
                            font.pointSize: 9
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: Theme.space4
            Layout.rightMargin: Theme.space4
            Layout.topMargin: Theme.space3
            Layout.bottomMargin: Theme.space3
            spacing: Theme.space3

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space2

                Column {
                    Layout.fillWidth: true
                    spacing: 5
                    Text {
                        text: qsTr("LOCAL CONNECTION")
                        color: Theme.accent
                        font.family: Theme.fontFamily
                        font.pointSize: 9
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1.5
                    }
                    Text {
                        text: root.sections[root.page].label
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pointSize: Theme.titleSize
                        font.weight: Font.DemiBold
                    }
                }

                NavButton {
                    Layout.preferredWidth: 120
                    label: qsTr("Refresh")
                    symbol: "↻"
                    onClicked: Service.refresh()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 82
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: Theme.outline

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.space2
                    spacing: Theme.space2

                    Rectangle {
                        Layout.preferredWidth: 10
                        Layout.preferredHeight: 10
                        radius: 5
                        color: Service.available ? Theme.accent : Theme.warning
                        Accessible.ignored: true
                    }
                    Column {
                        Layout.fillWidth: true
                        spacing: 5
                        Text {
                            text: Service.available ? qsTr("Background service available")
                                : qsTr("Background service unavailable")
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 11
                            font.weight: Font.DemiBold
                        }
                        Text {
                            text: Service.detail
                            color: Theme.secondaryText
                            font.family: Theme.fontFamily
                            font.pointSize: 9
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Theme.radius
                color: Theme.surface

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.space3
                    spacing: Theme.space2

                    ColumnLayout {
                        visible: root.page === 0
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: Theme.space2
                        Text {
                            text: qsTr("A calm place for your devices")
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 20
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: qsTr("Share text and links with a paired phone. Approved files and selected notifications stay on your local network.")
                            color: Theme.secondaryText
                            font.family: Theme.fontFamily
                            font.pointSize: 11
                        }
                        Text {
                            text: qsTr("Send to phone")
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 14
                            font.weight: Font.DemiBold
                        }
                        T.TextField {
                            id: shareInput
                            Layout.fillWidth: true
                            Layout.preferredHeight: 46
                            maximumLength: 16384
                            placeholderText: qsTr("Type or paste text or a link")
                            color: Theme.text
                            font.family: Theme.fontFamily
                            Accessible.name: qsTr("Text to share with phone")
                            background: Rectangle {
                                radius: Theme.radius
                                color: Theme.surfaceRaised
                                border.color: shareInput.activeFocus ? Theme.accent : Theme.outline
                            }
                        }
                        ListView {
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(Service.deviceCount * 52, 108)
                            visible: Service.deviceCount > 0
                            model: Service.devices
                            clip: true
                            delegate: RowLayout {
                                id: shareTarget
                                required property string deviceId
                                required property string deviceName
                                required property bool online
                                width: ListView.view.width
                                height: 52
                                Text {
                                    Layout.fillWidth: true
                                    text: shareTarget.deviceName
                                        + (shareTarget.online ? qsTr(" · connected") : qsTr(" · offline"))
                                    textFormat: Text.PlainText
                                    color: Theme.secondaryText
                                    elide: Text.ElideRight
                                }
                                NavButton {
                                    label: qsTr("Queue share")
                                    symbol: "→"
                                    onClicked: Service.queueShare(shareTarget.deviceId,
                                        shareInput.text)
                                }
                            }
                        }
                        Text {
                            visible: Service.shareStatus.length > 0
                            Layout.fillWidth: true
                            text: Service.shareStatus
                            color: Theme.accent
                            wrapMode: Text.WordWrap
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Waiting on phones: %1").arg(Service.outgoingShares.length)
                                color: Theme.secondaryText
                                font.pointSize: 9
                            }
                            NavButton {
                                visible: Service.outgoingShares.length > 0
                                label: qsTr("Clear queue")
                                symbol: "×"
                                onClicked: Service.clearOutgoingShares()
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Shared from phone")
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pointSize: 14
                                font.weight: Font.DemiBold
                            }
                            NavButton {
                                visible: Service.sharedItems.length > 0
                                label: qsTr("Clear history")
                                symbol: "×"
                                onClicked: Service.clearSharedItems()
                            }
                        }
                        Text {
                            visible: Service.sharedItems.length === 0
                            text: qsTr("Nothing shared yet. Use Send to desktop in the Android app or its text share menu.")
                            color: Theme.mutedText
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: Service.sharedItems.length > 0
                            model: Service.sharedItems
                            spacing: Theme.space1
                            clip: true
                            delegate: Rectangle {
                                id: sharedDelegate
                                required property var modelData
                                width: ListView.view.width
                                height: 104
                                radius: Theme.radius
                                color: Theme.surfaceRaised

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: Theme.space2
                                    spacing: Theme.space2
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            text: String(sharedDelegate.modelData.deviceName)
                                                + " · " + String(sharedDelegate.modelData.kind)
                                            textFormat: Text.PlainText
                                            color: Theme.accent
                                            font.pointSize: 9
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: String(sharedDelegate.modelData.text)
                                            textFormat: Text.PlainText
                                            color: Theme.text
                                            wrapMode: Text.WrapAnywhere
                                            maximumLineCount: 2
                                            elide: Text.ElideRight
                                            font.pointSize: 11
                                        }
                                    }
                                    NavButton {
                                        label: qsTr("Copy")
                                        symbol: "⧉"
                                        onClicked: Service.copyText(
                                            String(sharedDelegate.modelData.text))
                                    }
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        visible: root.page === 1
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: Theme.space2

                        Text {
                            text: qsTr("Trusted devices")
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 17
                            font.weight: Font.DemiBold
                        }
                        Text {
                            visible: Service.deviceCount === 0
                            text: qsTr("No devices are paired yet. Create an invitation to connect your phone.")
                            wrapMode: Text.WordWrap
                            color: Theme.secondaryText
                            font.family: Theme.fontFamily
                            font.pointSize: 11
                        }
                        NavButton {
                            label: qsTr("Pair a phone")
                            symbol: "+"
                            current: true
                            onClicked: {
                                root.pairingOpen = true
                                Service.beginPairing("")
                            }
                        }
                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: Service.deviceCount > 0
                            model: Service.devices
                            reuseItems: true
                            spacing: Theme.space1
                            delegate: Rectangle {
                                id: deviceDelegate
                                required property string deviceId
                                required property string deviceName
                                required property string platform
                                required property string lastSeen
                                required property bool online
                                width: ListView.view.width
                                height: 66
                                radius: 12
                                color: Theme.surfaceRaised

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: Theme.space1
                                    Text {
                                        Layout.fillWidth: true
                                        text: deviceDelegate.deviceName + " · " + deviceDelegate.platform
                                        textFormat: Text.PlainText
                                        color: Theme.text
                                        font.family: Theme.fontFamily
                                        font.pointSize: 11
                                    }
                                    Text {
                                        text: deviceDelegate.online ? qsTr("Connected") : qsTr("Offline")
                                        color: deviceDelegate.online ? Theme.accent : Theme.mutedText
                                        font.pointSize: 9
                                    }
                                    NavButton {
                                        Layout.preferredWidth: 128
                                        label: qsTr("Unpair")
                                        symbol: "×"
                                        onClicked: root.pendingRevokeId = deviceDelegate.deviceId
                                    }
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        visible: root.page === 2
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: Theme.space2
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Send to phone")
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pointSize: 17
                                font.weight: Font.DemiBold
                            }
                            NavButton {
                                label: root.fileSendOpen ? qsTr("Hide") : qsTr("Choose file")
                                symbol: root.fileSendOpen ? "−" : "+"
                                onClicked: root.fileSendOpen = !root.fileSendOpen
                            }
                        }
                        Text {
                            visible: root.fileSendOpen
                            Layout.fillWidth: true
                            text: qsTr("Choose a target phone, then a local file. The phone must open LinkDeck and save it.")
                            color: Theme.secondaryText
                            wrapMode: Text.WordWrap
                        }
                        ListView {
                            visible: root.fileSendOpen && Service.deviceCount > 0
                            Layout.fillWidth: true
                            Layout.preferredHeight: visible
                                ? Math.min(Service.deviceCount * 52, 104) : 0
                            model: Service.devices
                            clip: true
                            delegate: RowLayout {
                                id: sendTarget
                                required property string deviceId
                                required property string deviceName
                                width: ListView.view.width
                                height: 52
                                Text {
                                    Layout.fillWidth: true
                                    text: sendTarget.deviceName
                                    textFormat: Text.PlainText
                                    color: Theme.secondaryText
                                    elide: Text.ElideRight
                                }
                                NavButton {
                                    label: qsTr("Select file")
                                    symbol: "→"
                                    onClicked: Service.chooseFile(sendTarget.deviceId)
                                }
                            }
                        }
                        Text {
                            visible: Service.fileStatus.length > 0
                            Layout.fillWidth: true
                            text: Service.fileStatus
                            color: Theme.accent
                            wrapMode: Text.WordWrap
                        }
                        Text {
                            visible: Service.outgoingFiles.length > 0
                            text: qsTr("Waiting on phones: %1").arg(
                                Service.outgoingFiles.length)
                            color: Theme.secondaryText
                            font.pointSize: 9
                        }
                        ListView {
                            visible: Service.outgoingFiles.length > 0
                            Layout.fillWidth: true
                            Layout.preferredHeight: visible
                                ? Math.min(Service.outgoingFiles.length * 62, 124) : 0
                            model: Service.outgoingFiles
                            clip: true
                            delegate: RowLayout {
                                id: outboundDelegate
                                required property var modelData
                                width: ListView.view.width
                                height: 62
                                Text {
                                    Layout.fillWidth: true
                                    text: String(outboundDelegate.modelData.fileName)
                                        + " · " + String(outboundDelegate.modelData.deviceName)
                                    textFormat: Text.PlainText
                                    color: Theme.text
                                    elide: Text.ElideRight
                                }
                                NavButton {
                                    label: qsTr("Cancel")
                                    symbol: "×"
                                    onClicked: Service.cancelOutgoingFile(
                                        String(outboundDelegate.modelData.deviceId),
                                        String(outboundDelegate.modelData.id))
                                }
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Transfer history")
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pointSize: 17
                                font.weight: Font.DemiBold
                            }
                            NavButton {
                                visible: Service.transfers.length > 0
                                label: qsTr("Clear history")
                                symbol: "×"
                                onClicked: Service.clearTransferHistory()
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Approved incoming files go to %1; selected media goes to Pictures/LinkDeck by date. Existing files receive a safe new name.")
                                .arg(Service.transferInbox || qsTr("your Downloads folder"))
                            color: Theme.secondaryText
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                        }
                        Text {
                            visible: Service.transfers.length === 0
                            text: qsTr("No transfers yet. Choose files in the Android app or send one from here.")
                            color: Theme.mutedText
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: Service.transfers.length > 0
                            model: Service.transfers
                            spacing: Theme.space1
                            clip: true
                            delegate: Rectangle {
                                id: transferDelegate
                                required property var modelData
                                width: ListView.view.width
                                height: 110
                                radius: Theme.radius
                                color: Theme.surfaceRaised
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: Theme.space2
                                    spacing: Theme.space2
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: String(transferDelegate.modelData.fileName)
                                                + " · " + String(transferDelegate.modelData.deviceName)
                                            textFormat: Text.PlainText
                                            color: Theme.text
                                            font.pointSize: 11
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            text: transferDelegate.modelData.state === "queued"
                                                ? qsTr("Waiting on phone")
                                                : transferDelegate.modelData.state === "awaiting_approval"
                                                ? qsTr("Waiting for your approval")
                                                : transferDelegate.modelData.state === "completed"
                                                    ? transferDelegate.modelData.direction === "outgoing"
                                                        ? qsTr("Saved on phone")
                                                        : qsTr("Completed")
                                                    : transferDelegate.modelData.state === "interrupted"
                                                        ? qsTr("Interrupted — retry on phone")
                                                        : transferDelegate.modelData.state === "declined"
                                                        ? transferDelegate.modelData.direction === "outgoing"
                                                            ? qsTr("Canceled")
                                                            : qsTr("Declined")
                                                            : transferDelegate.modelData.state === "failed"
                                                                ? transferDelegate.modelData.errorCode === "CONFLICT"
                                                                    ? qsTr("Already imported")
                                                                    : transferDelegate.modelData.errorCode === "SIZE_LIMIT"
                                                                        ? qsTr("Not enough space")
                                                                        : transferDelegate.modelData.errorCode === "HASH_MISMATCH"
                                                                            ? qsTr("Failed verification")
                                                                            : qsTr("Transfer failed")
                                                                : qsTr("%1 / %2 bytes received").arg(
                                                                    transferDelegate.modelData.confirmedBytes).arg(
                                                                    transferDelegate.modelData.size)
                                            color: Theme.secondaryText
                                            font.pointSize: 9
                                        }
                                    }
                                    NavButton {
                                        visible: transferDelegate.modelData.state === "awaiting_approval"
                                        label: qsTr("Decline")
                                        symbol: "×"
                                        onClicked: Service.rejectTransfer(
                                            String(transferDelegate.modelData.id))
                                    }
                                    NavButton {
                                        visible: transferDelegate.modelData.state === "awaiting_approval"
                                        label: transferDelegate.modelData.purpose === "photo"
                                            ? qsTr("Import") : qsTr("Accept")
                                        symbol: "↓"
                                        current: true
                                        onClicked: Service.approveTransfer(
                                            String(transferDelegate.modelData.id))
                                    }
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        visible: root.page === 4
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: Theme.space2
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Phone notifications")
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pointSize: 17
                                font.weight: Font.DemiBold
                            }
                            NavButton {
                                visible: Service.notifications.length > 0
                                label: qsTr("Clear history")
                                symbol: "×"
                                onClicked: Service.clearNotifications()
                            }
                        }
                        Text {
                            visible: Service.notifications.length === 0
                            Layout.fillWidth: true
                            text: qsTr("No notifications forwarded. Grant notification access on Android, then select the apps you want to share.")
                            color: Theme.secondaryText
                            wrapMode: Text.WordWrap
                        }
                        ListView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: Service.notifications.length > 0
                            model: Service.notifications
                            clip: true
                            spacing: Theme.space1
                            delegate: Rectangle {
                                id: notificationDelegate
                                required property var modelData
                                width: ListView.view.width
                                height: 124
                                radius: Theme.radius
                                color: Theme.surfaceRaised
                                Accessible.name: String(modelData.app) + ": "
                                    + String(modelData.title) + ". " + String(modelData.body)

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: Theme.space2
                                    spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: String(notificationDelegate.modelData.app)
                                                + " · " + String(notificationDelegate.modelData.deviceName)
                                            textFormat: Text.PlainText
                                            color: Theme.accent
                                            font.pointSize: 9
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            text: notificationDelegate.modelData.removedAt
                                                ? qsTr("Removed on phone") : qsTr("Active")
                                            color: Theme.mutedText
                                            font.pointSize: 9
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: String(notificationDelegate.modelData.title)
                                        textFormat: Text.PlainText
                                        color: Theme.text
                                        font.pointSize: 11
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: String(notificationDelegate.modelData.body)
                                        textFormat: Text.PlainText
                                        color: Theme.secondaryText
                                        font.pointSize: 10
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        text: String(notificationDelegate.modelData.postedAt)
                                        color: Theme.mutedText
                                        font.pointSize: 8
                                    }
                                }
                            }
                        }
                    }

                    PhotosView {
                        visible: root.page === 3
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                    }

                    Column {
                        visible: root.page >= 5 && root.page <= 6
                        Layout.fillWidth: true
                        spacing: Theme.space2
                        Text {
                            text: qsTr("This feature is not available yet")
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 18
                            font.weight: Font.DemiBold
                        }
                        Text {
                            width: Math.min(parent.width, 560)
                            wrapMode: Text.WordWrap
                            text: qsTr("LinkDeck will show controls here when the phone client and secure connection support them.")
                            color: Theme.secondaryText
                            font.family: Theme.fontFamily
                            font.pointSize: 11
                        }
                    }

                    Flickable {
                        id: settingsScroll
                        visible: root.page === 7
                        onVisibleChanged: {
                            if (visible) Service.refreshStartup()
                        }
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentHeight: settingsColumn.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        Column {
                            id: settingsColumn
                            width: settingsScroll.width
                            spacing: Theme.space2
                            Text {
                                text: qsTr("Appearance")
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pointSize: 17
                                font.weight: Font.DemiBold
                            }
                            NavButton {
                                label: Theme.dark ? qsTr("Use light theme") : qsTr("Use dark theme")
                                symbol: "◐"
                                onClicked: Theme.dark = !Theme.dark
                            }
                            Text {
                                text: qsTr("Background connection")
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pointSize: 17
                                font.weight: Font.DemiBold
                            }
                            Text {
                                width: Math.min(parent.width, 560)
                                text: qsTr("The phone connection runs independently of this window. Choose whether the service starts when you log in.")
                                color: Theme.secondaryText
                                font.family: Theme.fontFamily
                                font.pointSize: 10
                                wrapMode: Text.WordWrap
                            }
                            NavButton {
                                visible: Service.startupAvailable
                                enabled: !Service.startupBusy
                                label: Service.startupEnabled
                                    ? qsTr("Turn off login startup")
                                    : qsTr("Start at login")
                                symbol: Service.startupEnabled ? "×" : "↗"
                                onClicked: Service.setStartupEnabled(!Service.startupEnabled)
                            }
                            Text {
                                width: Math.min(parent.width, 560)
                                text: Service.startupStatus
                                color: Theme.secondaryText
                                font.family: Theme.fontFamily
                                font.pointSize: 10
                                wrapMode: Text.WordWrap
                            }
                            Text {
                                text: qsTr("Notification history")
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pointSize: 17
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: qsTr("Active notifications remain visible. Removed items are kept for the selected period.")
                                color: Theme.secondaryText
                                font.family: Theme.fontFamily
                                font.pointSize: 10
                                wrapMode: Text.WordWrap
                                width: Math.min(parent.width, 560)
                            }
                            Row {
                                spacing: Theme.space1
                                NavButton {
                                    label: qsTr("Off")
                                    symbol: "0"
                                    current: Service.notificationRetentionDays === 0
                                    onClicked: Service.setNotificationRetentionDays(0)
                                }
                                NavButton {
                                    label: qsTr("7 days")
                                    symbol: "7"
                                    current: Service.notificationRetentionDays === 7
                                    onClicked: Service.setNotificationRetentionDays(7)
                                }
                                NavButton {
                                    label: qsTr("30 days")
                                    symbol: "30"
                                    current: Service.notificationRetentionDays === 30
                                    onClicked: Service.setNotificationRetentionDays(30)
                                }
                            }
                            Text {
                                text: qsTr("Desktop popups hide notification content by default.")
                                color: Theme.secondaryText
                                font.family: Theme.fontFamily
                                font.pointSize: 11
                            }
                            Text {
                                text: qsTr("Incoming file folder")
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pointSize: 17
                                font.weight: Font.DemiBold
                            }
                            Text {
                                width: Math.min(parent.width, 560)
                                text: Service.transferInbox
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                                color: Theme.secondaryText
                                font.pointSize: 10
                            }
                            Row {
                                spacing: Theme.space1
                                NavButton {
                                    label: qsTr("Choose folder")
                                    symbol: "…"
                                    onClicked: Service.chooseTransferInbox()
                                }
                                NavButton {
                                    label: qsTr("Use default")
                                    symbol: "↺"
                                    onClicked: Service.resetTransferInbox()
                                }
                            }
                            Text {
                                visible: Service.inboxStatus !== ""
                                width: Math.min(parent.width, 560)
                                text: Service.inboxStatus
                                textFormat: Text.PlainText
                                color: Theme.secondaryText
                                wrapMode: Text.WordWrap
                            }
                            Text {
                                text: qsTr("About and licenses")
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pointSize: 17
                                font.weight: Font.DemiBold
                            }
                            Text {
                                width: Math.min(parent.width, 560)
                                text: qsTr("LinkDeck source: Apache-2.0. This application uses dynamically linked Qt 6 under LGPLv3. Package license files are installed in /usr/share/doc/linkdeck.")
                                color: Theme.secondaryText
                                font.family: Theme.fontFamily
                                font.pointSize: 10
                                wrapMode: Text.WordWrap
                            }
                        }
                    }

                    Item { Layout.fillHeight: root.page !== 7 }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: qsTr("LOCAL ONLY  ·  NO ACCOUNT REQUIRED")
                    color: Theme.mutedText
                    font.family: Theme.fontFamily
                    font.pointSize: 8
                    font.letterSpacing: 1
                }
                T.AbstractButton {
                    id: quitButton
                    text: qsTr("Quit LinkDeck")
                    Accessible.name: text
                    onClicked: Service.quitAll()
                    contentItem: Text {
                        text: quitButton.text
                        color: Theme.secondaryText
                        font.family: Theme.fontFamily
                        font.pointSize: 9
                    }
                }
            }
        }
    }

    PairingDialog {
        anchors.fill: parent
        visible: root.pairingOpen
        z: 9
        onClosed: root.pairingOpen = false
    }

    Loader {
        anchors.fill: parent
        active: root.pendingRevokeId !== ""
        z: 10
        sourceComponent: Component {
            Rectangle {
                color: "#b0101c23"
                Accessible.role: Accessible.Dialog
                Accessible.name: qsTr("Unpair device confirmation")

                Rectangle {
                    width: 390
                    height: 188
                    anchors.centerIn: parent
                    radius: Theme.radius
                    color: Theme.surfaceRaised
                    border.color: Theme.outline

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: Theme.space3
                        Text {
                            text: qsTr("Unpair this device?")
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 17
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: qsTr("The device will lose access and must pair again to reconnect.")
                            color: Theme.secondaryText
                            font.family: Theme.fontFamily
                            font.pointSize: 10
                        }
                        Item { Layout.fillHeight: true }
                        RowLayout {
                            Layout.alignment: Qt.AlignRight
                            NavButton {
                                label: qsTr("Cancel")
                                symbol: "×"
                                onClicked: root.pendingRevokeId = ""
                            }
                            NavButton {
                                label: qsTr("Unpair")
                                symbol: "−"
                                current: true
                                onClicked: {
                                    Service.revokeDevice(root.pendingRevokeId)
                                    root.pendingRevokeId = ""
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
