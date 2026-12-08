import Grabba 1.0
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts

ApplicationWindow {
    id: win

    width: 720
    height: 520
    minimumWidth: 560
    minimumHeight: 420
    visible: true
    title: qsTr("Grabba")
    color: "#0e0e10"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: Math.min(4, theme.radius)

    property bool helpVisible: false

    // Closing the window is quitting, so it asks the same question as Q and
    // keeps the window open until the person decides.
    onClosing: function(close) {
        if (backend.updating) {
            close.accepted = false
            return
        }
        if (backend.busy) {
            close.accepted = false
            quitDialog.open()
        }
    }

    // Clicking anywhere that is not a control leaves the text fields, so the
    // keyboard shortcuts work again. The surface sits beneath the content;
    // controls above it still receive their own clicks.
    MouseArea {
        id: backgroundClick
        objectName: "backgroundClick"
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        onClicked: win.contentItem.forceActiveFocus()
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 24
            spacing: 12

            Label {
                text: qsTr("YouTube link")
                font.bold: true
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                TextField {
                    id: urlField
                    objectName: "urlField"
                    Layout.fillWidth: true
                    property bool userEditing: false
                    enabled: backend.status !== Backend.Downloading
                    onTextEdited: {
                        userEditing = true
                        backend.url = text
                        // Only a complete http(s) prefix is worth resolving;
                        // typing the rest must not lock the field mid-word.
                        if (text.startsWith("http://") || text.startsWith("https://"))
                            resolveTimer.restart()
                        else
                            resolveTimer.stop()
                    }
                    onActiveFocusChanged: {
                        if (!activeFocus) {
                            userEditing = false
                            text = backend.url // show the normalized value
                        }
                    }
                    onAccepted: {
                        resolveTimer.stop()
                        if (backend.status === Backend.Ready)
                            backend.download()
                        else
                            backend.resolve()
                    }
                    Component.onCompleted: forceActiveFocus()
                }

                BusyIndicator {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    visible: backend.status === Backend.Resolving
                    running: visible
                }
            }

            Label {
                text: qsTr("File name")
                font.bold: true
                Layout.topMargin: 6
            }

            TextField {
                id: nameField
                objectName: "nameField"
                Layout.fillWidth: true
                property bool userEditing: false
                enabled: backend.title.length > 0 && backend.status !== Backend.Downloading
                onTextEdited: {
                    userEditing = true
                    backend.fileName = text
                }
                onActiveFocusChanged: {
                    if (!activeFocus) {
                        userEditing = false
                        text = backend.fileName
                    }
                }
                onAccepted: {
                    resolveTimer.stop()
                    backend.download()
                }
            }

            Label {
                text: qsTr("Format")
                font.bold: true
                Layout.topMargin: 6
            }

            ComboBox {
                id: formatPicker
                objectName: "formatPicker"
                Layout.fillWidth: true
                enabled: backend.status !== Backend.Downloading
                model: [
                    { text: qsTr("Audio · WAV"), formatId: "audio-wav" },
                    { text: qsTr("Audio · FLAC"), formatId: "audio-flac" },
                    { text: qsTr("Video · Best"), formatId: "video-best" },
                    { text: qsTr("Video · 2160p"), formatId: "video-2160p" },
                    { text: qsTr("Video · 1440p"), formatId: "video-1440p" },
                    { text: qsTr("Video · 1080p"), formatId: "video-1080p" },
                    { text: qsTr("Video · 720p"), formatId: "video-720p" },
                    { text: qsTr("Video · 480p"), formatId: "video-480p" }
                ]
                textRole: "text"
                valueRole: "formatId"
                Material.roundedScale: Math.min(4, theme.radius)
                function syncToBackend() {
                    currentIndex = indexOfValue(backend.format)
                }
                Component.onCompleted: syncToBackend()
                onActivated: function(index) {
                    backend.format = model[index].formatId
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 2
                spacing: 8

                Label {
                    id: destinationLabel
                    objectName: "destinationLabel"
                    text: qsTr("Saving to %1").arg(backend.destination)
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: "#a0a0a8"
                    font.pixelSize: 13
                }

                Button {
                    id: destinationButton
                    objectName: "destinationButton"
                    text: qsTr("Change…")
                    flat: true
                    enabled: !backend.busy
                    onClicked: destinationDialog.open()
                }
            }

            ProgressBar {
                Layout.fillWidth: true
                Layout.topMargin: 4
                visible: backend.status === Backend.Downloading
                value: backend.progress
                indeterminate: backend.progress === 0
            }

            RowLayout {
                Layout.fillWidth: true
                visible: backend.status === Backend.Downloading
                spacing: 12

                Label {
                    objectName: "statusLabel"
                    text: statusLine()
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: "#c8c8d0"
                    font.pixelSize: 13
                }

                Label {
                    text: qsTr("%1%").arg(Math.round(backend.progress * 100))
                    visible: backend.progress > 0
                    color: "#c8c8d0"
                    font.pixelSize: 13
                }
            }

            Label {
                text: backend.errorMessage
                Layout.fillWidth: true
                visible: backend.status === Backend.Error
                wrapMode: Text.Wrap
                color: "#ffb4ab"
                font.pixelSize: 13
            }

            Label {
                text: qsTr("Saved to %1").arg(backend.outputPath)
                Layout.fillWidth: true
                visible: backend.status === Backend.Done
                wrapMode: Text.Wrap
                color: "#c8c8d0"
                font.pixelSize: 13
            }

            Item {
                Layout.fillHeight: true
                Layout.minimumHeight: 4
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Button {
                    id: downloadButton
                    objectName: "downloadButton"
                    text: qsTr("Download")
                    enabled: backend.canDownload
                    highlighted: true
                    Material.foreground: theme.accentForeground
                    Material.roundedScale: Math.min(4, theme.radius)
                    // This Qt build leaves Material's highlighted buttons
                    // transparent, so paint the accent explicitly.
                    background: Rectangle {
                        implicitWidth: 104
                        implicitHeight: 40
                        radius: Math.min(4, theme.radius)
                        color: downloadButton.enabled ? theme.accent : "#2a2a30"
                    }
                    contentItem: Label {
                        text: downloadButton.text
                        color: downloadButton.enabled ? theme.accentForeground : "#808088"
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    onClicked: backend.download()
                }

                Button {
                    id: cancelButton
                    objectName: "cancelButton"
                    text: qsTr("Cancel")
                    visible: backend.busy
                    onClicked: backend.cancel()
                }

                Button {
                    id: openFolderButton
                    objectName: "openFolderButton"
                    text: qsTr("Open folder")
                    visible: backend.status === Backend.Done
                    onClicked: backend.openDestination()
                }

                Button {
                    id: updateYtdlpButton
                    objectName: "updateYtdlpButton"
                    text: backend.updating ? qsTr("Updating…") : qsTr("Update yt-dlp")
                    flat: true
                    enabled: !backend.busy && !backend.updating
                    onClicked: backend.updateYtdlp()
                }

                Item {
                    Layout.fillWidth: true
                }

                Label {
                    text: qsTr("Space")
                    visible: downloadButton.enabled
                    color: "#808088"
                    font.pixelSize: 12
                }

                Button {
                    id: helpButton
                    objectName: "helpButton"
                    text: qsTr("?")
                    flat: true
                    onClicked: win.helpVisible = true
                }
            }

            Label {
                objectName: "updateMessageLabel"
                text: backend.updateMessage
                visible: text.length > 0
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: "#c8c8d0"
                font.pixelSize: 13
            }
        }
    }

    FolderDialog {
        id: destinationDialog
        objectName: "destinationDialog"
        title: qsTr("Choose where to save samples")
        currentFolder: backend.destinationUrl
        onAccepted: backend.destination = selectedFolder
    }

    Pane {
        id: helpOverlay
        objectName: "helpOverlay"
        anchors.centerIn: parent
        visible: win.helpVisible
        width: Math.min(360, win.width - 48)
        Material.elevation: 6
        background: Rectangle {
            color: "#1e1e22"
            border.color: "#3a3a42"
            radius: Math.min(8, theme.radius)
        }

        contentItem: ColumnLayout {
            spacing: 8

            Label {
                text: qsTr("Keyboard shortcuts")
                font.bold: true
                font.pixelSize: 15
                Layout.bottomMargin: 4
            }

            GridLayout {
                columns: 2
                rowSpacing: 6
                columnSpacing: 16

                Label { text: qsTr("Space"); font.bold: true }
                Label { text: qsTr("Download") }
                Label { text: qsTr("Enter"); font.bold: true }
                Label { text: qsTr("Resolve or download") }
                Label { text: qsTr("Esc"); font.bold: true }
                Label { text: qsTr("Leave a field, close the overlay, or cancel") }
                Label { text: qsTr("Q"); font.bold: true }
                Label { text: qsTr("Quit, asking first during a download") }
                Label { text: qsTr("?"); font.bold: true }
                Label { text: qsTr("Show or hide this help") }
                Label { text: qsTr("F1"); font.bold: true }
                Label { text: qsTr("Show or hide this help") }
                Label { text: qsTr("Ctrl+V"); font.bold: true }
                Label { text: qsTr("Paste a link") }
            }
        }
    }

    Dialog {
        id: quitDialog
        objectName: "quitDialog"
        title: qsTr("Stop the download?")
        modal: true
        standardButtons: Dialog.NoButton
        width: Math.min(380, win.width - 48)

        footer: RowLayout {
            spacing: 8

            Item {
                Layout.fillWidth: true
            }

            Button {
                id: keepDownloadingButton
                objectName: "keepDownloadingButton"
                text: qsTr("Keep downloading")
                flat: true
                onClicked: quitDialog.close()
            }

            Button {
                id: stopAndQuitButton
                objectName: "stopAndQuitButton"
                text: qsTr("Stop")
                highlighted: true
                Material.foreground: theme.accentForeground
                background: Rectangle {
                    implicitWidth: 80
                    implicitHeight: 36
                    radius: Math.min(4, theme.radius)
                    color: theme.accent
                }
                contentItem: Label {
                    text: stopAndQuitButton.text
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                onClicked: {
                    backend.cancel()
                    quitDialog.close()
                    Qt.quit()
                }
            }
        }

        Label {
            text: qsTr("The partial download will be removed.")
            wrapMode: Text.Wrap
        }
    }

    Shortcut {
        sequence: "?"
        context: Qt.ApplicationShortcut
        enabled: !urlField.activeFocus && !nameField.activeFocus
        onActivated: win.helpVisible = !win.helpVisible
    }

    Shortcut {
        sequence: "F1"
        context: Qt.ApplicationShortcut
        onActivated: win.helpVisible = !win.helpVisible
    }

    Timer {
        id: resolveTimer
        interval: 700
        repeat: false
        onTriggered: backend.resolve()
    }

    Connections {
        target: backend
        function onUrlChanged() {
            // Programmatic changes (grabba open <url>, setUrl) must show even
            // while the field has focus; only the person's own typing is kept.
            if (!urlField.userEditing)
                urlField.text = backend.url
        }
        function onFileNameChanged() {
            if (!nameField.userEditing)
                nameField.text = backend.fileName
        }
        function onTitleChanged() {
            // The suggested name arrives just after this signal; select it once
            // the text binding has caught up so typing replaces the whole name.
            Qt.callLater(function() { nameField.selectAll() })
        }
        function onStatusChanged() {
            // An explicit resolve (Enter) must not be repeated by the debounce.
            if (backend.status !== Backend.Empty)
                resolveTimer.stop()
        }
        function onFormatChanged() {
            formatPicker.syncToBackend()
        }
    }

    function statusLine() {
        var parts = []
        if (backend.stage === "video")
            parts.push(qsTr("Downloading video"))
        else if (backend.stage === "audio")
            parts.push(qsTr("Downloading audio"))
        else if (backend.stage === "merging")
            parts.push(qsTr("Merging audio and video"))
        else if (backend.stage === "converting")
            parts.push(backend.downloadFormat === "audio-flac" ? qsTr("Converting to FLAC")
                                                               : qsTr("Converting to WAV"))
        if (backend.speed.length > 0)
            parts.push(qsTr("Speed: %1").arg(backend.speed))
        if (backend.eta.length > 0)
            parts.push(qsTr("ETA: %1").arg(backend.eta))
        return parts.join(qsTr(" · "))
    }

    Shortcut {
        objectName: "spaceShortcut"
        sequence: "Space"
        context: Qt.ApplicationShortcut
        // A focused control owns Space: typing in a field, opening the format
        // picker, or pressing a button such as Change… or help.
        enabled: !urlField.activeFocus && !nameField.activeFocus
                 && !formatPicker.activeFocus && !formatPicker.popup.opened
                 && !destinationButton.activeFocus && !helpButton.activeFocus
                 && !updateYtdlpButton.activeFocus
                 && backend.canDownload
        onActivated: {
            resolveTimer.stop()
            backend.download()
        }
    }

    Shortcut {
        sequence: "Esc"
        context: Qt.ApplicationShortcut
        onActivated: {
            if (win.helpVisible)
                win.helpVisible = false
            else if (quitDialog.opened)
                quitDialog.close()
            else if (formatPicker.popup.opened)
                formatPicker.popup.close()
            else if (backend.status !== Backend.Downloading &&
                     (urlField.activeFocus || nameField.activeFocus)) {
                urlField.focus = false
                nameField.focus = false
                win.contentItem.forceActiveFocus()
            }
            else
                backend.cancel()
        }
    }

    Shortcut {
        sequence: "Q"
        context: Qt.ApplicationShortcut
        onActivated: {
            if (backend.updating)
                return
            if (backend.busy)
                quitDialog.open()
            else
                Qt.quit()
        }
    }

}
