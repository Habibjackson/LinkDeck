pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Item {
    id: gallery
    property string previewUrl: ""
    property string previewName: ""

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.space2

        Text {
            text: qsTr("Imported photos and videos")
            color: Theme.text
            font.family: Theme.fontFamily
            font.pointSize: 17
            font.weight: Font.DemiBold
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("Select media in the Android app, then approve each transfer here. Imports are saved under Pictures/LinkDeck by capture date when available.")
            color: Theme.secondaryText
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }
        Text {
            visible: Service.photos.length === 0
            Layout.fillWidth: true
            text: qsTr("No media imported yet. Open LinkDeck on your phone and choose photos or videos to import.")
            color: Theme.mutedText
            wrapMode: Text.WordWrap
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: Service.photos.length > 0
            model: Service.photos
            spacing: Theme.space1
            clip: true
            reuseItems: true
            delegate: Rectangle {
                id: mediaDelegate
                required property var modelData
                width: ListView.view.width
                height: 104
                radius: Theme.radius
                color: Theme.surfaceRaised
                Accessible.name: String(modelData.fileName) + ", "
                    + String(modelData.deviceName)

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.space1
                    spacing: Theme.space2
                    Rectangle {
                        Layout.preferredWidth: 118
                        Layout.preferredHeight: 86
                        radius: 8
                        color: Theme.surface
                        clip: true
                        Image {
                            anchors.fill: parent
                            visible: Boolean(mediaDelegate.modelData.isImage)
                            source: visible ? String(mediaDelegate.modelData.previewUrl) : ""
                            sourceSize.width: 160
                            sourceSize.height: 120
                            asynchronous: true
                            fillMode: Image.PreserveAspectCrop
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: !mediaDelegate.modelData.isImage
                            text: mediaDelegate.modelData.isVideo ? qsTr("VIDEO")
                                : qsTr("FILE")
                            color: Theme.accent
                            font.pointSize: 9
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: String(mediaDelegate.modelData.fileName)
                            textFormat: Text.PlainText
                            color: Theme.text
                            elide: Text.ElideRight
                            font.pointSize: 11
                            font.weight: Font.DemiBold
                        }
                        Text {
                            text: String(mediaDelegate.modelData.deviceName)
                            textFormat: Text.PlainText
                            color: Theme.secondaryText
                            font.pointSize: 9
                        }
                        Text {
                            text: qsTr("Imported %1").arg(
                                String(mediaDelegate.modelData.importedAt))
                            color: Theme.mutedText
                            font.pointSize: 8
                        }
                    }
                    NavButton {
                        visible: Boolean(mediaDelegate.modelData.isImage)
                        label: qsTr("Preview")
                        symbol: "↗"
                        onClicked: {
                            gallery.previewUrl = String(mediaDelegate.modelData.previewUrl)
                            gallery.previewName = String(mediaDelegate.modelData.fileName)
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: gallery.previewUrl !== ""
        z: 5
        color: Theme.canvas
        border.color: Theme.outline
        radius: Theme.radius
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Photo preview")

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.space2
            spacing: Theme.space2
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: gallery.previewName
                    textFormat: Text.PlainText
                    color: Theme.text
                    elide: Text.ElideRight
                    font.pointSize: 12
                }
                NavButton {
                    label: qsTr("Close")
                    symbol: "×"
                    onClicked: gallery.previewUrl = ""
                }
            }
            Image {
                Layout.fillWidth: true
                Layout.fillHeight: true
                source: gallery.previewUrl
                sourceSize.width: 1600
                sourceSize.height: 1200
                asynchronous: true
                cache: false
                fillMode: Image.PreserveAspectFit
            }
        }
    }
}
