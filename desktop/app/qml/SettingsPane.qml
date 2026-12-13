pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Paired devices, appearance, login startup, notification history and the
// incoming-file folder.
Flickable {
    id: settingsScroll
    property bool confirmingClear: false
    signal notificationsRequested()
    signal diagnosticsRequested()
    signal pairRequested
    signal unpairRequested(string deviceId)
    onVisibleChanged: {
        confirmingClear = false;
        if (visible)
            Service.refreshStartup();
    }
    clip: true
    contentHeight: settingsColumn.implicitHeight
    boundsBehavior: Flickable.StopAtBounds
    Column {
        id: settingsColumn
        width: settingsScroll.width
        spacing: Theme.space2
        ColumnLayout {
            width: settingsColumn.width
            spacing: Theme.space2

            Text {
                text: qsTr("Your phone")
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
            RowLayout {
                NavButton {
                    label: qsTr("Pair a phone")
                    symbol: "+"
                    current: true
                    onClicked: settingsScroll.pairRequested()
                }
                NavButton {
                    objectName: "settingsDiagnostics"
                    label: qsTr("Connection check")
                    symbol: "wifi"
                    onClicked: settingsScroll.diagnosticsRequested()
                }
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(3, Service.deviceCount) * 74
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
                            onClicked: settingsScroll.unpairRequested(deviceDelegate.deviceId)
                        }
                    }
                }
            }
        }
        Text {
            text: qsTr("Appearance")
            color: Theme.text
            font.family: Theme.fontFamily
            font.pointSize: 17
            font.weight: Font.DemiBold
        }
        SettingsToggle {
            width: Math.min(parent.width, 620)
            label: qsTr("Dark appearance")
            description: qsTr("Charcoal surfaces with a soft cyan accent.")
            checked: Theme.dark
            onToggled: Theme.dark = checked
        }
        SettingsToggle {
            width: Math.min(parent.width, 620)
            label: qsTr("Transparency")
            description: qsTr("Let soft color show through the glass panels.")
            checked: Theme.transparencyEnabled
            onToggled: Theme.transparencyEnabled = checked
        }
        SettingsToggle {
            width: Math.min(parent.width, 620)
            label: qsTr("Depth and blur")
            description: qsTr("Add soft shadows and frosted menus.")
            checked: Theme.effectsEnabled
            onToggled: Theme.effectsEnabled = checked
        }
        SettingsToggle {
            width: Math.min(parent.width, 620)
            label: qsTr("Reduce motion")
            description: qsTr("Keep transitions and movement to a minimum.")
            checked: Theme.reducedMotion
            onToggled: Theme.reducedMotion = checked
        }
        Text {
            text: qsTr("Call audio")
            color: Theme.text
            font.family: Theme.fontFamily
            font.pointSize: 17
            font.weight: Font.DemiBold
        }
        SettingsToggle {
            objectName: "reduceOtherSounds"
            width: Math.min(parent.width, 620)
            label: qsTr("Lower other sounds during PC calls")
            description: qsTr("Restore playback when the call ends or moves to your phone.")
            checked: Communication.reduceOtherSounds
            onToggled: Communication.reduceOtherSounds = checked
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
            label: Service.startupEnabled ? qsTr("Turn off login startup") : qsTr("Start at login")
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
        Flow {
            width: parent.width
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
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTr("Desktop alerts show the app icon, title, and notification details.")
            color: Theme.secondaryText
            font.family: Theme.fontFamily
            font.pointSize: 11
        }
        Text {
            visible: settingsScroll.confirmingClear
            width: Math.min(parent.width, 560)
            text: qsTr("Delete all notification history from this PC, including older items? This cannot be undone. Your phone is unaffected.")
            wrapMode: Text.WordWrap
            color: Theme.warning
        }
        Flow {
            width: parent.width
            spacing: Theme.space1
            NavButton {
                label: settingsScroll.confirmingClear ? qsTr("Cancel") : qsTr("Manage notifications")
                symbol: settingsScroll.confirmingClear ? "back" : "notifications"
                onClicked: {
                    if (settingsScroll.confirmingClear)
                        settingsScroll.confirmingClear = false;
                    else
                        settingsScroll.notificationsRequested();
                }
            }
            NavButton {
                visible: !settingsScroll.confirmingClear
                enabled: Service.available
                label: qsTr("Clear history")
                symbol: "close"
                onClicked: settingsScroll.confirmingClear = true
            }
            NavButton {
                visible: settingsScroll.confirmingClear
                enabled: Service.available
                label: qsTr("Delete all history")
                symbol: "close"
                onClicked: {
                    settingsScroll.confirmingClear = false;
                    Service.clearNotifications();
                }
            }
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
        Flow {
            width: parent.width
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
