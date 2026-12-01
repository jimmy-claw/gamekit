// Skyway: an 8-bit stunt racer on gamekit. A raised road made from the game seed: crests that
// throw you in the air, ramps over gaps, narrow bridges without rails. Every relay gate stamps
// your run; a stamp counts once your machine has proven it (proof of work), and a crash loses
// the stamps not yet proven. Collect them all to win, then claim an RLN membership with the race.
//
// A thin view: skyway_core runs the rules, the loop, the record, the proof of work and the check.
// While a race is on, the view asks for a frame about 30 times a second (at most two calls in
// flight) and sends the pedals and steering held; when it stops asking, the core pauses.
// Every core call is logos.callModuleAsync (never a blocking call in a view).
//
// The picture is drawn at 320x200 and scaled up without smoothing: the pixels are the style.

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
    readonly property color cText: tok(pal.text, "#e8efe9")
    readonly property color cSub: tok(pal.textSecondary, "#a5b3a8")
    readonly property color cFaint: tok(pal.textTertiary, "#6f7d72")
    readonly property color cOk: tok(pal.success, "#5fbf7f")
    readonly property color cBad: tok(pal.error, "#ef6f6c")

    // ── core bridge
    readonly property string coreName: "skyway_core"
    function callVia(method, args, cb) {
        if (typeof logos === "undefined" || logos === null || typeof logos.callModuleAsync !== "function") { if (cb) Qt.callLater(function () { cb("") }); return }
        try { logos.callModuleAsync(root.coreName, method, args || [], function (res) { if (cb) { try { cb(res) } catch (e) { console.warn("skyway view: " + e) } } }, 30000) }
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
    property var trk: null               // track()
    property var fr: null                // the last frame
    property int inFlight: 0
    property int seq: 0
    property int drawn: 0
    property bool kLeft: false
    property bool kRight: false
    property bool kGas: false
    property bool kBrake: false
    property bool paused: false
    readonly property bool activeNow: Qt.application.state === Qt.ApplicationActive && root.visible
    readonly property var st: root.fr && root.fr.stats ? root.fr.stats : ({})
    readonly property var proofs: root.fr && root.fr.proofs ? root.fr.proofs : ({})
    readonly property var check: root.fr && root.fr.check ? root.fr.check : ({})
    onActiveFocusChanged: if (!activeFocus) { kLeft = kRight = kGas = kBrake = false }

    // View-side effects (not part of the race): camera smoothing, the skyline's drift, banners.
    property real camY: 0
    property real skyShift: 0
    property real groundShift: 0
    property int lastStamps: 0
    property int lastCrashes: 0
    property string banner: ""
    property int bannerUntil: 0
    property int frameNo: 0

    function startGame(practice) {
        root.forceActiveFocus()
        root.screen = "starting"; root.message = ""; root.fr = null; root.trk = null; root.paused = false
        root.lastStamps = 0; root.lastCrashes = 0; root.banner = ""; root.camY = 0
        callVia("newGame", [practice ? "{\"practice\":true}" : "{}"], function (raw) {
            var r = root.parse(raw)
            if (!r || !r.ok) { root.screen = "start"; root.message = (r && r.error) || "skyway_core did not answer."; return }
            root.info = r
            callVia("track", [r.gameId], function (raw2) {
                var t = root.parse(raw2)
                if (!t || !t.ok) { root.screen = "start"; root.message = "No track: " + ((t && t.error) || "no answer"); return }
                root.prepTrack(t)
                root.trk = t
                root.screen = "play"
                root.say("GO!", 45)
                root.forceActiveFocus()
            })
        })
    }
    function giveUp() {
        if (!root.info || root.screen !== "play") return
        callVia("abandon", [root.info.gameId], null)
        root.screen = "over"; root.message = "You gave up."
    }
    function say(text, frames) { root.banner = text; root.bannerUntil = root.frameNo + frames }
    function tick() {
        if (!root.info || root.inFlight >= 2) return
        const n = ++root.seq
        root.inFlight++
        const input = JSON.stringify({ left: root.kLeft, right: root.kRight, gas: root.kGas, brake: root.kBrake })
        callVia("frame", [root.info.gameId, input], function (raw) {
            root.inFlight--
            const f = root.parse(raw)
            if (!f || !f.ok || n < root.drawn) return
            root.drawn = n
            root.frameNo++
            const s = f.stats || {}
            if ((s.crashes || 0) > root.lastCrashes) root.say((s.lastCrash || "crash").toUpperCase() + "!", 75)
            else if ((s.stamps || 0) + (s.queued || 0) > root.lastStamps && root.fr) root.say("GATE STAMPED", 28)
            root.lastCrashes = s.crashes || 0
            root.lastStamps = (s.stamps || 0) + (s.queued || 0)
            root.fr = f
            scr.requestPaint()
            if (f.over && (!f.won || (f.check && f.check.state === "done"))) {
                root.screen = "over"
                root.message = f.won ? "" : (f.why === "time is up" ? "Time is up." : f.why === "wrecked" ? "Your car is a wreck." : f.why)
            }
        })
    }
    Timer { interval: 33; repeat: true; running: (root.screen === "play" || (root.screen === "over" && root.fr && root.fr.won && root.check.state !== "done")) && !root.paused && root.activeNow; onTriggered: root.tick() }

    function key(e, down) {
        const k = e.key
        if (k === Qt.Key_Left || k === Qt.Key_A) root.kLeft = down
        else if (k === Qt.Key_Right || k === Qt.Key_D) root.kRight = down
        else if (k === Qt.Key_Up || k === Qt.Key_W) root.kGas = down
        else if (k === Qt.Key_Down || k === Qt.Key_S || k === Qt.Key_Space) root.kBrake = down
        else return false
        return true
    }
    Keys.onPressed: function (e) {
        if (e.isAutoRepeat) { e.accepted = true; return }
        const k = e.key
        if (root.key(e, true)) {}
        else if (k === Qt.Key_P && root.screen === "play") root.paused = !root.paused
        else if (k === Qt.Key_Escape) root.giveUp()
        else if ((k === Qt.Key_Return || k === Qt.Key_Enter) && (root.screen === "start" || root.screen === "over")) root.startGame(false)
        else return
        e.accepted = true
    }
    Keys.onReleased: function (e) { if (!e.isAutoRepeat && root.key(e, false)) e.accepted = true }

    // ── the track, prepared once per race
    property var segCurve: []
    property var segH: []
    property var segFlags: []
    property var warnGap: []     // segments with a jump sign
    function prepTrack(t) {
        const n = t.curve.length
        const warn = []
        for (let i = 0; i < n; i++) warn.push(0)
        for (let i = 0; i < n; i++)
            if ((t.flags[i] & 16) && !(t.flags[(i + n - 1) % n] & 16))   // a ramp starts: signs before it
                for (const k of [5, 9, 13]) warn[(i - k + n) % n] = 1
        root.segCurve = t.curve; root.segH = t.h; root.segFlags = t.flags; root.warnGap = warn
    }

    // ── the 3x5 pixel font
    readonly property var font35: ({
        "0": [7,5,5,5,7], "1": [2,6,2,2,7], "2": [7,1,7,4,7], "3": [7,1,3,1,7], "4": [5,5,7,1,1], "5": [7,4,7,1,7], "6": [7,4,7,5,7],
        "7": [7,1,1,2,2], "8": [7,5,7,5,7], "9": [7,5,7,1,7], "A": [2,5,7,5,5], "B": [6,5,6,5,6], "C": [3,4,4,4,3], "D": [6,5,5,5,6],
        "E": [7,4,6,4,7], "F": [7,4,6,4,4], "G": [3,4,5,5,3], "H": [5,5,7,5,5], "I": [7,2,2,2,7], "J": [1,1,1,5,2], "K": [5,5,6,5,5],
        "L": [4,4,4,4,7], "M": [5,7,7,5,5], "N": [6,5,5,5,5], "O": [2,5,5,5,2], "P": [6,5,6,4,4], "Q": [2,5,5,6,3], "R": [6,5,6,5,5],
        "S": [3,4,2,1,6], "T": [7,2,2,2,2], "U": [5,5,5,5,7], "V": [5,5,5,5,2], "W": [5,5,7,7,5], "X": [5,5,2,5,5], "Y": [5,5,2,2,2],
        "Z": [7,1,2,4,7], " ": [0,0,0,0,0], ".": [0,0,0,0,2], "/": [1,1,2,4,4], ":": [0,2,0,2,0], "-": [0,0,7,0,0], "!": [2,2,2,0,2],
        "%": [5,1,2,4,5], "+": [0,2,7,2,0], "<": [1,2,4,2,1], ">": [4,2,1,2,4], "'": [2,2,0,0,0], "?": [7,1,3,0,2]
    })
    function textW(s, px) { return s.length * 4 * px - px }
    function text(c, s, x, y, px, col, shadow) {
        s = String(s).toUpperCase()
        if (shadow) root.text(c, s, x + px, y + px, px, shadow, null)
        c.fillStyle = col
        for (let i = 0; i < s.length; i++) {
            const g = root.font35[s[i]] || root.font35["?"]
            for (let r = 0; r < 5; r++) {
                const b = g[r]
                if (b & 4) c.fillRect(x + i * 4 * px, y + r * px, px, px)
                if (b & 2) c.fillRect(x + (i * 4 + 1) * px, y + r * px, px, px)
                if (b & 1) c.fillRect(x + (i * 4 + 2) * px, y + r * px, px, px)
            }
        }
    }
    function textC(c, s, y, px, col, shadow) { root.text(c, s, Math.round((rw - root.textW(String(s), px)) / 2), y, px, col, shadow) }

    // ── the picture
    readonly property int rw: 320
    readonly property int rh: 200
    readonly property real fproj: 144            // projection: screen px per world unit at depth 1
    readonly property real horizon: 86
    readonly property real camH: 6800        // the camera above the car
    readonly property real camBack: 12288    // the camera behind the car (3 segments)
    readonly property int drawDist: 64
    readonly property var sky: ["#1b1f4a", "#24266a", "#3a2a7e", "#5a3088", "#86398b", "#b2477f", "#d85a70", "#ee7a62", "#f9a25a"]

    function quad(c, x1, y1, w1, x2, y2, w2, col) {
        c.fillStyle = col
        c.beginPath(); c.moveTo(x1 - w1, y1); c.lineTo(x1 + w1, y1); c.lineTo(x2 + w2, y2); c.lineTo(x2 - w2, y2); c.closePath(); c.fill()
    }
    function poly(c, pts, col) {
        c.fillStyle = col
        c.beginPath(); c.moveTo(pts[0], pts[1])
        for (let i = 2; i < pts.length; i += 2) c.lineTo(pts[i], pts[i + 1])
        c.closePath(); c.fill()
    }

    function paint(c) {
        c.fillStyle = "#000000"; c.fillRect(0, 0, rw, rh)
        const t = root.trk, f = root.fr
        if (!t || !f || !f.car) return
        const car = f.car, SEG = t.seg, n = t.curve.length, L = n * SEG
        // Camera: behind the car, smoothed in height (a jump lifts the car before the camera follows).
        const target = car.y + root.camH
        if (Math.abs(target - root.camY) > 40000 || root.camY === 0) root.camY = target
        else root.camY += (target - root.camY) * 0.3
        const camY = root.camY, camX = car.x
        const camZ = car.z - root.camBack
        const baseSeg = Math.floor(camZ / SEG)
        const frac = (camZ - baseSeg * SEG) / SEG
        const curveHere = t.curve[((Math.floor(car.z / SEG) % n) + n) % n]
        root.skyShift = root.skyShift + curveHere * car.v * 0.00045

        // Sky, sun, skyline.
        const hz = root.horizon
        for (let i = 0; i < root.sky.length; i++) { c.fillStyle = root.sky[i]; c.fillRect(0, Math.floor(hz * i / root.sky.length), rw, Math.ceil(hz / root.sky.length) + 1) }
        const sunX = (((240 - root.skyShift * 0.25) % 400) + 400) % 400 - 40
        c.fillStyle = "#ffd76a"
        for (let y = -22; y <= 0; y++) {
            if (y > -9 && (y & 1)) continue
            const w = Math.sqrt(22 * 22 - y * y)
            c.fillRect(Math.round(sunX - w), hz - 6 + y, Math.round(w * 2), 1)
        }
        c.fillStyle = "#2c2150"
        for (let x = 0; x < rw; x += 4) {
            const k = Math.floor((x + root.skyShift) / 4)
            const hh = 6 + ((k * 37) % 11) + (((k * 13) % 7) > 4 ? 6 : 0)
            c.fillRect(x, hz - hh, 4, hh)
        }
        c.fillStyle = "#1a1438"
        for (let x = 0; x < rw; x += 2) {
            const k = Math.floor((x + root.skyShift * 2) / 2)
            const hh = 2 + ((k * 7) % 5)
            c.fillRect(x, hz - hh, 2, hh)
        }
        // The ground, far below: fields that move with you (and slide sideways in the bends).
        root.groundShift += curveHere * car.v * 0.6
        c.fillStyle = "#1f3d2a"; c.fillRect(0, hz, rw, rh - hz)
        const GD = 24000, FW = 48000, fieldCols = ["#1f3d2a", "#2a5233", "#3b5e2b", "#4a6a30", "#5c6b2e", "#26482f"]
        const j0 = Math.floor(camZ / GD), off = root.groundShift - camX
        for (let j = 80; j >= 0; j--) {
            const zn = (j0 + j) * GD - camZ, zf = zn + GD
            if (zf <= 500) continue
            const yN = Math.min(rh, hz + camY * root.fproj / Math.max(zn, 500)), yF = hz + camY * root.fproj / zf
            if (yF >= rh) continue
            const sc = root.fproj / Math.max(500, (Math.max(zn, 500) + zf) / 2)
            const k0 = Math.floor((-rw / 2 / sc - off) / FW), k1 = Math.ceil((rw / 2 / sc - off) / FW)
            if (k1 - k0 > 48) continue
            for (let k = k0; k <= k1; k++) {
                const hsh = ((((j0 + j) * 73856093) ^ (k * 19349663)) >>> 0) % fieldCols.length
                c.fillStyle = fieldCols[hsh]
                const x0 = Math.floor(rw / 2 + (k * FW + off) * sc)
                c.fillRect(x0, Math.floor(yF), Math.ceil(FW * sc) + 1, Math.ceil(yN - yF) + 1)
            }
        }

        // Project the road: centre lines accumulate the bends (relative to the road at the car).
        const P = []
        let xo = 0, dx = 0
        for (let i = 0; i <= drawDist + 1; i++) {
            const si = (((baseSeg + i) % n) + n) % n
            P.push({ si: si, xo: xo, z: (baseSeg + i) * SEG - camZ })
            const cv = t.curve[si] * 80
            if (i === 0) { dx = cv * (1 - frac); xo = -dx * frac } else { xo += dx; dx += cv }
        }
        // The road's centre where the car is (3 segments + frac ahead): the camera looks along it.
        const carI = Math.floor(root.camBack / SEG + frac)
        const cf = root.camBack / SEG + frac - carI
        const xoCar = P[carI].xo + (P[carI + 1].xo - P[carI].xo) * cf
        const hOf = function (i) { return t.h[P[i].si] }
        const proj = function (i, x, y) {
            const z = Math.max(P[i].z, 1)
            const s = root.fproj / z
            return [rw / 2 + (x + P[i].xo - xoCar - camX) * s, hz - (y - camY) * s, s]
        }
        const projAt = function (zz, x, y) {   // any point at depth zz (for the car's shadow)
            const s = root.fproj / Math.max(zz, 1)
            return [rw / 2 + (x - camX) * s, hz - (y - camY) * s, s]
        }
        const nextGate = t.gates[f.stats.nextGate || 0]
        // Far to near: later (nearer) pieces cover the further ones.
        for (let i = drawDist; i >= 0; i--) {
            const a = P[i], b = P[i + 1]
            if (b.z <= 300) continue
            const fl = t.flags[a.si]
            const half = (fl & 4) ? t.narrowHalf : t.half
            const h1 = hOf(i), h2 = t.h[b.si]
            const z1 = Math.max(a.z, 300)
            const s1 = root.fproj / z1, s2 = root.fproj / b.z
            const x1 = rw / 2 + (a.xo - xoCar - camX) * s1, x2 = rw / 2 + (b.xo - xoCar - camX) * s2
            const y1 = hz - (h1 - camY) * s1, y2 = hz - (h2 - camY) * s2
            const dark = ((a.si >> 1) & 1) === 1
            if (!(fl & 2)) {
                // Pillars down to the ground (every fourth segment).
                if (a.si % 4 === 0) {
                    const pw = 1400 * s1, gy = hz + camY * s1
                    c.fillStyle = "#6b6b7a"; c.fillRect(x1 - pw, y1, pw * 2, gy - y1)
                    c.fillStyle = "#4a4a58"; c.fillRect(x1 + pw * 0.3, y1, pw * 0.7, gy - y1)
                }
                // The deck's underside and side, then the road on top.
                root.quad(c, x1, y1 + 1500 * s1, half * s1 * 1.02, x2, y2 + 1500 * s2, half * s2 * 1.02, "#2a2a36")
                let col = (fl & 4) ? (dark ? "#7a5634" : "#8c6440") : (dark ? "#4c4c5a" : "#575766")
                if ((fl & 16)) col = (a.si & 1) ? "#e0b020" : "#c0581c"
                root.quad(c, x1, y1, half * s1, x2, y2, half * s2, col)
                if (!(fl & 20) && dark) root.quad(c, x1, y1, 220 * s1, x2, y2, 220 * s2, "#d8d8e0")   // centre dashes
                if (fl & 4) {   // planks
                    c.fillStyle = "#5e4026"; c.fillRect(Math.min(x1 - half * s1, x2 - half * s2), y2, Math.abs(half * s1 * 2), Math.max(1, (y1 - y2) * 0.2))
                }
                if (fl & 1) {   // rails
                    const rh1 = 700 * s1, rh2 = 700 * s2
                    const rc = dark ? "#e23b3b" : "#f2f2f2"
                    for (const sd of [-1, 1]) {
                        const ex1 = x1 + sd * half * s1, ex2 = x2 + sd * half * s2
                        root.poly(c, [ex1, y1, ex2, y2, ex2, y2 - rh2, ex1, y1 - rh1], rc)
                    }
                } else if (!(fl & 4)) {   // no rails: a hazard edge
                    for (const sd of [-1, 1]) {
                        const ex1 = x1 + sd * half * s1, ex2 = x2 + sd * half * s2
                        root.poly(c, [ex1, y1, ex2, y2, ex2 - sd * 400 * s2, y2, ex1 - sd * 400 * s1, y1], dark ? "#ffd040" : "#26262c")
                    }
                }
            } else {
                // A gap: the far edge's face, so you can see where the landing is.
                const nfl = t.flags[b.si]
                if (!(nfl & 2)) root.quad(c, x2, y2 + 1500 * s2, half * s2, x2, y2, half * s2, "#3a3a48")
            }
            // Signs: chevrons outside hard bends, jump boards before ramps.
            const cv = t.curve[a.si]
            if (Math.abs(cv) >= 3 && a.si % 3 === 0 && !(fl & 2)) {
                const sd = cv > 0 ? -1 : 1   // the outside of the bend
                const sx = x1 + sd * (half + 2600) * s1, sw = 1400 * s1, sh = 1400 * s1
                c.fillStyle = "#101010"; c.fillRect(sx - sw * 0.1, y1 - sh * 1.6, sw * 0.2, sh * 1.6)
                c.fillStyle = "#ffd040"; c.fillRect(sx - sw, y1 - sh * 2.6, sw * 2, sh)
                c.fillStyle = "#101010"
                const ax = sx + (cv > 0 ? -sw * 0.4 : sw * 0.4), dir = cv > 0 ? 1 : -1
                root.poly(c, [ax, y1 - sh * 2.5, ax + dir * sw * 0.7, y1 - sh * 2.1, ax, y1 - sh * 1.7], "#101010")
            }
            if (root.warnGap[a.si]) {
                for (const sd of [-1, 1]) {
                    const sx = x1 + sd * (half + 2600) * s1, sw = 1600 * s1
                    c.fillStyle = "#101010"; c.fillRect(sx - sw * 0.08, y1 - sw * 1.5, sw * 0.16, sw * 1.5)
                    c.fillStyle = "#e23b3b"; root.poly(c, [sx, y1 - sw * 3.2, sx + sw, y1 - sw * 1.5, sx - sw, y1 - sw * 1.5], "#e23b3b")
                    c.fillStyle = "#ffffff"; root.poly(c, [sx, y1 - sw * 2.8, sx + sw * 0.65, y1 - sw * 1.75, sx - sw * 0.65, y1 - sw * 1.75], "#ffffff")
                    c.fillStyle = "#101010"; c.fillRect(sx - sw * 0.08, y1 - sw * 2.55, sw * 0.16, sw * 0.5); c.fillRect(sx - sw * 0.08, y1 - sw * 1.95, sw * 0.16, sw * 0.14)
                }
            }
            // Relay gates: an arch; the next one blinks green, the start line is checkered.
            if ((fl & 8) && a.z > root.camBack) {
                const gx = (half + 900) * s1, gh = 9000 * s1, pw = Math.max(1, 500 * s1)
                const isNext = a.si === nextGate
                const pc = isNext ? ((root.frameNo >> 3) & 1 ? "#7cf07c" : "#2fa84f") : "#3a6aa8"
                c.fillStyle = pc
                c.fillRect(x1 - gx - pw, y1 - gh, pw * 2, gh); c.fillRect(x1 + gx - pw, y1 - gh, pw * 2, gh)
                const bh = 1800 * s1
                if (a.si === t.gates[0]) {
                    const cells = 12, cw = (gx * 2 + pw * 2) / cells
                    for (let k = 0; k < cells; k++) for (let r = 0; r < 2; r++) {
                        c.fillStyle = (k + r) & 1 ? "#101010" : "#f2f2f2"
                        c.fillRect(x1 - gx - pw + k * cw, y1 - gh + r * bh / 2, cw + 0.5, bh / 2 + 0.5)
                    }
                } else { c.fillStyle = pc; c.fillRect(x1 - gx - pw, y1 - gh, gx * 2 + pw * 2, bh) }
                if (s1 > 0.003) root.textC2(c, a.si === t.gates[0] ? "START" : "RELAY", x1, y1 - gh + bh * 0.2, Math.max(1, Math.round(bh / 8)), "#101010")
            }
        }

        // The car (and its shadow in the air).
        const cz = root.camBack
        const cp = projAt(cz, car.x, car.y)
        if (car.air) {
            const sp = projAt(cz, car.x, car.ground)
            if (sp[1] > cp[1] + 2 && sp[1] < rh) { c.fillStyle = "rgba(0,0,0,0.45)"; c.fillRect(Math.round(sp[0] - 15), Math.round(sp[1] - 2), 30, 3) }
        }
        const blink = car.crane > 0 && ((root.frameNo >> 2) & 1)
        if (!blink) root.drawCar(c, Math.round(cp[0]), Math.round(cp[1]), car.steer, car.air, f.stats.damage || 0, f.stats.scrape)

        // HUD.
        const s = f.stats
        const kmh = Math.round(car.v * 240 / 1152)
        c.fillStyle = "rgba(10,10,20,0.55)"; c.fillRect(0, 0, rw, 15)
        root.text(c, ("   " + kmh).slice(-3) + " KM/H", 4, 5, 1, "#ffffff", null)
        root.text(c, "LAP " + Math.min(s.lap || 1, s.laps || 3) + "/" + (s.laps || 3), 62, 5, 1, "#ffd040", null)
        const sec = f.seconds || 0
        root.text(c, Math.floor(sec / 60) + ":" + ("0" + (sec % 60)).slice(-2), 112, 5, 1, "#ffffff", null)
        root.text(c, "STAMPS " + (s.stamps || 0) + "/" + (s.goal || 0), 146, 5, 1, "#7cf07c", null)
        for (let k = 0; k < (s.queued || 0); k++) { c.fillStyle = ((root.frameNo >> 2) + k) & 1 ? "#ffd040" : "#7a6420"; c.fillRect(214 + k * 6, 5, 4, 5) }
        root.text(c, "DMG", 246, 5, 1, "#ff8080", null)
        c.fillStyle = "#30303a"; c.fillRect(262, 5, 52, 5)
        const dmg = (s.damage || 0) / (s.wreck || 1000)
        c.fillStyle = dmg > 0.7 ? "#ff4040" : dmg > 0.4 ? "#ffa040" : "#7cf07c"; c.fillRect(262, 5, Math.round(52 * dmg), 5)
        // Speedo bar.
        c.fillStyle = "#30303a"; c.fillRect(4, rh - 8, 80, 4)
        c.fillStyle = "#ffd040"; c.fillRect(4, rh - 8, Math.round(80 * Math.min(1, car.v / 1152)), 4)
        if (s.impact > 400) root.textC(c, s.impact > 800 ? "OUCH!" : "THUMP", 118, 2, "#ff8080", "#000000")
        if (s.scrape) root.text(c, "SCRAPE", car.x > 0 ? 250 : 30, 120, 1, "#ffd040", "#000000")
        if (root.banner && root.frameNo < root.bannerUntil) root.textC(c, root.banner, 34, 2, root.banner.indexOf("!") >= 0 && root.banner !== "GO!" ? "#ff6060" : "#ffffff", "#000000")
        if (car.crane > 0) root.textC(c, "THE CRANE PUTS YOU BACK AT THE LAST GATE", 50, 1, "#ffd040", "#000000")
        if (f.won) root.textC(c, "FINISHED!", 60, 3, "#7cf07c", "#000000")
        if (root.paused) root.textC(c, "PAUSED", 90, 3, "#ffffff", "#000000")
    }
    function textC2(c, s, cx, y, px, col) { root.text(c, s, Math.round(cx - root.textW(s, px) / 2), Math.round(y), px, col, null) }

    // The car: 8-bit, from behind. Leans with the steering; wheels hang in the air; cracks show damage.
    function drawCar(c, cx, cy, steer, air, damage, scrape) {
        const x = cx - 18, y = cy - 18 + (air ? -1 : 0)
        const lean = steer * 2
        c.fillStyle = "#101014"
        // tyres
        const wy = y + 12 + (air ? 2 : 0)
        c.fillRect(x + 1, wy, 7, 6); c.fillRect(x + 28, wy, 7, 6)
        // body
        c.fillStyle = "#c8261f"; c.fillRect(x + 2, y + 8, 32, 8)
        c.fillStyle = "#e0302a"; c.fillRect(x + 3, y + 7, 30, 5)
        c.fillStyle = "#8e1a15"; c.fillRect(x + 2, y + 14, 32, 2)
        // cabin + rear window
        c.fillStyle = "#b0221c"; c.fillRect(x + 8 + lean, y + 1, 20, 7)
        c.fillStyle = "#9ad8ff"; c.fillRect(x + 10 + lean, y + 2, 16, 4)
        c.fillStyle = "#d8f2ff"; c.fillRect(x + 11 + lean, y + 2, 4, 1)
        // spoiler, lights, plate
        c.fillStyle = "#101014"; c.fillRect(x + 1, y + 6, 34, 2)
        c.fillStyle = "#ffd040"; c.fillRect(x + 3, y + 10, 5, 2); c.fillRect(x + 28, y + 10, 5, 2)
        c.fillStyle = "#f2f2f2"; c.fillRect(x + 14, y + 11, 8, 3)
        c.fillStyle = "#101014"; c.fillRect(x + 15, y + 12, 6, 1)
        // cracks
        if (damage > 300) { c.fillStyle = "#ffffff"; c.fillRect(x + 12 + lean, y + 3, 1, 1); c.fillRect(x + 13 + lean, y + 4, 1, 1); c.fillRect(x + 14 + lean, y + 3, 2, 1) }
        if (damage > 600) { c.fillStyle = "#3a0a08"; c.fillRect(x + 5, y + 9, 1, 3); c.fillRect(x + 6, y + 11, 2, 1); c.fillRect(x + 25, y + 8, 3, 1); c.fillRect(x + 27, y + 9, 1, 2) }
        if (scrape && (root.frameNo & 1)) { c.fillStyle = "#ffe070"; c.fillRect(steer >= 0 ? x + 36 : x - 4, y + 10, 3, 2); c.fillRect(steer >= 0 ? x + 38 : x - 6, y + 8, 2, 1) }
    }

    Rectangle { anchors.fill: parent; color: root.cBg }

    // ── the screen
    Item {
        id: stage
        visible: root.trk !== null && (root.screen === "play" || root.screen === "over")
        readonly property real k: Math.max(1, Math.floor(Math.min((root.width - 300) / root.rw, (root.height - 40) / root.rh) * 2) / 2)
        width: root.rw * k
        height: root.rh * k
        x: 20
        y: Math.max(20, (root.height - height) / 2)
        Canvas {
            id: scr
            width: root.rw
            height: root.rh
            scale: stage.k
            transformOrigin: Item.TopLeft
            smooth: false
            antialiasing: false
            renderStrategy: Canvas.Immediate
            onPaint: { const c = getContext("2d"); root.paint(c) }
        }
    }

    // ── the side panel
    ColumnLayout {
        visible: root.screen === "play" || root.screen === "over"
        x: stage.x + stage.width + 24
        y: stage.y
        width: root.width - x - 20
        spacing: 10
        Text { text: "Skyway"; color: root.cText; font.pixelSize: 22; font.bold: true }
        Text { text: root.info && root.info.claimable ? "Track made from LEZ block " + root.info.beacon.id : "Practice race (not claimable)"; color: root.cFaint; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Text { text: "Stamps proven"; color: root.cSub; font.pixelSize: 13 }
        Rectangle {
            Layout.fillWidth: true; height: 14; radius: 7; color: "#2a332d"
            Rectangle { height: parent.height; radius: 7; color: root.cOk; width: parent.width * Math.min(1, (root.st.stamps || 0) / Math.max(1, root.st.goal || 1)) }
        }
        Text { text: (root.st.stamps || 0) + " / " + (root.st.goal || "?") + (root.st.queued ? "  (+" + root.st.queued + " being proven)" : ""); color: root.cText; font.pixelSize: 14 }
        Text { text: "Lost in crashes: " + (root.st.lost || 0) + " stamps  ·  crashes " + (root.st.crashes || 0); color: root.cSub; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Text { text: "Damage " + Math.round((root.st.damage || 0) / 10) + " %" + ((root.st.damage || 0) > 600 ? ": careful, the car is cracking up" : ""); color: (root.st.damage || 0) > 600 ? root.cBad : root.cSub; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Text { text: "Best lap " + ((root.st.bestLap || 0) > 0 ? root.st.bestLap.toFixed(1) + " s" : "-") + "  ·  this lap " + (root.st.lapSeconds || 0).toFixed(0) + " s"; color: root.cFaint; font.pixelSize: 12 }
        Text { text: "Proof of work: " + Math.round(root.proofs.hashRate || 0) + " tries/s"; color: root.cFaint; font.pixelSize: 12 }
        Item { height: 6 }
        Text { text: "Every relay gate stamps your run; a stamp counts once it's proven. Crash and the unproven ones are lost (drive on: the race lasts until you have them all)."; color: root.cSub; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Text { text: "Yellow/black edges: no rails, you can fall off. Red signs: a ramp over a gap ahead, keep your speed. Hard landings crack the car: lift off before the big ones."; color: root.cSub; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Text { text: "↑/W gas · ↓/S/Space brake · ←→/AD steer · P pause · Esc give up"; color: root.cFaint; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true }

        ColumnLayout {
            visible: root.screen === "over"
            Layout.fillWidth: true
            spacing: 8
            Item { height: 8 }
            Text {
                text: root.fr && root.fr.won ? (root.check.state === "done" ? (root.check.result && root.check.result.ok ? "You finished in " + root.fr.seconds + " s, and the race checks out." : "You finished, but the check failed: " + (root.check.result ? root.check.result.reason : "?")) : "You finished! Checking the race…") : root.message
                color: root.fr && root.fr.won ? root.cOk : root.cBad; font.pixelSize: 16; font.bold: true; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            Text {
                visible: !!(root.fr && root.fr.won && root.check.state === "done" && root.check.result && root.check.result.ok)
                text: root.info && root.info.claimable ? "Claiming an RLN membership with this race opens when our gifter moves to the v0.4 testnet." : "This was a practice race: its track isn't made from a LEZ block, so it can't be claimed."
                color: root.cSub; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true
            }
            LogosButton { text: "Race again"; onClicked: root.startGame(false) }
        }
    }

    // ── start
    ColumnLayout {
        visible: root.screen === "start" || root.screen === "starting"
        anchors.centerIn: parent
        width: Math.min(560, root.width - 80)
        spacing: 14
        Image { source: "../icon.png"; Layout.preferredWidth: 128; Layout.preferredHeight: 128; Layout.alignment: Qt.AlignHCenter; fillMode: Image.PreserveAspectFit; smooth: false }
        Text { text: "Skyway"; color: root.cText; font.pixelSize: 32; font.bold: true; Layout.alignment: Qt.AlignHCenter }
        Text {
            text: "An 8-bit stunt racer on a road in the sky. Every race is a new track, made from the game's seed: crests that throw you in the air, ramps over gaps, narrow bridges without rails. Each relay gate stamps your run, and a stamp counts once your machine has proven it (proof of work). Crash and you lose the stamps not yet proven; crash too often and the car is a wreck. Collect every stamp to finish, then claim an RLN membership with the race."
            color: root.cSub; font.pixelSize: 14; wrapMode: Text.Wrap; Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 12
            LogosButton { text: root.screen === "starting" ? "Starting…" : "Race"; enabled: root.screen === "start"; onClicked: root.startGame(false) }
            LogosButton { text: "Practice"; enabled: root.screen === "start"; onClicked: root.startGame(true) }
        }
        Text { text: root.message; visible: root.message !== ""; color: root.cBad; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter }
        Text { text: "Built on gamekit, the Logos game SDK."; color: root.cFaint; font.pixelSize: 11; Layout.alignment: Qt.AlignHCenter }
    }
}
