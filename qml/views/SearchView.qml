import QtQuick
import JellyfinTV 1.0
import "../components"

FocusScope {
    id: root
    property string query: ""
    property var results: []

    signal openDetail(var item)
    signal openContextMenu(var item, var caller)
    signal focusTopBar()

    onActiveFocusChanged: {
        if (activeFocus) osk.forceActiveFocus()
    }

    Connections {
        target: Jellyfin
        function onSearchResultsLoaded(q, items) {
            if (q === root.query.trim()) {
                root.results = items
            }
        }
    }

    Timer {
        id: searchDebounce
        interval: 280
        onTriggered: Jellyfin.searchItems(root.query)
    }

    Row {
        anchors.fill: parent
        anchors.topMargin: Theme.px(116)
        anchors.leftMargin: Theme.px(48)
        anchors.rightMargin: Theme.px(48)
        anchors.bottomMargin: Theme.px(32)
        spacing: Theme.px(42)

        Column {
            width: Theme.px(640)
            spacing: Theme.px(20)

            Rectangle {
                width: parent.width
                height: Theme.px(66)
                radius: Theme.radiusMd
                color: Theme.bgCard
                border.color: Theme.accentPrimary
                border.width: 2

                Text {
                    visible: Qt.platform.os !== "android"
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: Theme.px(18)
                    text: root.query.length > 0 ? root.query : "Type with remote or keyboard to search…"
                    color: root.query.length > 0 ? Theme.textPrimary : Theme.textMuted
                    font.pixelSize: Theme.px(24)
                    elide: Text.ElideRight
                }
                TextInput {
                    id: searchNativeInput
                    visible: Qt.platform.os === "android"
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: Theme.px(18)
                    text: root.query
                    color: Theme.textPrimary
                    font.pixelSize: Theme.px(24)
                    clip: true
                    onTextEdited: {
                        osk.textValue = text
                        root.query = text
                        searchDebounce.restart()
                    }
                    onAccepted: if (resultsGrid.count > 0) resultsGrid.forceActiveFocus()
                    Text {
                        anchors.fill: parent
                        visible: searchNativeInput.text.length === 0
                        text: "Tap to search…"
                        color: Theme.textMuted
                        font.pixelSize: Theme.px(24)
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }

            OnScreenKeyboard {
                id: osk
                onTextValueChanged: {
                    root.query = textValue
                    searchDebounce.restart()
                }
                onSubmitted: if (resultsGrid.count > 0) resultsGrid.forceActiveFocus()
                onExitUp: root.focusTopBar()
                onExitRight: if (resultsGrid.count > 0) resultsGrid.forceActiveFocus()
            }
        }

        Item {
            width: parent.width - Theme.px(682)
            height: parent.height

            GridView {
                id: resultsGrid
                focus: true
                readonly property int cellW: Theme.px(244)
                readonly property int columns: Math.max(1, Math.floor(parent.width / cellW))
                width: columns * cellW
                height: parent.height
                anchors.horizontalCenter: parent.horizontalCenter
                cellWidth: cellW
                cellHeight: Theme.px(410)
                clip: true
                cacheBuffer: Theme.px(1000)
                highlightMoveDuration: 65
                model: root.results

                Keys.onPressed: function(e) {
                    if (e.key === Qt.Key_Left || e.key === Qt.Key_Right || e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
                        resultsGrid.highlightMoveDuration = e.isAutoRepeat ? 0 : 65
                    }
                }
                Keys.onReleased: function(e) {
                    if (e.key === Qt.Key_Left || e.key === Qt.Key_Right || e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
                        resultsGrid.highlightMoveDuration = 65
                    }
                }

                Keys.onLeftPressed: {
                    if (currentIndex % columns === 0) osk.forceActiveFocus()
                    else if (currentIndex > 0) currentIndex--
                }
                Keys.onRightPressed: if (currentIndex + 1 < count) currentIndex++
                Keys.onUpPressed: {
                    if (currentIndex - columns >= 0) currentIndex -= columns
                    else root.focusTopBar()
                }
                Keys.onDownPressed: if (currentIndex + columns < count) currentIndex += columns

                delegate: MediaCard {
                    itemData: modelData
                    onActivated: function(it) { root.openDetail(it) }
                    onContextRequested: function(it, caller) { root.openContextMenu(it, caller) }
                    onFocusedItem: function() { resultsGrid.currentIndex = index }
                }
            }
        }
    }
}
