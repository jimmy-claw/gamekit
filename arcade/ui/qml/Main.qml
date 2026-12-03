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
    property string selId: ""
    property string category: ""        // the filters: "" = every category
    property string search: ""
    property int order: 0               // 0 = the directory's order, 1 = A to Z, 2 = most scores
    property bool details: false        // the whole page about the selected game
    property var board: null            // leaderboard(selected)
    property string launchMsg: ""
    property color launchCol: cSub
    property int idleSecs: 0
    property int blink: 0
    readonly property var gamesList: root.dir && root.dir.games ? root.dir.games : []
    readonly property var categories: {
        const seen = []
        for (const g of root.gamesList) if (g.category && seen.indexOf(g.category) < 0) seen.push(g.category)
        return seen.sort()
    }
    // What the filters leave, in the chosen order.
    readonly property var shown: {
        const q = root.search.trim().toLowerCase()
        const l = root.gamesList.filter(function (g) {
            return (root.category === "" || g.category === root.category)
                && (q === "" || (g.name + " " + g.tagline + " " + (g.category || "")).toLowerCase().indexOf(q) >= 0)
        })
        if (root.order === 1) l.sort(function (a, b) { return a.name.localeCompare(b.name) })
        if (root.order === 2) l.sort(function (a, b) { return (b.board ? b.board.count : 0) - (a.board ? a.board.count : 0) })
        return l
    }
    readonly property int sel: { for (let i = 0; i < root.shown.length; i++) if (root.shown[i].id === root.selId) return i; return 0 }
    readonly property var cur: root.shown.length ? root.shown[root.sel] : null
    readonly property bool activeNow: Qt.application.state === Qt.ApplicationActive && root.visible
    readonly property bool attract: root.idleSecs >= 25

    property var dirRaw: ""
    function load() {
        call("games", [], function (raw) { 
            if (raw === root.dirRaw) return         // nothing new: don't redraw the cards
            const d = root.parse(raw); if (d && d.ok) { root.dirRaw = raw; root.dir = d }
        })
        if (root.cur) call("leaderboard", [root.cur.id], function (raw) { const b = root.parse(raw); if (b && b.ok && root.cur && b.game === root.cur.id) root.board = b })
    }
    function select(i) {
        if (!root.shown.length) return
        root.selId = root.shown[Math.max(0, Math.min(root.shown.length - 1, i))].id
    }
    onCurIdChanged: { root.board = null; root.launchMsg = ""; root.needShot(root.curId); root.load(); grid.positionViewAtIndex(root.sel, GridView.Contain) }
    function touched() { root.idleSecs = 0 }

    // ── the games' pictures, each asked for once, when its card is first seen
    property var shots: ({})
    property var asked: ({})
    function needShot(id) {
        if (id === "" || root.asked[id]) return
        root.asked[id] = true
        call("shot", [id], function (raw) {
            const r = root.parse(raw)
            if (!r || !r.ok || !root.dir) { delete root.asked[id]; return }
            const s = Object.assign({}, root.shots); s[id] = r.shot; root.shots = s
        })
    }
    function shotOf(id) { return id && root.shots[id] ? root.img(id, "shot", root.shots[id]) : "" }
    readonly property string curId: cur ? cur.id : ""
    readonly property int dirSeq: dir ? dir.seq : 0
    onDirSeqChanged: { asked = ({}); for (const id of Object.keys(shots)) needShot(id); needShot(curId) }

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
            const atEnd = chat.atYEnd || !root.lobby, y = chat.contentY
            root.lobbyRaw = now
            root.lobby = l
            Qt.callLater(function () { if (atEnd) root.chatEnd(); else chat.contentY = y })   // reading further up: stay there
        })
    }
    function chatEnd() { chat.positionViewAtEnd(); Qt.callLater(chat.positionViewAtEnd) }   // twice: the bubbles' heights are known after the first
    // A colour per writer, from their key's tag.
    function hue(tag) { let h = 0; for (const ch of String(tag)) h = (h * 31 + ch.charCodeAt(0)) % 997; return ["#4fe0ff", "#7cf07c", "#ff8ac4", "#b79bff", "#ffa35c", "#6fb4ff", "#5ff0c8"][h % 7] }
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
            if (r && r.ok) { chatField.text = ""; root.chatEnd() }
            root.loadLobby()
        })
    }
    function retry(id) {
        root.touched()
        call("lobbyRetry", [id], function (raw) { const r = root.parse(raw); root.lobbyErr = r && r.ok ? "" : ((r && r.error) || "not sent"); root.loadLobby() })
    }
    function netDetails() {
        const n = root.lobby && root.lobby.net ? root.lobby.net : ({})
        return "Delivery: " + n.light + ", " + n.text + "\nnode: " + n.node + ", version " + n.version + ", peers " + n.peers + ", others' messages in 10 minutes: " + n.heardLive + " live, " + n.late + " late, Store answered " + n.storeSecs + " s ago"
            + "\nRLN: " + (root.lobby ? root.lobby.rln : "") + "\n" + (n.log || []).join("\n")
    }
    property string copied: ""           // the message whose error was just copied
    TextEdit { id: clip; visible: false }
    function copy(id, text) { root.touched(); clip.text = text; clip.selectAll(); clip.copy(); root.copied = id; copiedFor.restart() }
    Timer { id: copiedFor; interval: 2000; onTriggered: root.copied = "" }
    function mute(key) { call("lobbyMute", [key], function (raw) { root.muteAsk = ""; root.loadLobby() }) }
    // Every second until the light is green, so it's seen at once.
    Timer { interval: root.lobby && root.lobby.net && root.lobby.net.light === "green" ? 3000 : 1000; repeat: true; triggeredOnStart: true; running: root.activeNow; onTriggered: root.loadLobby() }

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
    // Propose a game: WhisperBox opens the form the directory links, its answers are sealed to the form's
    // owners. The file opens the form at once, even when
    // the network no longer has it; the link brings what the file lacks. Basecamp itself offers to install WhisperBox when nothing installed can answer forms.
    readonly property string proposeUrl: root.dir && root.dir.proposeLink ? root.dir.proposeLink : ""
    property string proposeMsg: ""
    function propose() {
        root.touched()
        if (typeof logos === "undefined" || !logos || typeof logos.request !== "function") { root.proposeMsg = "This Basecamp can't open the form."; return }
        root.proposeMsg = "Opening the form…"
        logos.request("whisperbox.respond", root.dir.proposeForm ? { link: root.proposeUrl, form: root.dir.proposeForm } : { link: root.proposeUrl }, function (res) {
            if (res && res.ok) root.proposeMsg = res.data && res.data.submitted ? "Thank you! Your proposal is sent. WhisperBox shows when it has arrived." : ""
            else root.proposeMsg = ({ cancelled: "", timeout: "", unavailable: "The form opens in WhisperBox (Answer a Form). Install it, then press again." })[res && res.error] ?? "Couldn't open the form: " + (res ? res.error : "no answer")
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
            if (root.attract && root.idleSecs % 7 === 0 && !root.details && root.shown.length > 1) root.select((root.sel + 1) % root.shown.length)
        }
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.NoButton; hoverEnabled: true; onPositionChanged: root.touched() }
    Keys.onPressed: function (e) {
        root.touched()
        if (find.activeFocus) { if (e.key === Qt.Key_Escape) { find.text = ""; root.forceActiveFocus() } e.accepted = true; return }
        if (chatField.activeFocus) { if (e.key === Qt.Key_Escape) { root.naming = false; root.forceActiveFocus() } e.accepted = true; return }   // typing in the lobby isn't playing
        if (e.key === Qt.Key_Down || e.key === Qt.Key_S) root.select(root.sel + grid.columns)
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_W) root.select(root.sel - grid.columns)
        else if (e.key === Qt.Key_Right || e.key === Qt.Key_D) root.select(root.sel + 1)
        else if (e.key === Qt.Key_Left || e.key === Qt.Key_A) root.select(root.sel - 1)
        else if (e.key === Qt.Key_I) root.details = !root.details
        else if (e.key === Qt.Key_Slash) find.forceActiveFocus()
        else if (e.key === Qt.Key_Escape && root.details) root.details = false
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
        x: 16; y: 12; width: root.width - 32; height: 54; radius: 6
        color: "#1a0f2e"; border.color: root.cNeon; border.width: 3
        Image { id: logo; x: 12; source: "../icon.png"; width: 34; height: 34; smooth: false; anchors.verticalCenter: parent.verticalCenter }
        Text { id: title; anchors.left: logo.right; anchors.leftMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: "LOGOS ARCADE"; color: root.cGold; font.family: root.mono; font.pixelSize: 24; font.bold: true; font.letterSpacing: 4 }
        Text {
            anchors.left: title.right; anchors.right: parent.right; anchors.margins: 16; anchors.verticalCenter: parent.verticalCenter
            horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
            text: root.attract ? (root.blink ? "PRESS ENTER TO PLAY" : " ") : "scores checked by every game's own rules"
            color: root.attract ? root.cCyan : root.cSub; font.family: root.mono; font.pixelSize: 12
        }
    }

    // ── the games: filters, the cards, and a strip about the selected one
    readonly property int lobbyW: Math.max(320, Math.min(560, Math.round(width * 0.36)))
    readonly property real bodyY: marquee.y + marquee.height + 12
    Item {
        id: browser
        x: 16; y: root.bodyY
        width: root.width - root.lobbyW - 44; height: root.height - y - 34

        Item {
            id: filters
            width: parent.width; height: chips.visible ? chips.y + chips.height : proposeLink.visible ? 60 : 40
            TextField {
                id: find
                width: Math.min(300, parent.width * 0.5); height: 32
                placeholderText: "find a game  ( / )"; placeholderTextColor: root.cFaint
                color: root.cText; font.pixelSize: 13
                background: Rectangle { color: "#0f0b20"; border.color: find.activeFocus ? root.cCyan : "#2e2656"; radius: 4 }
                onTextChanged: { root.touched(); root.search = text }
                onAccepted: root.forceActiveFocus()
            }
            Text {
                anchors.right: parent.right; anchors.verticalCenter: find.verticalCenter
                text: root.shown.length + (root.shown.length === 1 ? " game" : " games") + "  ·  <u>" + ["featured first", "A to Z", "most scores"][root.order] + "</u>"
                textFormat: Text.StyledText; color: root.cSub; font.pixelSize: 12
                MouseArea { anchors.fill: parent; anchors.margins: -8; cursorShape: Qt.PointingHandCursor; onClicked: { root.touched(); root.order = (root.order + 1) % 3 } }
            }
            Text {
                id: proposeLink
                visible: root.proposeUrl !== ""
                y: 40; text: "+ propose a game"; color: root.cNeon; font.pixelSize: 13; font.underline: true
                MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: root.propose() }
            }
            Text {
                visible: proposeLink.visible && text !== ""
                anchors.left: proposeLink.right; anchors.leftMargin: 14; anchors.right: parent.right; y: 41
                text: root.proposeMsg; textFormat: Text.PlainText; elide: Text.ElideRight; color: root.cSub; font.pixelSize: 12
            }
            Flow {
                id: chips
                visible: root.categories.length > 1
                y: proposeLink.visible ? 66 : 40; width: parent.width; height: visible ? implicitHeight : 0; spacing: 6
                Repeater {
                    model: [""].concat(root.categories)
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool on: root.category === modelData
                        width: chip.implicitWidth + 20; height: 24; radius: 12
                        color: on ? root.cCyan : root.cPanel; border.color: on ? root.cCyan : "#3b2f70"
                        Text { id: chip; anchors.centerIn: parent; text: modelData || "All"; textFormat: Text.PlainText; color: on ? root.cNight : root.cSub; font.pixelSize: 12; font.bold: on }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.touched(); root.category = on ? "" : modelData; root.forceActiveFocus() } }
                    }
                }
            }
        }

        GridView {
            id: grid
            y: filters.height + 10
            width: parent.width; height: strip.y - y - 10
            clip: true; boundsBehavior: Flickable.StopAtBounds
            readonly property int columns: Math.max(2, Math.floor((width - 10) / 190))
            cellWidth: Math.floor((width - 10) / columns); cellHeight: Math.round((cellWidth - 10) * 0.5) + 62
            model: root.shown.length
            ScrollBar.vertical: ScrollBar { policy: grid.contentHeight > grid.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
            delegate: Item {
                id: card
                required property int index
                readonly property var g: root.shown[index] || null
                readonly property bool picked: index === root.sel
                readonly property string gid: g ? g.id : ""
                readonly property string pic: String(root.shotOf(gid))
                onGidChanged: root.needShot(gid)
                Component.onCompleted: root.needShot(gid)
                width: grid.cellWidth; height: grid.cellHeight
                Rectangle {
                    width: parent.width - 10; height: parent.height - 10; radius: 6
                    color: card.picked ? root.cPanelHi : root.cPanel
                    border.color: card.picked ? root.cCyan : "#2e2656"; border.width: card.picked ? 2 : 1
                    Rectangle {
                        id: screen
                        x: 4; y: 4; width: parent.width - 8; height: parent.height - 60; color: "#0a0716"; radius: 4; clip: true
                        Image { anchors.fill: parent; source: card.pic; visible: card.pic !== ""; fillMode: Image.PreserveAspectCrop; asynchronous: true }
                        Image { anchors.centerIn: parent; visible: card.pic === ""; source: card.g ? root.img(card.g.id, "icon", card.g.icon) : ""; width: 56; height: 56; smooth: false }
                    }
                    Column {
                        x: 10; anchors.top: screen.bottom; anchors.topMargin: 6; width: parent.width - 20; spacing: 3
                        Text { text: card.g ? card.g.name : ""; textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight; color: card.picked ? root.cGold : root.cText; font.family: root.mono; font.pixelSize: 14; font.bold: true }
                        Text {
                            readonly property var best: card.g && card.g.board && card.g.board.top && card.g.board.top.length ? card.g.board.top[0] : null
                            text: best ? "★ " + root.fmtScore(card.g, best.score) + "  " + (best.name || "anonymous") : "no scores yet"
                            textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight
                            color: best ? root.cGreen : root.cFaint; font.family: root.mono; font.pixelSize: 11
                        }
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: { root.touched(); root.select(card.index); root.forceActiveFocus() } onDoubleClicked: root.play() }
            }
            Text {
                visible: root.shown.length === 0
                text: root.gamesList.length ? "No game matches." : "Loading the games…"; color: root.cSub; font.family: root.mono; font.pixelSize: 14
            }
        }

        Rectangle {
            id: strip
            visible: !!root.cur
            width: parent.width; height: 150; y: parent.height - height
            radius: 6; color: root.cPanel; border.color: "#3b2f70"
            RowLayout {
                anchors.fill: parent; anchors.margins: 12; spacing: 16
                ColumnLayout {
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 3; spacing: 4
                    RowLayout {
                        spacing: 10
                        Image { source: root.cur ? root.img(root.cur.id, "icon", root.cur.icon) : ""; Layout.preferredWidth: 36; Layout.preferredHeight: 36; smooth: false }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 1
                            Text { text: root.cur ? root.cur.name.toUpperCase() : ""; textFormat: Text.PlainText; color: root.cGold; font.family: root.mono; font.pixelSize: 17; font.bold: true; font.letterSpacing: 2; elide: Text.ElideRight; Layout.fillWidth: true }
                            Text { text: root.cur ? [root.cur.category, root.cur.membership ? "a win can claim an RLN membership" : ""].filter(function (t) { return !!t }).join("  ·  ") : ""; textFormat: Text.PlainText; color: root.cCyan; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
                        }
                    }
                    Text { text: root.launchMsg !== "" ? root.launchMsg : root.cur ? root.cur.tagline : ""; textFormat: Text.PlainText; color: root.launchMsg !== "" ? root.launchCol : root.cText; font.pixelSize: 12; wrapMode: Text.Wrap; elide: Text.ElideRight; maximumLineCount: 3; Layout.fillWidth: true }
                    Item { Layout.fillHeight: true }
                    RowLayout {
                        spacing: 10
                        LogosButton { text: "▶  PLAY"; Layout.preferredWidth: 120; Layout.preferredHeight: 36; onClicked: root.play() }
                        LogosButton { text: "Details"; Layout.preferredWidth: 100; Layout.preferredHeight: 36; onClicked: { root.touched(); root.details = true } }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 2; spacing: 4
                    Text { text: "HIGH SCORES"; color: root.cNeon; font.family: root.mono; font.pixelSize: 12; font.bold: true; font.letterSpacing: 2 }
                    Repeater {
                        model: root.cur && root.cur.board && root.cur.board.top ? Math.min(4, root.cur.board.top.length) : 0
                        delegate: RowLayout {
                            required property int index
                            readonly property var e: root.cur && root.cur.board && root.cur.board.top[index] ? root.cur.board.top[index] : ({ name: "", score: 0 })
                            Layout.fillWidth: true; spacing: 8
                            Text { text: (index + 1) + ". " + (e.name || "anonymous"); textFormat: Text.PlainText; elide: Text.ElideRight; color: index === 0 ? root.cGold : root.cText; font.family: root.mono; font.pixelSize: 12; Layout.fillWidth: true }
                            Text { text: root.fmtScore(root.cur, e.score); textFormat: Text.PlainText; color: index === 0 ? root.cGold : root.cGreen; font.family: root.mono; font.pixelSize: 12 }
                        }
                    }
                    Text { visible: !(root.cur && root.cur.board && root.cur.board.top && root.cur.board.top.length); text: "none yet"; color: root.cFaint; font.pixelSize: 12 }
                    Item { Layout.fillHeight: true }
                }
            }
        }
    }

    // ── the lobby
    Rectangle {
        x: root.width - width - 16; y: root.bodyY
        width: root.lobbyW; height: root.height - y - 34
        radius: 6; color: root.cPanel; border.color: "#2e2656"
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 12
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                Text { text: "LOBBY"; color: root.cNeon; font.family: root.mono; font.pixelSize: 14; font.bold: true; font.letterSpacing: 3 }
                Text {
                    Layout.fillWidth: true; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
                    text: "public: anyone can read it"
                    textFormat: Text.PlainText
                    color: root.cFaint; font.pixelSize: 11
                }
            }
            // Does Delivery work? Green = yes, checked. Orange and red say what happens now, or what to do.
            Rectangle {
                id: netBox
                readonly property var net: root.lobby && root.lobby.net ? root.lobby.net : ({ light: "orange", text: "starting", fix: "" })
                readonly property bool good: net.light === "green"
                readonly property color col: good ? root.cGreen : net.light === "red" ? "#ff5050" : "#ffa030"
                Layout.fillWidth: true; Layout.preferredHeight: netCol.height + (good ? 2 : 14); radius: 5
                color: good ? "transparent" : "#0f0b20"; border.width: good ? 0 : 1; border.color: col
                Column {
                    id: netCol
                    x: netBox.good ? 0 : 8; width: parent.width - 2 * x; anchors.verticalCenter: parent.verticalCenter; spacing: 4
                    Row {
                        width: parent.width; spacing: 7
                        Rectangle { width: 10; height: 10; radius: 5; color: netBox.col; y: 3 }
                        Text { width: parent.width - 17; text: netBox.net.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: netBox.good ? root.cSub : root.cText; font.pixelSize: 12 }
                    }
                    Text { visible: text !== ""; width: parent.width; text: netBox.net.fix || ""; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: root.cSub; font.pixelSize: 11 }
                    Row {
                        visible: !netBox.good; spacing: 16
                        Text { text: "reconnect"; color: root.cCyan; font.pixelSize: 12; font.underline: true; MouseArea { anchors.fill: parent; anchors.margins: -5; cursorShape: Qt.PointingHandCursor; onClicked: { root.touched(); root.call("deliveryReconnect", [], function () { root.loadLobby() }) } } }
                        Text { text: root.copied === "net" ? "copied" : "copy details"; color: root.cCyan; font.pixelSize: 12; font.underline: true; MouseArea { anchors.fill: parent; anchors.margins: -5; cursorShape: Qt.PointingHandCursor; onClicked: root.copy("net", root.netDetails()) } }
                    }
                }
            }
            ListView {
                id: chat
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true; spacing: 3; cacheBuffer: 4000; boundsBehavior: Flickable.StopAtBounds
                model: root.lobby ? root.lobby.messages.length : 0
                ScrollBar.vertical: ScrollBar { policy: chat.contentHeight > chat.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff }
                // Yours on the right, everyone else's on the left under their name.
                delegate: Item {
                    id: line
                    required property int index
                    readonly property var none: ({ name: "", tag: "", text: "", key: "", when: 0, mine: false, sent: true, stored: true, late: false, error: "" })
                    readonly property var m: root.lobby && root.lobby.messages[index] ? root.lobby.messages[index] : none
                    readonly property var before: index > 0 && root.lobby && root.lobby.messages[index - 1] ? root.lobby.messages[index - 1] : none
                    readonly property bool first: before.key !== m.key || m.when - before.when > 300000
                    readonly property real inner: chat.width - 12
                    width: chat.width; height: bubble.y + bubble.height
                    Text {
                        id: who
                        visible: line.first
                        x: line.m.mine ? line.inner - width : 2; y: line.index ? 7 : 0; width: Math.min(implicitWidth, line.inner)
                        elide: Text.ElideRight; textFormat: Text.PlainText
                        text: (line.m.mine ? "you" : (line.m.name || "anonymous") + " " + line.m.tag) + "  " + Qt.formatDateTime(new Date(line.m.when), new Date().toDateString() === new Date(line.m.when).toDateString() ? "hh:mm" : "d MMM hh:mm")
                        color: line.m.mine ? root.cGold : root.hue(line.m.tag); font.pixelSize: 11
                    }
                    Rectangle {
                        id: bubble
                        y: line.first ? who.y + who.height + 2 : 0
                        x: line.m.mine ? line.inner - width : 0
                        width: Math.max(words.width, state.visible ? state.width : 0, again.visible ? again.width : 0) + 20; height: words.height + (state.visible ? state.height + 2 : 0) + (again.visible ? again.height + 4 : 0) + 12; radius: 9
                        color: line.m.mine ? "#4a3560" : root.cPanelHi
                        Text {
                            id: words
                            x: 10; y: 6; width: Math.min(implicitWidth, line.inner * 0.84 - 20)
                            text: line.m.text; textFormat: Text.PlainText   // other people's words: never markup
                            wrapMode: Text.Wrap; color: root.cText; font.pixelSize: 13
                        }
                        Text {
                            id: state
                            visible: !!line.m.mine
                            x: 10; y: words.y + words.height + 2; width: Math.min(implicitWidth, line.inner * 0.84 - 20)
                            text: line.m.error ? "not delivered: " + line.m.error : !line.m.sent ? "sending…" : line.m.stored ? "✓✓" : line.m.late ? "✓ sent, but the network doesn't have it yet" : "✓ sent"; textFormat: Text.PlainText
                            wrapMode: Text.Wrap; color: line.m.error ? root.cNeon : line.m.late ? root.cGold : line.m.stored ? root.cGreen : root.cFaint; font.pixelSize: 11
                        }
                    }
                    Row {
                        id: again
                        visible: state.visible && (!!line.m.error || !!line.m.late)
                        x: bubble.x + 10; y: bubble.y + bubble.height - height - 6; z: 1; spacing: 16
                        Text { text: "retry"; color: root.cCyan; font.pixelSize: 12; font.underline: true; MouseArea { anchors.fill: parent; anchors.margins: -5; cursorShape: Qt.PointingHandCursor; onClicked: root.retry(line.m.id) } }
                        Text { text: root.copied === line.m.id ? "copied" : "copy the error"; color: root.cCyan; font.pixelSize: 12; font.underline: true; MouseArea { anchors.fill: parent; anchors.margins: -5; cursorShape: Qt.PointingHandCursor; onClicked: root.copy(line.m.id, (line.m.error || state.text) + "\n" + root.netDetails()) } }
                    }
                    MouseArea { anchors.fill: bubble; onClicked: { root.touched(); root.muteAsk = line.m.mine ? "" : line.m.key } }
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

    // ── everything about the selected game, over the cards
    Rectangle {
        id: detail
        visible: root.details && !!root.cur
        x: browser.x; y: browser.y; width: browser.width; height: browser.height
        radius: 6; color: root.cPanel; border.color: "#2e2656"
        MouseArea { anchors.fill: parent; onWheel: function (w) { w.accepted = true } }   // not the cards beneath
        Flickable {
            anchors.fill: parent; anchors.margins: 18
            contentHeight: col.height; clip: true
            ColumnLayout {
                id: col
                width: parent.width
                spacing: 12
                RowLayout {
                    spacing: 16
                    Image { source: root.cur ? root.img(root.cur.id, "icon", root.cur.icon) : ""; Layout.preferredWidth: 72; Layout.preferredHeight: 72; smooth: false }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 6
                        Text { text: root.cur ? root.cur.name.toUpperCase() : ""; color: root.cGold; font.family: root.mono; font.pixelSize: 22; font.bold: true; font.letterSpacing: 3 }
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
                    }
                    // the game's screen, as on the website's cabinets
                    Rectangle {
                        visible: String(root.shotOf(root.curId)) !== ""
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: Math.min(560, col.width * 0.52)
                        Layout.preferredHeight: (Layout.preferredWidth - 16) * 9 / 16 + 16
                        color: "#0a0716"; radius: 10; border.color: "#3b2f70"; border.width: 2
                        Image { anchors.fill: parent; anchors.margins: 8; source: root.shotOf(root.curId); fillMode: Image.PreserveAspectCrop; smooth: true; asynchronous: true }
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
        LogosButton { anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 12; width: 150; height: 36; text: "Back to the games"; onClicked: { root.touched(); root.details = false; root.forceActiveFocus() } }
    }

    // footer
    Text {
        x: 16; y: root.height - 24; width: root.width - 32; elide: Text.ElideRight
        text: root.dir ? "directory #" + root.dir.seq + " (" + root.dir.source + ")  ·  built on gamekit" + (root.lobby && root.lobby.rln ? "  ·  RLN: " + root.lobby.rln : "") + "  ·  arrows choose, Enter plays, I details" : "built on gamekit"
        color: root.cFaint; font.pixelSize: 11
    }
}
