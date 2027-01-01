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
            else if (backend.confirmingSnapshots) backend.cancelSnapshotPlan()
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
                        textFormat: Text.PlainText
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
                    height: Math.max(62, taskRowLayout.implicitHeight + 18)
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
                        id: taskRowLayout
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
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

                            Flow {
                                visible: modelData.id === "snapshots" && modelData.enabled
                                Layout.fillWidth: true
                                Layout.topMargin: 4
                                spacing: 6

                                Text {
                                    text: qsTr("Configs:")
                                    font.pixelSize: 11
                                    color: win.textMuted
                                    height: 22
                                    verticalAlignment: Text.AlignVCenter
                                }

                                Repeater {
                                    model: backend.snapperConfigs

                                    Rectangle {
                                        id: cfgPill
                                        required property var modelData
                                        height: 22
                                        width: cfgPillText.implicitWidth + 14
                                        radius: Math.min(4, theme.radius)
                                        color: modelData.selected ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.20) : "#1d1d22"
                                        border.width: 1
                                        border.color: modelData.selected ? theme.accent : win.borderSubtle

                                        Text {
                                            id: cfgPillText
                                            anchors.centerIn: parent
                                            textFormat: Text.PlainText
                                            text: (cfgPill.modelData.selected ? "✓ " : "") + cfgPill.modelData.name
                                                  + (cfgPill.modelData.subvolume.length > 0 ? " (" + cfgPill.modelData.subvolume + ")" : "")
                                            font.pixelSize: 11
                                            font.bold: cfgPill.modelData.selected
                                            color: cfgPill.modelData.selected ? theme.accent : win.textMuted
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            enabled: !backend.running
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: function(mouse) {
                                                mouse.accepted = true
                                                backend.toggleSnapperConfig(cfgPill.modelData.name)
                                            }
                                        }
                                    }
                                }

                                Text {
                                    visible: backend.snapperConfigs.length === 0
                                    text: qsTr("No Snapper configs found")
                                    font.pixelSize: 11
                                    color: win.statusAmber
                                    height: 22
                                    verticalAlignment: Text.AlignVCenter
                                }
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
                                textFormat: Text.PlainText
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

            // Pre-authorization snapshot cleanup plan review
            Rectangle {
                visible: backend.confirmingSnapshots && !backend.running
                Layout.fillWidth: true
                Layout.preferredHeight: planBox.implicitHeight + 20
                color: "#1b1710"
                border.color: win.statusAmber
                border.width: 1
                radius: theme.radius

                ColumnLayout {
                    id: planBox
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 10
                    spacing: 6

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Snapshot Cleanup Plan — Review Before Authorization")
                        font.pixelSize: 13
                        font.bold: true
                        color: win.statusAmber
                    }

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("Only older automatic (number/timeline) snapshots in the selected configs will be deleted. Manual snapshots (no cleanup algorithm), important=yes, booted snapshot, and the latest automatic snapshot are always preserved.")
                        font.pixelSize: 11
                        color: win.textMuted
                    }

                    Text {
                        visible: backend.snapshotPlanChangedNotice
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("The snapshot list changed before deletion. No snapshots were deleted — please review and confirm the updated plan.")
                        font.pixelSize: 11
                        font.bold: true
                        color: win.statusRed
                    }

                    Text {
                        visible: backend.snapshotPlanAuthCancelled
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("Read-only preview authentication was cancelled. Preview is required before deletion.")
                        font.pixelSize: 11
                        color: win.statusRed
                    }

                    Text {
                        visible: backend.loadingSnapshotPlan
                        Layout.fillWidth: true
                        text: backend.snapshotPlanPrivilegedRun
                              ? qsTr("Loading read-only administrator preview...")
                              : qsTr("Inspecting selected Snapper configurations...")
                        font.pixelSize: 11
                        color: win.textMuted
                    }

                    Text {
                        visible: !backend.loadingSnapshotPlan && backend.selectedSnapperConfigs.length === 0
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("Select at least one Snapper configuration above before continuing.")
                        font.pixelSize: 11
                        color: win.statusRed
                    }

                    Text {
                        visible: !backend.loadingSnapshotPlan && backend.snapshotPlanSnapperMissing
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("Snapper is not installed on this system.")
                        font.pixelSize: 11
                        color: win.statusRed
                    }

                    Repeater {
                        model: backend.snapshotPlanEntries

                        Text {
                            required property var modelData
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                            font.pixelSize: 11
                            color: modelData.mode === "error" ? win.statusRed : win.textPrimary
                            text: {
                                var label = modelData.config + (modelData.subvolume.length > 0 ? " (" + modelData.subvolume + ")" : "")
                                if (modelData.mode === "readable") {
                                    if (modelData.deleteIds.length > 0) {
                                        var ids = []
                                        for (var i = 0; i < modelData.deleteIds.length; i++)
                                            ids.push("#" + modelData.deleteIds[i])
                                        return qsTr("%1: prune %2 (preserve %3)").arg(label).arg(ids.join(", ")).arg(modelData.preserveCount)
                                    }
                                    return qsTr("%1: nothing to prune (%2 preserved)").arg(label).arg(modelData.preserveCount)
                                }
                                if (modelData.mode === "error") {
                                    if (modelData.errorReason === "boot_state_unknown")
                                        return qsTr("%1: cannot verify active/booted snapshot — pruning blocked").arg(label)
                                    if (modelData.errorReason === "unknown_subvol")
                                        return qsTr("%1: cannot verify Snapper subvolume — pruning blocked").arg(label)
                                    return qsTr("%1: failed to inspect snapshots safely — pruning blocked").arg(label)
                                }
                                return qsTr("%1: requires read-only admin preview before deletion can be confirmed").arg(label)
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }

                        Button {
                            text: qsTr("Cancel")
                            font.pixelSize: 12
                            onClicked: backend.cancelSnapshotPlan()
                        }

                        Button {
                            visible: !backend.loadingSnapshotPlan && (backend.snapshotPlanNeedsPrivilege || backend.snapshotPlanAuthCancelled) && backend.selectedSnapperConfigs.length > 0 && !backend.snapshotPlanSnapperMissing
                            text: qsTr("Load Preview (Admin)")
                            highlighted: true
                            font.pixelSize: 12
                            font.bold: true
                            Material.background: theme.accent
                            Material.foreground: theme.accentForeground
                            onClicked: backend.requestPrivilegedSnapshotPlan()
                        }

                        Button {
                            text: qsTr("Confirm & Delete")
                            highlighted: backend.snapshotPlanReady
                            enabled: backend.snapshotPlanReady
                            font.pixelSize: 12
                            font.bold: true
                            Material.background: theme.accent
                            Material.foreground: theme.accentForeground
                            onClicked: backend.confirmSnapshotPlan()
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
                            textFormat: TextEdit.PlainText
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
                    textFormat: Text.PlainText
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
