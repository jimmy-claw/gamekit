#pragma once
// gamekit's gifter: the service side of auth vector "gk-play" for ANY allowlisted game, without
// running any game's native code. A claim's record is replayed by the game's WASM verifier
// (pinned by sha256 in the allowlist, run in wasm3); the beacon, the proofs of work at the
// gifter's own price, the signature and the caps are checked natively (claim.h verifyClaim).
//
// Config (the allocator passes it on every call: authVerifiers {"gk-play": {"module":
// "gamekit_gifter", "config": {...}}}):
//   {"games": [allowlist entries, claim.h Allowed; each with "verifierSha256"],
//    "beacon"?: source (beacon.h; default drand quicknet), "maxBeaconAgeS"?, "audience"?,
//    "verifiers"?: {"<sha256>": "https://…/NAME-verifier.wasm"}}
// A verifier is looked for in memory, then in dir/<sha256>.wasm, then fetched from its URL
// (checked against the hash and kept in dir).
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <nlohmann/json.hpp>
#include "beacon.h"
#include "claim.h"
#include "wasm_verifier.h"

namespace gk {

class Gifter {
public:
    explicit Gifter(std::string verifiersDir);
    // The auth vector's verify: {"ok", "reason"?, "nullifier"?, "identity"?, "scheme"?} or {"error"}.
    // lookup: override the beacon lookup (tests); nowMs: the clock (0 = now).
    std::string verifyAuth(const std::string& requestJson, const BeaconLookup& lookup = nullptr, int64_t nowMs = 0);
    // {"ok", "verifiers": [sha...], "accepted": {game: n}}
    std::string status();
    // The verifier for a sha (memory, dir, url), or nullptr + why.
    std::shared_ptr<WasmVerifier> verifier(const std::string& sha, const std::string& url, std::string& why);

private:
    std::string dir_;
    std::mutex m_;
    std::map<std::string, std::shared_ptr<WasmVerifier>> loaded_;
    ClaimCaps caps_;
};

}
