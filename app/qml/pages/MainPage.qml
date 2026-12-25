import QtQuick 2.0
import Sailfish.Silica 1.0

Page {
    id: page
    property var log

    SilicaListView {
        id: list
        anchors.fill: parent
        model: page.log

        PullDownMenu {
            MenuItem {
                text: qsTr("Settings")
                onClicked: pageStack.push(Qt.resolvedUrl("SettingsPage.qml"))
            }
            MenuItem {
                text: qsTr("Maps")
                onClicked: pageStack.push(Qt.resolvedUrl("MapsPage.qml"))
            }
            MenuItem {
                text: qsTr("Copy log")
                onClicked: {
                    var lines = []
                    for (var i = page.log.count - 1; i >= 0; --i)
                        lines.push(page.log.get(i).line)
                    Clipboard.text = lines.join("\n")
                }
            }
            MenuItem {
                text: qsTr("Connect to test head unit")
                onClicked: pageStack.push(Qt.resolvedUrl("DirectConnectDialog.qml"))
            }
            MenuItem {
                visible: coachman.wirelessAvailable || coachman.busy || coachman.streaming
                text: coachman.busy || coachman.streaming ? qsTr("Stop") : qsTr("Connect to car")
                onClicked: {
                    if (coachman.busy || coachman.streaming)
                        coachman.stop()
                    else
                        pageStack.push(Qt.resolvedUrl("CarPickerPage.qml"))
                }
            }
        }

        header: Column {
            width: list.width
            spacing: Theme.paddingMedium

            PageHeader { title: "Coachman" }

            Row {
                x: Theme.horizontalPageMargin
                spacing: Theme.paddingMedium
                BusyIndicator {
                    size: BusyIndicatorSize.Small
                    running: coachman.busy
                    visible: running
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: coachman.status
                    color: Theme.highlightColor
                    font.pixelSize: Theme.fontSizeLarge
                    wrapMode: Text.Wrap
                    width: page.width - 2 * Theme.horizontalPageMargin - (coachman.busy ? Theme.itemSizeSmall : 0)
                }
            }

            TextSwitch {
                text: qsTr("Wired (USB)")
                description: coachman.wiredEnabled
                             ? (coachman.wiredDetail.length ? coachman.wiredDetail : qsTr("Starting…"))
                             : qsTr("Plug into the car's USB port. Turn this off to use USB with a computer again.")
                checked: coachman.wiredEnabled
                automaticCheck: false
                busy: coachman.wiredEnabled && coachman.wiredState === "off"
                onClicked: coachman.wiredEnabled = !coachman.wiredEnabled
            }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: coachman.wiredState === "stopped" || coachman.busy || coachman.streaming
                text: coachman.wiredState === "stopped" ? qsTr("Connect again") : qsTr("Stop")
                onClicked: coachman.wiredState === "stopped" ? coachman.resumeWired() : coachman.stop()
            }

            DetailItem {
                label: qsTr("Head unit")
                value: coachman.headUnit
                visible: coachman.headUnit.length > 0
            }
            DetailItem {
                label: qsTr("Last touch on car screen")
                value: coachman.lastTouch
                visible: coachman.lastTouch.length > 0
            }

            // Shown when the phone could not join the car's Wi-Fi by itself.
            Column {
                width: parent.width
                visible: coachman.wifiSsid.length > 0 && !coachman.busy && !coachman.streaming
                spacing: Theme.paddingSmall
                SectionHeader { text: qsTr("Car Wi-Fi") }
                DetailItem { label: qsTr("Network"); value: coachman.wifiSsid }
                DetailItem { label: qsTr("Key"); value: coachman.wifiKey }
                Button {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("I've joined it — Continue")
                    onClicked: coachman.continueAfterManualWifi()
                }
            }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: coachman.wirelessAvailable && !coachman.busy && !coachman.streaming
                text: qsTr("Connect to car")
                onClicked: pageStack.push(Qt.resolvedUrl("CarPickerPage.qml"))
            }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Maps")
                onClicked: pageStack.push(Qt.resolvedUrl("MapsPage.qml"))
            }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Try the car screen here")
                onClicked: pageStack.push(Qt.resolvedUrl("PreviewPage.qml"))
            }

            SectionHeader { text: qsTr("Log") }

            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Save log")
                onClicked: {
                    var name = coachman.saveLog()
                    savedLabel.text = name.length ? qsTr("Saved in Documents as %1").arg(name) : qsTr("Could not save the log")
                }
            }
            Label {
                id: savedLabel
                x: Theme.horizontalPageMargin
                width: list.width - 2 * Theme.horizontalPageMargin
                visible: text.length > 0
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryHighlightColor
            }
        }

        delegate: Label {
            x: Theme.horizontalPageMargin
            width: list.width - 2 * Theme.horizontalPageMargin
            text: model.line
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeExtraSmall
            color: Theme.secondaryColor
        }

        VerticalScrollDecorator {}
    }
}
