import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Truss

ApplicationWindow {
    id: win
    width: 1380
    height: 840
    minimumWidth: 900
    minimumHeight: 520
    visible: true
    title: (backend.dirty ? "• " : "") + (backend.projectName || backend.fileName || qsTr("Untitled schedule")) + " — truss"
    color: "#0e0e10"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    property bool helpVisible: false
    property bool inspectorVisible: true
    property bool quitting: false
    // Runs once the schedule is saved, for "save, then quit" and the like.
    property var afterSave: null
    // Single-key shortcuts stand down while a text field has the keyboard.
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.cursorPosition !== undefined
    readonly property bool keys: !typing && !helpVisible && !confirm.visible
    readonly property int selected: backend.selectedUid

    function focusChart() { gantt.forceActiveFocus() }

    // Asks before throwing away unsaved work, then runs the action.
    function guard(action) {
        if (!backend.dirty) {
            action()
            return
        }
        confirm.action = action
        confirm.open()
    }

    function save(then) {
        afterSave = then || null
        if (backend.save()) {
            afterSave = null
            if (then)
                then()
        } else {
            backend.requestSaveAs()
        }
    }

    function quit() {
        guard(function() {
            win.quitting = true
            Qt.quit()
        })
    }

    // A new task lands in the row under the pointer, on the day under it;
    // without the pointer over the chart, below the selection and in the
    // middle of what's visible.
    function newTask(milestone) {
        let row = backend.taskCount
        let date = gantt.centerDate()
        if (gantt.pointerInside && gantt.pointerRow >= 0) {
            row = gantt.pointerRow
            if (gantt.pointerDate !== "")
                date = gantt.pointerDate
        } else if (backend.rowOf(selected) >= 0) {
            row = backend.rowOf(selected) + 1
        }
        const uid = backend.addTask(row, date, milestone)
        gantt.reveal(uid)
        inspectorVisible = true
        inspector.editName()
    }

    function withTask(action) {
        if (selected < 0) {
            backend.showMessage(qsTr("Select a task first."), true)
            return
        }
        action(selected)
    }

    onClosing: (close) => {
        if (backend.dirty && !quitting) {
            close.accepted = false
            quit()
        }
    }

    Connections {
        target: backend
        function onSaved() {
            const then = win.afterSave
            win.afterSave = null
            if (then)
                then()
        }
    }

    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; enabled: !win.typing && !confirm.visible; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Escape"; context: Qt.ApplicationShortcut; enabled: !confirm.visible
        onActivated: {
            if (win.helpVisible)
                win.helpVisible = false
            else if (!win.typing && gantt.activeFocus)
                backend.selectedUid = -1
            else
                win.focusChart()
        }
    }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.quit() }
    Shortcut { sequence: "Space"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: backend.lookahead = !backend.lookahead }
    Shortcut { sequence: "N"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.newTask(false) }
    Shortcut { sequence: "M"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.newTask(true) }
    Shortcut { sequences: ["Return", "Enter"]; context: Qt.ApplicationShortcut; enabled: win.keys && win.selected >= 0
        onActivated: { win.inspectorVisible = true; inspector.editName() } }
    Shortcut { sequence: "Delete"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.deleteTask(uid)) }
    Shortcut { sequence: "Up"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: { backend.selectNext(-1); gantt.reveal(win.selected) } }
    Shortcut { sequence: "Down"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: { backend.selectNext(1); gantt.reveal(win.selected) } }
    Shortcut { sequence: "Alt+Up"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.moveTask(uid, -1)) }
    Shortcut { sequence: "Alt+Down"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.moveTask(uid, 1)) }
    Shortcut { sequence: "Tab"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.indent(uid)) }
    Shortcut { sequences: ["Shift+Tab", "Backtab"]; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.outdent(uid)) }
    Shortcut { sequence: "Shift+Left"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.shiftTask(uid, -1)) }
    Shortcut { sequence: "Shift+Right"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.shiftTask(uid, 1)) }
    Shortcut { sequences: ["+", "="]; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.nudgeDuration(uid, 1)) }
    Shortcut { sequence: "-"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.nudgeDuration(uid, -1)) }
    Shortcut { sequence: "L"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.linkToPrevious(uid)) }
    Shortcut { sequence: "Shift+L"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.removeLinks(uid)) }
    Shortcut { sequence: "S"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.markStarted(uid)) }
    Shortcut { sequence: "C"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.withTask(uid => backend.toggleComplete(uid)) }
    Shortcut { sequence: "B"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: backend.setBaseline() }
    Shortcut { sequence: "["; context: Qt.ApplicationShortcut; enabled: win.keys
        onActivated: { backend.lookahead = true; backend.shiftLookahead(-1) } }
    Shortcut { sequence: "]"; context: Qt.ApplicationShortcut; enabled: win.keys
        onActivated: { backend.lookahead = true; backend.shiftLookahead(1) } }
    Shortcut { sequence: "T"; context: Qt.ApplicationShortcut; enabled: win.keys
        onActivated: backend.lookahead ? backend.lookaheadToStatusWeek() : gantt.scrollToStatusDate() }
    Shortcut { sequence: "I"; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: win.inspectorVisible = !win.inspectorVisible }
    Shortcut { sequences: ["Ctrl+=", "Ctrl++"]; context: Qt.ApplicationShortcut; onActivated: gantt.zoom(1.25) }
    Shortcut { sequence: "Ctrl+-"; context: Qt.ApplicationShortcut; onActivated: gantt.zoom(0.8) }
    Shortcut { sequence: "Ctrl+0"; context: Qt.ApplicationShortcut; onActivated: gantt.fit() }
    Shortcut { sequence: "Ctrl+N"; context: Qt.ApplicationShortcut; enabled: !confirm.visible; onActivated: win.guard(() => backend.newProject()) }
    Shortcut { sequence: "Ctrl+O"; context: Qt.ApplicationShortcut; enabled: !confirm.visible; onActivated: win.guard(() => backend.requestOpen()) }
    Shortcut { sequence: "Ctrl+S"; context: Qt.ApplicationShortcut; enabled: !confirm.visible; onActivated: win.save() }
    Shortcut { sequence: "Ctrl+Shift+S"; context: Qt.ApplicationShortcut; enabled: !confirm.visible
        onActivated: { win.afterSave = null; backend.requestSaveAs() } }
    Shortcut { sequence: "Ctrl+E"; context: Qt.ApplicationShortcut; enabled: !confirm.visible; onActivated: backend.requestExport("xml") }
    Shortcut { sequence: "Ctrl+P"; context: Qt.ApplicationShortcut; enabled: !confirm.visible; onActivated: backend.requestExport("pdf") }
    Shortcut { sequences: [StandardKey.Undo]; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: backend.undo() }
    Shortcut { sequences: [StandardKey.Redo, "Ctrl+Shift+Z"]; context: Qt.ApplicationShortcut; enabled: win.keys; onActivated: backend.redo() }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 54
                color: "#121215"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 10
                    spacing: 14

                    ColumnLayout {
                        spacing: 0
                        Layout.preferredWidth: 280
                        Label {
                            Layout.fillWidth: true
                            text: backend.projectName || qsTr("Untitled schedule")
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            color: "#e8e8ea"
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: (backend.fileName || qsTr("Not saved yet")) + (backend.dirty ? " · " + qsTr("edited") : "")
                            font.pixelSize: 12
                            color: "#8b8b94"
                            elide: Text.ElideRight
                        }
                    }

                    Item { Layout.fillWidth: true }

                    TabBar {
                        id: views
                        Layout.alignment: Qt.AlignVCenter
                        currentIndex: backend.lookahead ? 1 : 0
                        background: null
                        TabButton {
                            text: qsTr("Schedule")
                            width: implicitWidth
                            onClicked: { backend.lookahead = false; win.focusChart() }
                        }
                        TabButton {
                            text: qsTr("3-week look-ahead")
                            width: implicitWidth
                            onClicked: { backend.lookahead = true; win.focusChart() }
                        }
                    }

                    RowLayout {
                        visible: backend.lookahead
                        spacing: 2
                        ToolButton {
                            text: "‹"
                            font.pixelSize: 18
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.shiftLookahead(-1)
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Previous week ( [ )")
                        }
                        Label {
                            text: { translator.language; backend.revision; backend.lookaheadStart; return backend.lookaheadRange() }
                            color: "#e8e8ea"
                            font.pixelSize: 13
                        }
                        ToolButton {
                            text: "›"
                            font.pixelSize: 18
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.shiftLookahead(1)
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Next week ( ] )")
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Label {
                        text: {
                            translator.language
                            backend.revision
                            if (backend.taskCount === 0)
                                return ""
                            return qsTr("%n tasks", "", backend.taskCount) + "  ·  " +
                                   qsTr("Finishes %1").arg(backend.finishText()) + "  ·  " +
                                   qsTr("%n critical", "", backend.criticalCount)
                        }
                        color: "#8b8b94"
                        font.pixelSize: 13
                    }

                    ToolButton {
                        text: "?"
                        font.pixelSize: 15
                        focusPolicy: Qt.NoFocus
                        onClicked: win.helpVisible = true
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Keyboard shortcuts")
                    }
                }

                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: "#24242a"
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                GanttView {
                    id: gantt
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    source: backend
                    accent: theme.accent
                    radius: theme.radius
                    focus: true
                    onEditRequested: { win.inspectorVisible = true; inspector.editName() }

                    Rectangle {
                        anchors.fill: empty
                        anchors.margins: -18
                        visible: empty.visible
                        color: "#0e0e10"
                        border.color: "#24242a"
                        radius: theme.radius
                    }
                    Column {
                        id: empty
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: 23
                        spacing: 8
                        visible: backend.taskCount === 0 || (backend.lookahead && backend.lookaheadCount === 0)
                        width: Math.min(parent.width - 48, 460)

                        Label {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: backend.taskCount === 0 ? qsTr("No tasks yet") : qsTr("Nothing scheduled in these three weeks")
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            color: "#e8e8ea"
                        }
                        Label {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: backend.taskCount === 0
                                  ? qsTr("Press N to add a task where the pointer is, M for a milestone, or Ctrl+O to open a schedule or Microsoft Project XML.")
                                  : qsTr("Press [ and ] to move a week, T for this week, or Space for the whole schedule.")
                            font.pixelSize: 13
                            color: "#8b8b94"
                        }
                    }
                }

                Rectangle {
                    Layout.fillHeight: true
                    Layout.preferredWidth: 1
                    color: "#24242a"
                    visible: inspector.visible
                }

                Inspector {
                    id: inspector
                    Layout.fillHeight: true
                    Layout.preferredWidth: 340
                    visible: win.inspectorVisible
                    onDone: win.focusChart()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 30
                color: "#121215"

                Rectangle {
                    anchors.top: parent.top
                    width: parent.width
                    height: 1
                    color: "#24242a"
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 16

                    Label {
                        Layout.fillWidth: true
                        text: backend.scheduleError !== "" ? backend.scheduleError : backend.message
                        color: backend.scheduleError !== "" || backend.messageIsError ? "#f05d5e" : "#b4b4bc"
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                    Label {
                        text: qsTr("N task · M milestone · L link · drag bars to move · Space look-ahead · ? shortcuts")
                        color: "#6b6b74"
                        font.pixelSize: 12
                        elide: Text.ElideLeft
                        Layout.maximumWidth: parent.width * 0.6
                    }
                }
            }
        }

        HelpOverlay {
            anchors.fill: parent
            visible: win.helpVisible
            onClosed: win.helpVisible = false
        }
    }

    Dialog {
        id: confirm
        property var action: null
        anchors.centerIn: parent
        modal: true
        width: Math.min(460, win.width - 48)
        title: qsTr("Save changes to “%1”?").arg(backend.projectName || backend.fileName || qsTr("Untitled schedule"))
        Material.roundedScale: theme.radius

        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTr("Your changes will be lost if you don't save them.")
            color: "#b4b4bc"
        }

        footer: DialogButtonBox {
            Button {
                text: qsTr("Don't save")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
            }
            Button {
                text: qsTr("Cancel")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                text: qsTr("Save")
                highlighted: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
            onClicked: (button) => {
                const action = confirm.action
                confirm.action = null
                confirm.close()
                if (button.DialogButtonBox.buttonRole === DialogButtonBox.DestructiveRole)
                    action()
                else if (button.DialogButtonBox.buttonRole === DialogButtonBox.AcceptRole)
                    win.save(action)
                win.focusChart()
            }
        }

        Shortcut { sequences: ["Return", "Enter"]; enabled: confirm.visible; context: Qt.ApplicationShortcut
            onActivated: { const action = confirm.action; confirm.action = null; confirm.close(); win.save(action) } }
        Shortcut { sequence: "D"; enabled: confirm.visible; context: Qt.ApplicationShortcut
            onActivated: { const action = confirm.action; confirm.action = null; confirm.close(); action() } }
        onRejected: { action = null; win.focusChart() }
    }
}
