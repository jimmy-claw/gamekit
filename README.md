# gamekit: the Logos game SDK

Build a Basecamp game whose win can claim an **RLN membership** (the rate-limit membership a
node needs to send on Logos Messaging). You write the rules and the view; gamekit does the rest:

- the **game seed** from public randomness (a drand round by default, or a LEZ block) and a per-game key, so no game can be prepared ahead;
- the **record** of every input and its **replay**;
- **digestion**: the work a player earns comes in chunks, and a chunk only counts once the
  player's machine has found its proof of work (argon2id). That is the price of a membership;
- the **check** of a finished game, and the signed **claim** the RLN membership allocator takes;
- the **gifter's side**: verify a claim against an allowlist, with the gifter's own price;
- a **WebAssembly verifier** of your rules, so a gifter can check your game without running
  your native code.

Status: **v0.1**. The library, the WASM verifier template and two games,
[Grassroots](games/grassroots) (a maze chase) and [Skyway](games/skyway) (an 8-bit stunt
racer), work and are tested. Claims are wired end to end in code and
tests; the gifter that pays them moves to the v0.4 testnet next. See [PLAN.md](PLAN.md).

| Path | What |
|---|---|
| [`sdk/gk`](sdk/gk) | the C++17 library (`game.h` is where to start) |
| [`sdk/wasm`](sdk/wasm) | the verifier ABI v1, its build script and the native-vs-wasm comparison |
| [`sdk/vendor.sh`](sdk/vendor.sh) | copies `sdk/gk` into a game core (and `sdk/qml/GameShell.qml` into its view) |
| [`sdk/test`](sdk/test) | the test kit every game's tests run on (replay, tamper, claim checks) |
| [`sdk/harness`](sdk/harness) | screenshots of a game's view against its real module surface, in-process |
| [`sdk/check-game.sh`](sdk/check-game.sh) | everything a game must pass, in one go |
| [`games/grassroots`](games/grassroots) | a maze chase on gamekit: core module, view, verifier, tests |
| [`games/skyway`](games/skyway) | an 8-bit stunt racer on gamekit: core module, view, verifier, tests |
| [`arcade`](arcade) | the Logos Arcade: a signed directory of games, their high scores (checked by each game's WASM verifier), Play via Basecamp intents |
| [`gifter`](gifter) | `gamekit_gifter`: the allocator's `gk-play` auth vector for every allowlisted game, on WASM verifiers |
| [`docs/guide.md`](docs/guide.md) | how to build a game on gamekit and get it allowlisted |

## Quick look

```
sdk/check-game.sh games/skyway        # tests (bot, replay, tamper, claim), SDK copies, wasm build, native == wasm
games/skyway/core/test/run.sh 8 --show   # just the tests, a line per game
BOT=1 sdk/harness/render.sh games/skyway "root.start(true);;;;"   # screenshots of the view, the bot driving
```

Basecamp modules build with Nix (`nix build .#lgx-portable` in `games/NAME/core` and `ui`).

## Licence

Dual-licensed under MIT and Apache-2.0, at your option.
