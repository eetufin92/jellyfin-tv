import QtQuick
import JellyfinTV 1.0
import "../components"

FocusScope {
    id: root
    property var focusedItem: null

    signal openDetail(var item)
    signal openContextMenu(var item, var caller)
    signal focusTopBar()

    onActiveFocusChanged: {
        if (activeFocus) {
            focusFirstAvailableShelf()
        }
    }

    function focusFirstAvailableShelf() {
        if (continueShelf.visible) continueShelf.forceActiveFocus()
        else if (nextUpShelf.visible) nextUpShelf.forceActiveFocus()
        else if (latestShelf.visible) latestShelf.forceActiveFocus()
        else root.focusTopBar()
    }

    // Hero backdrop for currently focused item
    Item {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: Theme.px(360)

        Image {
            anchors.fill: parent
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            opacity: 0.38
            source: root.focusedItem ? (root.focusedItem.backdropUrl || root.focusedItem.thumbUrl || "") : ""
        }

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#880b0d13" }
                GradientStop { position: 0.7; color: "#cc0b0d13" }
                GradientStop { position: 1.0; color: Theme.bgBase }
            }
        }

        Column {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.leftMargin: Theme.px(42)
            anchors.bottomMargin: Theme.px(24)
            width: parent.width - Theme.px(84)
            spacing: Theme.px(6)
            visible: root.focusedItem !== null

            Text {
                text: {
                    if (!root.focusedItem) return ""
                    return root.focusedItem.seriesName ? root.focusedItem.seriesName : (root.focusedItem.name || "")
                }
                color: Theme.textPrimary
                font.pixelSize: Theme.px(36)
                font.bold: true
                elide: Text.ElideRight
                width: parent.width
            }

            Text {
                text: Theme.formatItemSubtitle(root.focusedItem)
                color: Theme.accentSecondary
                font.pixelSize: Theme.px(20)
                font.weight: Font.Medium
            }

            Text {
                text: root.focusedItem ? (root.focusedItem.overview || "") : ""
                color: Theme.textSecondary
                font.pixelSize: Theme.px(18)
                maximumLineCount: 2
                elide: Text.ElideRight
                wrapMode: Text.WordWrap
                width: parent.width
            }
        }
    }

    Flickable {
        id: scroller
        anchors.top: parent.top
        anchors.topMargin: Theme.px(345)
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        contentWidth: width
        contentHeight: shelvesCol.height + Theme.px(60)
        clip: true

        function ensureVisible(item) {
            var yTop = item.y
            var yBottom = yTop + item.height
            if (yTop < contentY) contentY = Math.max(0, yTop - Theme.px(16))
            else if (yBottom > contentY + height) contentY = Math.min(contentHeight - height, yBottom - height + Theme.px(24))
        }

        Behavior on contentY { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

        Column {
            id: shelvesCol
            width: scroller.width
            spacing: Theme.px(34)

            ShelfRow {
                id: continueShelf
                title: "Continue Watching"
                items: Jellyfin.continueWatching
                landscape: true
                onItemActivated: function(it) { root.openDetail(it) }
                onItemContextRequested: function(it, caller) { root.openContextMenu(it, caller) }
                onItemFocused: function(it) { root.focusedItem = it; scroller.ensureVisible(continueShelf) }
                onNavigateUp: root.focusTopBar()
                onNavigateDown: {
                    if (nextUpShelf.visible) nextUpShelf.forceActiveFocus()
                    else if (latestShelf.visible) latestShelf.forceActiveFocus()
                }
            }

            ShelfRow {
                id: nextUpShelf
                title: "Next Up"
                items: Jellyfin.nextUp
                landscape: true
                onItemActivated: function(it) { root.openDetail(it) }
                onItemContextRequested: function(it, caller) { root.openContextMenu(it, caller) }
                onItemFocused: function(it) { root.focusedItem = it; scroller.ensureVisible(nextUpShelf) }
                onNavigateUp: {
                    if (continueShelf.visible) continueShelf.forceActiveFocus()
                    else root.focusTopBar()
                }
                onNavigateDown: {
                    if (latestShelf.visible) latestShelf.forceActiveFocus()
                }
            }

            ShelfRow {
                id: latestShelf
                title: "Recently Added"
                items: Jellyfin.latestItems
                landscape: false
                onItemActivated: function(it) { root.openDetail(it) }
                onItemContextRequested: function(it, caller) { root.openContextMenu(it, caller) }
                onItemFocused: function(it) { root.focusedItem = it; scroller.ensureVisible(latestShelf) }
                onNavigateUp: {
                    if (nextUpShelf.visible) nextUpShelf.forceActiveFocus()
                    else if (continueShelf.visible) continueShelf.forceActiveFocus()
                    else root.focusTopBar()
                }
            }
        }
    }

    Text {
        anchors.centerIn: parent
        visible: !Jellyfin.busy && Jellyfin.continueWatching.length === 0 && Jellyfin.nextUp.length === 0 && Jellyfin.latestItems.length === 0
        text: "No items loaded yet. Select Refresh above or check your server libraries."
        color: Theme.textSecondary
        font.pixelSize: Theme.px(24)
    }
}
