import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

Item {
    id: row
    required property string name
    required property string subtitle
    property string callType: ""
    property url photoSource: ""
    property string timestamp: ""
    property bool selected: false
    property bool missed: false
    property bool pooled: false
    readonly property bool actionsVisible: !pooled && (hover.hovered
        || selectButton.visualFocus || callButton.visualFocus || messageButton.visualFocus)
    signal selectedByUser()
    signal callRequested()
    signal messageRequested()
    implicitHeight: Theme.peopleRowHeight
    ListView.onPooled: {
        pooled = true
        selectButton.focus = false
        callButton.focus = false
        messageButton.focus = false
    }
    ListView.onReused: pooled = false
    HoverHandler { id: hover; enabled: !row.pooled }
    T.AbstractButton {
        id: selectButton
        anchors.fill: parent
        activeFocusOnTab: true
        Accessible.name: row.name + ", " + row.subtitle
        onClicked: row.selectedByUser()
        background: Rectangle {
            radius: Theme.radius
            color: row.selected ? Theme.selectedRow : "transparent"
            Rectangle {
                anchors.fill: parent
                color: Theme.rowHover
                opacity: row.actionsVisible && !row.selected ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Theme.motionFast } }
            }
            Rectangle {
                anchors.fill: parent
                color: "transparent"
                border.width: selectButton.visualFocus ? 2 : 0
                border.color: Theme.accent
            }
        }
        contentItem: Item {}
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 12
        PersonAvatar {
            name: row.name
            source: row.photoSource
            size: Theme.avatarSize
            Layout.preferredWidth: Theme.avatarSize
            Layout.preferredHeight: Theme.avatarSize
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                Layout.fillWidth: true
                text: row.name
                textFormat: Text.PlainText
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: 14
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                LineIcon {
                    visible: row.callType !== ""
                    Layout.preferredWidth: 14
                    Layout.preferredHeight: 14
                    name: row.callType === "outgoing" ? "outgoing" : "incoming"
                    color: row.missed ? Theme.danger : Theme.secondaryText
                }
                Text {
                    Layout.fillWidth: true
                    text: row.subtitle
                    textFormat: Text.PlainText
                    color: row.missed ? Theme.danger : Theme.secondaryText
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                    elide: Text.ElideRight
                }
            }
        }

        Item {
            Layout.preferredWidth: 88
            Layout.preferredHeight: 44
            Text {
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right
                visible: !row.actionsVisible
                text: row.timestamp
                color: Theme.mutedText
                font.pixelSize: 12
            }
            Row {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                opacity: row.actionsVisible ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Theme.motionFast } }
                IconButton {
                    id: callButton
                    label: qsTr("Call")
                    iconName: "calls"
                    enabled: !row.pooled && row.actionsVisible
                    activeFocusOnTab: !row.pooled
                    onClicked: row.callRequested()
                }
                IconButton {
                    id: messageButton
                    label: qsTr("Message")
                    iconName: "messages"
                    enabled: !row.pooled && row.actionsVisible
                    activeFocusOnTab: !row.pooled
                    onClicked: row.messageRequested()
                }
            }
        }
    }
}
