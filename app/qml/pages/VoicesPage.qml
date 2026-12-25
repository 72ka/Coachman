import QtQuick 2.0
import Sailfish.Silica 1.0

// Download the neural voices here instead of shipping them with the app.
Page {
    id: page
    allowedOrientations: Orientation.All
    Component.onCompleted: voiceStore.refresh()

    SilicaListView {
        anchors.fill: parent
        model: voiceStore.voices

        PullDownMenu {
            MenuItem { text: qsTr("Refresh"); onClicked: voiceStore.refresh() }
        }

        header: Column {
            width: page.width
            spacing: Theme.paddingSmall
            PageHeader { title: qsTr("Voices") }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryColor
                text: qsTr("Download the neural voice for your language; it is not shipped with the app. English always works without a download.")
            }
            Label {
                visible: voiceStore.status !== ""
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.highlightColor
                text: voiceStore.status
            }
        }

        delegate: ListItem {
            id: item
            contentHeight: Theme.itemSizeMedium

            Column {
                anchors.verticalCenter: parent.verticalCenter
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * Theme.horizontalPageMargin
                Label {
                    text: modelData.name + (modelData.installed ? "  ✓" : "")
                    color: item.highlighted ? Theme.highlightColor : Theme.primaryColor
                }
                Label {
                    width: parent.width
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: Theme.secondaryColor
                    text: modelData.downloading ? qsTr("Downloading… %1%").arg(Math.round(modelData.progress * 100))
                        : modelData.installed ? qsTr("Installed")
                        : modelData.size
                }
                ProgressBar {
                    visible: modelData.downloading
                    width: parent.width
                    value: modelData.progress
                }
            }

            menu: ContextMenu {
                MenuItem {
                    visible: !modelData.installed && !modelData.downloading
                    text: qsTr("Download")
                    onClicked: voiceStore.download(modelData.lang)
                }
                MenuItem {
                    visible: modelData.downloading
                    text: qsTr("Cancel")
                    onClicked: voiceStore.cancel()
                }
                MenuItem {
                    visible: modelData.installed
                    text: qsTr("Remove")
                    onClicked: voiceStore.remove(modelData.lang)
                }
            }

            onClicked: if (!modelData.installed && !modelData.downloading) voiceStore.download(modelData.lang)
        }

        ViewPlaceholder {
            enabled: voiceStore.voices.length === 0 && !voiceStore.busy
            text: qsTr("No voices")
            hintText: voiceStore.status
        }
        VerticalScrollDecorator {}
    }
}
