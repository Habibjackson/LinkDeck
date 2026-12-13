pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

// Top navigation: Home, Calls, Messages and Photos plus the active-call,
// transfers and settings buttons.
Item {
    id: header
    property int page: 0
    readonly property bool showActiveCall: Communication.calls.length > 0 || !!Communication.pendingCall.number
    readonly property bool iconsOnly: width < 590 && showActiveCall
    signal pageRequested(int target)
    signal searchRequested
    signal activeCallsRequested
    implicitHeight: Theme.headerHeight


    Rectangle {
        anchors.fill: parent
        color: Theme.header
    }
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.divider
        Accessible.ignored: true
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: Theme.space1
            spacing: 4
            Repeater {
                model: [
                    {
                        page: 0,
                        label: qsTr("Home"),
                        symbol: "home"
                    },
                    {
                        page: 5,
                        label: qsTr("Calls"),
                        symbol: "calls"
                    },
                    {
                        page: 8,
                        label: qsTr("Messages"),
                        symbol: "messages"
                    },
                    {
                        page: 3,
                        label: qsTr("Photos"),
                        symbol: "photos"
                    }
                ]
                delegate: T.AbstractButton {
                    id: topTab
                    required property var modelData
                    objectName: "topTab" + modelData.page
                    Layout.preferredWidth: header.iconsOnly ? 76 : (modelData.page === 8 ? 120 : 98) - (header.width < 600 ? 7 : 0)
                    Layout.fillHeight: true
                    readonly property bool tabSelected: header.page === modelData.page || (modelData.page === 5 && header.page === 6)
                    text: modelData.label
                    activeFocusOnTab: true
                    Accessible.name: text
                    Accessible.selected: tabSelected
                    onClicked: header.pageRequested(modelData.page)
                    scale: pressed ? 0.97 : 1
                    Behavior on scale {
                        NumberAnimation {
                            duration: Theme.motionFast
                            easing.type: Easing.OutCubic
                        }
                    }
                    background: Item {
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 8
                            radius: Theme.radius
                            color: topTab.pressed ? Theme.selectedRow : topTab.hovered ? Theme.accentSoft : "transparent"
                            border.width: topTab.visualFocus ? 2 : 0
                            border.color: Theme.accent
                            Behavior on color {
                                ColorAnimation {
                                    duration: Theme.motionFast
                                }
                            }
                        }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 6
                            width: topTab.tabSelected ? 18 : 0
                            height: 3
                            radius: 2
                            color: Theme.accent
                            Behavior on width {
                                NumberAnimation {
                                    duration: Theme.motionNormal
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }
                    }
                    contentItem: Item {
                        Row {
                            anchors.centerIn: parent
                            spacing: header.width < 600 ? 5 : 9
                            LineIcon {
                                width: 20
                                height: 20
                                anchors.verticalCenter: parent.verticalCenter
                                name: topTab.modelData.symbol
                                color: topTab.tabSelected ? Theme.accent : Theme.secondaryText
                            }
                            Text {
                                visible: !header.iconsOnly
                                text: topTab.text
                                color: topTab.tabSelected ? Theme.text : Theme.secondaryText
                                font.family: Theme.fontFamily
                                font.pointSize: 11
                                font.weight: Font.Normal
                            }
                        }
                    }
                }
            }
            Item {
                Layout.fillWidth: true
            }
            IconButton {
                objectName: "openGlobalSearch"
                label: qsTr("Search LinkDeck (Ctrl+K)")
                iconName: "search"
                onClicked: header.searchRequested()
            }
            IconButton {
                visible: header.showActiveCall
                label: qsTr("Active calls")
                iconName: "calls"
                selected: true
                onClicked: header.activeCallsRequested()
            }
            IconButton {
                label: qsTr("Transfers")
                iconName: "transfers"
                selected: header.page === 2
                onClicked: header.pageRequested(2)
            }
            IconButton {
                Layout.rightMargin: Theme.space2
                label: qsTr("Settings")
                iconName: "settings"
                selected: header.page === 7
                onClicked: header.pageRequested(7)
            }
        }
    }
}
