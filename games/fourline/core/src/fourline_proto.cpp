#include "fourline_proto.h"
#include <algorithm>
#include <cctype>
#include <set>
#include <sodium.h>
#include <unordered_set>

namespace fourline {

namespace {

const char* kAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";   // 32 symbols, no 0/O/1/I
constexpr int64_t kFutureMs = 5 * 60 * 1000;
constexpr int64_t kMaxAgeMs = 14LL * 86400 * 1000;           // Delivery's Store keeps 14 days

bool validSeed() {
    static bool ok = (sodium_init() >= 0);
    return ok;
}

std::string bodyOpen(const std::string& room, const std::string& pub, int64_t whenMs, const std::string& name) {
    return "gk-fourline/v1\nopen\n" + room + "\n" + pub + "\n" + std::to_string(whenMs) + "\n" + name;
}
std::string bodyJoin(const std::string& room, const std::string& pub, int64_t whenMs, const std::string& name) {
    return "gk-fourline/v1\njoin\n" + room + "\n" + pub + "\n" + std::to_string(whenMs) + "\n" + name;
}
std::string bodyStart(const std::string& room, const std::string& pub, const std::string& opponent, int64_t whenMs) {
    return "gk-fourline/v1\nstart\n" + room + "\n" + pub + "\n" + opponent + "\n" + std::to_string(whenMs);
}
std::string bodyMove(const std::string& room, int index, int col, const std::string& pub) {
    return "gk-fourline/v1\nmove\n" + room + "\n" + std::to_string(index) + "\n" + std::to_string(col) + "\n" + pub;
}
std::string chainCanonical(const std::vector<MoveRecord>& chain) {
    std::string s;
    for (size_t i = 0; i < chain.size(); i++) {
        if (i) s.push_back('\n');
        s += std::to_string(chain[i].index) + ":" + std::to_string(chain[i].col) + ":" + chain[i].pub + ":" + chain[i].sig;
    }
    return s;
}
std::string bodyTurn(const std::string& room, const std::string& pub, int64_t whenMs, const std::vector<MoveRecord>& chain) {
    return "gk-fourline/v1\nturn\n" + room + "\n" + pub + "\n" + std::to_string(whenMs) + "\n" + chainCanonical(chain);
}

std::string signBody(const Keys& me, const std::string& body) {
    unsigned char sig[crypto_sign_BYTES];
    unsigned long long len = 0;
    crypto_sign_detached(sig, &len, (const unsigned char*)body.data(), body.size(), me.sk.data());
    return hexOf(sig, crypto_sign_BYTES);
}

bool verifyBody(const std::string& body, const std::string& pubHex, const std::string& sigHex) {
    std::vector<unsigned char> pk, sig;
    if (!hexTo(pubHex, pk) || pk.size() != 32) return false;
    if (!hexTo(sigHex, sig) || sig.size() != 64) return false;
    return crypto_sign_verify_detached(sig.data(), (const unsigned char*)body.data(), body.size(), pk.data()) == 0;
}

bool validName(const std::string& n) {
    if (n.size() > 96) return false;
    for (unsigned char c : n) if (c < 0x20 || c == 0x7f) return false;
    return true;
}

bool validHexKey(const std::string& h) {
    std::vector<unsigned char> b;
    return hexTo(h, b) && b.size() == 32;
}

std::string tieKey(const std::vector<MoveRecord>& chain) {
    const std::string c = chainCanonical(chain);
    unsigned char h[crypto_hash_sha256_BYTES];
    crypto_hash_sha256(h, (const unsigned char*)c.data(), c.size());
    return hexOf(h, sizeof(h));
}

}  // namespace

Keys newKeys() {
    Keys k;
    if (!validSeed()) return k;
    k.pk.resize(crypto_sign_PUBLICKEYBYTES);
    k.sk.resize(crypto_sign_SECRETKEYBYTES);
    crypto_sign_keypair(k.pk.data(), k.sk.data());
    return k;
}

Keys keysFromSecretHex(const std::string& secretHex) {
    Keys k;
    if (!validSeed()) return k;
    if (!hexTo(secretHex, k.sk) || k.sk.size() != crypto_sign_SECRETKEYBYTES) { k.sk.clear(); return k; }
    k.pk.resize(crypto_sign_PUBLICKEYBYTES);
    crypto_sign_ed25519_sk_to_pk(k.pk.data(), k.sk.data());
    return k;
}

std::string secretHexOf(const Keys& k) {
    return k.sk.size() == crypto_sign_SECRETKEYBYTES ? hexOf(k.sk.data(), k.sk.size()) : std::string();
}

std::string hexOf(const unsigned char* p, size_t n) {
    static const char* hx = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; i++) {
        s.push_back(hx[p[i] >> 4]);
        s.push_back(hx[p[i] & 15]);
    }
    return s;
}

bool hexTo(const std::string& h, std::vector<unsigned char>& out) {
    out.clear();
    if (h.size() % 2 != 0) return false;
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < h.size(); i += 2) {
        const int a = nib(h[i]), b = nib(h[i + 1]);
        if (a < 0 || b < 0) return false;
        out.push_back((unsigned char)((a << 4) | b));
    }
    return true;
}

std::string newRoomCode() {
    unsigned char r[8] = {0};
    if (validSeed()) randombytes_buf(r, sizeof(r));
    std::string s;
    for (unsigned char c : r) s.push_back(kAlphabet[c & 31]);
    return s;
}

bool validRoomCode(const std::string& code) {
    if (code.size() < 6 || code.size() > 12) return false;
    for (unsigned char c : code) {
        if (c == 0) return false;
        const char* p = (const char*)memchr(kAlphabet, c, 32);
        if (!p) return false;
    }
    return true;
}

std::string roomTopic(const std::string& code) { return "/gk-fourline/1/room-" + code + "/json"; }

std::string cleanName(const std::string& raw) {
    std::string out;
    bool lastSpace = true;
    for (unsigned char c : raw) {
        if (c < 0x20 || c == 0x7f) { c = ' '; }
        if (c == ' ') {
            if (lastSpace) continue;
            lastSpace = true;
        } else {
            lastSpace = false;
        }
        out.push_back((char)c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    // At most 24 characters (bytes) — enough for the same limit the leaderboard uses; do not split a UTF-8 sequence.
    if (out.size() > 24) {
        size_t cut = 24;
        while (cut > 0 && ((unsigned char)out[cut] & 0xC0) == 0x80) cut--;
        out.resize(cut);
    }
    return out;
}

nlohmann::json makeOpen(const Keys& me, const std::string& room, const std::string& name, int64_t whenMs) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size()), n = cleanName(name);
    nlohmann::json j = {{"t", "gk-fourline"}, {"v", 1}, {"room", room}, {"kind", "open"}, {"pub", pub},
                        {"name", n}, {"when", whenMs}};
    j["sig"] = signBody(me, bodyOpen(room, pub, whenMs, n));
    return j;
}

nlohmann::json makeJoin(const Keys& me, const std::string& room, const std::string& name, int64_t whenMs) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size()), n = cleanName(name);
    nlohmann::json j = {{"t", "gk-fourline"}, {"v", 1}, {"room", room}, {"kind", "join"}, {"pub", pub},
                        {"name", n}, {"when", whenMs}};
    j["sig"] = signBody(me, bodyJoin(room, pub, whenMs, n));
    return j;
}

nlohmann::json makeStart(const Keys& creator, const std::string& room, const std::string& opponentPub, int64_t whenMs) {
    const std::string pub = hexOf(creator.pk.data(), creator.pk.size());
    nlohmann::json j = {{"t", "gk-fourline"}, {"v", 1}, {"room", room}, {"kind", "start"}, {"pub", pub},
                        {"opponent", opponentPub}, {"when", whenMs}};
    j["sig"] = signBody(creator, bodyStart(room, pub, opponentPub, whenMs));
    return j;
}

nlohmann::json makeTurn(const Keys& me, const std::string& room, const std::vector<MoveRecord>& chain, int64_t whenMs) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size());
    nlohmann::json moves = nlohmann::json::array();
    for (const auto& m : chain)
        moves.push_back({{"i", m.index}, {"c", m.col}, {"p", m.pub}, {"s", m.sig}});
    nlohmann::json j = {{"t", "gk-fourline"}, {"v", 1}, {"room", room}, {"kind", "turn"}, {"pub", pub},
                        {"when", whenMs}, {"moves", moves}};
    j["sig"] = signBody(me, bodyTurn(room, pub, whenMs, chain));
    return j;
}

MoveRecord signMove(const Keys& me, const std::string& room, int index, int col) {
    MoveRecord m;
    m.index = index;
    m.col = col;
    m.pub = hexOf(me.pk.data(), me.pk.size());
    m.sig = signBody(me, bodyMove(room, index, col, m.pub));
    return m;
}

std::string checkMessage(const nlohmann::json& j, const std::string& room, int64_t nowMs) {
    if (!j.is_object()) return "not an object";
    auto str = [&](const char* k) -> std::string {
        return j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : std::string();
    };
    if (str("t") != "gk-fourline") return "not a fourline message";
    if (!j.contains("v") || !j["v"].is_number_integer() || j["v"] != 1) return "unknown version";
    if (str("room") != room) return "another room";
    const std::string kind = str("kind"), pub = str("pub"), sig = str("sig");
    if (kind != "open" && kind != "join" && kind != "start" && kind != "turn") return "unknown kind";
    if (!validHexKey(pub)) return "bad public key";
    if (!j.contains("when") || !j["when"].is_number_integer()) return "no time";
    const int64_t when = j["when"].get<int64_t>();
    if (when > nowMs + kFutureMs) return "message from the future";
    if (when < nowMs - kMaxAgeMs) return "message too old";

    if (kind == "open" || kind == "join") {
        const std::string name = str("name");
        if (!j.contains("name") || !j["name"].is_string() || !validName(name)) return "bad name";
        const std::string body = kind == "open" ? bodyOpen(room, pub, when, name) : bodyJoin(room, pub, when, name);
        return verifyBody(body, pub, sig) ? "" : "bad signature";
    }
    if (kind == "start") {
        const std::string opp = str("opponent");
        if (!validHexKey(opp) || opp == pub) return "bad opponent";
        return verifyBody(bodyStart(room, pub, opp, when), pub, sig) ? "" : "bad signature";
    }
    // turn
    if (!j.contains("moves") || !j["moves"].is_array()) return "no moves";
    if (j["moves"].size() > (size_t)(kCols * kRows)) return "too many moves";
    std::vector<MoveRecord> chain;
    chain.reserve(j["moves"].size());
    for (const auto& e : j["moves"]) {
        if (!e.is_object()) return "bad move entry";
        auto num = [&](const char* k) -> int {
            return e.contains(k) && e[k].is_number_integer() ? e[k].get<int>() : -1;
        };
        const int idx = num("i"), col = num("c");
        const std::string p = e.contains("p") && e["p"].is_string() ? e["p"].get<std::string>() : std::string();
        const std::string s = e.contains("s") && e["s"].is_string() ? e["s"].get<std::string>() : std::string();
        if (idx < 0 || col < 0 || col >= kCols) return "bad move";
        if (!validHexKey(p)) return "bad move key";
        if (!verifyBody(bodyMove(room, idx, col, p), p, s)) return "bad move signature";
        chain.push_back({idx, col, p, s});
    }
    return verifyBody(bodyTurn(room, pub, when, chain), pub, sig) ? "" : "bad signature";
}

Match::Match(std::string room) : room_(std::move(room)) {}

std::vector<MoveRecord> Match::validPrefix(const nlohmann::json& moves, const std::string& creator, const std::string& opponent) {
    std::vector<MoveRecord> out;
    State st;
    for (size_t i = 0; i < moves.size(); i++) {
        const auto& e = moves[i];
        const int idx = e.value("i", -1), col = e.value("c", -1);
        const std::string p = e.value("p", std::string());
        if (idx != (int)i) break;                      // indices must be 0,1,2,... in order
        const std::string want = (i % 2 == 0) ? creator : opponent;
        if (p != want) break;                          // strict alternation from the creator
        if (!fourline::play(st, col)) break;                     // illegal column, or the game is already over
        out.push_back({idx, col, p, e.value("s", std::string())});
    }
    return out;
}

void Match::rebuild() {
    // Creator: the earliest valid "open" (by time, then key) — deterministic across arrival orders.
    std::string creator, creatorName;
    int64_t bestWhen = 0;
    for (const auto& j : opens_) {
        const std::string pub = j["pub"];
        const int64_t when = j["when"];
        if (creator.empty() || when < bestWhen || (when == bestWhen && pub < creator)) {
            creator = pub; creatorName = j.value("name", std::string()); bestWhen = when;
        }
    }
    creator_ = creator;

    names_.clear();
    for (const auto& j : opens_) names_[j["pub"].get<std::string>()] = j.value("name", std::string());
    for (const auto& j : joins_) {
        const std::string pub = j["pub"];
        if (!names_.count(pub)) names_[pub] = j.value("name", std::string());
    }

    // Join candidates: every distinct valid joiner, excluding the creator itself.
    joiners_.clear();
    {
        std::set<std::string> seen;
        for (const auto& j : joins_) {
            const std::string pub = j["pub"];
            if (pub == creator_ || !seen.insert(pub).second) continue;
            joiners_.push_back(pub);
        }
    }

    // Start: the creator's earliest start (by time, then opponent key) naming someone other than itself.
    std::string opponent;
    bool haveStart = false;
    bestWhen = 0;
    for (const auto& j : starts_) {
        if (j["pub"] != creator_) continue;
        const std::string opp = j["opponent"];
        if (opp == creator_) continue;
        const int64_t when = j["when"];
        if (!haveStart || when < bestWhen || (when == bestWhen && opp < opponent)) {
            opponent = opp; bestWhen = when; haveStart = true;
        }
    }
    started_ = haveStart;
    opponent_ = haveStart ? opponent : std::string();

    chain_.clear();
    state_ = State{};
    if (!started_) return;

    // The best valid chain across every turn message: longest wins; equal length breaks the tie by
    // the smaller sha256 of the canonical chain, so every copy of the game agrees on a fork.
    std::string bestTie;
    for (const auto& j : turns_) {
        const std::string sender = j["pub"];
        if (sender != creator_ && sender != opponent_) continue;
        std::vector<MoveRecord> prefix = validPrefix(j["moves"], creator_, opponent_);
        if (prefix.empty()) continue;
        bool better = false;
        if (prefix.size() > chain_.size()) better = true;
        else if (prefix.size() == chain_.size()) {
            const std::string tk = tieKey(prefix);
            if (tk < bestTie) better = true;
        }
        if (better) {
            chain_ = std::move(prefix);
            bestTie = tieKey(chain_);
        }
    }
    State st;
    for (const auto& m : chain_) fourline::play(st, m.col);
    state_ = st;
}

bool Match::receive(const std::string& rawJson, int64_t nowMs, std::string* why) {
    nlohmann::json j = nlohmann::json::parse(rawJson, nullptr, false);
    if (j.is_discarded()) { if (why) *why = "not JSON"; return false; }
    const std::string bad = checkMessage(j, room_, nowMs);
    if (!bad.empty()) { if (why) *why = bad; return false; }
    if (std::find(seen_.begin(), seen_.end(), rawJson) != seen_.end()) return false;
    seen_.push_back(rawJson);
    const std::string kind = j["kind"];
    if (kind == "open") opens_.push_back(j);
    else if (kind == "join") joins_.push_back(j);
    else if (kind == "start") starts_.push_back(j);
    else if (kind == "turn") turns_.push_back(j);

    const std::string pc = creator_, po = opponent_;
    const bool ps = started_;
    const std::string pchain = chainCanonical(chain_);
    rebuild();
    return pc != creator_ || po != opponent_ || ps != started_ || pchain != chainCanonical(chain_);
}

std::string Match::nameOf(const std::string& pub) const {
    const auto it = names_.find(pub);
    return it == names_.end() ? std::string() : it->second;
}

int Match::playerIndex(const std::string& pub) const {
    if (pub.empty()) return -1;
    if (pub == creator_) return 0;
    if (started_ && pub == opponent_) return 1;
    return -1;
}

bool Match::myTurn(const std::string& pub) const {
    const int idx = playerIndex(pub);
    if (idx < 0 || !started_ || state_.over()) return false;
    return state_.toMove() == idx;
}

nlohmann::json Match::play(const Keys& me, const std::string& name, int col, int64_t whenMs, std::string& why) {
    (void)name;
    why.clear();
    const std::string pub = hexOf(me.pk.data(), me.pk.size());
    if (!started_) { why = "the match has not started yet"; return nlohmann::json(); }
    const int idx = playerIndex(pub);
    if (idx < 0) { why = "this key is not a player in this match"; return nlohmann::json(); }
    if (state_.over()) { why = "the game is over"; return nlohmann::json(); }
    if (state_.toMove() != idx) { why = "not your turn"; return nlohmann::json(); }
    if (!canPlay(state_, col)) { why = "illegal column"; return nlohmann::json(); }

    MoveRecord rec = signMove(me, room_, (int)chain_.size(), col);
    std::vector<MoveRecord> next = chain_;
    next.push_back(rec);
    nlohmann::json msg = makeTurn(me, room_, next, whenMs);
    receive(msg.dump(), whenMs);
    return msg;
}

nlohmann::json Match::start(const Keys& creator, const std::string& joinerPub, int64_t whenMs, std::string& why) {
    why.clear();
    const std::string pub = hexOf(creator.pk.data(), creator.pk.size());
    if (creator_.empty()) { why = "no open message yet"; return nlohmann::json(); }
    if (pub != creator_) { why = "only the room's creator can start it"; return nlohmann::json(); }
    if (!validHexKey(joinerPub) || joinerPub == creator_) { why = "bad opponent key"; return nlohmann::json(); }
    nlohmann::json msg = makeStart(creator, room_, joinerPub, whenMs);
    receive(msg.dump(), whenMs);
    return msg;
}

}  // namespace fourline
