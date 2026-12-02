#!/usr/bin/env python3
"""Made-up data for the view (ARCADE_MOCK): the real games plus invented ones up to 20, and a busy lobby. usage: mock.py > mock.json"""
import base64, json, os, random, struct, time, zlib
here = os.path.dirname(os.path.abspath(__file__)); rnd = random.Random(7)
def png(w, h, px, k):
    raw = b"".join((b"\0" + b"".join(bytes(px[y][x]) * k for x in range(w))) * k for y in range(h))
    c = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return "data:image/png;base64," + base64.b64encode(b"\x89PNG\r\n\x1a\n" + c(b"IHDR", struct.pack(">IIBBBBB", w * k, h * k, 8, 2, 0, 0, 0)) + c(b"IDAT", zlib.compress(raw)) + c(b"IEND", b"")).decode()
def picture(w, h, k):
    a, b = [tuple(rnd.randrange(10, 90) for _ in range(3)) for _ in "ab"]; hi = [tuple(rnd.randrange(90, 255) for _ in range(3)) for _ in range(4)]
    px = [[tuple(a[i] + (b[i] - a[i]) * y // h for i in range(3)) for _ in range(w)] for y in range(h)]
    for _ in range(14):
        x, y, s, t, c = rnd.randrange(w), rnd.randrange(h), rnd.randrange(1, max(3, w // 5)), rnd.randrange(1, max(3, h // 5)), rnd.choice(hi)
        for yy in range(y, min(h, y + t)):
            for xx in range(x, min(w, x + s)): px[yy][xx] = c
    return png(w, h, px, k)
idx = json.load(open(os.path.join(here, "../../index/index.json")))["index"]
cat = {"skyway": "Racing", "grassroots": "Maze", "bubble": "Arena"}
names = ["ada", "quiet fox", "mira", "0xbee", "juno", "pavement", "sol", "north", "teo"]
games, shots = [], dict(idx["shots"])
for g in idx["games"]: g = dict(g); g.pop("rules", 0); g["category"] = cat[g["id"]]; games.append(g)
for n, c, t in [("Lighthouse Keeper", "Puzzle", "Keep the ships apart with one beam"), ("Moss", "Puzzle", "Grow a garden in as few turns as you can"), ("Night Courier", "Racing", "Deliver letters before dawn"),
    ("Tin Orchestra", "Rhythm", "Conduct a band of small robots"), ("Salt Road", "Strategy", "Trade across a desert that changes every day"), ("Echo Cave", "Maze", "Find the way out by sound"),
    ("Paper Fleet", "Strategy", "Folded ships, a windy pond"), ("Comet Post", "Racing", "Slingshot parcels round planets"), ("Bell Tower", "Rhythm", "Ring the changes"), ("Beekeepers", "Arena", "Two hives, one meadow"),
    ("Knotwork", "Puzzle", "Untie it without crossing"), ("Rooftops", "Platform", "Cross the city before the rain"), ("Ember", "Platform", "Carry a flame through the wind"), ("Cartographer", "Puzzle", "Draw the island from its coast"),
    ("Undertow", "Arena", "Stay afloat the longest"), ("Glass Bridge", "Platform", "Remember which tiles held"), ("Switchyard", "Strategy", "Every train on the right track")]:
    i = n.lower().replace(" ", "-"); shots[i] = picture(64, 36, 5)
    games.append({"id": i, "name": n, "app": i, "core": i, "tagline": t, "blurb": t + ". (A made-up game: this is a layout test.)", "controls": "Arrows", "icon": picture(16, 16, 4), "category": c,
        "score": {"unit": "points", "lowerIsBetter": False, "label": "best score"}, "membership": rnd.random() < .5, "repos": []})
for g in games:
    n = rnd.choice([0, 2, 5, 5, 5]); low = g["score"]["lowerIsBetter"]
    g["board"] = {"status": "online", "count": n * rnd.randrange(1, 9), "checked": n, "refused": 0, "top": [{"name": rnd.choice(names), "score": s} for s in sorted((rnd.randrange(900, 5000) for _ in range(n)), reverse=not low)]}
talk = ["morning all", "anyone beaten 70 s on Skyway today?", "73.2 here, the second ramp keeps throwing me off", "take it without boost", "oh. that works!", "Grassroots on the second maze is brutal, the Big Tech ones cut you off at the corner every single time and I run out of encryption",
    "encrypt later, when two are close", "new Bubble record: 412", "nice", "is the track the same for everyone?", "same for the same randomness round, so you can race someone by starting in the same minute", "Beekeepers round in five minutes?", "in", "me too", "who is hosting?", "nobody, that's the point :)",
    "my proof of work is slow on the laptop", "close the browser, it uses every core", "done, much better", "claimed my membership!", "congrats", "gg"]
who = [(n, "%06x" % rnd.randrange(1 << 24)) for n in names[:6]]; now = int(time.time() * 1000); msgs = []
for k in range(70):
    mine = rnd.random() < .27; n, t = ("vpavlin", "3fa2c1") if mine else rnd.choice(who)
    msgs.append({"id": "m%d" % k, "name": n, "tag": t, "key": t * 10, "text": talk[k % len(talk)], "when": now - (70 - k) * 140000, "mine": mine, "sent": True, "stored": True, "late": False, "error": ""})
msgs[-3].update(mine=True, name="vpavlin", tag="3fa2c1", key="3fa2c1" * 10, sent=False, error="NotPropagated: Unable to send within the delivery window")
msgs[-5].update(mine=True, name="vpavlin", tag="3fa2c1", key="3fa2c1" * 10, stored=False)
msgs[-1].update(mine=True, name="vpavlin", tag="3fa2c1", key="3fa2c1" * 10, sent=False, stored=False)
print(json.dumps({"games": {"ok": True, "seq": idx["seq"], "source": "made-up data", "fetched": now, "games": games},
    "lobby": {"ok": True, "status": "online", "net": {"light": "green", "peers": 6, "text": "everything works: 6 peers", "fix": "", "node": "ours", "version": "0.41.0", "heardLive": 9, "late": 0, "storeSecs": 4, "log": ["14:01:02 created the node", "14:01:04 the node runs"]}, "rln": "Ready (active membership)", "name": "vpavlin", "tag": "3fa2c1", "muted": 0, "messages": msgs}, "shots": shots}))
