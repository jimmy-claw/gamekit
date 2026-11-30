#pragma once
// The game's beacon: a recent LEZ block, read from a sequencer's JSON-RPC (getLastBlockId,
// getBlock). getBlock returns the block borsh-encoded in base64; its header starts with
// u64le block_id, prev_block_hash(32), hash(32), u64le timestamp (ms). No game can be played
// (or its proofs computed) before its beacon block exists.
#include <cstdint>
#include <functional>
#include <string>

namespace gk {

struct Beacon {
    uint64_t id = 0;
    unsigned char hash[32] = {0};
    int64_t tsMs = 0;
};

// The newest block. false + why on failure.
bool latestBeacon(const std::string& lezUrl, Beacon& out, std::string& why);
// Block `id`. unreachable = the node failed (vs. the block is unknown). Cached per URL and id.
bool beaconById(const std::string& lezUrl, uint64_t id, Beacon& out, std::string& why, bool& unreachable);

using BeaconLookup = std::function<bool(uint64_t id, Beacon& out, std::string& why, bool& unreachable)>;

}
