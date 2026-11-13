pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

Item {
    id: peopleView
    property int currentTab: 0
    property bool showTabs: true
    property bool detailMode: false
    property bool loading: false
    property var selectedEntry: null
    readonly property var callHistory: {
        if (!selectedEntry || currentTab !== 1) return []
        return Service.recentPhoneCalls.filter(function(call) {
            return String(call.deviceId) === String(peopleView.selectedEntry.deviceId)
                && String(call.number) === String(peopleView.selectedEntry.number)
        })
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.space2

        RowLayout {
            visible: !peopleView.detailMode
            Layout.fillWidth: true
            spacing: Theme.space1
            NavButton {
                visible: peopleView.showTabs
                Layout.preferredWidth: 150
                label: qsTr("Contacts")
                symbol: "◎"
                current: peopleView.currentTab === 0
                onClicked: peopleView.currentTab = 0
            }
            NavButton {
                visible: peopleView.showTabs
                Layout.preferredWidth: 164
                label: qsTr("Recent calls")
                symbol: "↗"
                current: peopleView.currentTab === 1
                onClicked: peopleView.currentTab = 1
            }
            Item { Layout.fillWidth: true }
            NavButton {
                Layout.preferredWidth: 130
                label: qsTr("Refresh")
                symbol: "↻"
                onClicked: Service.refreshPhonePeople()
            }
        }

        PhoneConnection { visible: peopleView.detailMode; Layout.fillWidth: true }
        Text {
            visible: !peopleView.detailMode
            Layout.fillWidth: true
            text: qsTr("Your phone shares this information only after you grant access in Android. Recent calls show history, without call controls.")
            wrapMode: Text.WordWrap
            color: Theme.secondaryText
            font.family: Theme.fontFamily
        }

        C.TextField {
            id: contactSearch
            visible: !peopleView.detailMode && peopleView.currentTab === 0
            Layout.fillWidth: true
            placeholderText: qsTr("Search names or numbers")
            color: Theme.text
            selectionColor: Theme.accent
            font.family: Theme.fontFamily
            background: Rectangle {
                radius: Theme.radius
                color: Theme.surfaceRaised
                border.color: contactSearch.activeFocus ? Theme.accent : Theme.outline
            }
            onTextChanged: searchDelay.restart()
        }
        Timer {
            id: searchDelay
            interval: 250
            onTriggered: Service.searchPhoneContacts(contactSearch.text)
        }

        Text {
            visible: peopleView.currentTab === 0 && Service.phoneContacts.length === 0
            Layout.fillWidth: true
            text: peopleView.loading ? qsTr("Loading contacts…")
                : qsTr("No contacts are shared yet. Allow Contacts in the Android app.")
            wrapMode: Text.WordWrap
            color: Theme.mutedText
        }
        ListView {
            visible: !peopleView.detailMode && peopleView.currentTab === 0
                && Service.phoneContacts.length > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: Service.phoneContacts
            spacing: Theme.space1
            clip: true
            reuseItems: true
            delegate: Rectangle {
                id: contactRow
                required property var modelData
                width: ListView.view.width
                height: 72
                radius: Theme.radius
                color: Theme.surfaceRaised
                Accessible.name: qsTr("%1, %2")
                    .arg(String(modelData.name))
                    .arg(String(modelData.numbers))

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.space1
                    spacing: 3
                    Text {
                        Layout.fillWidth: true
                        text: String(contactRow.modelData.name)
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Theme.text
                        font.weight: Font.DemiBold
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("%1 · %2")
                            .arg(String(contactRow.modelData.numbers))
                            .arg(String(contactRow.modelData.deviceName))
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Theme.secondaryText
                    }
                }
            }
        }
        NavButton {
            visible: !peopleView.detailMode && peopleView.currentTab === 0
                && Service.phoneContactsHasMore
            label: qsTr("Load more contacts")
            symbol: "↓"
            onClicked: Service.loadMorePhoneContacts()
        }

        Text {
            visible: peopleView.currentTab === 1 && Service.recentPhoneCalls.length === 0
            Layout.fillWidth: true
            text: peopleView.loading ? qsTr("Loading recent calls…")
                : qsTr("No recent calls are shared yet. Allow Recent calls in the Android app.")
            wrapMode: Text.WordWrap
            color: Theme.mutedText
        }
        ListView {
            visible: !peopleView.detailMode && peopleView.currentTab === 1
                && Service.recentPhoneCalls.length > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: Service.recentPhoneCalls
            spacing: Theme.space1
            clip: true
            reuseItems: true
            delegate: Rectangle {
                id: callRow
                required property var modelData
                width: ListView.view.width
                height: 74
                radius: Theme.radius
                color: Theme.surfaceRaised
                Accessible.name: qsTr("%1 call with %2")
                    .arg(String(modelData.type))
                    .arg(String(modelData.name || modelData.number))

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.space1
                    spacing: Theme.space2
                    Text {
                        text: callRow.modelData.type === "missed" ? "!"
                            : callRow.modelData.type === "outgoing" ? "↗" : "↙"
                        color: callRow.modelData.type === "missed"
                            ? Theme.warning : Theme.accent
                        font.pointSize: 16
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Text {
                            Layout.fillWidth: true
                            text: String(callRow.modelData.name || callRow.modelData.number)
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: Theme.text
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("%1 · %2 · %3")
                                .arg(String(callRow.modelData.number))
                                .arg(new Date(Number(callRow.modelData.atMs)).toLocaleString())
                                .arg(String(callRow.modelData.deviceName))
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: Theme.secondaryText
                        }
                    }
                }
            }
        }
        Item {
            visible: peopleView.detailMode && peopleView.selectedEntry !== null
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.fill: parent
                spacing: Theme.space3
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 0
                    spacing: Theme.space2
                    PersonAvatar {
                        name: peopleView.selectedEntry
                            ? String(peopleView.selectedEntry.name
                                || peopleView.selectedEntry.number || "") : ""
                        Layout.preferredWidth: 64
                        Layout.preferredHeight: 64
                        size: 64
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Text {
                            Layout.fillWidth: true
                            text: peopleView.selectedEntry
                                ? String(peopleView.selectedEntry.name
                                    || peopleView.selectedEntry.number || "") : ""
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 23
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: peopleView.selectedEntry
                                ? peopleView.currentTab === 0
                                    ? String(peopleView.selectedEntry.numbers || "")
                                    : String(peopleView.selectedEntry.number || "") : ""
                            textFormat: Text.PlainText
                            color: Theme.secondaryText
                            font.pointSize: 11
                            elide: Text.ElideRight
                        }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.divider
                    Accessible.ignored: true
                }
                ColumnLayout {
                    visible: peopleView.currentTab === 0
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    Text {
                        text: qsTr("Phone numbers")
                        color: Theme.secondaryText
                        font.family: Theme.fontFamily
                        font.pointSize: 10
                    }
                    Repeater {
                        model: peopleView.selectedEntry
                            ? peopleView.selectedEntry.numbers || [] : []
                        delegate: RowLayout {
                            id: contactNumber
                            required property string modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 52
                            spacing: Theme.space2
                            LineIcon { name: "calls"; color: Theme.accent }
                            Text {
                                Layout.fillWidth: true
                                text: contactNumber.modelData
                                textFormat: Text.PlainText
                                color: Theme.text
                                font.family: Theme.fontFamily
                                font.pointSize: 12
                            }
                            IconButton {
                                label: qsTr("Copy number")
                                iconName: "copy"
                                onClicked: Service.copyText(contactNumber.modelData)
                            }
                        }
                    }
                    Text {
                        text: peopleView.selectedEntry
                            ? qsTr("From %1").arg(String(peopleView.selectedEntry.deviceName || "")) : ""
                        textFormat: Text.PlainText
                        color: Theme.mutedText
                        font.pointSize: 9
                    }
                }
                ListView {
                    visible: peopleView.currentTab === 1
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    model: peopleView.callHistory
                    spacing: Theme.space2
                    clip: true
                    reuseItems: true
                    delegate: Item {
                        id: historyRow
                        required property var modelData
                        width: ListView.view.width
                        height: 82
                        readonly property bool outgoing: modelData.type === "outgoing"
                        PersonAvatar {
                            visible: !historyRow.outgoing
                            name: peopleView.selectedEntry
                                ? String(peopleView.selectedEntry.name
                                    || peopleView.selectedEntry.number || "") : ""
                            size: 32
                            width: 32
                            height: 32
                        }
                        Rectangle {
                            width: Math.min(historyRow.width * 0.76, 390)
                            height: 78
                            x: historyRow.outgoing ? historyRow.width - width : 42
                            radius: 7
                            color: historyRow.outgoing
                                ? Theme.selectedRow : Theme.surfaceRaised
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 6
                                RowLayout {
                                    spacing: 8
                                    LineIcon {
                                        Layout.preferredWidth: 17
                                        Layout.preferredHeight: 17
                                        name: historyRow.outgoing ? "outgoing" : "incoming"
                                        color: historyRow.modelData.type === "missed"
                                            ? Theme.danger : Theme.secondaryText
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: Theme.callLabel(String(historyRow.modelData.type))
                                        color: historyRow.modelData.type === "missed"
                                            ? Theme.danger : Theme.text
                                        font.family: Theme.fontFamily
                                        font.pointSize: 11
                                        font.weight: Font.DemiBold
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: new Date(Number(historyRow.modelData.atMs))
                                        .toLocaleString(Qt.locale(), "d MMM · h:mm AP")
                                    color: Theme.secondaryText
                                    font.family: Theme.fontFamily
                                    font.pointSize: 10
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }
                Item { Layout.fillHeight: peopleView.currentTab === 0 }
            }
        }
        Item {
            Layout.fillHeight: peopleView.detailMode
                && peopleView.selectedEntry === null
        }
    }
}
