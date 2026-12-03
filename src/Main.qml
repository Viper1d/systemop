import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 920
    height: 680
    minimumWidth: 680
    minimumHeight: 500
    visible: true
    title: "SystemOP"
    color: "#0e0e10"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    property bool helpVisible: false
    property bool logVisible: false
    property bool quitConfirmVisible: false

    readonly property color bgSurface: "#161618"
    readonly property color bgElevated: "#1d1d21"
    readonly property color borderSubtle: "#28282d"
    readonly property color textPrimary: "#f5f5f7"
    readonly property color textMuted: "#8e8e93"
    readonly property color statusGreen: "#32d74b"
    readonly property color statusAmber: "#ffd60a"
    readonly property color statusRed: "#ff453a"

    function requestQuit() {
        if (backend.running)
            quitConfirmVisible = true
        else
            Qt.quit()
    }

    onClosing: function(close) {
        if (backend.running && !quitConfirmVisible) {
            close.accepted = false
            quitConfirmVisible = true
        }
    }

    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; onActivated: win.requestQuit() }
    Shortcut {
        sequence: "Space"
        context: Qt.ApplicationShortcut
        onActivated: {
            if (win.helpVisible || win.quitConfirmVisible)
                return
            if (backend.running)
                backend.cancelMaintenance()
            else
                backend.startMaintenance()
        }
    }
    Shortcut { sequence: "R"; context: Qt.ApplicationShortcut; onActivated: if (!backend.running) backend.refreshStats() }
    Shortcut { sequence: "A"; context: Qt.ApplicationShortcut; onActivated: if (!backend.running) backend.toggleAllTasks() }
    Shortcut { sequence: "L"; context: Qt.ApplicationShortcut; onActivated: win.logVisible = !win.logVisible }
    Shortcut { sequence: "1"; context: Qt.ApplicationShortcut; onActivated: backend.toggleTask(0) }
    Shortcut { sequence: "2"; context: Qt.ApplicationShortcut; onActivated: backend.toggleTask(1) }
    Shortcut { sequence: "3"; context: Qt.ApplicationShortcut; onActivated: backend.toggleTask(2) }
    Shortcut { sequence: "4"; context: Qt.ApplicationShortcut; onActivated: backend.toggleTask(3) }
    Shortcut { sequence: "5"; context: Qt.ApplicationShortcut; onActivated: backend.toggleTask(4) }
    Shortcut { sequence: "6"; context: Qt.ApplicationShortcut; onActivated: backend.toggleTask(5) }
    Shortcut {
        sequence: "Escape"
        context: Qt.ApplicationShortcut
        onActivated: {
            if (win.quitConfirmVisible) win.quitConfirmVisible = false
            else if (win.helpVisible) win.helpVisible = false
            else if (win.logVisible) win.logVisible = false
        }
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 22
            spacing: 16

            // Header bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    implicitWidth: 34
                    implicitHeight: 34
                    radius: Math.min(8, theme.radius)
                    color: theme.accent

                    Text {
                        anchors.centerIn: parent
                        text: "✓"
                        font.pixelSize: 18
                        font.bold: true
                        color: theme.accentForeground
                    }
                }

                ColumnLayout {
                    spacing: 1
                    Text {
                        text: "SystemOP"
                        font.pixelSize: 18
                        font.bold: true
                        color: win.textPrimary
                    }
                    Text {
                        text: qsTr("Omarchy %1 · Kernel %2").arg(backend.omarchyVersion).arg(backend.kernelVersion)
                        font.pixelSize: 12
                        color: win.textMuted
                    }
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    visible: backend.freedSpaceText.length > 0
                    color: Qt.rgba(0.20, 0.84, 0.29, 0.16)
                    border.color: Qt.rgba(0.20, 0.84, 0.29, 0.45)
                    border.width: 1
                    radius: Math.min(4, theme.radius)
                    implicitWidth: freedLabel.implicitWidth + 16
                    implicitHeight: 28

                    Text {
                        id: freedLabel
                        anchors.centerIn: parent
                        text: backend.freedSpaceText
                        font.pixelSize: 12
                        font.bold: true
                        color: win.statusGreen
                    }
                }

                Button {
                    text: backend.scanning ? qsTr("Scanning...") : qsTr("Refresh")
                    enabled: !backend.running && !backend.scanning
                    flat: true
                    font.pixelSize: 13
                    onClicked: backend.refreshStats()
                }

                Button {
                    text: win.logVisible ? qsTr("Hide Log") : qsTr("Log")
                    flat: true
                    highlighted: win.logVisible
                    font.pixelSize: 13
                    onClicked: win.logVisible = !win.logVisible
                }

                Button {
                    text: "?"
                    flat: true
                    implicitWidth: 36
                    font.pixelSize: 14
                    font.bold: true
                    onClicked: win.helpVisible = !win.helpVisible
                }
            }

            // Telemetry cards
            GridLayout {
                Layout.fillWidth: true
                columns: 4
                columnSpacing: 12
                rowSpacing: 12

                // Disk card
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 82
                    color: win.bgSurface
                    border.color: win.borderSubtle
                    border.width: 1
                    radius: theme.radius

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: qsTr("DISK")
                                font.pixelSize: 10
                                font.bold: true
                                font.letterSpacing: 0.8
                                color: win.textMuted
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: backend.diskPercent + "%"
                                font.pixelSize: 11
                                font.bold: true
                                color: backend.diskPercent > 85 ? win.statusRed : theme.accent
                            }
                        }

                        Text {
                            text: backend.diskUsed + " / " + backend.diskTotal
                            font.pixelSize: 15
                            font.bold: true
                            color: win.textPrimary
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 4
                            radius: Math.min(2, theme.radius)
                            color: win.borderSubtle

                            Rectangle {
                                width: parent.width * Math.min(1, backend.diskPercent / 100.0)
                                height: parent.height
                                radius: parent.radius
                                color: backend.diskPercent > 85 ? win.statusRed : theme.accent
                            }
                        }
                    }
                }

                // Updates card
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 82
                    color: win.bgSurface
                    border.color: win.borderSubtle
                    border.width: 1
                    radius: theme.radius

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 4

                        Text {
                            text: qsTr("UPDATES")
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 0.8
                            color: win.textMuted
                        }

                        Text {
                            text: backend.pendingUpdates === 0
                                  ? qsTr("Up to date")
                                  : qsTr("%n pending", "", backend.pendingUpdates)
                            font.pixelSize: 15
                            font.bold: true
                            color: backend.pendingUpdates === 0 ? win.statusGreen : theme.accent
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            text: qsTr("Official + AUR")
                            font.pixelSize: 11
                            color: win.textMuted
                        }
                    }
                }

                // Cache card
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 82
                    color: win.bgSurface
                    border.color: win.borderSubtle
                    border.width: 1
                    radius: theme.radius

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 4

                        Text {
                            text: qsTr("CACHES")
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 0.8
                            color: win.textMuted
                        }

                        Text {
                            text: backend.cacheSizeText
                            font.pixelSize: 15
                            font.bold: true
                            color: win.textPrimary
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            text: qsTr("/boot: %1").arg(backend.bootSummary)
                            font.pixelSize: 11
                            color: win.textMuted
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }

                // Health card
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 82
                    color: win.bgSurface
                    border.color: win.borderSubtle
                    border.width: 1
                    radius: theme.radius

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 4

                        Text {
                            text: qsTr("HEALTH")
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 0.8
                            color: win.textMuted
                        }

                        Text {
                            text: backend.failedUnits === 0
                                  ? qsTr("Optimal")
                                  : qsTr("%n failed", "", backend.failedUnits)
                            font.pixelSize: 15
                            font.bold: true
                            color: backend.failedUnits === 0 ? win.statusGreen : win.statusRed
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            text: qsTr("%n orphans", "", backend.orphanCount)
                            font.pixelSize: 11
                            color: win.textMuted
                        }
                    }
                }
            }

            // Task list header
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    text: qsTr("MAINTENANCE TASKS")
                    font.pixelSize: 11
                    font.bold: true
                    font.letterSpacing: 0.9
                    color: win.textMuted
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: qsTr("Toggle all (A)")
                    font.pixelSize: 12
                    color: backend.running ? win.textMuted : theme.accent

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: backend.running ? Qt.ArrowCursor : Qt.PointingHandCursor
                        enabled: !backend.running
                        onClicked: backend.toggleAllTasks()
                    }
                }
            }

            // Maintenance checklist
            ListView {
                id: taskList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 8
                model: backend.tasks

                delegate: Rectangle {
                    id: rowRect
                    width: taskList.width
                    height: 62
                    color: rowArea.containsMouse && !backend.running ? win.bgElevated : win.bgSurface
                    border.color: modelData.status === "running"
                                  ? theme.accent
                                  : (modelData.status === "error" ? win.statusRed : win.borderSubtle)
                    border.width: 1
                    radius: theme.radius
                    opacity: modelData.enabled ? 1.0 : 0.55

                    MouseArea {
                        id: rowArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: backend.running ? Qt.ArrowCursor : Qt.PointingHandCursor
                        enabled: !backend.running
                        onClicked: backend.toggleTask(modelData.index)
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 12

                        // Key hint + checkbox
                        Rectangle {
                            implicitWidth: 22
                            implicitHeight: 22
                            radius: Math.min(4, theme.radius)
                            color: modelData.enabled ? theme.accent : "transparent"
                            border.color: modelData.enabled ? theme.accent : win.textMuted
                            border.width: 1.5

                            Text {
                                anchors.centerIn: parent
                                text: modelData.enabled ? "✓" : (modelData.index + 1)
                                font.pixelSize: 12
                                font.bold: true
                                color: modelData.enabled ? theme.accentForeground : win.textMuted
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            RowLayout {
                                spacing: 8
                                Text {
                                    text: modelData.title
                                    font.pixelSize: 14
                                    font.bold: true
                                    color: win.textPrimary
                                }

                                Rectangle {
                                    visible: modelData.requiresRoot
                                    color: "#232328"
                                    radius: Math.min(3, theme.radius)
                                    implicitWidth: rootTag.implicitWidth + 10
                                    implicitHeight: 18

                                    Text {
                                        id: rootTag
                                        anchors.centerIn: parent
                                        text: qsTr("ADMIN")
                                        font.pixelSize: 9
                                        font.bold: true
                                        font.letterSpacing: 0.6
                                        color: win.textMuted
                                    }
                                }
                            }

                            Text {
                                text: modelData.description
                                font.pixelSize: 12
                                color: win.textMuted
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        // Status pill / detail
                        RowLayout {
                            spacing: 8

                            BusyIndicator {
                                visible: modelData.status === "running"
                                running: visible
                                implicitWidth: 18
                                implicitHeight: 18
                            }

                            Text {
                                visible: modelData.detail.length > 0
                                text: modelData.detail
                                font.pixelSize: 12
                                font.bold: modelData.status !== "idle"
                                color: modelData.status === "done" ? win.statusGreen
                                     : modelData.status === "warning" ? win.statusAmber
                                     : modelData.status === "error" ? win.statusRed
                                     : theme.accent
                            }
                        }
                    }
                }
            }

            // Live log drawer
            Rectangle {
                visible: win.logVisible
                Layout.fillWidth: true
                Layout.preferredHeight: 150
                color: "#0a0a0c"
                border.color: win.borderSubtle
                border.width: 1
                radius: theme.radius

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: qsTr("LIVE OUTPUT")
                            font.pixelSize: 10
                            font.bold: true
                            font.letterSpacing: 0.8
                            color: win.textMuted
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: qsTr("Clear")
                            font.pixelSize: 11
                            color: theme.accent
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.clearLog()
                            }
                        }
                    }

                    Flickable {
                        id: logFlick
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentWidth: width
                        contentHeight: logArea.implicitHeight

                        TextEdit {
                            id: logArea
                            width: logFlick.width
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.WrapAnywhere
                            font.family: "monospace"
                            font.pixelSize: 11
                            color: "#c8c8ce"
                            text: backend.logText.length > 0 ? backend.logText : qsTr("No output yet.")
                            onTextChanged: logFlick.contentY = Math.max(0, contentHeight - logFlick.height)
                        }
                    }
                }
            }

            // Progress bar
            ProgressBar {
                Layout.fillWidth: true
                visible: backend.running || backend.progress > 0
                value: backend.progress
            }

            // Footer action bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    Layout.fillWidth: true
                    text: backend.statusMessage.length > 0
                          ? backend.statusMessage
                          : qsTr("Press Space to run selected tasks · ? for shortcuts")
                    font.pixelSize: 13
                    color: win.textMuted
                    elide: Text.ElideRight
                }

                Button {
                    id: primaryBtn
                    text: backend.running ? qsTr("Cancel (Space)") : qsTr("Run Maintenance (Space)")
                    enabled: backend.running || backend.hasSelectedTasks
                    highlighted: !backend.running
                    font.pixelSize: 14
                    font.bold: true
                    leftPadding: 20
                    rightPadding: 20
                    Material.background: backend.running ? win.statusRed : theme.accent
                    Material.foreground: backend.running ? "white" : theme.accentForeground
                    onClicked: {
                        if (backend.running)
                            backend.cancelMaintenance()
                        else
                            backend.startMaintenance()
                    }
                }
            }
        }

        // Keyboard shortcuts overlay (?)
        Rectangle {
            visible: win.helpVisible
            anchors.fill: parent
            color: Qt.rgba(0, 0, 0, 0.72)

            MouseArea {
                anchors.fill: parent
                onClicked: win.helpVisible = false
            }

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(440, parent.width - 48)
                implicitHeight: helpCol.implicitHeight + 36
                color: win.bgSurface
                border.color: win.borderSubtle
                border.width: 1
                radius: theme.radius

                MouseArea { anchors.fill: parent }

                ColumnLayout {
                    id: helpCol
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 10

                    Text {
                        text: qsTr("Keyboard Shortcuts")
                        font.pixelSize: 16
                        font.bold: true
                        color: win.textPrimary
                    }

                    Repeater {
                        model: [
                            { key: "Space", desc: qsTr("Run or cancel maintenance") },
                            { key: "R", desc: qsTr("Refresh system diagnostics") },
                            { key: "A", desc: qsTr("Toggle all tasks") },
                            { key: "1–6", desc: qsTr("Toggle individual task") },
                            { key: "L", desc: qsTr("Show or hide live output log") },
                            { key: "?", desc: qsTr("Show or hide shortcuts") },
                            { key: "Esc", desc: qsTr("Close overlay or log") },
                            { key: "Q", desc: qsTr("Quit SystemOP") }
                        ]

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Rectangle {
                                implicitWidth: 64
                                implicitHeight: 24
                                radius: Math.min(4, theme.radius)
                                color: win.bgElevated
                                border.color: win.borderSubtle
                                border.width: 1

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData.key
                                    font.family: "monospace"
                                    font.pixelSize: 12
                                    font.bold: true
                                    color: theme.accent
                                }
                            }

                            Text {
                                text: modelData.desc
                                font.pixelSize: 13
                                color: win.textPrimary
                                Layout.fillWidth: true
                            }
                        }
                    }
                }
            }
        }

        // Quit confirmation overlay while maintenance is running
        Rectangle {
            visible: win.quitConfirmVisible
            anchors.fill: parent
            color: Qt.rgba(0, 0, 0, 0.72)

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(400, parent.width - 48)
                implicitHeight: quitCol.implicitHeight + 36
                color: win.bgSurface
                border.color: win.borderSubtle
                border.width: 1
                radius: theme.radius

                ColumnLayout {
                    id: quitCol
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 12

                    Text {
                        text: qsTr("Maintenance in progress")
                        font.pixelSize: 16
                        font.bold: true
                        color: win.textPrimary
                    }

                    Text {
                        text: qsTr("A maintenance task is still running. Stop it and quit SystemOP?")
                        font.pixelSize: 13
                        color: win.textMuted
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }
                        Button {
                            text: qsTr("Keep Running")
                            flat: true
                            onClicked: win.quitConfirmVisible = false
                        }
                        Button {
                            text: qsTr("Stop & Quit")
                            Material.background: win.statusRed
                            Material.foreground: "white"
                            onClicked: {
                                backend.cancelMaintenance()
                                Qt.quit()
                            }
                        }
                    }
                }
            }
        }
    }
}
