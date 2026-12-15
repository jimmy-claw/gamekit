#include "mp.h"
#include <sodium.h>
#include <algorithm>
#include <climits>
#include <filesystem>
#include <fstream>
#include <set>
#include <tuple>

using nlohmann::json;

namespace gk::mp {

namespace {

std::string hexOf(const unsigned char* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; i++) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
    return s;
}

bool unhex(const std::string& h, std::vector<unsigned char>& out) {
    if (h.size() % 2) return false;
    out.clear();
    for (size_t i = 0; i < h.size(); i += 2) {
        int v = 0;
        for (int k = 0; k < 2; k++) {
            const char c = h[i + (size_t)k];
            int x = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;   // lower case only: one spelling
            if (x < 0) return false;
            v = v * 16 + x;
        }
        out.push_back((unsigned char)v);
    }
    return true;
}

bool isHex(const json& v, size_t bytes) {
    std::vector<unsigned char> b;
    return v.is_string() && unhex(v.get<std::string>(), b) && b.size() == bytes;
}

std::string sha256Hex(const std::string& s) {
    unsigned char h[32];
    crypto_hash_sha256(h, (const unsigned char*)s.data(), s.size());
    return hexOf(h, 32);
}

void putU64(std::string& m, uint64_t v) { for (int i = 0; i < 8; i++) m += (char)(unsigned char)(v >> (8 * i)); }

bool hasFloat(const json& v) {
    if (v.is_number_float()) return true;
    if (v.is_structured()) for (auto& x : v) if (hasFloat(x)) return true;
    return false;
}

const std::set<std::string> kKinds = {"open", "roster", "act", "skip", "leave", "remove"};
const std::set<std::string> kFields = {"v", "game", "room", "kind", "round", "slot", "seat", "pub", "prev", "state", "when", "body", "sig"};

bool seatKind(const std::string& k) { return k == "act" || k == "skip" || k == "leave" || k == "remove"; }

int targetOf(const json& m) {
    const json& b = m["body"];
    return b.contains("target") && b["target"].is_number_integer() ? b["target"].get<int>() : -1;
}

struct Init { Init() { if (sodium_init() < 0) abort(); } };
void init() { static Init once; }

}

// ---- Key, envelope ----

Key Key::make() {
    init();
    Key k;
    crypto_sign_keypair(k.pk.data(), k.sk.data());
    return k;
}

std::string Key::pub() const { return hexOf(pk.data(), 32); }

std::string canonical(const json& msg) {
    if (!msg.is_object() || hasFloat(msg)) return "";
    json m = msg;
    m.erase("sig");
    try {
        return std::string(kDomain) + "\n" + m.dump();   // keys sorted (nlohmann keeps objects in a std::map), no spaces
    } catch (...) {
        return "";   // invalid UTF-8
    }
}

std::string msgId(const json& msg) { return sha256Hex(canonical(msg)); }

void sign(json& msg, const Key& k) {
    init();
    msg["pub"] = k.pub();
    msg.erase("sig");
    const std::string c = canonical(msg);
    unsigned char sig[64];
    crypto_sign_detached(sig, nullptr, (const unsigned char*)c.data(), c.size(), k.sk.data());
    msg["sig"] = hexOf(sig, 64);
}

std::string checkEnvelope(const json& m) {
    init();
    if (!m.is_object()) return "not an object";
    for (auto& [k, v] : m.items()) if (!kFields.count(k)) return "unknown field " + k;
    for (auto& k : kFields) if (!m.contains(k)) return "missing field " + k;
    if (m["v"] != 1) return "version";
    if (!m["game"].is_string() || m["game"].get<std::string>().empty() || m["game"].get<std::string>().size() > 32) return "game";
    if (!m["kind"].is_string() || !kKinds.count(m["kind"].get<std::string>())) return "kind";
    const bool open = m["kind"] == "open";
    if (open ? m["room"] != "" : !isHex(m["room"], 32)) return "room";
    for (const char* k : {"round", "seat", "when"})
        if (!m[k].is_number_integer() || m[k].get<int64_t>() < 0) return k;
    if (m["seat"].get<int64_t>() > 1000) return "seat";
    if (!m["slot"].is_string() || m["slot"].get<std::string>().size() > 32) return "slot";
    for (const char* k : {"prev", "state"})
        if (!(m[k] == "" || isHex(m[k], 32))) return k;
    if (!isHex(m["pub"], 32)) return "pub";
    if (!isHex(m["sig"], 64)) return "sig";
    if (!m["body"].is_object()) return "body";
    const std::string c = canonical(m);
    if (c.empty()) return "not canonical (a float or invalid UTF-8)";
    std::vector<unsigned char> pub, sig;
    unhex(m["pub"].get<std::string>(), pub);
    unhex(m["sig"].get<std::string>(), sig);
    if (crypto_sign_verify_detached(sig.data(), (const unsigned char*)c.data(), c.size(), pub.data()) != 0) return "bad signature";
    return "";
}

std::string roomTopic(const std::string& game, const std::string& room) { return "/gk-mp/1/" + game + "/" + room + "/json"; }

json OpenRules::body() const {
    return {{"rules", rules}, {"params", params}, {"minSeats", minSeats}, {"maxSeats", maxSeats}, {"deadlines", deadlines},
            {"unresponsive", unresponsive}, {"nonce", nonce.empty() ? newSalt() : nonce}, {"name", name.substr(0, 128)}};
}

json makeOpen(const Key& creator, const std::string& game, const OpenRules& rules, int64_t whenMs) {
    json m = {{"v", 1}, {"game", game}, {"room", ""}, {"kind", "open"}, {"round", 0}, {"slot", ""}, {"seat", 0},
              {"prev", ""}, {"state", ""}, {"when", whenMs}, {"body", rules.body()}};
    sign(m, creator);
    return m;
}

// ---- Commitments ----

std::string newSalt() {
    init();
    unsigned char s[32];
    randombytes_buf(s, 32);
    return hexOf(s, 32);
}

std::string commit(const std::string& data, const std::string& saltHex, const std::string& room, int64_t round, int seat) {
    std::vector<unsigned char> r, s;
    if (!unhex(room, r) || r.size() != 32 || !unhex(saltHex, s) || s.size() != 32) return "";
    std::string m = std::string(kDomain) + "/commit";
    m.append((const char*)r.data(), 32);
    putU64(m, (uint64_t)round);
    putU64(m, (uint64_t)seat);
    m.append((const char*)s.data(), 32);
    m += data;
    return sha256Hex(m);
}

bool openCommit(const std::string& c, const std::string& data, const std::string& saltHex, const std::string& room, int64_t round, int seat) {
    const std::string x = commit(data, saltHex, room, round, seat);
    return !x.empty() && x == c;
}

// ---- Room ----

Room::Room(Spec spec, std::string room, std::string log) : spec_(std::move(spec)), id_(std::move(room)), log_(std::move(log)) {
    init();
    if (!log_.empty()) {
        std::ifstream in(log_);
        std::string line;
        while (std::getline(in, line)) {
            json m = json::parse(line, nullptr, false);
            if (!m.is_discarded()) keep(m, true);   // all checks again, but the clock: that one was done on arrival
        }
    }
    rebuild();
}

std::string Room::add(const std::string& bytes, int64_t nowMs) {
    if (bytes.size() > kMaxBytes) return "too big";
    json m = json::parse(bytes, nullptr, false);
    if (m.is_discarded()) return "not JSON";
    if (m.is_object() && m.contains("when") && m["when"].is_number_integer() && m["when"].get<int64_t>() > nowMs + kSkewMs)
        return "dated in the future";
    const std::string why = keep(m, false);
    if (why.empty()) rebuild();
    return why;
}

// The checks that don't need the rebuild; then it's stored and logged.
std::string Room::keep(const json& m, bool fromLog) {
    if (std::string why = checkEnvelope(m); !why.empty()) return why;
    if (m["game"] != spec_.id) return "another game";
    const std::string kind = m["kind"];
    const std::string id = msgId(m);
    if (kind == "open" ? id != id_ : m["room"] != id_) return kind == "open" ? "not this room's open" : "another room";
    if (!open_.is_null()) {
        if (kind != "open" && m["when"].get<int64_t>() < open_["when"].get<int64_t>()) return "dated before the open";
        if (kind == "roster" && m["pub"] != open_["pub"]) return "a roster not signed by the creator";
    }
    if (seatKind(kind) && !roster_.empty()) {
        const int64_t s = m["seat"];
        if (s >= (int64_t)roster_.size() || m["pub"] != roster_[(size_t)s]) return "not seated there";
    }
    if (msgs_.count(id)) return "duplicate";
    msgs_[id] = m;
    if (!fromLog && !log_.empty()) {
        std::ofstream out(log_, std::ios::app);
        out << m.dump() << "\n";
    }
    return "";
}

int Room::seatOf(const std::string& pub) const {
    for (size_t i = 0; i < roster_.size(); i++) if (roster_[i] == pub) return (int)i;
    return -1;
}

json Room::view(int seat) const { return game_ ? game_->view(seat) : json::object(); }

int64_t Room::deadline(const std::string& slot) const {
    if (open_.is_null()) return kDefaultDeadlineMs;
    const json& d = open_["body"]["deadlines"];
    if (d.is_object() && d.contains(slot) && d[slot].is_number_integer()) return d[slot].get<int64_t>();
    if (d.is_object() && d.contains("*") && d["*"].is_number_integer()) return d["*"].get<int64_t>();
    return kDefaultDeadlineMs;
}

// The later of: the end of the previous round, and this seat's own previous message.
int64_t Room::dueSince(int seat) const {
    if (seat < 0 || seat >= (int)lastWhen_.size()) return roundStart_;
    return std::max(roundStart_, lastWhen_[(size_t)seat]);
}

std::string Room::hashState() const {
    std::string m = std::string(kDomain) + "/state" + id_;
    putU64(m, (uint64_t)round_);
    putU64(m, game_ ? game_->stateHash32() : 0);
    for (bool l : live_) m += l ? '1' : '0';
    return sha256Hex(m);
}

void Room::voidRoom(const std::string& why) {
    phase_ = "void";
    why_ = why;
    waiting_.clear();
    winners_.clear();
}

json Room::composeRoster(const Key& k, const std::vector<std::string>& pubs, int64_t nowMs, std::string& why) const {
    if (open_.is_null()) { why = "no open yet"; return nullptr; }
    if (open_["pub"] != k.pub()) { why = "only the creator signs the roster"; return nullptr; }
    json m = {{"v", 1}, {"game", spec_.id}, {"room", id_}, {"kind", "roster"}, {"round", 0}, {"slot", ""}, {"seat", 0},
              {"prev", id_}, {"state", ""}, {"when", nowMs}, {"body", {{"seats", pubs}}}};
    sign(m, k);
    return m;
}

json Room::compose(const Key& k, const std::string& kind, const std::string& slot, const json& body, int target, int64_t nowMs,
                   std::string& why) const {
    if (phase_ != "playing") { why = "the room is " + phase_; return nullptr; }
    if (!seatKind(kind)) { why = "kind"; return nullptr; }
    const int seat = seatOf(k.pub());
    if (seat < 0) { why = "not seated"; return nullptr; }
    if (!live_[(size_t)seat]) { why = "out of the game"; return nullptr; }
    json b = body.is_object() ? body : json::object();
    if (kind == "skip" || kind == "remove") b["target"] = target;
    json m = {{"v", 1}, {"game", spec_.id}, {"room", id_}, {"kind", kind}, {"round", round_}, {"slot", slot}, {"seat", seat},
              {"prev", head_[(size_t)seat].empty() ? rosterId_ : head_[(size_t)seat]}, {"state", state_}, {"when", nowMs}, {"body", b}};
    sign(m, k);
    if (m.dump().size() > kMaxBytes) { why = "too big"; return nullptr; }
    return m;
}

// The game, from the message set alone. Called after every new message.
void Room::rebuild() {
    game_.reset();
    open_ = nullptr;
    phase_ = "waiting for the open";
    why_.clear(); state_.clear(); rosterId_.clear();
    roster_.clear(); head_.clear(); lastWhen_.clear(); headWhen_.clear(); streak_.clear(); live_.clear();
    round_ = 0; roundStart_ = 0;
    waiting_.clear(); winners_.clear(); equivocations_.clear(); problems_.clear(); missing_.clear();
    auto problem = [&](const json& m, const std::string& why) {
        problems_.push_back(m["kind"].get<std::string>() + " r" + std::to_string(m["round"].get<int64_t>()) + " seat " +
                            std::to_string(m["seat"].get<int64_t>()) + ": " + why);
    };

    auto oi = msgs_.find(id_);
    if (oi == msgs_.end()) return;
    open_ = oi->second;
    const std::string creator = open_["pub"];
    const int64_t openWhen = open_["when"];
    int unresponsive = kDefaultUnresponsive;
    json params;
    try {
        const json& ob = open_["body"];
        if (ob.at("rules").get<int>() != spec_.rulesVersion) return voidRoom("another rules version");
        const int lo = ob.at("minSeats").get<int>(), hi = ob.at("maxSeats").get<int>();
        if (lo < spec_.minSeats || hi > spec_.maxSeats || lo > hi) return voidRoom("seat limits out of the game's range");
        unresponsive = ob.at("unresponsive").get<int>();
        params = ob.at("params");
        if (!ob.at("deadlines").is_object()) return voidRoom("deadlines");
    } catch (...) {
        return voidRoom("a malformed open");
    }

    // The roster: one, from the creator. Two different ones void the room.
    std::vector<const json*> rosters;
    for (auto& [id, m] : msgs_) {
        if (m["kind"] != "roster") continue;
        if (m["pub"] != creator) { problem(m, "a roster not signed by the creator"); continue; }
        if (m["when"].get<int64_t>() < openWhen) { problem(m, "dated before the open"); continue; }
        rosters.push_back(&m);
    }
    if (rosters.size() > 1) {
        equivocations_.push_back({0, 0, *rosters[0], *rosters[1]});
        return voidRoom("the creator signed two rosters");
    }
    if (rosters.empty()) { phase_ = "waiting for the roster"; return; }
    const json& ros = *rosters[0];
    rosterId_ = msgId(ros);
    const json& seats = ros["body"].contains("seats") ? ros["body"]["seats"] : json();
    const int lo = open_["body"]["minSeats"], hi = open_["body"]["maxSeats"];
    if (!seats.is_array() || (int)seats.size() < lo || (int)seats.size() > hi) return voidRoom("a roster outside the seat limits");
    std::set<std::string> distinct;
    for (auto& p : seats) {
        if (!isHex(p, 32)) return voidRoom("a roster with a bad key");
        distinct.insert(p.get<std::string>());
        roster_.push_back(p);
    }
    if (distinct.size() != roster_.size()) return voidRoom("a roster with a seat twice");
    if (roster_[0] != creator) return voidRoom("the creator isn't seat 0");
    const int n = (int)roster_.size();
    std::string whyMake;
    try { game_ = spec_.make(params, n, id_, whyMake); } catch (...) { whyMake = "the game threw"; }
    if (!game_) { roster_.clear(); return voidRoom("params refused: " + whyMake); }
    const int64_t rosterWhen = ros["when"];

    // Seat chains. Each message points at its seat's previous one (the first at the roster).
    // Two messages on one link is a fork: the seat signed two histories.
    std::vector<int64_t> eqRound((size_t)n, INT64_MAX);
    std::set<std::pair<std::string, std::string>> pairs;   // a re-signed act is a fork and a double slot: one proof
    auto equivocate = [&](int seat, const json& a, const json& b) {
        const std::string x = msgId(a), y = msgId(b);
        if (!pairs.insert({std::min(x, y), std::max(x, y)}).second) return;
        const int64_t r = std::min(a["round"].get<int64_t>(), b["round"].get<int64_t>());
        equivocations_.push_back({seat, r, a, b});
        eqRound[(size_t)seat] = std::min(eqRound[(size_t)seat], r);
    };
    std::map<std::pair<int, std::string>, std::vector<const json*>> kids;
    for (auto& [id, m] : msgs_) {
        if (!seatKind(m["kind"])) continue;
        const int64_t s = m["seat"];
        if (s >= n || m["pub"] != roster_[(size_t)s]) { problem(m, "not seated there"); continue; }
        if (m["when"].get<int64_t>() < openWhen) { problem(m, "dated before the open"); continue; }
        if ((m["kind"] == "skip" || m["kind"] == "remove") && (targetOf(m) < 0 || targetOf(m) >= n)) { problem(m, "no target"); continue; }
        kids[{(int)s, m["prev"].get<std::string>()}].push_back(&m);
    }
    std::set<const json*> linked;
    head_.assign((size_t)n, "");
    headWhen_.assign((size_t)n, rosterWhen);
    for (int s = 0; s < n; s++) {
        struct At { std::string id; int64_t when; int depth; };
        std::vector<At> stack{{rosterId_, INT64_MIN, 0}};
        int best = 0;
        while (!stack.empty()) {
            At at = stack.back();
            stack.pop_back();
            auto it = kids.find({s, at.id});
            if (it == kids.end()) continue;
            if (it->second.size() > 1) equivocate(s, *it->second[0], *it->second[1]);
            for (const json* k : it->second) {
                const int64_t w = (*k)["when"];
                if (at.when != INT64_MIN && w + kSkewMs < at.when) { problem(*k, "back-dated in its chain"); continue; }
                linked.insert(k);
                const std::string kid = msgId(*k);
                if (at.depth + 1 > best) { best = at.depth + 1; head_[(size_t)s] = kid; headWhen_[(size_t)s] = w; }
                stack.push_back({kid, w, at.depth + 1});
            }
        }
    }
    std::set<std::string> miss;
    for (auto& [key, ms] : kids)
        for (const json* m : ms)
            if (!linked.count(m)) {
                if (!msgs_.count(key.second) && key.second != rosterId_) miss.insert(key.second);
                else problem(*m, "not linked to its seat's chain");
            }
    missing_.assign(miss.begin(), miss.end());

    // Slots. Two different acts for one slot, made in one state, are equivocation. (Made in
    // different states they can't both count: only the one matching the rebuilt state is used.)
    // Skips, leaves and removes only ever take a seat out, so a second one changes nothing.
    using SlotKey = std::tuple<int64_t, std::string, std::string, int, int, std::string>;   // round, kind, slot, target, seat, state
    std::map<SlotKey, std::vector<const json*>> slots;
    auto I = [](const json& m, const char* k) { return m[k].get<int64_t>(); };
    auto S = [](const json& m, const char* k) { return m[k].get<std::string>(); };
    for (const json* m : linked)
        slots[SlotKey{I(*m, "round"), S(*m, "kind"), S(*m, "slot"), targetOf(*m), (int)I(*m, "seat"), S(*m, "state")}].push_back(m);
    using Rss = std::tuple<int64_t, std::string, int>;
    std::map<Rss, std::vector<const json*>> acts, skips;   // (round, slot, seat) and (round, slot, target)
    std::map<int64_t, std::vector<const json*>> leaves, removes;
    for (auto& [key, ms] : slots) {
        std::sort(ms.begin(), ms.end(), [](const json* a, const json* b) { return msgId(*a) < msgId(*b); });
        if (std::get<1>(key) == "act" && ms.size() > 1) { equivocate(std::get<4>(key), *ms[0], *ms[1]); continue; }
        for (const json* pm : ms) {
            const json& m = *pm;
            const std::string kind = m["kind"];
            if (kind == "act") acts[Rss{I(m, "round"), S(m, "slot"), (int)I(m, "seat")}].push_back(&m);
            else if (kind == "skip") skips[Rss{I(m, "round"), S(m, "slot"), targetOf(m)}].push_back(&m);
            else if (kind == "leave") leaves[I(m, "round")].push_back(&m);
            else removes[I(m, "round")].push_back(&m);
        }
    }

    // The rounds.
    live_.assign((size_t)n, true);
    streak_.assign((size_t)n, 0);
    lastWhen_.assign((size_t)n, rosterWhen);
    roundStart_ = rosterWhen;
    state_ = hashState();
    phase_ = "playing";
    auto liveCount = [&] { return (int)std::count(live_.begin(), live_.end(), true); };
    auto out = [&](int s) { if (live_[(size_t)s]) { live_[(size_t)s] = false; game_->eliminate(s); } };
    bool ended = false;
    for (int guard = 0; guard < 1000000; guard++) {
        const int64_t r = round_;
        // Start of the round: who is out from here on. The round's state was fixed before this.
        for (int s = 0; s < n; s++) if (eqRound[(size_t)s] <= r) out(s);
        for (const json* m : leaves[r]) out((*m)["seat"].get<int>());
        std::map<int, std::set<int>> removers;
        for (const json* m : removes[r]) {
            const int s = (*m)["seat"];
            if (live_[(size_t)s] && s != targetOf(*m)) removers[targetOf(*m)].insert(s);
        }
        for (auto& [t, by] : removers) {
            const int others = std::max(0, liveCount() - (live_[(size_t)t] ? 1 : 0));
            const bool host = by.count(0) && t != 0;
            const bool majority = (int)by.size() * 2 > others;
            if (!live_[(size_t)t]) continue;
            if (streak_[(size_t)t] < unresponsive || (!host && !majority)) {
                for (const json* m : removes[r]) if (targetOf(*m) == t) problem(*m, "remove refused: not unresponsive or not enough signers");
                continue;
            }
            out(t);
        }
        if (game_->over() || liveCount() <= 1) { ended = true; break; }
        std::vector<Due> dues = game_->due();
        if (dues.empty()) { ended = true; break; }
        std::stable_sort(dues.begin(), dues.end(), [](const Due& a, const Due& b) { return a.seat < b.seat; });

        std::vector<json> bodies(dues.size());
        std::vector<bool> skipped(dues.size(), false);
        std::vector<Due> wait;
        std::vector<int64_t> actedWhen(dues.size(), -1);
        int64_t end = roundStart_;
        for (size_t i = 0; i < dues.size(); i++) {
            const Due& d = dues[i];
            if (d.seat < 0 || d.seat >= n) return voidRoom("the game named a seat that doesn't exist");
            if (!live_[(size_t)d.seat]) { skipped[i] = true; continue; }
            const int64_t from = dueSince(d.seat) + deadline(d.slot);
            std::set<int> by;
            int64_t skipEnd = 0;
            for (const json* m : skips[Rss{r, d.slot, d.seat}]) {
                const int s = (*m)["seat"];
                if (s == d.seat || !live_[(size_t)s]) problem(*m, "a skip from a seat that can't skip this");
                else if ((*m)["state"] != state_) problem(*m, "state mismatch");
                else if ((*m)["when"].get<int64_t>() < from) problem(*m, "skip too early");
                else { by.insert(s); skipEnd = std::max(skipEnd, (*m)["when"].get<int64_t>()); }
            }
            if ((int)by.size() * 2 > liveCount() - 1) {   // a skip quorum wins over a late act
                skipped[i] = true;
                end = std::max(end, skipEnd);
                continue;
            }
            bool filled = false;
            for (const json* m : acts[Rss{r, d.slot, d.seat}]) {
                if ((*m)["state"] != state_) { problem(*m, "state mismatch"); continue; }
                std::string why;
                try { why = game_->check(d, (*m)["body"]); } catch (...) { why = "the game threw"; }
                if (!why.empty()) { problem(*m, "refused by the rules: " + why); continue; }
                bodies[i] = (*m)["body"];
                actedWhen[i] = (*m)["when"];
                end = std::max(end, actedWhen[i]);
                filled = true;
                break;
            }
            if (!filled) wait.push_back(d);
        }
        if (!wait.empty()) { waiting_ = wait; break; }

        // Two players: a timeout is an exit, not a pass.
        if (n == 2) {
            bool exit = false;
            for (size_t i = 0; i < dues.size(); i++) if (skipped[i] && live_[(size_t)dues[i].seat]) { out(dues[i].seat); exit = true; }
            if (exit) continue;
        }
        std::string why;
        try { why = game_->resolve(dues, bodies, skipped); } catch (...) { why = "the game threw"; }
        if (!why.empty()) return voidRoom("the game refused a round: " + why);
        for (size_t i = 0; i < dues.size(); i++) {
            const size_t s = (size_t)dues[i].seat;
            if (skipped[i]) { if (live_[s]) streak_[s]++; }
            else { streak_[s] = 0; lastWhen_[s] = actedWhen[i]; }
        }
        roundStart_ = end;
        round_++;
        state_ = hashState();
    }
    if (ended) {
        phase_ = "over";
        if (game_->over()) { for (int w : game_->winners()) if (w >= 0 && w < n && live_[(size_t)w]) winners_.push_back(w); }
        else if (liveCount() == 1) winners_.push_back((int)(std::find(live_.begin(), live_.end(), true) - live_.begin()));
    }
}

// ---- Transport ----

size_t LoopbackHub::deliver() {
    std::vector<std::pair<std::string, std::string>> q;
    q.swap(queue);
    for (auto& [topic, bytes] : q)
        for (size_t i = 0; i < subs.size(); i++)
            if (subs[i].topic == topic) subs[i].on(bytes);
    return q.size();
}

namespace {
struct Loopback : Net {
    std::shared_ptr<LoopbackHub> hub;
    void subscribe(const std::string& topic, OnMessage on) override { hub->subs.push_back({topic, std::move(on)}); }
    bool send(const std::string& topic, const std::string& bytes, std::string&) override {
        hub->queue.emplace_back(topic, bytes);
        hub->sent.emplace_back(topic, bytes);
        return true;
    }
    void history(const std::string& topic, int64_t, OnMessage on) override {
        auto all = hub->sent;
        for (auto& [t, b] : all) if (t == topic) on(b);
    }
};
}

std::unique_ptr<Net> loopback(std::shared_ptr<LoopbackHub> hub) {
    auto n = std::make_unique<Loopback>();
    n->hub = std::move(hub);
    return n;
}

// ---- Player ----

Player::Player(Spec spec, Key key, std::unique_ptr<Net> net, std::string dir, Clock clock)
    : spec_(std::move(spec)), key_(key), net_(std::move(net)), dir_(std::move(dir)), clock_(std::move(clock)) {}

std::string Player::create(const OpenRules& rules) {
    const json open = makeOpen(key_, spec_.id, rules, clock_());
    const std::string room = msgId(open);
    join(room);
    std::string why;
    post(open, why);
    return room;
}

void Player::join(const std::string& room) {
    std::string log;
    if (!dir_.empty()) {
        std::filesystem::create_directories(dir_ + "/mp");
        log = dir_ + "/mp/" + room + ".log";
    }
    room_ = std::make_unique<Room>(spec_, room, log);
    const std::string topic = roomTopic(spec_.id, room);
    auto on = [this](const std::string& bytes) { room_->add(bytes, clock_()); };
    net_->subscribe(topic, on);
    net_->history(topic, 0, on);   // step 3: since the newest message in the log minus 10 min, paged
}

bool Player::post(const json& msg, std::string& why) {
    if (msg.is_null()) return false;
    const std::string bytes = msg.dump();
    why = room_->add(bytes, clock_());
    if (!why.empty() && why != "duplicate") return false;
    return net_->send(roomTopic(spec_.id, room_->id()), bytes, why);
}

bool Player::roster(const std::vector<std::string>& pubs, std::string& why) {
    return post(room_->composeRoster(key_, pubs, clock_(), why), why);
}

bool Player::act(const std::string& slot, const json& body, std::string& why) {
    const int s = seat();
    bool due = false;
    for (auto& d : room_->due()) if (d.seat == s && d.slot == slot) due = true;
    if (!due) { why = "not due"; return false; }
    if (room_->game()) { why = room_->game()->check({s, slot}, body); if (!why.empty()) return false; }
    return post(room_->compose(key_, "act", slot, body, -1, clock_(), why), why);
}

bool Player::skip(int target, std::string& why) {
    for (auto& d : room_->due()) {
        if (d.seat != target) continue;
        if (clock_() < room_->dueSince(target) + room_->deadline(d.slot)) { why = "its deadline hasn't passed"; return false; }
        return post(room_->compose(key_, "skip", d.slot, json::object(), target, clock_(), why), why);
    }
    why = "that seat isn't due";
    return false;
}

bool Player::leave(std::string& why) { return post(room_->compose(key_, "leave", "", json::object(), -1, clock_(), why), why); }

bool Player::remove(int target, std::string& why) {
    if (room_->skipStreak(target) < (room_->open().is_null() ? kDefaultUnresponsive : room_->open()["body"]["unresponsive"].get<int>())) {
        why = "that seat isn't unresponsive yet";
        return false;
    }
    return post(room_->compose(key_, "remove", "", json::object(), target, clock_(), why), why);
}

}
