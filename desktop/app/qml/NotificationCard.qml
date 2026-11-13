pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

T.Control {
    id: card
    required property var notice
    property var drafts: ({})
    readonly property string noticeKey: String(notice.deviceId) + "/" + String(notice.sourceKey)
    readonly property var actions: readActions()
    function readActions() {
        try {
            const value = JSON.parse(String(notice.actionsJson || "[]"));
            return Array.isArray(value) ? value : [];
        } catch (error) {
            return [];
        }
    }
    readonly property var phone: Service.deviceInfo.find(function (item) {
        return String(item.id) === String(card.notice.deviceId);
    }) || ({})
    readonly property bool actionsReady: Service.available && !!phone.online && !!phone.phoneState && !!phone.phoneState.actionsSupported && !phone.phoneState.pending
    property string replyId: ""
    function saveDraft() {
        drafts[noticeKey] = {
            actionId: replyId,
            text: replyInput.text
        };
    }
    function restoreDraft() {
        const draft = drafts[noticeKey];
        replyId = draft && actions.some(function (action) {
            return action.id === draft.actionId;
        }) ? draft.actionId : "";
        replyInput.text = replyId !== "" ? String(draft.text || "") : "";
    }
    Component.onCompleted: restoreDraft()
    implicitHeight: Math.max(108, implicitContentHeight + topPadding + bottomPadding)
    padding: 16
    activeFocusOnTab: true
    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("%1: %2").arg(String(notice.app || "")).arg(String(notice.title || ""))
    HoverHandler {
        id: cardHover
    }
    background: Rectangle {
        radius: Theme.radius
        color: Theme.notificationCard
        border.color: card.activeFocus ? Theme.accent : Theme.glassBorder
    }
    IconButton {
        id: dismiss
        objectName: "dismissNotification"
        anchors.top: parent.top
        anchors.right: parent.right
        visible: cardHover.hovered || card.activeFocus || activeFocus
        label: qsTr("Dismiss from LinkDeck")
        iconName: "close"
        enabled: Service.available
        onClicked: Service.dismissNotification(String(card.notice.deviceId), String(card.notice.sourceKey))
        z: 1
    }
    contentItem: ColumnLayout {
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            Layout.rightMargin: 24
            spacing: 8
            AppIcon {
                Layout.preferredWidth: 16
                Layout.preferredHeight: 16
                appName: String(card.notice.app || "")
                source: String(card.notice.iconUrl || "")
            }
            Text {
                Layout.fillWidth: true
                text: String(card.notice.app || "")
                textFormat: Text.PlainText
                color: Theme.text
                font.pixelSize: 12
                elide: Text.ElideRight
            }
            Text {
                text: new Date(String(card.notice.postedAt)).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
                color: Theme.secondaryText
                font.pixelSize: 11
            }
        }
        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: String(card.notice.title || "")
            textFormat: Text.PlainText
            color: Theme.text
            font.pixelSize: 14
            font.weight: Font.DemiBold
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: String(card.notice.body || "")
            textFormat: Text.PlainText
            color: Theme.secondaryText
            font.pixelSize: 14
            wrapMode: Text.WordWrap
            maximumLineCount: 6
            elide: Text.ElideRight
        }
        Flow {
            Layout.fillWidth: true
            visible: card.actions.length > 0
            spacing: 4
            Repeater {
                model: card.actions
                delegate: T.AbstractButton {
                    id: actionButton
                    hoverEnabled: true
                    required property var modelData
                    implicitWidth: Math.min(implicitContentWidth + 16, card.availableWidth)
                    implicitHeight: 44
                    padding: 8
                    text: String(modelData.label)
                    enabled: card.actionsReady
                    activeFocusOnTab: true
                    Accessible.name: text
                    onClicked: {
                        if (modelData.reply) {
                            card.replyId = String(modelData.id);
                            card.saveDraft();
                            replyInput.forceActiveFocus();
                        } else
                            Service.invokeNotificationAction(String(card.notice.deviceId), String(card.notice.sourceKey), String(modelData.id), "");
                    }
                    background: Rectangle {
                        radius: Theme.radius
                        color: actionButton.hovered ? Theme.accentSoft : "transparent"
                        border.color: actionButton.visualFocus ? Theme.accent : "transparent"
                    }
                    contentItem: Text {
                        text: actionButton.text
                        color: actionButton.enabled ? Theme.accent : Theme.mutedText
                        font.pixelSize: 13
                        elide: Text.ElideRight
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: card.replyId !== ""
            T.TextField {
                id: replyInput
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                padding: 10
                maximumLength: 2000
                placeholderText: qsTr("Write a reply")
                Accessible.name: placeholderText
                color: Theme.text
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
                onTextEdited: card.saveDraft()
                Text {
                    anchors.fill: parent
                    anchors.margins: 10
                    visible: !replyInput.text
                    text: replyInput.placeholderText
                    color: Theme.mutedText
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: replyInput.activeFocus ? Theme.accent : Theme.outline
                }
            }
            IconButton {
                label: qsTr("Send reply")
                iconName: "send"
                enabled: card.actionsReady && replyInput.text.trim().length > 0
                onClicked: Service.invokeNotificationAction(String(card.notice.deviceId), String(card.notice.sourceKey), card.replyId, replyInput.text)
            }
            IconButton {
                label: qsTr("Cancel reply")
                iconName: "close"
                onClicked: {
                    card.replyId = "";
                    replyInput.clear();
                    card.saveDraft();
                }
            }
        }
        Text {
            Layout.fillWidth: true
            visible: Service.notificationActionKey === card.noticeKey && text !== ""
            text: Service.notificationActionStatus
            textFormat: Text.PlainText
            color: Theme.secondaryText
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }
    }
    Connections {
        target: Service
        function onNotificationsChanged() {
            if (Service.notificationActionKey === card.noticeKey && Service.notificationActionStatus === "Action completed") {
                card.replyId = "";
                replyInput.clear();
                card.saveDraft();
            }
        }
    }
}
