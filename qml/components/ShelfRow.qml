import QtQuick
import JellyfinTV 1.0

FocusScope {
    id: root
    property string title: ""
    property var items: []
    property bool landscape: false
    property int currentIndex: 0

    signal itemActivated(var item)
    signal itemContextRequested(var item, var caller)
    signal itemFocused(var item)
    signal navigateUp()
    signal navigateDown()

    width: parent ? parent.width : Theme.px(1800)
    height: visible ? (Theme.px(44) + (landscape ? Theme.px(278) : Theme.px(410))) : 0
    visible: items && items.length > 0

    onActiveFocusChanged: {
        if (activeFocus) {
            listView.forceActiveFocus()
        }
    }

    Column {
        anchors.fill: parent
        spacing: Theme.px(12)

        Text {
            text: root.title
            color: root.activeFocus ? Theme.textPrimary : Theme.textSecondary
            font.pixelSize: Theme.px(26)
            font.bold: true
            leftPadding: Theme.px(48)
        }

        ListView {
            id: listView
            focus: true
            width: parent.width
            height: root.height - Theme.px(46)
            orientation: ListView.Horizontal
            spacing: Theme.px(6)
            leftMargin: Theme.px(36)
            rightMargin: Theme.px(36)
            clip: true
            model: root.items
            currentIndex: root.currentIndex
            highlightMoveDuration: 75
            preferredHighlightBegin: Theme.px(48)
            preferredHighlightEnd: width - Theme.px(380)
            highlightRangeMode: ListView.ApplyRange

            Keys.onPressed: function(e) {
                if (e.key === Qt.Key_Left || e.key === Qt.Key_Right) {
                    listView.highlightMoveDuration = e.isAutoRepeat ? 0 : 75
                }
            }
            Keys.onReleased: function(e) {
                if (e.key === Qt.Key_Left || e.key === Qt.Key_Right) {
                    listView.highlightMoveDuration = 75
                }
            }

            Keys.onUpPressed: root.navigateUp()
            Keys.onDownPressed: root.navigateDown()
            Keys.onLeftPressed: {
                if (currentIndex > 0) {
                    currentIndex--
                }
            }
            Keys.onRightPressed: {
                if (currentIndex + 1 < count) {
                    currentIndex++
                }
            }

            delegate: MediaCard {
                itemData: modelData
                landscape: root.landscape
                onActivated: function(item) { root.itemActivated(item) }
                onContextRequested: function(item, caller) { root.itemContextRequested(item, caller) }
                onFocusedItem: function(item) {
                    root.currentIndex = index
                    root.itemFocused(item)
                }
            }
        }
    }
}
