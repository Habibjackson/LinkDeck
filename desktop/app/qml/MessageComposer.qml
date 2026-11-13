pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

ColumnLayout {
    id: composer
    objectName: "messageComposer"
    property bool showCallError: false
    property var entry: ({})
    readonly property var numbers: entry.numbers && entry.numbers.length ? entry.numbers : entry.number ? [String(entry.number)] : []
    readonly property string number: numbers.length > 1 ? numberPicker.currentText : numbers.length ? String(numbers[0]) : ""
    readonly property string draftKey: Communication.phoneAddress + "|" + number.replace(/[ ().-]/g, "")
    property var drafts: ({})
    property string submittedKey: ""
    property bool restoringDraft: false
    signal closed
    spacing: 8
    function open(entry) {
        composer.showCallError = false;
        composer.entry = entry;
        numberPicker.currentIndex = 0;
        restoreDraft();
        Communication.connectMessages();
        messageInput.forceActiveFocus();
    }
    function restoreDraft() {
        restoringDraft = true;
        messageInput.text = drafts[draftKey] || "";
        restoringDraft = false;
    }
    onDraftKeyChanged: restoreDraft()
    Connections {
        target: Communication
        function onMessageSubmitted() {
            delete composer.drafts[composer.submittedKey];
            if (composer.draftKey === composer.submittedKey)
                composer.restoreDraft();
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 14
        PersonAvatar {
            name: String(composer.entry.name || composer.number)
            source: String(composer.entry.photoUrl || "")
            size: 44
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                Layout.fillWidth: true
                text: String(composer.entry.name || qsTr("New message"))
                textFormat: Text.PlainText
                color: Theme.text
                font.family: Theme.fontFamily
                font.pixelSize: composer.height < 520 ? 18 : 22
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                text: composer.number
                color: Theme.secondaryText
                font.pixelSize: 14
                elide: Text.ElideRight
            }
        }
        IconButton {
            label: qsTr("Back to details")
            iconName: "back"
            onClicked: composer.closed()
        }
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: Theme.divider
    }
    Text {
        visible: composer.showCallError && Communication.callError
        Layout.fillWidth: true
        text: Communication.callStatus
        textFormat: Text.PlainText
        color: Theme.danger
        font.pixelSize: 12
        wrapMode: Text.WordWrap
    }
    C.ComboBox {
        id: numberPicker
        visible: composer.numbers.length > 1
        Layout.fillWidth: true
        Layout.preferredHeight: 44
        model: composer.numbers
        Accessible.name: qsTr("Message recipient number")
        palette.text: Theme.text
        palette.buttonText: Theme.text
        palette.window: Theme.surface
        background: Rectangle {
            color: Theme.surfaceRaised
            radius: Theme.radius
            border.color: Theme.outline
        }
    }
    PhoneConnection {
        messageMode: true
        Layout.fillWidth: true
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("New SMS")
        color: Theme.text
        font.pixelSize: 16
        font.weight: Font.DemiBold
    }
    Text {
        Layout.fillWidth: true
        text: qsTr("Sent through your phone. Your mobile plan's SMS charges apply.")
        color: Theme.mutedText
        font.pixelSize: 12
        wrapMode: Text.WordWrap
    }
    C.ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredHeight: 140
        Layout.minimumHeight: 64
        clip: true
        C.TextArea {
            id: messageInput
            objectName: "messageInput"
            placeholderText: qsTr("Write a message…")
            Accessible.name: qsTr("SMS message")
            textFormat: TextEdit.PlainText
            color: Theme.text
            placeholderTextColor: Theme.mutedText
            selectionColor: Theme.accent
            selectedTextColor: Theme.accentText
            font.family: Theme.fontFamily
            font.pixelSize: 16
            padding: 16
            wrapMode: TextEdit.Wrap
            enabled: !Communication.messageBusy || !Communication.messageReady
            onTextChanged: if (!composer.restoringDraft)
                composer.drafts[composer.draftKey] = text
            background: Rectangle {
                radius: Theme.radius
                color: Theme.surface
                border.color: messageInput.activeFocus ? Theme.accent : Theme.outline
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Text {
            Layout.fillWidth: true
            text: qsTr("%1 / 1600").arg(messageInput.text.length)
            font.pixelSize: 12
            color: messageInput.text.length > 1600 ? Theme.danger : Theme.mutedText
        }
        NavButton {
            Layout.preferredWidth: 132
            label: Communication.messageBusy && Communication.messageReady ? qsTr("Sending…") : qsTr("Send SMS")
            symbol: "→"
            current: true
            enabled: Communication.messageReady && !Communication.messageBusy && /^\+?[0-9]{1,32}$/.test(composer.number.replace(/[ ().-]/g, "")) && messageInput.text.trim().length > 0 && messageInput.text.length <= 1600
            onClicked: {
                composer.submittedKey = composer.draftKey;
                Communication.sendMessage(composer.number, messageInput.text);
            }
        }
    }
}
