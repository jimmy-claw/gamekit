# Building a game on gamekit

A gamekit game is two Basecamp modules, like any Basecamp app: a **core** (C++, all the logic)
and a **view** (QML, draws and steers). The core links gamekit; the rules also build to a
WebAssembly **verifier** for the gifter. Grassroots ([`games/grassroots`](../games/grassroots))
is the worked example: copy it and change the rules.

## 1. The rules

Implement `gk::Game` ([`sdk/gk/game.h`](../sdk/gk/game.h)) and describe it with a `gk::Spec`:

```cpp
gk::Spec spec() {
    gk::Spec s;
    s.id = "mygame";          // [a-z0-9-], used in seeds, proofs, claims and the allowlist
    s.rulesVersion = 1;       // bump on any rules change: old records stop replaying
    s.make = [](const std::string& seedHex, const nlohmann::json& params, gk::Limits& lim, std::string& why)
        -> std::unique_ptr<gk::Game> { /* parse params, set lim.goalChunks/minTicks/maxTicks/tickHz */ };
    return s;
}
```

The rules must be **deterministic**: the same seed and inputs give the same state on every
machine and in WASM.

- integers only (no `float`/`double`), seeded randomness only (`gk::Rng`);
- a fixed tick: `step()` advances exactly one tick;
- no clocks, files, threads, globals that survive between games, or platform-dependent types
  (`int64_t`, not `long`);
- **one random draw per statement**: in `f(rng.below(3), rng.below(5))` the compiler picks
  the order of the arguments (GCC goes right to left, Clang left to right), so the native build
  and the WASM verifier get different numbers. Draw into named variables first (braced lists
  `{a, b}` are the exception: they're always left to right). `sdk/wasm/compare.js` catches it.

What `step(input, digests)` must do:

- `input` is your own encoding (≥ 0); `-1` means "repeat the last input" (the record stores
  changes only, so treat `-1` exactly like the previous input, every bit of it);
- `digests` are the chunk numbers whose proofs arrive at this tick, always the head of your
  `queue()` in order: move them from the queue into the digested chunks;
- earned work goes into `queue()` as `{tick, stateHash32()}`: the proof binds to that moment;
- `chunks()` is the number digested in the current life; a win holds exactly `goalChunks` of them.

A setback (being caught, dying) may drop queued chunks and cut digested ones from the end. The
claim proves the chunks the win holds; dropped ones must be earned again with new proofs.

## 2. The core module

`gk::Session` ([`session.h`](../sdk/gk/session.h)) runs a live game: it makes the game key, reads
the beacon block (or starts a practice game), runs your rules at your tick rate while the view
keeps calling, digests in background threads and checks the finished game. Your module methods
are thin:

| method | does |
|---|---|
| `newGame(options)` | `gk::Session::start` |
| `frame(gameId, input)` | `touch(input)`, then `read()` your game for the view, plus `status()` |
| `record`, `abandon` | `recordJson()`, `stop()` |
| `produce_auth(request)` | `claimPayload(domain, action, audience)`: the claim for the allocator |
| `verify_auth(request)` | `gk::verifyClaim` (only if your module also serves as a gifter) |

Copy the SDK into the core with `sdk/vendor.sh path/to/core` and list `gk/*.cpp` in your
`CMakeLists.txt` (see Grassroots'). Keep views thin: no logic and no blocking calls in QML.

## 3. The verifier

Add a `spec_entry.cpp` that defines `gk::Spec gkGameSpec()`, and build with
[`sdk/wasm/build.sh`](../sdk/wasm/build.sh) (see `games/grassroots/verifier/build.sh`). You get:

- `NAME-verifier.wasm`: ABI v1, **no imports**: exports `memory`, `alloc`, `abi_version`, `verify`;
- `NAME-verify-native`: the same source, natively.

`sdk/wasm/compare.js` runs both on your recorded games plus tampered copies; they must agree
byte for byte. Pin `JSON_INCLUDE` (nlohmann_json 3.11.3) so the hash is reproducible.

## 4. Getting allowlisted

A gifter pays only for games on its allowlist. An entry pins your verifier and sets the price:

```json
{ "game": "mygame", "rulesVersion": 1, "verifierSha256": "…",
  "params": {}, "pow": {"bits": 10, "memKiB": 8192},
  "minChunks": 20, "minTicks": 1800, "perHour": 6, "total": 50 }
```

The review:

1. **Someone plays it.** A win should take human effort: a few minutes plus digestion.
2. **A bot test.** A simple scripted player must not win much faster than a person (Grassroots'
   test has one).
3. **The verifier** builds from your published source to the same hash, has no imports, and
   agrees with the native build on your vectors.
4. **The price** (`pow`, `minChunks`, `minTicks`, caps) is the gifter's, not the game's. A lying
   verifier can at most claim a game was won; it can't skip the proofs, the beacon or the caps.

Claims are small: the allocator takes at most 4096 bytes per request, so a claim (header, the
whole record in binary, signature) may be at most `gk::kMaxClaimBytes` (3584). That is about 15
minutes of play with a key change every second or so; keep inputs coarse.

## Formats

- seed = `sha256("gk1/" game "/seed" || u64le beacon id || beacon hash || game pubkey)`
- proof: `argon2id(pw = "gk1/" game "/digest" || seed || u32le chunk || u32le tick || u32le state || u32le nonce,
  salt = sha256("gk1/" game "/salt" || seed)[0..16], ops 1, mem memKiB)` with ≥ `bits` leading zero bits
- record (binary): `"GKR1" | var end | var n | n×(var Δtick, var input) | var m | m×(var Δtick, var chunk, var nonce)`
- claim: `"GKC1" | u8 len | game | u16le rulesVersion | u64le beacon id | pubkey(32) | u16le len | record | sig(64)`,
  Ed25519 over `sha256("logos/auth/" domain "/gk-play" || action || u8 len(aud) || aud || sha256(claim before sig))`
- the nullifier is the seed: one claim per game.
