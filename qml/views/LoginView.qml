import QtQuick
import JellyfinTV 1.0
import "../components"

FocusScope {
    id: root
    property string activeField: "server" // "server" | "user" | "pass"
    property string serverText: AppConfig.serverUrl || "http://"
    property string userText: ""
    property string passText: ""

    onActiveFocusChanged: {
        if (activeFocus) serverField.forceActiveFocus()
    }

    function updateActiveFieldText(newVal) {
        if (activeField === "server") serverText = newVal
        else if (activeField === "user") userText = newVal
        else if (activeField === "pass") passText = newVal
    }

    function activeFieldText() {
        if (activeField === "server") return serverText
        if (activeField === "user") return userText
        return passText
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.bgBase
    }

    // Desktop-only window mode & close buttons on Login screen
    Row {
        visible: Qt.platform.os !== "android"
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: Theme.px(32)
        spacing: Theme.px(12)

        Rectangle {
            visible: !LosslessScaling.useBorderlessWindow
            width: loginWinTxt.implicitWidth + Theme.px(26)
            height: Theme.px(42)
            radius: Theme.px(21)
            color: loginWinArea.containsMouse ? "#33ffffff" : "#18ffffff"
            border.color: loginWinArea.containsMouse ? Theme.accentSecondary : "#33ffffff"
            border.width: 1

            Text {
                id: loginWinTxt
                anchors.centerIn: parent
                text: AppConfig.windowMode === "windowed" ? "⛶ Fullscreen" : "🗗 Windowed"
                color: Theme.textPrimary
                font.pixelSize: Theme.px(16)
            }
            MouseArea {
                id: loginWinArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: AppConfig.windowMode = (AppConfig.windowMode === "windowed") ? "fullscreen" : "windowed"
            }
        }

        Rectangle {
            width: loginCloseTxt.implicitWidth + Theme.px(26)
            height: Theme.px(42)
            radius: Theme.px(21)
            color: loginCloseArea.containsMouse ? Theme.accentDanger : "#18ffffff"
            border.color: loginCloseArea.containsMouse ? Theme.accentFocusBorder : "#44f87171"
            border.width: 1

            Text {
                id: loginCloseTxt
                anchors.centerIn: parent
                text: "✕ Close"
                color: Theme.textPrimary
                font.pixelSize: Theme.px(16)
                font.bold: true
            }
            MouseArea {
                id: loginCloseArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: Qt.quit()
            }
        }
    }

    Row {
        anchors.centerIn: parent
        spacing: Theme.px(44)

        // Left: Form + Quick Connect
        Column {
            width: Theme.px(520)
            spacing: Theme.px(18)

            Text {
                text: "Sign in to Jellyfin"
                color: Theme.textPrimary
                font.pixelSize: Theme.px(42)
                font.bold: true
            }

            // Server URL
            FocusScope {
                id: serverField
                focus: true
                width: parent.width
                height: Theme.px(74)
                onActiveFocusChanged: {
                    if (activeFocus) {
                        root.activeField = "server"
                        osk.textValue = root.serverText
                    }
                }
                Keys.onDownPressed: userField.forceActiveFocus()
                Keys.onRightPressed: osk.forceActiveFocus()
                Keys.onReturnPressed: osk.forceActiveFocus()
                Keys.onEnterPressed: osk.forceActiveFocus()
                Keys.onPressed: function(e) {
                    if (e.key === Qt.Key_Backspace) { root.serverText = root.serverText.slice(0, -1); osk.textValue = root.serverText; e.accepted = true }
                    else if (e.text && e.text.length === 1 && e.text.charCodeAt(0) >= 32) { root.serverText += e.text; osk.textValue = root.serverText; e.accepted = true }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusMd
                    color: Theme.bgCard
                    border.color: serverField.activeFocus ? Theme.accentFocusBorder : (root.activeField === "server" ? Theme.accentPrimary : "#33ffffff")
                    border.width: serverField.activeFocus ? Theme.px(3) : 1

                    Column {
                        anchors.fill: parent
                        anchors.margins: Theme.px(12)
                        Text { text: "Server URL"; color: Theme.textMuted; font.pixelSize: Theme.px(14) }
                        Text { visible: Qt.platform.os !== "android"; text: root.serverText; color: Theme.textPrimary; font.pixelSize: Theme.px(22); elide: Text.ElideLeft; width: parent.width }
                        TextInput {
                            id: serverNativeInput
                            visible: Qt.platform.os === "android"
                            width: parent.width
                            text: root.serverText
                            color: Theme.textPrimary
                            font.pixelSize: Theme.px(22)
                            clip: true
                            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                            onTextEdited: { root.serverText = text; osk.textValue = text }
                            onAccepted: userNativeInput.forceActiveFocus()
                        }
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: { serverField.forceActiveFocus(); if (Qt.platform.os === "android") serverNativeInput.forceActiveFocus() } }
            }

            // Username
            FocusScope {
                id: userField
                width: parent.width
                height: Theme.px(74)
                onActiveFocusChanged: {
                    if (activeFocus) {
                        root.activeField = "user"
                        osk.textValue = root.userText
                    }
                }
                Keys.onUpPressed: serverField.forceActiveFocus()
                Keys.onDownPressed: passField.forceActiveFocus()
                Keys.onRightPressed: osk.forceActiveFocus()
                Keys.onReturnPressed: osk.forceActiveFocus()
                Keys.onEnterPressed: osk.forceActiveFocus()
                Keys.onPressed: function(e) {
                    if (e.key === Qt.Key_Backspace) { root.userText = root.userText.slice(0, -1); osk.textValue = root.userText; e.accepted = true }
                    else if (e.text && e.text.length === 1 && e.text.charCodeAt(0) >= 32) { root.userText += e.text; osk.textValue = root.userText; e.accepted = true }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusMd
                    color: Theme.bgCard
                    border.color: userField.activeFocus ? Theme.accentFocusBorder : (root.activeField === "user" ? Theme.accentPrimary : "#33ffffff")
                    border.width: userField.activeFocus ? Theme.px(3) : 1

                    Column {
                        anchors.fill: parent
                        anchors.margins: Theme.px(12)
                        Text { text: "Username"; color: Theme.textMuted; font.pixelSize: Theme.px(14) }
                        Text { visible: Qt.platform.os !== "android"; text: root.userText || "(enter username)"; color: root.userText ? Theme.textPrimary : Theme.textMuted; font.pixelSize: Theme.px(22) }
                        TextInput {
                            id: userNativeInput
                            visible: Qt.platform.os === "android"
                            width: parent.width
                            text: root.userText
                            color: Theme.textPrimary
                            font.pixelSize: Theme.px(22)
                            clip: true
                            inputMethodHints: Qt.ImhNoAutoUppercase
                            onTextEdited: { root.userText = text; osk.textValue = text }
                            onAccepted: passNativeInput.forceActiveFocus()
                        }
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: { userField.forceActiveFocus(); if (Qt.platform.os === "android") userNativeInput.forceActiveFocus() } }
            }

            // Password
            FocusScope {
                id: passField
                width: parent.width
                height: Theme.px(74)
                onActiveFocusChanged: {
                    if (activeFocus) {
                        root.activeField = "pass"
                        osk.textValue = root.passText
                    }
                }
                Keys.onUpPressed: userField.forceActiveFocus()
                Keys.onDownPressed: signInBtn.forceActiveFocus()
                Keys.onRightPressed: osk.forceActiveFocus()
                Keys.onReturnPressed: osk.forceActiveFocus()
                Keys.onEnterPressed: osk.forceActiveFocus()
                Keys.onPressed: function(e) {
                    if (e.key === Qt.Key_Backspace) { root.passText = root.passText.slice(0, -1); osk.textValue = root.passText; e.accepted = true }
                    else if (e.text && e.text.length === 1 && e.text.charCodeAt(0) >= 32) { root.passText += e.text; osk.textValue = root.passText; e.accepted = true }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusMd
                    color: Theme.bgCard
                    border.color: passField.activeFocus ? Theme.accentFocusBorder : (root.activeField === "pass" ? Theme.accentPrimary : "#33ffffff")
                    border.width: passField.activeFocus ? Theme.px(3) : 1

                    Column {
                        anchors.fill: parent
                        anchors.margins: Theme.px(12)
                        Text { text: "Password"; color: Theme.textMuted; font.pixelSize: Theme.px(14) }
                        Text {
                            visible: Qt.platform.os !== "android"
                            text: root.passText.length > 0 ? "•".repeat(root.passText.length) : "(optional / blank)"
                            color: root.passText ? Theme.textPrimary : Theme.textMuted
                            font.pixelSize: Theme.px(22)
                        }
                        TextInput {
                            id: passNativeInput
                            visible: Qt.platform.os === "android"
                            width: parent.width
                            text: root.passText
                            echoMode: TextInput.Password
                            color: Theme.textPrimary
                            font.pixelSize: Theme.px(22)
                            clip: true
                            onTextEdited: { root.passText = text; osk.textValue = text }
                            onAccepted: Jellyfin.login(root.serverText, root.userText, root.passText)
                        }
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: { passField.forceActiveFocus(); if (Qt.platform.os === "android") passNativeInput.forceActiveFocus() } }
            }

            Row {
                spacing: Theme.px(18)

                FocusScope {
                    id: signInBtn
                    width: Theme.px(250)
                    height: Theme.px(60)
                    Keys.onUpPressed: passField.forceActiveFocus()
                    Keys.onRightPressed: qcBtn.forceActiveFocus()
                    Keys.onReturnPressed: Jellyfin.login(root.serverText, root.userText, root.passText)
                    Keys.onEnterPressed: Jellyfin.login(root.serverText, root.userText, root.passText)

                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.radiusMd
                        color: signInBtn.activeFocus ? Theme.accentPrimary : Theme.bgElevated
                        border.color: signInBtn.activeFocus ? Theme.accentFocusBorder : "transparent"
                        border.width: Theme.px(3)
                        Text {
                            anchors.centerIn: parent
                            text: Jellyfin.busy ? "Signing in…" : "Sign In"
                            color: Theme.textPrimary
                            font.pixelSize: Theme.px(22)
                            font.bold: true
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onPositionChanged: if (!signInBtn.activeFocus) signInBtn.forceActiveFocus()
                        onClicked: Jellyfin.login(root.serverText, root.userText, root.passText)
                    }
                }

                FocusScope {
                    id: qcBtn
                    width: Theme.px(260)
                    height: Theme.px(60)
                    Keys.onUpPressed: passField.forceActiveFocus()
                    Keys.onLeftPressed: signInBtn.forceActiveFocus()
                    Keys.onRightPressed: osk.forceActiveFocus()
                    Keys.onReturnPressed: Jellyfin.startQuickConnect(root.serverText)
                    Keys.onEnterPressed: Jellyfin.startQuickConnect(root.serverText)

                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.radiusMd
                        color: qcBtn.activeFocus ? Theme.accentSecondary : Theme.bgElevated
                        border.color: qcBtn.activeFocus ? Theme.accentFocusBorder : "transparent"
                        border.width: Theme.px(3)
                        Text {
                            anchors.centerIn: parent
                            text: "Quick Connect"
                            color: qcBtn.activeFocus ? "#081018" : Theme.textPrimary
                            font.pixelSize: Theme.px(22)
                            font.bold: true
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onPositionChanged: if (!qcBtn.activeFocus) qcBtn.forceActiveFocus()
                        onClicked: Jellyfin.startQuickConnect(root.serverText)
                    }
                }
            }

            // Quick Connect Code display
            Rectangle {
                visible: Jellyfin.quickConnectPending
                width: parent.width
                height: Theme.px(110)
                radius: Theme.radiusMd
                color: "#2200c2ff"
                border.color: Theme.accentSecondary
                border.width: 2

                Column {
                    anchors.centerIn: parent
                    spacing: Theme.px(6)
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Approve code in Jellyfin Dashboard → Quick Connect:"
                        color: Theme.textSecondary
                        font.pixelSize: Theme.px(18)
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: Jellyfin.quickConnectCode
                        color: Theme.accentSecondary
                        font.pixelSize: Theme.px(44)
                        font.bold: true
                        font.letterSpacing: Theme.px(8)
                    }
                }
            }

            Text {
                visible: Jellyfin.lastError !== ""
                width: parent.width
                text: Jellyfin.lastError
                color: Theme.accentDanger
                font.pixelSize: Theme.px(18)
                wrapMode: Text.WordWrap
            }
        }

        // Right: On-screen keyboard for remote input
        Column {
            spacing: Theme.px(16)
            anchors.verticalCenter: parent.verticalCenter

            Text {
                text: "Remote Keyboard (" + root.activeField.toUpperCase() + ")"
                color: Theme.textSecondary
                font.pixelSize: Theme.px(20)
            }

            OnScreenKeyboard {
                id: osk
                onTextValueChanged: root.updateActiveFieldText(textValue)
                onSubmitted: {
                    if (root.activeField === "server") userField.forceActiveFocus()
                    else if (root.activeField === "user") passField.forceActiveFocus()
                    else signInBtn.forceActiveFocus()
                }
                Keys.onLeftPressed: {
                    if (focusCol === 0) {
                        if (root.activeField === "server") serverField.forceActiveFocus()
                        else if (root.activeField === "user") userField.forceActiveFocus()
                        else passField.forceActiveFocus()
                    }
                }
                Keys.onBackPressed: {
                    if (root.activeField === "server") serverField.forceActiveFocus()
                    else if (root.activeField === "user") userField.forceActiveFocus()
                    else passField.forceActiveFocus()
                }
                Keys.onEscapePressed: {
                    if (root.activeField === "server") serverField.forceActiveFocus()
                    else if (root.activeField === "user") userField.forceActiveFocus()
                    else passField.forceActiveFocus()
                }
            }
        }
    }
}
