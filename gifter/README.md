# gamekit_gifter

The service side of auth vector `gk-play` for **every** allowlisted gamekit game: a Basecamp
core module the RLN membership allocator calls to check a game claim. It runs no game's native
code. Each claim's record is replayed by the game's **WASM verifier**, pinned by sha256 in the
allowlist and run in [wasm3](wasm3/VENDORED) (an interpreter: no JIT, no imports, a fresh
instance per claim). The beacon, the proofs of work (at the gifter's own price), the signature
and the caps are checked natively (`gk::verifyClaim`).

```json
"authVerifiers": {
  "gk-play": {
    "module": "gamekit_gifter",
    "config": {
      "beacon": "drand:https://api.drand.sh/52db9ba70e0cc0f6eaf7803dd07447a1f5477735fd3f661792ba94600c84e971",
      "maxBeaconAgeS": 3600,
      "games": [
        { "game": "skyway", "rulesVersion": 1, "verifierSha256": "1ba20ecb…",
          "params": {}, "pow": {"bits": 10, "memKiB": 8192},
          "minChunks": 24, "minTicks": 2700, "perHour": 6, "total": 50 }
      ],
      "verifiers": { "1ba20ecb…": "https://github.com/vpavlin/gamekit/releases/download/skyway-v0.1.0/skyway-verifier.wasm" }
    }
  }
}
```

A verifier is looked for in memory, then in the module's data (`verifiers/<sha256>.wasm`), then
fetched from its URL in `verifiers` (checked against the hash, then kept). An entry without a
`verifierSha256` is refused. Caps are counted in memory: the allocator's nullifiers (the game
seed: one claim per game) are what stops a replay.

| Path | What |
|---|---|
| `src/gifter.*` | `gk::Gifter`: config, verifier loading, `verifyAuth`, caps (plain C++) |
| `src/wasm_verifier.*` | the ABI v1 runner on wasm3, and a `gk::Verifier` backed by it |
| `src/gamekit_gifter_impl.*` | the Basecamp module: `verify_auth`, `status` |
| `test/run.sh` | claims from Skyway and Grassroots, one gifter, WASM only; tampering, wrong pin, not allowlisted, caps |
| `gk/`, `wasm3/` | vendored: the SDK (`sdk/vendor.sh gifter`) and the interpreter |
