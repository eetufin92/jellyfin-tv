import QtQuick
import JellyfinTV 1.0

FocusScope {
    id: root
    property string textValue: ""

    signal submitted(string text)
    signal exitUp()
    signal exitRight()

    readonly property var rows: [
        ["a", "b", "c", "d", "e", "f", "g", "h", "i", "j"],
        ["k", "l", "m", "n", "o", "p", "q", "r", "s", "t"],
        ["u", "v", "w", "x", "y", "z", "0", "1", "2", "3"],
        ["4", "5", "6", "7", "8", "9", ".", ":", "/", "-"],
        ["SPACE", "BACK", "CLEAR", "DONE"]
    ]

    width: Theme.px(640)
    height: col.implicitHeight

    property int focusRow: 0
    property int focusCol: 0

    onActiveFocusChanged: {
        if (activeFocus) focusKey(focusRow, focusCol)
    }

    function focusKey(r, c) {
        r = Math.max(0, Math.min(rows.length - 1, r))
        c = Math.max(0, Math.min(rows[r].length - 1, c))
        focusRow = r
        focusCol = c
        var rowItem = rowRepeater.itemAt(r)
        if (rowItem && rowItem.rep) {
            var k = rowItem.rep.itemAt(c)
            if (k) k.forceActiveFocus()
        }
    }

    function pressKey(label) {
        if (label === "SPACE") textValue += " "
        else if (label === "BACK") textValue = textValue.slice(0, -1)
        else if (label === "CLEAR") textValue = ""
        else if (label === "DONE") submitted(textValue)
        else textValue += label
    }

    Column {
        id: col
        width: parent.width
        spacing: Theme.px(10)

        Repeater {
            id: rowRepeater
            model: root.rows.length

            Row {
                id: keyRow
                property int rIdx: index
                property alias rep: colRepeater
                spacing: Theme.px(10)

                Repeater {
                    id: colRepeater
                    model: root.rows[keyRow.rIdx]

                    FocusScope {
                        id: keyBtn
                        property bool isWide: modelData.length > 1
                        width: isWide ? Theme.px(146) : Theme.px(55)
                        height: Theme.px(52)

                        Keys.onReturnPressed: root.pressKey(modelData)
                        Keys.onEnterPressed: root.pressKey(modelData)
                        Keys.onSpacePressed: root.pressKey(modelData)
                        Keys.onUpPressed: {
                            if (keyRow.rIdx === 0) root.exitUp()
                            else root.focusKey(keyRow.rIdx - 1, index)
                        }
                        Keys.onDownPressed: {
                            if (keyRow.rIdx + 1 < root.rows.length) root.focusKey(keyRow.rIdx + 1, index)
                        }
                        Keys.onLeftPressed: {
                            if (index > 0) root.focusKey(keyRow.rIdx, index - 1)
                        }
                        Keys.onRightPressed: {
                            if (index + 1 < root.rows[keyRow.rIdx].length) root.focusKey(keyRow.rIdx, index + 1)
                            else root.exitRight()
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.radiusSm
                            color: keyBtn.activeFocus ? Theme.accentPrimary : (modelData === "DONE" ? "#3334d399" : Theme.bgElevated)
                            border.color: keyBtn.activeFocus ? Theme.accentFocusBorder : "#22ffffff"
                            border.width: keyBtn.activeFocus ? Theme.px(3) : 1

                            Text {
                                anchors.centerIn: parent
                                text: modelData === "BACK" ? "⌫" : modelData
                                color: Theme.textPrimary
                                font.pixelSize: Theme.px(20)
                                font.bold: keyBtn.activeFocus || isWide
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onPositionChanged: if (!keyBtn.activeFocus) root.focusKey(keyRow.rIdx, index)
                            onClicked: {
                                root.focusKey(keyRow.rIdx, index)
                                root.pressKey(modelData)
                            }
                        }
                    }
                }
            }
        }
    }
}
