// Grassroots: a maze chase on gamekit. You're a small grassroots project hunted by Big Tech
// crawlers and Government patrols; you grow on community work, which is digested with proof of
// work before it counts. Win, then claim an RLN membership with the game.
//
// The view draws; grassroots_core runs the rules, the loop, the record, the proof of work and the
// check. GameShell.qml (vendored from gamekit) does the rest: start and end screens, the frame
// loop, pause and give-up, the side panel's common lines. The maze is drawn once per game; the
// work layer only when it changes.

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Logos.Theme
import Logos.Controls

GameShell {
    id: root
    width: 1100
    height: 760
    coreName: "grassroots_core"
    title: "Grassroots"
    unitName: "chunks"
    blurb: "You're a small grassroots project in a city of corridors. Pick up community work to grow: every few pieces make a chunk, and a chunk counts once your machine has digested it (proof of work). Big Tech crawlers (Google, Meta, Amazon…) track where you've been; governments from around the world (flags) patrol, see down straight corridors and give chase. Get caught and you lose what you carry and a quarter of what you've digested. Digest enough to win, then claim an RLN membership with the game."
    help: "Arrows/WASD move · Space encrypt · P pause · Esc give up"
    panelWidth: 300
    inputFn: function () { const e = root.encryptKey; root.encryptKey = false; return { dir: root.dir, encrypt: e } }
    keyFn: function (e, down) {
        if (!down) return false
        const k = e.key
        if (k === Qt.Key_Up || k === Qt.Key_W) root.dir = 0
        else if (k === Qt.Key_Right || k === Qt.Key_D) root.dir = 1
        else if (k === Qt.Key_Down || k === Qt.Key_S) root.dir = 2
        else if (k === Qt.Key_Left || k === Qt.Key_A) root.dir = 3
        else if (k === Qt.Key_Space) root.encryptKey = true
        else return false
        return true
    }
    prepareFn: function (info, done, fail) {
        root.mz = null; root.work = ""; root.dir = 4
        root.call("maze", [info.gameId], function (raw) {
            const m = root.parse(raw)
            if (!m || !m.ok) { fail("No maze: " + ((m && m.error) || "no answer")); return }
            root.mz = m
            walls.requestPaint()
            done()
        })
    }
    onFrame: function (f) { if (f.work !== root.work) { root.work = f.work; workLayer.requestPaint() } }

    readonly property color cLine: tok(pal.borderHairline, "#2a332d")
    readonly property color cAccent: tok(pal.primary, "#ff7a3d")
    readonly property color cWall: "#2d4a36"
    readonly property color cWork: "#cfe8a0"
    readonly property color cMeetup: "#ffd25a"
    readonly property color cMe: "#7cc96a"
    readonly property color cCrawler: "#8e7dff"
    readonly property color cPatrol: "#e0605a"

    property var mz: null                // maze(): w, h, walls, home
    property string work: ""             // the work layer last drawn
    property int dir: 4                  // 0 up 1 right 2 down 3 left 4 stop
    property bool encryptKey: false
    readonly property var st: root.fr && root.fr.stats ? root.fr.stats : ({})

    // ── who hunts you: Government patrols carry a flag from anywhere in the world, Big Tech crawlers
    // a company's mark. A new mix every game, from its id.
    readonly property var flags: [
        { n: "France", t: "v", c: ["#0055a4", "#ffffff", "#ef4135"] },
        { n: "Germany", t: "h", c: ["#000000", "#dd0000", "#ffce00"] },
        { n: "Italy", t: "v", c: ["#009246", "#ffffff", "#ce2b37"] },
        { n: "Russia", t: "h", c: ["#ffffff", "#0039a6", "#d52b1e"] },
        { n: "Japan", t: "disc", c: ["#ffffff", "#bc002d"] },
        { n: "Bangladesh", t: "disc", c: ["#006a4e", "#f42a41"] },
        { n: "Nigeria", t: "v", c: ["#008751", "#ffffff", "#008751"] },
        { n: "Ukraine", t: "h", c: ["#0057b7", "#ffd700"] },
        { n: "Poland", t: "h", c: ["#ffffff", "#dc143c"] },
        { n: "Indonesia", t: "h", c: ["#ff0000", "#ffffff"] },
        { n: "Colombia", t: "h", c: ["#fcd116", "#fcd116", "#003893", "#ce1126"] },
        { n: "Peru", t: "v", c: ["#d91023", "#ffffff", "#d91023"] },
        { n: "Ireland", t: "v", c: ["#169b62", "#ffffff", "#ff883e"] },
        { n: "Mali", t: "v", c: ["#14b53a", "#fcd116", "#ce1126"] },
        { n: "Netherlands", t: "h", c: ["#ae1c28", "#ffffff", "#21468b"] },
        { n: "Austria", t: "h", c: ["#ed2939", "#ffffff", "#ed2939"] },
        { n: "Estonia", t: "h", c: ["#0072ce", "#000000", "#ffffff"] },
        { n: "Thailand", t: "h", c: ["#a51931", "#f4f5f8", "#2d2a4a", "#2d2a4a", "#f4f5f8", "#a51931"] },
        { n: "China", t: "star", c: ["#de2910", "#ffde00"] },
        { n: "Vietnam", t: "starC", c: ["#da251d", "#ffff00"] },
        { n: "USA", t: "usa", c: ["#b22234", "#ffffff", "#3c3b6e"] },
        { n: "India", t: "india", c: ["#ff9933", "#ffffff", "#138808", "#000080"] },
        { n: "Brazil", t: "brazil", c: ["#009c3b", "#ffdf00", "#002776"] },
        { n: "United Kingdom", t: "uk", c: ["#012169", "#ffffff", "#c8102e"] },
        { n: "Canada", t: "canada", c: ["#ff0000", "#ffffff"] },
        { n: "Sweden", t: "nordic", c: ["#006aa7", "#fecc00"] },
        { n: "Switzerland", t: "swiss", c: ["#ff0000", "#ffffff"] },
        { n: "Turkey", t: "crescent", c: ["#e30a17", "#ffffff"] }
    ]
    readonly property var techs: [
        { n: "Google", t: "google" }, { n: "Meta", t: "meta" }, { n: "Apple", t: "apple" }, { n: "Amazon", t: "amazon" },
        { n: "Microsoft", t: "microsoft" }, { n: "X", t: "x" }, { n: "TikTok", t: "tiktok" }, { n: "YouTube", t: "youtube" }
    ]
    function pickFor(i, crawler) {
        const id = root.info && root.info.gameId ? root.info.gameId : "0"
        const seed = parseInt(id.substr(crawler ? 0 : 8, 8), 16) || 0
        const n = crawler ? root.techs.length : root.flags.length
        return (seed + i * (crawler ? 3 : 11)) % n   // steps coprime with the list sizes (8, 28): no repeats
    }
    function star(c, cx, cy, r, col) {
        c.fillStyle = col; c.beginPath()
        for (let k = 0; k < 10; k++) {
            const a = -Math.PI / 2 + k * Math.PI / 5, rr = k % 2 ? r * 0.4 : r
            if (k) c.lineTo(cx + rr * Math.cos(a), cy + rr * Math.sin(a)); else c.moveTo(cx + rr * Math.cos(a), cy + rr * Math.sin(a))
        }
        c.closePath(); c.fill()
    }
    function drawFlag(c, f, w, h) {
        if (!f) return
        const col = f.c
        if (f.t === "h") { for (let k = 0; k < col.length; k++) { c.fillStyle = col[k]; c.fillRect(0, h * k / col.length, w, h / col.length + 1) } }
        else if (f.t === "v") { for (let k = 0; k < col.length; k++) { c.fillStyle = col[k]; c.fillRect(w * k / col.length, 0, w / col.length + 1, h) } }
        else if (f.t === "disc") { c.fillStyle = col[0]; c.fillRect(0, 0, w, h); c.fillStyle = col[1]; c.beginPath(); c.arc(w * 0.47, h / 2, h * 0.3, 0, Math.PI * 2); c.fill() }
        else if (f.t === "star") { c.fillStyle = col[0]; c.fillRect(0, 0, w, h); root.star(c, w * 0.18, h * 0.28, h * 0.2, col[1]) }
        else if (f.t === "starC") { c.fillStyle = col[0]; c.fillRect(0, 0, w, h); root.star(c, w / 2, h / 2, h * 0.32, col[1]) }
        else if (f.t === "usa") {
            for (let k = 0; k < 7; k++) { c.fillStyle = k % 2 ? col[1] : col[0]; c.fillRect(0, h * k / 7, w, h / 7 + 1) }
            c.fillStyle = col[2]; c.fillRect(0, 0, w * 0.42, h * 4 / 7)
        }
        else if (f.t === "india") {
            for (let k = 0; k < 3; k++) { c.fillStyle = col[k]; c.fillRect(0, h * k / 3, w, h / 3 + 1) }
            c.strokeStyle = col[3]; c.lineWidth = Math.max(1, h * 0.04); c.beginPath(); c.arc(w / 2, h / 2, h * 0.13, 0, Math.PI * 2); c.stroke()
        }
        else if (f.t === "brazil") {
            c.fillStyle = col[0]; c.fillRect(0, 0, w, h)
            c.fillStyle = col[1]; c.beginPath(); c.moveTo(w * 0.08, h / 2); c.lineTo(w / 2, h * 0.1); c.lineTo(w * 0.92, h / 2); c.lineTo(w / 2, h * 0.9); c.closePath(); c.fill()
            c.fillStyle = col[2]; c.beginPath(); c.arc(w / 2, h / 2, h * 0.22, 0, Math.PI * 2); c.fill()
        }
        else if (f.t === "uk") {
            c.fillStyle = col[0]; c.fillRect(0, 0, w, h)
            c.strokeStyle = col[1]; c.lineWidth = h * 0.22; c.beginPath(); c.moveTo(0, 0); c.lineTo(w, h); c.moveTo(w, 0); c.lineTo(0, h); c.stroke()
            c.strokeStyle = col[2]; c.lineWidth = h * 0.08; c.beginPath(); c.moveTo(0, 0); c.lineTo(w, h); c.moveTo(w, 0); c.lineTo(0, h); c.stroke()
            c.fillStyle = col[1]; c.fillRect(w * 0.4, 0, w * 0.2, h); c.fillRect(0, h * 0.33, w, h * 0.34)
            c.fillStyle = col[2]; c.fillRect(w * 0.44, 0, w * 0.12, h); c.fillRect(0, h * 0.4, w, h * 0.2)
        }
        else if (f.t === "canada") {
            c.fillStyle = col[0]; c.fillRect(0, 0, w, h); c.fillStyle = col[1]; c.fillRect(w * 0.25, 0, w * 0.5, h)
            root.star(c, w / 2, h / 2, h * 0.3, col[0])
        }
        else if (f.t === "nordic") { c.fillStyle = col[0]; c.fillRect(0, 0, w, h); c.fillStyle = col[1]; c.fillRect(w * 0.3, 0, w * 0.14, h); c.fillRect(0, h * 0.42, w, h * 0.16) }
        else if (f.t === "swiss") { c.fillStyle = col[0]; c.fillRect(0, 0, w, h); c.fillStyle = col[1]; c.fillRect(w / 2 - h * 0.08, h * 0.2, h * 0.16, h * 0.6); c.fillRect(w / 2 - h * 0.3, h * 0.42, h * 0.6, h * 0.16) }
        else if (f.t === "crescent") {
            c.fillStyle = col[0]; c.fillRect(0, 0, w, h)
            c.fillStyle = col[1]; c.beginPath(); c.arc(w * 0.38, h / 2, h * 0.26, 0, Math.PI * 2); c.fill()
            c.fillStyle = col[0]; c.beginPath(); c.arc(w * 0.44, h / 2, h * 0.21, 0, Math.PI * 2); c.fill()
            root.star(c, w * 0.64, h / 2, h * 0.12, col[1])
        }
        c.strokeStyle = "#101010"; c.lineWidth = 1; c.strokeRect(0.5, 0.5, w - 1, h - 1)
    }
    // Simplified marks of the companies (drawn, not their logo files).
    function drawTech(c, t, w, h) {
        if (!t) return
        const r = Math.min(w, h) / 2, cx = w / 2, cy = h / 2
        const disc = function (col) { c.fillStyle = col; c.beginPath(); c.arc(cx, cy, r, 0, Math.PI * 2); c.fill() }
        const letter = function (txt, col, size) { c.fillStyle = col; c.font = "bold " + Math.round(r * size) + "px sans-serif"; c.textAlign = "center"; c.textBaseline = "middle"; c.fillText(txt, cx, cy + r * 0.05) }
        if (t.t === "google") {
            disc("#ffffff")
            const segs = [["#ea4335", -2.6, -0.9], ["#fbbc05", 2.2, 2.9], ["#34a853", 0.6, 2.2], ["#4285f4", -0.9, 0.6]]
            c.lineWidth = r * 0.3
            for (const sg of segs) { c.strokeStyle = sg[0]; c.beginPath(); c.arc(cx, cy, r * 0.55, sg[1], sg[2]); c.stroke() }
            c.fillStyle = "#4285f4"; c.fillRect(cx, cy - r * 0.13, r * 0.7, r * 0.26)
        } else if (t.t === "meta") {
            disc("#0866ff")
            c.strokeStyle = "#ffffff"; c.lineWidth = r * 0.16; c.beginPath()
            for (let k = 0; k <= 64; k++) {
                const a = k / 64 * Math.PI * 2, d = 1 + Math.sin(a) * Math.sin(a)
                const x = cx + r * 0.68 * Math.cos(a) / d, y = cy + r * 0.62 * Math.sin(a) * Math.cos(a) / d
                if (k) c.lineTo(x, y); else c.moveTo(x, y)
            }
            c.stroke()
        } else if (t.t === "apple") {
            disc("#2b2b2e")
            c.fillStyle = "#ffffff"
            c.beginPath(); c.arc(cx - r * 0.17, cy + r * 0.12, r * 0.33, 0, Math.PI * 2); c.arc(cx + r * 0.17, cy + r * 0.12, r * 0.33, 0, Math.PI * 2); c.fill()
            c.fillStyle = "#2b2b2e"; c.beginPath(); c.arc(cx + r * 0.58, cy + r * 0.02, r * 0.2, 0, Math.PI * 2); c.fill()
            c.fillStyle = "#ffffff"; c.beginPath(); c.ellipse(cx + r * 0.02, cy - r * 0.62, r * 0.22, r * 0.12); c.fill()
        } else if (t.t === "amazon") {
            disc("#131a22")
            letter("a", "#ffffff", 1.1)
            c.strokeStyle = "#ff9900"; c.lineWidth = r * 0.12; c.beginPath(); c.arc(cx, cy - r * 0.35, r * 0.75, Math.PI * 0.3, Math.PI * 0.7); c.stroke()
        } else if (t.t === "microsoft") {
            disc("#f3f3f3")
            const q = r * 0.42, g = r * 0.06
            c.fillStyle = "#f25022"; c.fillRect(cx - q - g, cy - q - g, q, q)
            c.fillStyle = "#7fba00"; c.fillRect(cx + g, cy - q - g, q, q)
            c.fillStyle = "#00a4ef"; c.fillRect(cx - q - g, cy + g, q, q)
            c.fillStyle = "#ffb900"; c.fillRect(cx + g, cy + g, q, q)
        } else if (t.t === "x") {
            disc("#000000")
            c.strokeStyle = "#ffffff"; c.lineWidth = r * 0.2; c.beginPath(); c.moveTo(cx - r * 0.42, cy - r * 0.45); c.lineTo(cx + r * 0.42, cy + r * 0.45); c.stroke()
            c.lineWidth = r * 0.08; c.beginPath(); c.moveTo(cx + r * 0.42, cy - r * 0.45); c.lineTo(cx - r * 0.42, cy + r * 0.45); c.stroke()
        } else if (t.t === "tiktok") {
            disc("#000000")
            const note = function (dx, dy, col) {
                c.fillStyle = col; c.beginPath(); c.arc(cx - r * 0.18 + dx, cy + r * 0.3 + dy, r * 0.22, 0, Math.PI * 2); c.fill()
                c.fillRect(cx - r * 0.02 + dx, cy - r * 0.55 + dy, r * 0.16, r * 0.85); c.fillRect(cx + dx, cy - r * 0.55 + dy, r * 0.38, r * 0.14)
            }
            note(-r * 0.06, -r * 0.04, "#25f4ee"); note(r * 0.06, r * 0.04, "#fe2c55"); note(0, 0, "#ffffff")
        } else if (t.t === "youtube") {
            c.fillStyle = "#ff0000"; c.beginPath()
            const x0 = cx - r, y0 = cy - r * 0.7, ww = 2 * r, hh = 1.4 * r, rr = r * 0.35
            c.moveTo(x0 + rr, y0); c.lineTo(x0 + ww - rr, y0); c.quadraticCurveTo(x0 + ww, y0, x0 + ww, y0 + rr); c.lineTo(x0 + ww, y0 + hh - rr)
            c.quadraticCurveTo(x0 + ww, y0 + hh, x0 + ww - rr, y0 + hh); c.lineTo(x0 + rr, y0 + hh); c.quadraticCurveTo(x0, y0 + hh, x0, y0 + hh - rr)
            c.lineTo(x0, y0 + rr); c.quadraticCurveTo(x0, y0, x0 + rr, y0); c.fill()
            c.fillStyle = "#ffffff"; c.beginPath(); c.moveTo(cx - r * 0.25, cy - r * 0.35); c.lineTo(cx + r * 0.4, cy); c.lineTo(cx - r * 0.25, cy + r * 0.35); c.closePath(); c.fill()
        }
    }
    // Names of this game's hunters, for the side panel.
    function hunterNames(crawler) {
        const out = []
        const hs = root.fr && root.fr.hunters ? root.fr.hunters : []
        for (let i = 0; i < hs.length; i++)
            if ((hs[i][3] === "crawler") === crawler) {
                const p = root.pickFor(i, crawler)
                const nm = crawler ? root.techs[p].n : root.flags[p].n
                if (out.indexOf(nm) < 0) out.push(nm)
            }
        return out.join(", ")
    }

    // ── the city
    Item {
        id: board
        visible: root.mz !== null
        readonly property int cw: root.mz ? root.mz.w : 29
        readonly property int ch: root.mz ? root.mz.h : 21
        readonly property real cell: Math.max(8, Math.floor(Math.min(root.stage.width / cw, root.stage.height / ch)))
        width: cw * cell
        height: ch * cell
        y: Math.max(0, (root.stage.height - height) / 2)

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
        // Hunters: one delegate per hunter for the whole game (the model is a count, so a frame
        // moves them without re-creating them); each paints its flag or icon once.
        Repeater {
            model: root.fr && root.fr.hunters ? root.fr.hunters.length : 0
            delegate: Item {
                id: hd
                required property int index
                readonly property var h: root.fr && root.fr.hunters && index < root.fr.hunters.length ? root.fr.hunters[index] : [0, 0, 4, "crawler", ""]
                readonly property bool crawler: h[3] === "crawler"
                readonly property int pick: root.pickFor(index, crawler)
                readonly property bool chasing: h[4] === "chasing"
                width: board.cell * (crawler ? 0.82 : 0.94); height: board.cell * (crawler ? 0.82 : 0.64)
                x: h[0] * board.cell + (board.cell - width) / 2
                y: h[1] * board.cell + (board.cell - height) / 2
                opacity: h[4] === "resting" ? 0.5 : 1
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: -3
                    radius: hd.crawler ? width / 2 : 4
                    color: "transparent"
                    border.width: hd.chasing ? 3 : 0
                    border.color: "#ffffff"
                }
                Canvas {
                    anchors.fill: parent
                    onWidthChanged: requestPaint()
                    onPaint: {
                        const c = getContext("2d")
                        c.reset()
                        if (hd.crawler) root.drawTech(c, root.techs[hd.pick], width, height)
                        else root.drawFlag(c, root.flags[hd.pick], width, height)
                    }
                }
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
    }

    panel: [
        Text { text: "Digested work"; color: root.cSub; font.pixelSize: 13 },
        Rectangle {
            Layout.fillWidth: true; height: 14; radius: 7; color: root.cLine
            Rectangle { height: parent.height; radius: 7; color: root.cOk; width: parent.width * Math.min(1, (root.st.digested || 0) / Math.max(1, root.st.goal || 1)) }
        },
        Text { text: (root.st.digested || 0) + " / " + (root.st.goal || "?") + " chunks"; color: root.cText; font.pixelSize: 14 },
        Text { text: "Carrying: " + (root.st.stomach || 0) + " / " + (root.st.maxStomach || 0) + " chunks to digest" + (root.proofs.digesting ? "  (digesting…)" : ""); color: root.cSub; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true },
        Text { text: "Next chunk: " + (root.st.pieces || 0) + " / " + (root.st.chunk || 0) + " pieces of work"; color: root.cSub; font.pixelSize: 13 },
        Text {
            text: root.st.stomach >= root.st.maxStomach ? "Full: wait for digestion before picking up more." : ""
            visible: text !== ""; color: root.cAccent; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true
        },
        Text {
            text: "Encrypt (Space): " + ({ locked: "unlocks at " + root.st.encryptLevel + " chunks", ready: "ready", empty: "needs 3 pieces", on: "on: nobody sees you", rest: "recharging" }[root.st.encrypt] || "")
            color: root.st.encrypt === "ready" || root.st.encrypt === "on" ? root.cOk : root.cSub; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true
        },
        Text { text: "Time " + (root.fr ? root.fr.seconds : 0) + " s (a win needs at least " + (root.st.minSeconds || 0) + " s)  ·  caught " + (root.st.deaths || 0) + "×"; color: root.cFaint; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true },
        Text { text: "Big Tech (logos) tracks where you were: " + root.hunterNames(true); color: root.cCrawler; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true },
        Text { text: "Governments (flags) see down corridors, then chase: " + root.hunterNames(false); color: root.cPatrol; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true },
        Text { text: "▪ community work  ● meetup (worth 3)"; color: root.cWork; font.pixelSize: 12 }
    ]
}
