// The Logos Arcade: one place to find gamekit games, see their high scores, and play.
//
// The games are separate apps (each in its own repo, by whoever made it); the Arcade lists them
// from a signed directory (arcade_core) and launches the one you pick through Basecamp's intents:
// basecamp.apps.launch opens it if it's installed, and otherwise Basecamp itself offers to
// install it from your repositories (the Arcade never learns which apps you have). A game from a
// repository you haven't added: "Add repository" opens Basecamp's repository settings.
//
// High scores come from every listed game's score topic on Logos Delivery, each one checked by
// replaying it in that game's own verifier (arcade_core). Every core call is callModuleAsync.

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls
import "pictures/list.js" as Pictures

Item {
    id: root
    width: 1100
    height: 760
    focus: true

    // ── an arcade palette (the cabinet), with the theme's text colours where they fit
    readonly property color cNight: "#120e26"
    readonly property color cPanel: "#1c1638"
    readonly property color cPanelHi: "#2a2152"
    readonly property color cNeon: "#ff4fa0"
    readonly property color cCyan: "#4fe0ff"
    readonly property color cGold: "#ffd040"
    readonly property color cGreen: "#7cf07c"
    readonly property color cText: "#f2eefc"
    readonly property color cSub: "#b8b0d8"
    readonly property color cFaint: "#7a72a0"
    readonly property string mono: "monospace"

    // ── core bridge
    readonly property string coreName: "arcade_core"
    function call(method, args, cb) {
        if (typeof logos === "undefined" || logos === null || typeof logos.callModuleAsync !== "function") { if (cb) Qt.callLater(function () { cb("") }); return }
        try { logos.callModuleAsync(root.coreName, method, args || [], function (res) { if (cb) { try { cb(res) } catch (e) { console.warn("arcade view: " + e) } } }, 30000) }
        catch (e) { if (cb) Qt.callLater(function () { cb("") }) }
    }
    function parse(raw) {
        var v = raw
        for (var i = 0; i < 3 && typeof v === "string"; i++) {
            var s = v.trim(); if (s === "") return null
            try { v = JSON.parse(s) } catch (e) { return null }
        }
        return (v && typeof v === "object") ? v : null
    }
    // A game's picture (kind: icon or shot). The directory has it as a data URL, which Basecamp's sandbox
    // shows only through SandboxImages (0.4). Older Basecamps block it: there, the copy in this package.
    readonly property bool hostImages: typeof SandboxImages !== "undefined" && !!SandboxImages && typeof SandboxImages.sourceFor === "function"
    function img(id, kind, dataUrl) {
        if (hostImages && dataUrl) return SandboxImages.sourceFor(dataUrl)
        return Pictures.ids.indexOf(id) >= 0 ? Qt.resolvedUrl("pictures/" + id + "-" + kind + ".png") : ""
    }
    function fmtScore(g, v) {
        if (v === undefined || v === null) return "-"
        if (g && g.score && g.score.unit === "ticks") return (v / 30).toFixed(1) + " s"
        return v + (g && g.score ? " " + g.score.unit : "")
    }

    // ── state
    property var dir: null              // games()
    property int sel: 0
    property var board: null            // leaderboard(selected)
    property string launchMsg: ""
    property color launchCol: cSub
    property int idleSecs: 0
    property int blink: 0
    readonly property var gamesList: root.dir && root.dir.games ? root.dir.games : []
    readonly property var cur: root.gamesList.length ? root.gamesList[Math.min(root.sel, root.gamesList.length - 1)] : null
    readonly property bool activeNow: Qt.application.state === Qt.ApplicationActive && root.visible
    readonly property bool attract: root.idleSecs >= 25

    function load() {
        call("games", [], function (raw) { const d = root.parse(raw); if (d && d.ok) root.dir = d })
        if (root.cur) call("leaderboard", [root.cur.id], function (raw) { const b = root.parse(raw); if (b && b.ok && root.cur && b.game === root.cur.id) root.board = b })
    }
    function select(i) {
        if (!root.gamesList.length) return
        root.sel = (i + root.gamesList.length) % root.gamesList.length
        root.board = null
        root.launchMsg = ""
        root.load()
    }
    function touched() { root.idleSecs = 0 }

    // ── the games' pictures, each asked for once
    property var shots: ({})
    function needShot() {
        const id = root.cur ? root.cur.id : ""
        if (id === "" || root.shots[id] !== undefined) return
        call("shot", [id], function (raw) {
            const r = root.parse(raw)
            if (!r || !r.ok || !root.dir) return
            const s = Object.assign({}, root.shots); s[id] = r.shot; root.shots = s
        })
    }
    readonly property string curId: cur ? cur.id : ""
    onCurIdChanged: needShot()
    readonly property string curShot: curId !== "" && shots[curId] ? shots[curId] : ""
    readonly property int dirSeq: dir ? dir.seq : 0
    onDirSeqChanged: { shots = ({}); needShot() }

    // ── the lobby: a public chat
    property var lobby: null
    property string lobbyRaw: ""
    property string lobbyErr: ""
    property string muteAsk: ""          // the key of the message that was clicked
    property bool naming: false
    function loadLobby() {
        call("lobby", [], function (raw) {
            const l = root.parse(raw)
            if (!l || !l.ok) return
            const now = JSON.stringify(l)
            if (now === root.lobbyRaw) return          // nothing new: don't rebuild the list
            const atEnd = chat.atYEnd || !root.lobby
            root.lobbyRaw = now
            root.lobby = l
            if (atEnd) Qt.callLater(chat.positionViewAtEnd)
        })
    }
    function say() {
        root.touched()
        if (root.naming) {
            call("lobbyName", [chatField.text], function () { root.naming = false; chatField.text = ""; root.loadLobby() })
            return
        }
        if (chatField.text.trim() === "") return
        call("lobbySend", [chatField.text], function (raw) {
            const r = root.parse(raw)
            root.lobbyErr = r && r.ok ? "" : ((r && r.error) || "not sent")
            if (r && r.ok) { chatField.text = ""; chat.positionViewAtEnd() }
            root.loadLobby()
        })
    }
    function mute(key) { call("lobbyMute", [key], function (raw) { root.muteAsk = ""; root.loadLobby() }) }
    Timer { interval: 3000; repeat: true; triggeredOnStart: true; running: root.activeNow; onTriggered: root.loadLobby() }

    // Play: Basecamp opens the game, or offers to install it (from the repositories you have).
    function play() {
        const g = root.cur
        if (!g) return
        root.touched()
        if (typeof logos === "undefined" || !logos || typeof logos.request !== "function") {
            root.launchMsg = "This Basecamp can't open apps from here: open " + g.name + " from the sidebar, or install it from the Package Manager."
            root.launchCol = root.cNeon
            return
        }
        root.launchMsg = "Opening " + g.name + "…"
        root.launchCol = root.cSub
        logos.request("basecamp.apps.launch", { app: g.app }, function (res) {
            if (res && res.ok) {
                root.launchMsg = "If " + g.name + " isn't installed, Basecamp offers to install it now. Not offered? It comes from a repository you haven't added: see below."
                root.launchCol = root.cSub
            } else {
                root.launchMsg = ({ cancelled: "Cancelled.", not_declared: "This Arcade build can't launch apps (it doesn't declare the intent).", unavailable: "Basecamp couldn't open it." })[res && res.error] || ("Couldn't open it: " + (res ? res.error : "no answer"))
                root.launchCol = root.cNeon
            }
        })
    }
    function addRepo() {
        root.touched()
        if (typeof logos === "undefined" || !logos || typeof logos.request !== "function") return
        logos.request("basecamp.repositories.manage", {}, function (res) {})
    }

    Timer { interval: 5000; repeat: true; triggeredOnStart: true; running: root.activeNow; onTriggered: root.load() }
    Timer {
        interval: 1000; repeat: true; running: root.activeNow
        onTriggered: {
            root.blink = 1 - root.blink
            root.idleSecs++
            if (root.attract && root.idleSecs % 7 === 0 && root.gamesList.length > 1) { const k = root.idleSecs; root.select(root.sel + 1); root.idleSecs = k }
        }
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; hoverEnabled: true; onPositionChanged: root.touched() }
    Keys.onPressed: function (e) {
        root.touched()
        if (chatField.activeFocus) { if (e.key === Qt.Key_Escape) { root.naming = false; root.forceActiveFocus() } e.accepted = true; return }   // typing in the lobby isn't playing
        if (e.key === Qt.Key_Down || e.key === Qt.Key_S) root.select(root.sel + 1)
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_W) root.select(root.sel - 1)
        else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) root.play()
        else return
        e.accepted = true
    }

    // ── the cabinet
    Rectangle { anchors.fill: parent; color: root.cNight }
    // a still starfield, drawn once
    Canvas {
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onPaint: {
            const c = getContext("2d"); c.reset()
            for (let i = 0; i < 160; i++) {
                const x = ((i * 7919) % 1009) / 1009 * width, y = ((i * 104729 + 31) % 997) / 997 * height
                c.fillStyle = i % 5 === 0 ? "#4a3f8a" : "#2c2458"; c.fillRect(x, y, i % 7 === 0 ? 3 : 2, i % 7 === 0 ? 3 : 2)
            }
        }
    }

    // marquee
    Rectangle {
        id: marquee
        x: 20; y: 16; width: root.width - 40; height: 74; radius: 6
        color: "#1a0f2e"; border.color: root.cNeon; border.width: 3
        Row {
            anchors.centerIn: parent
            spacing: 18
            Image { source: "../icon.png"; width: 48; height: 48; smooth: false; anchors.verticalCenter: parent.verticalCenter }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text { text: "LOGOS ARCADE"; color: root.cGold; font.family: root.mono; font.pixelSize: 34; font.bold: true; font.letterSpacing: 6 }
                Text {
                    text: root.attract ? (root.blink ? "PRESS ENTER TO PLAY" : " ") : "games on Logos · scores checked by every game's own rules"
                    color: root.attract ? root.cCyan : root.cSub; font.family: root.mono; font.pixelSize: 13; font.letterSpacing: 2
                }
            }
        }
    }

    // ── the game list
    ListView {
        id: list
        x: 20; y: marquee.y + marquee.height + 16
        width: 400; height: Math.min(root.gamesList.length * 102 - 10, (root.height - y - 44) * 0.55)
        spacing: 10
        clip: true
        model: root.gamesList.length
        delegate: Rectangle {
            required property int index
            readonly property var g: root.gamesList[index]
            readonly property bool picked: index === root.sel
            width: list.width; height: 92; radius: 6
            color: picked ? root.cPanelHi : root.cPanel
            border.color: picked ? root.cCyan : "#2e2656"; border.width: picked ? 2 : 1
            Row {
                anchors.fill: parent; anchors.margins: 12; spacing: 14
                Image { source: g ? root.img(g.id, "icon", g.icon) : ""; width: 64; height: 64; smooth: false; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    width: parent.width - 80; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                    Text { text: g ? g.name.toUpperCase() : ""; color: picked ? root.cGold : root.cText; font.family: root.mono; font.pixelSize: 17; font.bold: true; font.letterSpacing: 2 }
                    Text { text: g ? g.tagline : ""; color: root.cSub; font.pixelSize: 12; elide: Text.ElideRight; width: parent.width }
                    Text {
                        readonly property var best: g && g.board && g.board.top && g.board.top.length ? g.board.top[0] : null
                        text: best ? "★ " + root.fmtScore(g, best.score) + "  " + (best.name || "anonymous") : "no scores yet"
                        textFormat: Text.PlainText
                        color: best ? root.cGreen : root.cFaint; font.family: root.mono; font.pixelSize: 12
                    }
                }
            }
            MouseArea { anchors.fill: parent; onClicked: { root.touched(); root.select(index); root.forceActiveFocus() } onDoubleClicked: root.play() }
        }
    }
    Text {
        visible: root.gamesList.length === 0
        x: list.x; y: list.y
        text: "Loading the games…"; color: root.cSub; font.family: root.mono; font.pixelSize: 14
    }

    // ── the lobby
    Rectangle {
        x: list.x; y: list.y + Math.max(list.height, 30) + 12
        width: list.width; height: root.height - y - 44
        radius: 6; color: root.cPanel; border.color: "#2e2656"
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 12
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                Text { text: "LOBBY"; color: root.cNeon; font.family: root.mono; font.pixelSize: 14; font.bold: true; font.letterSpacing: 3 }
                Text {
                    Layout.fillWidth: true; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
                    text: !root.lobby ? "" : root.lobby.status !== "online" ? root.lobby.status : "public: anyone can read it"
                    textFormat: Text.PlainText
                    color: root.cFaint; font.pixelSize: 11
                }
            }
            ListView {
                id: chat
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true; spacing: 5
                model: root.lobby ? root.lobby.messages.length : 0
                delegate: Text {
                    required property int index
                    readonly property var m: root.lobby && root.lobby.messages[index] ? root.lobby.messages[index] : ({ name: "", tag: "", text: "", key: "", when: 0 })
                    width: chat.width
                    wrapMode: Text.Wrap
                    // Other people's words: escaped, never markup.
                    function esc(t) { return String(t).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;") }
                    textFormat: Text.StyledText
                    text: "<font color='" + (m.mine ? root.cGold : root.cCyan) + "'>" + esc(m.name || "anonymous") + "</font> <font color='" + root.cFaint + "'>" + esc(m.tag)
                        + " " + Qt.formatDateTime(new Date(m.when), new Date().toDateString() === new Date(m.when).toDateString() ? "hh:mm" : "d MMM hh:mm") + "</font>  " + esc(m.text) + (m.mine && !m.sent ? (m.error ? " <font color='" + root.cNeon + "'>(not delivered: " + esc(m.error) + ")</font>" : " <font color='" + root.cFaint + "'>(sending…)</font>") : "")
                    color: root.cText; font.pixelSize: 13
                    MouseArea { anchors.fill: parent; onClicked: { root.touched(); root.muteAsk = m.mine ? "" : m.key } }
                }
                Text {
                    visible: chat.count === 0
                    width: parent.width; wrapMode: Text.Wrap
                    text: root.lobby && root.lobby.status === "online" ? "Quiet so far. Say hello." : "Messages arrive over Logos Delivery once it's up."
                    color: root.cFaint; font.pixelSize: 12
                }
            }
            RowLayout {
                visible: root.muteAsk !== ""
                spacing: 10
                Text { text: "Hide everything from " + root.muteAsk.slice(0, 6) + "?"; color: root.cSub; font.pixelSize: 12; Layout.fillWidth: true }
                Text { text: "hide"; color: root.cNeon; font.pixelSize: 12; font.underline: true; MouseArea { anchors.fill: parent; anchors.margins: -6; onClicked: root.mute(root.muteAsk) } }
                Text { text: "no"; color: root.cCyan; font.pixelSize: 12; font.underline: true; MouseArea { anchors.fill: parent; anchors.margins: -6; onClicked: root.muteAsk = "" } }
            }
            Text { visible: root.lobbyErr !== ""; text: root.lobbyErr; textFormat: Text.PlainText; color: root.cNeon; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
            TextField {
                id: chatField
                Layout.fillWidth: true
                maximumLength: root.naming ? 24 : 280
                placeholderText: root.naming ? "your name, then Enter" : "say something, then Enter"
                placeholderTextColor: root.cFaint
                color: root.cText; font.pixelSize: 13
                background: Rectangle { color: "#0f0b20"; border.color: chatField.activeFocus ? root.cCyan : "#2e2656"; radius: 4 }
                onTextEdited: { root.touched(); root.lobbyErr = "" }
                onAccepted: root.say()
            }
            RowLayout {
                Layout.fillWidth: true
                Text { text: root.lobby ? "you: " + (root.lobby.name || "anonymous") + " " + root.lobby.tag : ""; textFormat: Text.PlainText; color: root.cFaint; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
                Text {
                    visible: !!(root.lobby && root.lobby.muted > 0)
                    text: root.lobby ? "show " + root.lobby.muted + " hidden" : ""; color: root.cCyan; font.pixelSize: 11; font.underline: true
                    MouseArea { anchors.fill: parent; anchors.margins: -5; onClicked: root.mute("") }
                }
                Text {
                    text: root.naming ? "cancel" : "change name"; color: root.cCyan; font.pixelSize: 11; font.underline: true
                    MouseArea { anchors.fill: parent; anchors.margins: -5; onClicked: { root.naming = !root.naming; chatField.text = root.naming && root.lobby ? root.lobby.name : ""; chatField.forceActiveFocus() } }
                }
            }
        }
    }

    // ── the selected game
    Rectangle {
        id: detail
        visible: !!root.cur
        x: list.x + list.width + 20; y: list.y
        width: root.width - x - 20; height: root.height - y - 44
        radius: 6; color: root.cPanel; border.color: "#2e2656"
        Flickable {
            anchors.fill: parent; anchors.margins: 18
            contentHeight: col.height; clip: true
            ColumnLayout {
                id: col
                width: parent.width
                spacing: 12
                RowLayout {
                    spacing: 16
                    Image { source: root.cur ? root.img(root.cur.id, "icon", root.cur.icon) : ""; Layout.preferredWidth: 112; Layout.preferredHeight: 112; smooth: false }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 6
                        Text { text: root.cur ? root.cur.name.toUpperCase() : ""; color: root.cGold; font.family: root.mono; font.pixelSize: 28; font.bold: true; font.letterSpacing: 3 }
                        Text { text: root.cur ? root.cur.tagline : ""; color: root.cText; font.pixelSize: 14; wrapMode: Text.Wrap; Layout.fillWidth: true }
                        Text {
                            visible: !!(root.cur && root.cur.membership)
                            text: "A WIN CAN CLAIM AN RLN MEMBERSHIP"
                            color: root.cCyan; font.family: root.mono; font.pixelSize: 11; font.letterSpacing: 1
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 18
                    ColumnLayout {
                        Layout.fillWidth: true; Layout.alignment: Qt.AlignTop
                        spacing: 12
                        Text { text: root.cur ? root.cur.blurb : ""; color: root.cSub; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
                        Text { text: root.cur ? "Controls: " + root.cur.controls : ""; color: root.cFaint; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                        LogosButton { text: "▶  PLAY"; onClicked: root.play() }
                        Text { text: "Enter plays · ↑↓ choose"; color: root.cFaint; font.pixelSize: 11 }
                    }
                    // the game's screen, as on the website's cabinets
                    Rectangle {
                        visible: root.curShot !== "" && root.img(root.curId, "shot", root.curShot) != ""
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: Math.min(560, col.width * 0.52)
                        Layout.preferredHeight: (Layout.preferredWidth - 16) * 9 / 16 + 16
                        color: "#0a0716"; radius: 10; border.color: "#3b2f70"; border.width: 2
                        Image { anchors.fill: parent; anchors.margins: 8; source: root.curShot !== "" ? root.img(root.curId, "shot", root.curShot) : ""; fillMode: Image.PreserveAspectCrop; smooth: true; asynchronous: true }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.play() }
                    }
                }
                Text { visible: root.launchMsg !== ""; text: root.launchMsg; color: root.launchCol; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }

                // high scores
                Item { height: 4 }
                Text {
                    text: "HIGH SCORES" + (root.cur && root.cur.score ? "  (" + root.cur.score.label + ")" : "")
                    color: root.cNeon; font.family: root.mono; font.pixelSize: 15; font.bold: true; font.letterSpacing: 3
                }
                Text {
                    visible: !root.board || !root.board.entries || root.board.entries.length === 0
                    text: root.board && root.board.status && root.board.status.indexOf("error") === 0 ? "Scores arrive over Logos Delivery: " + root.board.status
                        : "No scores yet: win a game and press Post score."
                    color: root.cFaint; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true
                }
                Repeater {
                    model: root.board && root.board.entries ? root.board.entries.length : 0
                    delegate: RowLayout {
                        required property int index
                        readonly property var e: root.board.entries[index]
                        Layout.fillWidth: true; spacing: 14
                        Text { text: (index + 1) + "."; color: index === 0 ? root.cGold : root.cSub; font.family: root.mono; font.pixelSize: 14; Layout.preferredWidth: 32 }
                        Text { text: (e.name || "anonymous"); textFormat: Text.PlainText; elide: Text.ElideRight; color: index === 0 ? root.cGold : root.cText; font.family: root.mono; font.pixelSize: 14; Layout.fillWidth: true }
                        Text { text: root.fmtScore(root.cur, e.score); color: index === 0 ? root.cGold : root.cGreen; font.family: root.mono; font.pixelSize: 14 }
                    }
                }
                Text {
                    visible: !!(root.board && (root.board.checked || root.board.refused))
                    text: root.board ? "checked " + (root.board.checked || 0) + " scores by replaying them, refused " + (root.board.refused || 0) : ""
                    color: root.cFaint; font.pixelSize: 11
                }

                // where it comes from
                Item { height: 4 }
                Text { text: "WHERE IT COMES FROM"; color: root.cNeon; font.family: root.mono; font.pixelSize: 13; font.bold: true; font.letterSpacing: 3 }
                Repeater {
                    model: root.cur && root.cur.repos ? root.cur.repos.length : 0
                    delegate: ColumnLayout {
                        required property int index
                        readonly property var r: root.cur.repos[index]
                        Layout.fillWidth: true; spacing: 2
                        Text { text: r.label; color: root.cText; font.pixelSize: 12 }
                        TextEdit { text: r.url; readOnly: true; selectByMouse: true; color: root.cCyan; font.family: root.mono; font.pixelSize: 11; wrapMode: TextEdit.WrapAnywhere; Layout.fillWidth: true }
                    }
                }
                RowLayout {
                    spacing: 12
                    LogosButton { text: "Add repository…"; onClicked: root.addRepo() }
                    Text { text: "If Play offers no install, add the repository above, then press Play again."; color: root.cFaint; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true }
                }
            }
        }
    }

    // footer
    Text {
        x: 20; y: root.height - 26
        text: root.dir ? "directory #" + root.dir.seq + " (" + root.dir.source + ")  ·  built on gamekit" + (root.lobby && root.lobby.rln ? "  ·  RLN: " + root.lobby.rln : "") : "built on gamekit"
        color: root.cFaint; font.pixelSize: 11
    }
}
