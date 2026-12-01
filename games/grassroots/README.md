# Grassroots

A maze chase on [gamekit](../../README.md). You're a small grassroots project in a city of
corridors. Pick up community work to grow: every 7 pieces make a chunk, and a chunk counts once
your machine has digested it (proof of work). You carry at most 4 undigested chunks.

- **Big Tech crawlers** (T) learn where you are every 1.2 s and walk there by the shortest path.
  They are slower than you.
- **Government patrols** (G) walk their beats and see down straight corridors. Once they see
  you they chase at your speed for 5 s, then rest.
- More hunters join at 8, 16 and 26 digested chunks.
- **Encrypt** (Space, from 6 chunks): for 4 s nobody sees or tracks you. It costs 3 pieces.
- Caught: you lose what you carry and a quarter of what you've digested, and restart at the
  hideout with a moment of cover.

Digest 40 chunks (and play at least 150 s) to win. Every game is a new maze, made from the seed.

| Path | What |
|---|---|
| `core/` | `grassroots_core` Basecamp module: the rules (`src/grassroots.*`) and its module surface (`src/grassroots_host.*`, on `gk::Host`) and the Basecamp module that forwards to it (`src/grassroots_core_impl.*`); `gk/` is the vendored SDK |
| `core/test/run.sh` | bot games on the test kit: replay/tamper checks, a claim through the gifter's check, the module surface |
| `core/test/bot.*` | the bot (tests; `BOT=1 sdk/harness/render.sh games/grassroots ...` screenshots) |
| `ui/` | `grassroots` Basecamp view (QML, on the vendored `GameShell.qml`) |
| `verifier/` | the rules as a WASM verifier (`build.sh`) and recorded games (`vectors.json`) |

Arrows or WASD to move, Space to encrypt, P to pause, Esc to give up.
