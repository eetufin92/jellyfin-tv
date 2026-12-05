import QtQuick
import JellyfinTV 1.0

FocusScope {
    id: root
    property var itemData: ({})
    property bool landscape: false
    property int cardWidth: landscape ? Theme.px(320) : Theme.px(215)
    property int cardHeight: landscape ? Theme.px(180) : Theme.px(312)
    readonly property int pad: Theme.px(12)
    property bool longPressFired: false
    property bool pressStarted: false

    signal activated(var item)
    signal contextRequested(var item, var caller)
    signal focusedItem(var item)

    width: cardWidth + pad * 2
    height: cardHeight + Theme.px(66) + pad * 2

    onActiveFocusChanged: {
        if (activeFocus) {
            focusedItem(itemData)
        } else {
            holdTimer.stop()
            longPressFired = false
            pressStarted = false
        }
    }

    Timer {
        id: holdTimer
        interval: 480
        repeat: false
        onTriggered: {
            root.longPressFired = true
            root.pressStarted = false
            root.contextRequested(root.itemData, root)
        }
    }

    Keys.onPressed: function(e) {
        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) {
            if (e.isAutoRepeat) {
                e.accepted = true
                return
            }
            longPressFired = false
            pressStarted = true
            holdTimer.restart()
            e.accepted = true
        } else if (e.key === Qt.Key_Menu) {
            contextRequested(itemData, root)
            e.accepted = true
        }
    }

    Keys.onReleased: function(e) {
        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) {
            if (e.isAutoRepeat) {
                e.accepted = true
                return
            }
            holdTimer.stop()
            if (pressStarted && !longPressFired) {
                activated(itemData)
            }
            pressStarted = false
            longPressFired = false
            e.accepted = true
        }
    }

    Column {
        anchors.fill: parent
        anchors.margins: root.pad
        spacing: Theme.px(10)

        Item {
            width: root.cardWidth
            height: root.cardHeight

            scale: root.activeFocus ? 1.04 : 1.0
            Behavior on scale { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }

            Rectangle {
                id: frame
                anchors.fill: parent
                radius: Theme.radiusMd
                color: Theme.bgCard
                clip: true

                Image {
                    id: img
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    cache: true
                    source: {
                        if (!itemData) return ""
                        return root.landscape
                            ? (itemData.thumbUrl || itemData.posterUrl || "")
                            : (itemData.posterUrl || itemData.thumbUrl || "")
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    color: "#22000000"
                    visible: img.status !== Image.Ready
                    Text {
                        anchors.centerIn: parent
                        width: parent.width - Theme.px(24)
                        text: itemData ? (itemData.name || "") : ""
                        color: Theme.textSecondary
                        font.pixelSize: Theme.px(20)
                        font.weight: Font.Medium
                        wrapMode: Text.WordWrap
                        horizontalAlignment: Text.AlignHCenter
                    }
                }

                // Watched checkmark / unplayed count badge
                Rectangle {
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: Theme.px(10)
                    radius: Theme.px(14)
                    height: Theme.px(28)
                    width: badgeText.implicitWidth + Theme.px(18)
                    color: itemData && itemData.played ? Theme.accentSuccess : Theme.accentPrimary
                    visible: itemData && (itemData.played === true || (itemData.unplayedItemCount && itemData.unplayedItemCount > 0))

                    Text {
                        id: badgeText
                        anchors.centerIn: parent
                        text: (itemData && itemData.played) ? "✓" : (itemData ? ("" + itemData.unplayedItemCount) : "")
                        color: "#091018"
                        font.pixelSize: Theme.px(15)
                        font.bold: true
                    }
                }

                // Resume progress bar
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: Theme.px(6)
                    color: "#88000000"
                    visible: itemData && itemData.playedPercentage > 0 && !itemData.played

                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: parent.width * Math.min(1.0, Math.max(0.0, (itemData ? itemData.playedPercentage : 0) / 100.0))
                        color: Theme.accentSecondary
                    }
                }
            }

            // Crisp 10-foot focus ring
            Rectangle {
                anchors.fill: parent
                anchors.margins: -Theme.px(3)
                radius: Theme.radiusMd + Theme.px(3)
                color: "transparent"
                border.color: root.activeFocus ? Theme.accentFocusBorder : "transparent"
                border.width: Theme.px(4)
            }
        }

        Column {
            width: root.cardWidth
            spacing: Theme.px(2)

            Text {
                width: parent.width
                text: {
                    if (!itemData) return ""
                    if (itemData.type === "Episode" && itemData.seriesName) {
                        return itemData.seriesName
                    }
                    return itemData.name || ""
                }
                color: root.activeFocus ? Theme.textPrimary : Theme.textSecondary
                font.pixelSize: Theme.px(20)
                font.weight: root.activeFocus ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
            }

            Text {
                width: parent.width
                text: {
                    if (!itemData) return ""
                    if (itemData.type === "Episode") {
                        var s = itemData.parentIndexNumber >= 0 ? ("S" + (itemData.parentIndexNumber < 10 ? "0" : "") + itemData.parentIndexNumber) : ""
                        var e = itemData.indexNumber >= 0 ? ("E" + (itemData.indexNumber < 10 ? "0" : "") + itemData.indexNumber) : ""
                        var prefix = (s || e) ? (s + e + " • ") : ""
                        return prefix + (itemData.name || "")
                    }
                    return itemData.productionYear > 0 ? ("" + itemData.productionYear) : ""
                }
                color: Theme.textMuted
                font.pixelSize: Theme.px(16)
                elide: Text.ElideRight
                visible: text.length > 0
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        property bool pressHeld: false
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: Qt.PointingHandCursor
        onPressed: pressHeld = false
        onPressAndHold: {
            pressHeld = true
            root.forceActiveFocus()
            root.contextRequested(itemData, root)
        }
        onPositionChanged: if (!root.activeFocus) root.forceActiveFocus()
        onClicked: function(mouse) {
            if (pressHeld) {
                pressHeld = false
                return
            }
            root.forceActiveFocus()
            if (mouse.button === Qt.RightButton) {
                root.contextRequested(itemData, root)
            } else {
                root.activated(itemData)
            }
        }
    }
}
