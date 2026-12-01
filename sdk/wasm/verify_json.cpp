#include "verify_json.h"
#include "record.h"

using nlohmann::json;

namespace gk {

static std::string fail(const std::string& why) { return json{{"ok", false}, {"reason", why}}.dump(); }

static bool unhex(const std::string& h, std::vector<unsigned char>& out) {
    if (h.size() % 2 || h.size() > 2 * 65536) return false;
    out.clear();
    for (size_t i = 0; i < h.size(); i += 2) {
        int v = 0;
        for (size_t k = i; k < i + 2; k++) {
            const char c = h[k];
            const int x = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (x < 0) return false;
            v = v * 16 + x;
        }
        out.push_back((unsigned char)v);
    }
    return true;
}

std::string verifyJson(const Spec& spec, const std::string& in) {
    json j = json::parse(in, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return fail("input is not a JSON object");
    if (!j.contains("seed") || !j["seed"].is_string()) return fail("no seed");
    const std::string seed = j["seed"].get<std::string>();
    unsigned char s[32];
    if (!hex32(seed, s) || seed.find_first_not_of("0123456789abcdef") != std::string::npos) return fail("bad seed");
    std::vector<unsigned char> bin;
    if (!j.contains("record") || !j["record"].is_string() || !unhex(j["record"].get<std::string>(), bin)) return fail("record: expected hex");
    Record rec;
    std::string why;
    if (!Record::fromBin(bin, rec, why)) return fail(why);
    std::vector<Digest> dg;
    // "trace": N adds [tick, state hash] every N ticks (and at the end): compare.js uses it to
    // find the first tick where the native and wasm builds of the rules differ.
    const int64_t every = j.contains("trace") && j["trace"].is_number_integer() ? j["trace"].get<int64_t>() : 0;
    json trace = json::array();
    // The score of the finished game (games with Spec::score): what a leaderboard checks a posted
    // score against, without running the game's native code.
    bool hasScore = false;
    int64_t score = 0;
    std::function<void(const Game&)> each = [&](const Game& g) {
        if (every > 0 && (g.tick() % every == 0 || g.over())) trace.push_back({g.tick(), g.stateHash32()});
        if (g.over() && spec.score) hasScore = spec.score(g, score);
    };
    json out = replay(spec, seed, j.value("params", json::object()), rec, false, &dg, each);
    if (every > 0) out["trace"] = std::move(trace);
    if (hasScore) {
        out["score"] = score;
        // A game scored without a win (Bubble's endless mode: eaten, the clock, giving up) is a
        // good game to a leaderboard. A claim is never one: the gifter replays under its own
        // (claim) params, where only a win has a score, and checks the win's proofs itself.
        if (!out.value("ok", false) && !out.value("won", false) && out.contains("ticks")) { out["ok"] = true; out["reason"] = ""; }
    }
    json d = json::array();
    for (const auto& x : dg) d.push_back({x.chunk, x.tick, x.state, x.nonce});
    out["digest"] = std::move(d);
    return out.dump();
}

}
