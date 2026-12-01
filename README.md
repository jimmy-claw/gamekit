# gamekit: the Logos game SDK

Build a Basecamp game whose win can claim an **RLN membership** (the rate-limit membership a
node needs to send on Logos Messaging). You write the rules and the view; gamekit does the rest:

- the **game seed** from a recent LEZ block and a per-game key, so no game can be prepared ahead;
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
| [`sdk/vendor.sh`](sdk/vendor.sh) | copies `sdk/gk` into a game core so its Nix build is self-contained |
| [`games/grassroots`](games/grassroots) | a maze chase on gamekit: core module, view, verifier, tests |
| [`games/skyway`](games/skyway) | an 8-bit stunt racer on gamekit: core module, view, verifier, tests |
| [`docs/guide.md`](docs/guide.md) | how to build a game on gamekit and get it allowlisted |

## Quick look

```
games/grassroots/core/test/run.sh 8 --show   # a bot plays 8 games; replay, tamper and claim checks
games/grassroots/verifier/build.sh            # native + wasm32 verifier (no imports), sha256
WRITE_VECTORS=$PWD/v.json games/grassroots/core/test/run.sh 4
node sdk/wasm/compare.js games/grassroots/verifier/out/grassroots-verifier.wasm \
     games/grassroots/verifier/out/grassroots-verify-native v.json
```

Basecamp modules build with Nix (`nix build .#lgx-portable` in `games/grassroots/core` and `ui`).

## Licence

Dual-licensed under MIT and Apache-2.0, at your option.
