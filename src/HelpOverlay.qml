import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// Every shortcut, shown with ? and dismissed with ?, Escape, or a click.
Rectangle {
    id: overlay
    color: "#d90e0e10"
    signal closed()

    readonly property var groups: [
        { title: qsTr("Tasks"), keys: [
            ["N", qsTr("New task under the pointer")],
            ["M", qsTr("New milestone under the pointer")],
            ["Enter", qsTr("Rename the selected task")],
            ["Delete", qsTr("Delete the selected task")],
            ["↑ ↓", qsTr("Select the previous or next task")],
            ["Alt+↑ ↓", qsTr("Move the task up or down")],
            ["Tab  Shift+Tab", qsTr("Indent under a summary, or outdent")],
            ["Shift+← →", qsTr("Move a working day earlier or later")],
            ["+  −", qsTr("One day longer or shorter")],
            ["L  Shift+L", qsTr("Link to the task above, or unlink")],
            ["S  C", qsTr("Mark started, or complete")]
        ]},
        { title: qsTr("Schedule"), keys: [
            ["Space", qsTr("Switch between the schedule and the 3-week look-ahead")],
            ["[  ]", qsTr("Look-ahead a week earlier or later")],
            ["T", qsTr("Back to the status date")],
            ["B", qsTr("Set the baseline from today's plan")],
            ["Ctrl+= − 0", qsTr("Zoom in, out, or to fit")],
            ["I", qsTr("Show or hide the inspector")],
            ["Esc", qsTr("Back to the chart, or deselect")]
        ]},
        { title: qsTr("Files"), keys: [
            ["Ctrl+N  Ctrl+O", qsTr("New schedule, or open one")],
            ["Ctrl+S", qsTr("Save (Ctrl+Shift+S to save as)")],
            ["Ctrl+E", qsTr("Export Microsoft Project XML")],
            ["Ctrl+P", qsTr("Export PDF of the current view")],
            ["Ctrl+Z", qsTr("Undo (Ctrl+Shift+Z to redo)")],
            ["?  Q", qsTr("These shortcuts, or quit")]
        ]}
    ]

    MouseArea {
        anchors.fill: parent
        onClicked: overlay.closed()
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 980)
        height: Math.min(parent.height - 48, content.implicitHeight + 48)
        color: "#16161a"
        border.color: "#24242a"
        radius: theme.radius

        Flickable {
            anchors.fill: parent
            anchors.margins: 24
            contentHeight: content.implicitHeight
            clip: true

            Flow {
                id: content
                width: parent.width
                spacing: 28

                Repeater {
                    model: overlay.groups
                    delegate: ColumnLayout {
                        required property var modelData
                        width: (content.width - 56) / 3 < 260 ? content.width : (content.width - 56) / 3
                        spacing: 6

                        Label {
                            text: modelData.title
                            color: theme.accent
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            Layout.bottomMargin: 4
                        }
                        Repeater {
                            model: modelData.keys
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 12
                                Label {
                                    text: modelData[0]
                                    color: "#e8e8ea"
                                    font.pixelSize: 13
                                    font.family: "monospace"
                                    Layout.preferredWidth: 118
                                }
                                Label {
                                    text: modelData[1]
                                    color: "#b4b4bc"
                                    font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                    Layout.fillWidth: true
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
