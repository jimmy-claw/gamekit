# Logos Arcade

One place for games on Logos. The games stay separate apps, each in its own repo by whoever made
it (approved ones are also mirrored in `repo/`, so one repository installs them all); the Arcade lists them, shows their high scores, and plays them:

- **The directory** (`index/`): which games exist, where they come from (their repos), their
  icons and blurbs, and for each rules version the game's WASM verifier by sha256. Signed with the
  Arcade's key (`index/sign.py`); the newest verified copy wins: the cache, the network
  (`index/index.json` on main), or the copy built into `arcade_core`. A new game is a new
  directory, not a new Arcade.
- **Play**: the view raises Basecamp's `basecamp.apps.launch` intent: Basecamp opens the game if
  it's installed and otherwise offers to install it from your repositories. The Arcade never
  learns which apps you have. A game from a repo you haven't added: "Add repository" opens
  Basecamp's repository settings (`basecamp.repositories.manage`).
- **High scores**: every listed game's score topic on Logos Delivery; each score is replayed in
  that game's own WASM verifier (wasm3, `sdk/wasmhost`) with every proof of work before it's
  listed, so the Arcade trusts no one and runs no game's native code.

| Path | What |
|---|---|
| `core/` | `arcade_core`: the directory and the leaderboards (`src/arcade.*`, plain C++), the module (`src/arcade_core_impl.*`) |
| `core/test/run.sh` | the directory's signature; a real Skyway score checked by its WASM verifier and listed |
| `ui/` | `arcade`: the cabinet (QML); `ui/harness/render.sh` renders it against the real engine |
| `index/` | `games.json` (the source), `sign.py`, `index.json` (signed) |
| `repo/` | the Arcade's Basecamp repository: `approved.json` (what was approved, by hash), `index.json`, `mirror.py` |
| `site/` | arcade.vpavlin.xyz: `build.py` makes the page from `index/` and `repo/`; a push to main deploys it |

The directory says which games exist; the repository is where Basecamp installs them from. How a
game gets into both, step by step: [docs/submit.md](../docs/submit.md).
