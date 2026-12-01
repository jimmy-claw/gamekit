#pragma once

#include <string>
#include "logos_module_context.h"

struct GamekitGifterPrivate;

/**
 * GamekitGifterImpl - gamekit's gifter: the service side of the RLN membership allocator's auth
 * vector "gk-play", for every allowlisted game. Each game's claim is replayed by its WASM
 * verifier (pinned by sha256, run in wasm3); the beacon, the proofs of work at the gifter's own
 * price, the signature and the caps are checked natively. No game's native code runs here.
 *
 * Wire it into the allocator: authVerifiers {"gk-play": {"module": "gamekit_gifter", "config":
 * {"games": [...], "beacon"?: ..., "verifiers"?: {"<sha256>": "https://..."}}}}. Verifiers are kept
 * in this module's data (verifiers/<sha256>.wasm).
 *
 * Module glue rules: every public method returns a JSON string, no default arguments, at most
 * 4 arguments, no trailing comments on declarations.
 */
class GamekitGifterImpl : public LogosModuleContext
{
public:
    GamekitGifterImpl();
    ~GamekitGifterImpl() override;

    // The auth vector's verify. requestJson: {"auth_type": "gk-play", "payload_hex", "domain", "action_hex",
    // "config": {"games": [allowlist entries with "verifierSha256"], "beacon"?, "maxBeaconAgeS"?, "audience"?, "verifiers"?}}
    // -> {"ok", "reason"?, "nullifier"?, "identity"?, "scheme"?} or {"error"}.
    std::string verify_auth(const std::string& requestJson);

    // What it holds: {"ok", "verifiers": [sha256...], "accepted": {game: n}, "dir"}.
    std::string status();

private:
    GamekitGifterPrivate* d;
};
