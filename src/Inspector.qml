import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The selected task's details, or the project's when nothing is selected.
// Every field commits on Enter or when it loses focus; Enter and Escape hand
// the keyboard back to the chart.
Rectangle {
    id: inspector
    color: "#121215"
    Material.roundedScale: theme.radius

    signal done()

    readonly property int uid: backend.selectedUid
    readonly property var t: { backend.revision; translator.language; return backend.task(uid) }
    readonly property bool hasTask: t.uid !== undefined
    readonly property bool leaf: hasTask && !t.summary

    function editName() {
        if (!hasTask)
            return
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    component Caption: Label {
        color: "#8b8b94"
        font.pixelSize: 12
        Layout.topMargin: 6
    }

    component Value: Label {
        color: "#e8e8ea"
        font.pixelSize: 13
    }

    // A date typed as the language writes it, or as YYYY-MM-DD; empty clears it.
    component DateField: TextField {
        id: field
        property string value
        signal commit(string text)
        Layout.fillWidth: true
        text: value
        font.pixelSize: 13
        color: text !== "" && !backend.isValidDate(text) ? "#f05d5e" : "#e8e8ea"
        selectByMouse: true
        onEditingFinished: if (text !== value) commit(text)
        onAccepted: inspector.done()
        Keys.onEscapePressed: { text = value; inspector.done() }
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 4

            Item { Layout.preferredHeight: 10 }

            // The task.
            ColumnLayout {
                visible: inspector.hasTask
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    Layout.bottomMargin: 8
                    Label {
                        text: inspector.t.summary ? qsTr("Summary %1").arg(inspector.t.row)
                              : inspector.t.milestone ? qsTr("Milestone %1").arg(inspector.t.row)
                              : qsTr("Task %1").arg(inspector.t.row)
                        color: "#8b8b94"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        Layout.fillWidth: true
                    }
                    Rectangle {
                        visible: inspector.t.critical === true || inspector.t.done === true
                        color: inspector.t.done ? "#2a2a30" : "#3a1f22"
                        radius: Math.min(4, theme.radius)
                        implicitWidth: chip.implicitWidth + 14
                        implicitHeight: chip.implicitHeight + 6
                        Label {
                            id: chip
                            anchors.centerIn: parent
                            text: inspector.t.done ? qsTr("Done") : qsTr("Critical")
                            color: inspector.t.done ? "#b4b4bc" : "#f05d5e"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                    }
                }

                TextField {
                    id: nameField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Name")
                    text: inspector.t.name || ""
                    font.pixelSize: 15
                    selectByMouse: true
                    onEditingFinished: if (inspector.hasTask && text !== inspector.t.name) backend.setName(inspector.uid, text)
                    onAccepted: inspector.done()
                    Keys.onEscapePressed: { text = inspector.t.name; inspector.done() }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    spacing: 16

                    TextField {
                        id: duration
                        Layout.preferredWidth: 130
                        placeholderText: qsTr("Working days")
                        text: inspector.hasTask ? String(inspector.t.duration) : ""
                        enabled: inspector.leaf
                        validator: IntValidator { bottom: 0; top: 9999 }
                        inputMethodHints: Qt.ImhDigitsOnly
                        font.pixelSize: 13
                        selectByMouse: true
                        onEditingFinished: if (inspector.hasTask && text !== "" && Number(text) !== inspector.t.duration) backend.setDuration(inspector.uid, Number(text))
                        onAccepted: inspector.done()
                        Keys.onEscapePressed: { text = String(inspector.t.duration); inspector.done() }
                    }
                    ColumnLayout {
                        spacing: 2
                        Caption { text: qsTr("Start"); Layout.topMargin: 0 }
                        Value { text: inspector.t.start || "" }
                    }
                    ColumnLayout {
                        spacing: 2
                        Caption { text: qsTr("Finish"); Layout.topMargin: 0 }
                        Value { text: inspector.t.finish || "" }
                    }
                    Item { Layout.fillWidth: true }
                }

                Caption {
                    visible: inspector.leaf
                    text: inspector.t.done ? qsTr("Finished")
                          : inspector.t.critical ? qsTr("On the critical path: any delay moves the finish")
                          : qsTr("Float: can slip %n working days without moving the finish", "", inspector.t.totalFloat || 0)
                    color: inspector.t.critical && !inspector.t.done ? "#f05d5e" : "#8b8b94"
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }

                DateField {
                    visible: inspector.leaf
                    Layout.topMargin: 8
                    value: inspector.t.constraint || ""
                    placeholderText: qsTr("Start no earlier than")
                    onCommit: (text) => backend.setConstraint(inspector.uid, text)
                }

                RowLayout {
                    Layout.fillWidth: true
                    Caption { text: qsTr("Progress"); Layout.fillWidth: true }
                    Caption { text: (inspector.t.percent || 0).toLocaleString(Qt.locale(), 'f', 0) + " %" }
                }
                Slider {
                    id: progress
                    Layout.fillWidth: true
                    from: 0
                    to: 100
                    stepSize: 5
                    snapMode: Slider.SnapAlways
                    enabled: inspector.leaf
                    value: inspector.t.percent || 0
                    onPressedChanged: if (!pressed && value !== inspector.t.percent) backend.setPercent(inspector.uid, value)
                    onMoved: if (!pressed) backend.setPercent(inspector.uid, value)
                }

                GridLayout {
                    visible: inspector.leaf
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 0
                    DateField {
                        value: inspector.t.actualStart || ""
                        placeholderText: qsTr("Actual start")
                        onCommit: (text) => backend.setActualStart(inspector.uid, text)
                    }
                    DateField {
                        value: inspector.t.actualFinish || ""
                        placeholderText: qsTr("Actual finish")
                        onCommit: (text) => backend.setActualFinish(inspector.uid, text)
                    }
                    Button {
                        Layout.fillWidth: true
                        flat: true
                        enabled: !inspector.t.done
                        text: inspector.t.started ? qsTr("Clear start (S)") : qsTr("Mark started (S)")
                        onClicked: { backend.markStarted(inspector.uid); inspector.done() }
                    }
                    Button {
                        Layout.fillWidth: true
                        flat: true
                        text: inspector.t.done ? qsTr("Reopen (C)") : qsTr("Mark complete (C)")
                        onClicked: { backend.toggleComplete(inspector.uid); inspector.done() }
                    }
                }

                ColumnLayout {
                    visible: inspector.t.baselineFinish !== undefined && inspector.t.baselineFinish !== ""
                    Layout.fillWidth: true
                    spacing: 2
                    Caption { text: qsTr("Baseline") }
                    Value { text: qsTr("%1 – %2").arg(inspector.t.baselineStart || "").arg(inspector.t.baselineFinish || "") }
                    Label {
                        readonly property int variance: inspector.t.variance || 0
                        text: variance > 0 ? qsTr("Finishing %n working days late", "", variance)
                              : variance < 0 ? qsTr("Finishing %n working days early", "", -variance)
                              : qsTr("On baseline")
                        color: variance > 0 ? "#f05d5e" : variance < 0 ? "#7fcf8f" : "#8b8b94"
                        font.pixelSize: 12
                    }
                }

                Caption { text: qsTr("Predecessors"); visible: inspector.leaf }
                Repeater {
                    model: inspector.leaf ? inspector.t.links : []
                    delegate: RowLayout {
                        id: linkRow
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 4
                        Label {
                            Layout.fillWidth: true
                            text: linkRow.modelData.row + " · " + (linkRow.modelData.name || qsTr("Untitled"))
                            color: "#e8e8ea"
                            font.pixelSize: 13
                            elide: Text.ElideRight
                        }
                        ComboBox {
                            Layout.preferredWidth: 76
                            model: ["FS", "SS", "FF", "SF"]
                            currentIndex: model.indexOf(linkRow.modelData.type)
                            font.pixelSize: 12
                            onActivated: (index) => backend.setLinkType(inspector.uid, linkRow.modelData.uid, model[index])
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("FS finish-to-start · SS start-to-start · FF finish-to-finish · SF start-to-finish")
                        }
                        TextField {
                            Layout.preferredWidth: 88
                            placeholderText: qsTr("Lag")
                            text: String(linkRow.modelData.lag)
                            validator: IntValidator { bottom: -999; top: 999 }
                            font.pixelSize: 12
                            selectByMouse: true
                            onEditingFinished: if (text !== "" && Number(text) !== linkRow.modelData.lag) backend.setLinkLag(inspector.uid, linkRow.modelData.uid, Number(text))
                            onAccepted: inspector.done()
                            Keys.onEscapePressed: { text = String(linkRow.modelData.lag); inspector.done() }
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Lag in working days; negative is a lead")
                        }
                        ToolButton {
                            text: "×"
                            font.pixelSize: 16
                            onClicked: backend.removeLink(inspector.uid, linkRow.modelData.uid)
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Remove link")
                        }
                    }
                }
                ComboBox {
                    id: addLink
                    visible: inspector.leaf
                    Layout.fillWidth: true
                    model: { backend.revision; return inspector.leaf ? backend.predecessorChoices(inspector.uid) : [] }
                    textRole: "label"
                    displayText: qsTr("Add predecessor…")
                    currentIndex: -1
                    font.pixelSize: 13
                    onActivated: (index) => {
                        backend.addLink(model[index].uid, inspector.uid)
                        currentIndex = -1
                    }
                }

                TextArea {
                    id: notes
                    Layout.fillWidth: true
                    Layout.minimumHeight: 80
                    wrapMode: TextEdit.Wrap
                    text: inspector.t.notes || ""
                    Layout.topMargin: 10
                    placeholderText: qsTr("Notes")
                    font.pixelSize: 13
                    selectByMouse: true
                    onActiveFocusChanged: if (!activeFocus && inspector.hasTask && text !== inspector.t.notes) backend.setNotes(inspector.uid, text)
                    Keys.onEscapePressed: { text = inspector.t.notes; inspector.done() }
                }

                Item { Layout.preferredHeight: 18 }
            }

            // The project, when no task is selected.
            ColumnLayout {
                visible: !inspector.hasTask
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                spacing: 4

                Label {
                    text: qsTr("Project")
                    color: "#8b8b94"
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    Layout.bottomMargin: 8
                }
                TextField {
                    Layout.fillWidth: true
                    placeholderText: qsTr("Project name")
                    text: backend.projectName
                    font.pixelSize: 15
                    selectByMouse: true
                    onEditingFinished: if (text !== backend.projectName) backend.setProjectName(text)
                    onAccepted: inspector.done()
                    Keys.onEscapePressed: { text = backend.projectName; inspector.done() }
                }

                DateField {
                    Layout.topMargin: 8
                    value: { backend.revision; translator.language; return backend.startText() }
                    placeholderText: qsTr("Project start")
                    onCommit: (text) => backend.setProjectStart(text)
                }

                DateField {
                    Layout.topMargin: 8
                    value: { backend.revision; translator.language; return backend.statusText() }
                    placeholderText: { translator.language; return backend.statusText() === "" ? qsTr("Status date: today, %1").arg(backend.todayText()) : qsTr("Status date") }
                    onCommit: (text) => backend.setStatusDate(text)
                }
                Caption {
                    text: qsTr("Progress is measured against this day, and the look-ahead starts on its week.")
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                    Layout.topMargin: 0
                }

                Switch {
                    text: qsTr("Work Saturdays")
                    checked: backend.workSaturdays
                    onToggled: backend.setWorkSaturdays(checked)
                    Layout.topMargin: 6
                }

                Caption { text: qsTr("Baseline") }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: backend.hasBaseline ? qsTr("Set. Each bar shows its baseline underneath, and the table shows how far it has moved.")
                                              : qsTr("Not set. Set one to compare later progress against today's plan.")
                    color: "#b4b4bc"
                    font.pixelSize: 13
                }
                RowLayout {
                    Button {
                        text: backend.hasBaseline ? qsTr("Reset baseline (B)") : qsTr("Set baseline (B)")
                        highlighted: !backend.hasBaseline
                        enabled: backend.taskCount > 0
                        onClicked: { backend.setBaseline(); inspector.done() }
                    }
                    Button {
                        text: qsTr("Clear")
                        flat: true
                        visible: backend.hasBaseline
                        onClicked: { backend.clearBaseline(); inspector.done() }
                    }
                }

                Caption { text: qsTr("Files") }
                RowLayout {
                    Button { text: qsTr("Open…"); flat: true; onClicked: win.guard(() => backend.requestOpen()) }
                    Button { text: qsTr("Save"); flat: true; onClicked: win.save() }
                }
                RowLayout {
                    Button { text: qsTr("Export PDF…"); flat: true; onClicked: backend.requestExport("pdf") }
                    Button { text: qsTr("Export XML…"); flat: true; onClicked: backend.requestExport("xml") }
                }

                Label {
                    Layout.fillWidth: true
                    Layout.topMargin: 14
                    wrapMode: Text.WordWrap
                    text: qsTr("Select a task to edit it. Press N to add one where the pointer is.")
                    color: "#6b6b74"
                    font.pixelSize: 12
                }
            }
        }
    }
}
