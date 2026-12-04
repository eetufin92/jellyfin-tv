import QtQuick
import JellyfinTV 1.0

Rectangle {
    id: root
    property string message: ""

    function show(msg) {
        message = msg
        visible = true
        hideTimer.restart()
    }

    visible: false
    width: txt.implicitWidth + Theme.px(56)
    height: Theme.px(56)
    radius: Theme.px(28)
    color: "#ee1b2234"
    border.color: Theme.accentSecondary
    border.width: Theme.px(2)

    anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
    anchors.bottom: parent ? parent.bottom : undefined
    anchors.bottomMargin: Theme.px(44)
    z: 500

    Text {
        id: txt
        anchors.centerIn: parent
        text: root.message
        color: Theme.textPrimary
        font.pixelSize: Theme.px(20)
        font.weight: Font.Medium
    }

    Timer {
        id: hideTimer
        interval: 3200
        onTriggered: root.visible = false
    }
}
