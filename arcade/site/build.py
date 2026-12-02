#!/usr/bin/env python3
"""arcade.vpavlin.xyz: a static page from the Arcade's own lists. usage: build.py OUTDIR
Games: ../index/index.json (the signed directory). Packages: ../repo/index.json. A game's picture is
static/shots/ID.png if there is one, else its icon. Everything from the lists is escaped."""
import base64, html, json, os, re, shutil, sys

H = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1]
J = lambda p: json.load(open(os.path.join(H, "..", p)))
e = lambda s: html.escape(str(s), quote=True)
games, idx, repo = J("index/index.json")["index"]["games"], J("repo/index.json"), J("repo/logos-repo.json")
RAW = "https://raw.githubusercontent.com/vpavlin/gamekit/main/arcade/repo/logos-repo.json"
GH = "https://github.com/vpavlin/gamekit"
OS = {"linux-amd64": "Linux x86", "linux-arm64": "Linux ARM", "darwin-arm64": "Mac (Apple chip)"}
latest = {p["name"]: p["versions"][0] for p in idx["packages"]}

shutil.rmtree(OUT, ignore_errors=True)
shutil.copytree(os.path.join(H, "static"), OUT)
json.dump(repo, open(os.path.join(OUT, "logos-repo.json"), "w"), indent=2)   # the short address of the repository
os.makedirs(os.path.join(OUT, "icons"))

cabs = ""
for g in games:
    if not re.fullmatch(r"[a-z0-9-]{1,32}", g["id"]): sys.exit("bad game id")
    icon = ""
    m = re.fullmatch(r"data:image/png;base64,([A-Za-z0-9+/=]+)", g.get("icon", ""))
    if m:
        icon = f"icons/{g['id']}.png"
        open(os.path.join(OUT, icon), "wb").write(base64.b64decode(m[1]))
    shot = f"shots/{g['id']}.png"
    has = os.path.exists(os.path.join(OUT, shot))
    v = latest.get(g["app"])
    cabs += f"""
<article class="cab" id="{e(g['id'])}">
  <h3 class="marquee">{e(g['name'])}</h3>
  <div class="screen{'' if has else ' iconic'}"><img src="{shot if has else icon}" alt="{e(g['name'])}: a screenshot" loading="lazy"></div>
  <div class="deck" aria-hidden="true"><i class="stick"></i><i class="btn a"></i><i class="btn b"></i><i class="btn c"></i></div>
  <div class="body">
    <p class="tag">{e(g['tagline'])}</p>
    <p>{e(g['blurb'])}</p>
    <dl><dt>Controls</dt><dd>{e(g['controls'])}</dd><dt>Ranked by</dt><dd>{e(g['score'].get('label', ''))}</dd>
    <dt>Version</dt><dd>{e(v['manifest']['version']) if v else 'not in the repository yet'}</dd></dl>
  </div>
</article>"""

rows = ""
for n, v in latest.items():
    m = v["manifest"]
    on = [OS[k] for k in OS if "variants/" + k in m["hashes"]]
    url = v["url"] if v["url"].startswith("https://") else "#"
    size = f"{v['size'] / 1e6:.1f} MB" if v["size"] > 99999 else f"{v['size'] / 1e3:.0f} kB"
    kind = "app" if m["type"] == "ui_qml" else "engine"
    rows += f"""<tr><th scope="row">{e(m.get('display_name') or n)}<small>{e(n)}</small></th><td data-l="Kind">{kind}</td><td data-l="Version">{e(m['version'])}</td><td data-l="Runs on">{e(', '.join(on))}</td><td data-l="Size">{size}</td><td data-l="sha256"><a href="{e(url)}" title="{e(v['sha256'])}">{e(v['sha256'][:10])}…</a></td></tr>
"""

page = open(os.path.join(H, "page.html")).read()
for k, v in {"CABS": cabs, "ROWS": rows, "RAW": RAW, "GH": GH, "NGAMES": str(len(games)), "NPACK": str(len(latest)), "DATE": e(idx["generatedAt"][:10])}.items():
    page = page.replace("{{" + k + "}}", v)
open(os.path.join(OUT, "index.html"), "w").write(page)
print(f"{len(games)} games, {len(latest)} packages -> {OUT}")
