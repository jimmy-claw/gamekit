// Grassroots: a maze chase on gamekit. You're a small grassroots project hunted by Big Tech
// crawlers and Government patrols; you grow on community work, which is digested with proof of
// work before it counts. Win, then claim an RLN membership with the game.
//
// A thin view: grassroots_core runs the rules, the loop, the record, the proof of work and the
// check. While a game is on, the view asks for a frame about 30 times a second (at most two
// calls in flight) and sends the direction asked for; when it stops asking, the core pauses.
// Every core call is logos.callModuleAsync (never a blocking call in a view).
// The maze is drawn once per game; the work layer only when it changes.

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls

Item {
    id: root
    width: 1100
    height: 760
    focus: true

    function tok(v, fb) { return (v === undefined || v === null) ? fb : v }
    readonly property var pal: (typeof Theme !== "undefined" && Theme.palette) ? Theme.palette : ({})
    readonly property color cBg: tok(pal.background, "#121614")
    readonly property color cSurface: tok(pal.surface, "#1a201c")
    readonly property color cText: tok(pal.text, "#e8efe9")
    readonly property color cSub: tok(pal.textSecondary, "#a5b3a8")
    readonly property color cFaint: tok(pal.textTertiary, "#6f7d72")
    readonly property color cLine: tok(pal.borderHairline, "#2a332d")
    readonly property color cAccent: tok(pal.primary, "#ff7a3d")
    readonly property color cOk: tok(pal.success, "#5fbf7f")
    readonly property color cBad: tok(pal.error, "#ef6f6c")
    readonly property color cWall: "#2d4a36"
    readonly property color cWork: "#cfe8a0"
    readonly property color cMeetup: "#ffd25a"
    readonly property color cMe: "#7cc96a"
    readonly property color cCrawler: "#8e7dff"
    readonly property color cPatrol: "#e0605a"

    // ── core bridge
    readonly property string coreName: "grassroots_core"
    function callVia(method, args, cb) {
        if (typeof logos === "undefined" || logos === null || typeof logos.callModuleAsync !== "function") { if (cb) Qt.callLater(function () { cb("") }); return }
        try { logos.callModuleAsync(root.coreName, method, args || [], function (res) { if (cb) { try { cb(res) } catch (e) { console.warn("grassroots view: " + e) } } }, 30000) }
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

    // ── state
    property string screen: "start"      // start | starting | play | over
    property string message: ""
    property var info: null              // newGame's reply
    property var mz: null                // maze(): w, h, walls, home
    property var fr: null                // the last frame
    property string work: ""             // the work layer last drawn
    property int inFlight: 0
    property int seq: 0
    property int drawn: 0
    property int dir: 4                  // 0 up 1 right 2 down 3 left 4 stop
    property bool encryptKey: false
    property bool paused: false
    readonly property bool activeNow: Qt.application.state === Qt.ApplicationActive && root.visible
    readonly property var st: root.fr && root.fr.stats ? root.fr.stats : ({})
    readonly property var proofs: root.fr && root.fr.proofs ? root.fr.proofs : ({})
    readonly property var check: root.fr && root.fr.check ? root.fr.check : ({})

    function startGame(practice) {
        root.forceActiveFocus()
        root.screen = "starting"; root.message = ""; root.fr = null; root.mz = null; root.work = ""; root.dir = 4; root.paused = false
        callVia("newGame", [practice ? "{\"practice\":true}" : "{}"], function (raw) {
            var r = root.parse(raw)
            if (!r || !r.ok) { root.screen = "start"; root.message = (r && r.error) || "grassroots_core did not answer."; return }
            root.info = r
            callVia("maze", [r.gameId], function (raw2) {
                var m = root.parse(raw2)
                if (!m || !m.ok) { root.screen = "start"; root.message = "No maze: " + ((m && m.error) || "no answer"); return }
                root.mz = m
                walls.requestPaint()
                root.screen = "play"
                root.forceActiveFocus()
            })
        })
    }
    function giveUp() {
        if (!root.info || root.screen !== "play") return
        callVia("abandon", [root.info.gameId], null)
        root.screen = "over"; root.message = "You gave up."
    }
    function tick() {
        if (!root.info || root.inFlight >= 2) return
        const n = ++root.seq
        root.inFlight++
        const input = JSON.stringify({ dir: root.dir, encrypt: root.encryptKey })
        root.encryptKey = false
        callVia("frame", [root.info.gameId, input], function (raw) {
            root.inFlight--
            const f = root.parse(raw)
            if (!f || !f.ok || n < root.drawn) return
            root.drawn = n
            root.fr = f
            if (f.work !== root.work) { root.work = f.work; workLayer.requestPaint() }
            if (f.over && (!f.won || (f.check && f.check.state === "done"))) {
                root.screen = "over"
                root.message = f.won ? "" : (f.why === "time is up" ? "Time is up." : f.why)
            }
        })
    }
    Timer { interval: 33; repeat: true; running: (root.screen === "play" || (root.screen === "over" && root.fr && root.fr.won && root.check.state !== "done")) && !root.paused && root.activeNow; onTriggered: root.tick() }

    Keys.onPressed: function (e) {
        const k = e.key
        if (k === Qt.Key_Up || k === Qt.Key_W) root.dir = 0
        else if (k === Qt.Key_Right || k === Qt.Key_D) root.dir = 1
        else if (k === Qt.Key_Down || k === Qt.Key_S) root.dir = 2
        else if (k === Qt.Key_Left || k === Qt.Key_A) root.dir = 3
        else if (k === Qt.Key_Space) root.encryptKey = true
        else if (k === Qt.Key_P && root.screen === "play") root.paused = !root.paused
        else if (k === Qt.Key_Escape) root.giveUp()
        else if ((k === Qt.Key_Return || k === Qt.Key_Enter) && (root.screen === "start" || root.screen === "over")) root.startGame(false)
        else return
        e.accepted = true
    }

    Rectangle { anchors.fill: parent; color: root.cBg }

    // ── the city
    Item {
        id: board
        visible: root.mz !== null && (root.screen === "play" || root.screen === "over")
        readonly property int cw: root.mz ? root.mz.w : 29
        readonly property int ch: root.mz ? root.mz.h : 21
        readonly property real cell: Math.max(8, Math.floor(Math.min((root.width - 280) / cw, (root.height - 40) / ch)))
        width: cw * cell
        height: ch * cell
        x: 20
        y: Math.max(20, (root.height - height) / 2)

        Canvas {
            id: walls
            anchors.fill: parent
            onPaint: {
                const c = getContext("2d")
                c.reset()
                if (!root.mz) return
                const s = board.cell, w = root.mz.w, h = root.mz.h, m = root.mz.walls
                c.fillStyle = root.cWall
                for (let y = 0; y < h; y++)
                    for (let x = 0; x < w; x++)
                        if (m.charAt(y * w + x) === "1") c.fillRect(x * s + 1, y * s + 1, s - 2, s - 2)
                if (root.mz.home) { c.strokeStyle = root.cMe; c.lineWidth = 1; c.strokeRect(root.mz.home[0] * s + 2, root.mz.home[1] * s + 2, s - 4, s - 4) }
            }
            onWidthChanged: requestPaint()
        }
        Canvas {
            id: workLayer
            anchors.fill: parent
            onPaint: {
                const c = getContext("2d")
                c.reset()
                if (!root.mz || !root.work) return
                const s = board.cell, w = root.mz.w, h = root.mz.h, wk = root.work
                for (let y = 0; y < h; y++)
                    for (let x = 0; x < w; x++) {
                        const v = wk.charAt(y * w + x)
                        if (v === "1") { c.fillStyle = root.cWork; c.fillRect(x * s + s * 0.42, y * s + s * 0.42, s * 0.16, s * 0.16) }
                        else if (v === "3") { c.fillStyle = root.cMeetup; c.beginPath(); c.arc(x * s + s / 2, y * s + s / 2, s * 0.26, 0, Math.PI * 2); c.fill() }
                    }
            }
            onWidthChanged: requestPaint()
        }
        Repeater {
            model: root.fr && root.fr.hunters ? root.fr.hunters : []
            delegate: Rectangle {
                required property var modelData
                readonly property bool crawler: modelData[3] === "crawler"
                width: board.cell * 0.8; height: width
                x: modelData[0] * board.cell + board.cell * 0.1
                y: modelData[1] * board.cell + board.cell * 0.1
                radius: crawler ? width * 0.2 : width / 2
                color: crawler ? root.cCrawler : root.cPatrol
                border.width: modelData[4] === "chasing" ? 3 : 0
                border.color: "#ffffff"
                opacity: modelData[4] === "resting" ? 0.55 : 1
                Text { anchors.centerIn: parent; text: parent.crawler ? "T" : "G"; color: "#101010"; font.bold: true; font.pixelSize: parent.width * 0.5 }
            }
        }
        Rectangle {
            visible: !!(root.fr && root.fr.me)
            width: board.cell * 0.76; height: width; radius: width / 2
            x: root.fr && root.fr.me ? root.fr.me[0] * board.cell + board.cell * 0.12 : 0
            y: root.fr && root.fr.me ? root.fr.me[1] * board.cell + board.cell * 0.12 : 0
            color: root.cMe
            opacity: root.st.encrypt === "on" ? 0.35 : (root.st.cover ? 0.7 : 1)
            border.width: root.st.encrypt === "on" ? 2 : 0
            border.color: "#c8ffd0"
        }
        Rectangle {
            anchors.fill: parent
            visible: root.paused
            color: "#a0000000"
            Text { anchors.centerIn: parent; text: "Paused (P)"; color: root.cText; font.pixelSize: 24 }
        }
    }

    // ── the side panel
    ColumnLayout {
        visible: root.screen === "play" || root.screen === "over"
        x: board.x + board.width + 24
        y: board.y
        width: root.width - x - 20
        spacing: 10
        Text { text: "Grassroots"; color: root.cText; font.pixelSize: 22; font.bold: true }
        Text { text: root.info && root.info.claimable ? "Seeded from LEZ block " + root.info.beacon.id : "Practice game (not claimable)"; color: root.cFaint; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Text { text: "Digested work"; color: root.cSub; font.pixelSize: 13 }
        Rectangle {
            Layout.fillWidth: true; height: 14; radius: 7; color: root.cLine
            Rectangle { height: parent.height; radius: 7; color: root.cOk; width: parent.width * Math.min(1, (root.st.digested || 0) / Math.max(1, root.st.goal || 1)) }
        }
        Text { text: (root.st.digested || 0) + " / " + (root.st.goal || "?") + " chunks"; color: root.cText; font.pixelSize: 14 }
        Text { text: "Carrying: " + (root.st.stomach || 0) + " / " + (root.st.maxStomach || 0) + " chunks to digest" + (root.proofs.digesting ? "  (digesting…)" : ""); color: root.cSub; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Text { text: "Next chunk: " + (root.st.pieces || 0) + " / " + (root.st.chunk || 0) + " pieces of work"; color: root.cSub; font.pixelSize: 13 }
        Text {
            text: root.st.stomach >= root.st.maxStomach ? "Full: wait for digestion before picking up more." : ""
            visible: text !== ""; color: root.cAccent; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true
        }
        Text {
            text: "Encrypt (Space): " + ({ locked: "unlocks at " + root.st.encryptLevel + " chunks", ready: "ready", empty: "needs 3 pieces", on: "on: nobody sees you", rest: "recharging" }[root.st.encrypt] || "")
            color: root.st.encrypt === "ready" || root.st.encrypt === "on" ? root.cOk : root.cSub; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true
        }
        Text { text: "Time " + (root.fr ? root.fr.seconds : 0) + " s (a win needs at least " + (root.st.minSeconds || 0) + " s)  ·  caught " + (root.st.deaths || 0) + "×"; color: root.cFaint; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Text { text: "Proof of work: " + Math.round(root.proofs.hashRate || 0) + " tries/s"; color: root.cFaint; font.pixelSize: 12 }
        Item { height: 6 }
        Text { text: "■ T  Big Tech crawler: tracks where you were"; color: root.cCrawler; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Text { text: "● G  Government patrol: sees down corridors, then chases"; color: root.cPatrol; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Text { text: "▪ community work  ● meetup (worth 3)"; color: root.cWork; font.pixelSize: 12 }
        Text { text: "Arrows/WASD move · Space encrypt · P pause · Esc give up"; color: root.cFaint; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true }

        // ── the end
        ColumnLayout {
            visible: root.screen === "over"
            Layout.fillWidth: true
            spacing: 8
            Item { height: 8 }
            Text {
                text: root.fr && root.fr.won ? (root.check.state === "done" ? (root.check.result && root.check.result.ok ? "You won, and the game checks out." : "You won, but the check failed: " + (root.check.result ? root.check.result.reason : "?")) : "You won! Checking the game…") : root.message
                color: root.fr && root.fr.won ? root.cOk : root.cBad; font.pixelSize: 16; font.bold: true; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            Text {
                visible: !!(root.fr && root.fr.won && root.check.state === "done" && root.check.result && root.check.result.ok)
                text: root.info && root.info.claimable ? "Claiming an RLN membership with this win opens when our gifter moves to the v0.4 testnet." : "This was a practice game: it isn't seeded from a LEZ block, so it can't be claimed."
                color: root.cSub; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            LogosButton { text: "Play again"; onClicked: root.startGame(false) }
        }
    }

    // ── start
    ColumnLayout {
        visible: root.screen === "start" || root.screen === "starting"
        anchors.centerIn: parent
        width: Math.min(560, root.width - 80)
        spacing: 14
        Image { source: "../icon.png"; Layout.preferredWidth: 96; Layout.preferredHeight: 96; Layout.alignment: Qt.AlignHCenter; fillMode: Image.PreserveAspectFit }
        Text { text: "Grassroots"; color: root.cText; font.pixelSize: 32; font.bold: true; Layout.alignment: Qt.AlignHCenter }
        Text {
            text: "You're a small grassroots project in a city of corridors. Pick up community work to grow: every few pieces make a chunk, and a chunk counts once your machine has digested it (proof of work). Big Tech crawlers track where you've been; Government patrols see down straight corridors and give chase. Get caught and you lose what you carry and a quarter of what you've digested. Digest enough to win, then claim an RLN membership with the game."
            color: root.cSub; font.pixelSize: 14; wrapMode: Text.Wrap; Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 12
            LogosButton { text: root.screen === "starting" ? "Starting…" : "Play"; enabled: root.screen === "start"; onClicked: root.startGame(false) }
            LogosButton { text: "Practice"; enabled: root.screen === "start"; onClicked: root.startGame(true) }
        }
        Text { text: root.message; visible: root.message !== ""; color: root.cBad; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter }
        Text { text: "Built on gamekit, the Logos game SDK."; color: root.cFaint; font.pixelSize: 11; Layout.alignment: Qt.AlignHCenter }
    }
}
