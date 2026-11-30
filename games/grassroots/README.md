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
| `core/` | `grassroots_core` Basecamp module: the rules (`src/grassroots.*`) and the module (`src/grassroots_core_impl.*`) on the vendored SDK (`gk/`) |
| `core/test/run.sh` | bot games, replay/tamper checks, a claim through the gifter's check |
| `ui/` | `grassroots` Basecamp view (QML) |
| `verifier/` | the rules as a WASM verifier (`build.sh`) and recorded games (`vectors.json`) |

Arrows or WASD to move, Space to encrypt, P to pause, Esc to give up.
