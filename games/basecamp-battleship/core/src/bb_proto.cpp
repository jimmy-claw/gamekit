#include "bb_proto.h"
#include <algorithm>
#include <cctype>
#include <set>
#include <sodium.h>

using nlohmann::json;

namespace bb {

namespace {

const char* kAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";   // 32 symbols, no 0/O/1/I
const char* kPrefix = "basecamp-battleship/v1\n";
constexpr int64_t kFutureMs = 5 * 60 * 1000;
constexpr int64_t kMaxAgeMs = 14LL * 86400 * 1000;

bool validSeed() {
    static bool ok = (sodium_init() >= 0);
    return ok;
}

std::string bodyOpen(const std::string& room, const std::string& pub, int64_t whenMs, const std::string& name) {
    return std::string(kPrefix) + "open\n" + room + "\n" + pub + "\n" + std::to_string(whenMs) + "\n" + name;
}
std::string bodyJoin(const std::string& room, const std::string& pub, int64_t whenMs, const std::string& name) {
    return std::string(kPrefix) + "join\n" + room + "\n" + pub + "\n" + std::to_string(whenMs) + "\n" + name;
}
std::string bodyStart(const std::string& room, const std::string& pub, const std::string& opponent, int64_t whenMs) {
    return std::string(kPrefix) + "start\n" + room + "\n" + pub + "\n" + opponent + "\n" + std::to_string(whenMs);
}
std::string joinLines(const std::vector<std::string>& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); i++) { if (i) s.push_back('\n'); s += v[i]; }
    return s;
}
std::string bodyFleet(const std::string& room, const std::string& pub, int64_t whenMs, const std::vector<std::string>& cells) {
    return std::string(kPrefix) + "fleet\n" + room + "\n" + pub + "\n" + std::to_string(whenMs) + "\n" + joinLines(cells);
}
std::string bodyShot(const std::string& room, const std::string& pub, int64_t whenMs, int seq, int cell) {
    return std::string(kPrefix) + "shot\n" + room + "\n" + pub + "\n" + std::to_string(whenMs) + "\n" +
           std::to_string(seq) + "\n" + std::to_string(cell);
}
std::string bodyAnswer(const std::string& room, const std::string& pub, int64_t whenMs, int seq, int cell,
                       const std::string& salt, int bit) {
    return std::string(kPrefix) + "answer\n" + room + "\n" + pub + "\n" + std::to_string(whenMs) + "\n" +
           std::to_string(seq) + "\n" + std::to_string(cell) + "\n" + salt + "\n" + (bit ? "1" : "0");
}
std::string shipsCanonical(const std::vector<Ship>& ships) {
    std::vector<Ship> s = ships;
    std::sort(s.begin(), s.end(), [](const Ship& a, const Ship& b) { return a.type < b.type; });
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (i) out.push_back(';');
        out += std::to_string(s[i].type) + ":" + std::to_string(s[i].row) + ":" + std::to_string(s[i].col) + ":" +
               std::to_string(s[i].rot);
    }
    return out;
}
std::string bodyForfeit(const std::string& room, const std::string& pub, int64_t whenMs) {
    return std::string(kPrefix) + "forfeit\n" + room + "\n" + pub + "\n" + std::to_string(whenMs);
}
std::string bodyReveal(const std::string& room, const std::string& pub, int64_t whenMs, const std::string& ships,
                       const std::vector<std::string>& salts) {
    return std::string(kPrefix) + "reveal\n" + room + "\n" + pub + "\n" + std::to_string(whenMs) + "\n" + ships + "\n" +
           joinLines(salts);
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

bool validHexKey(const std::string& h) {
    std::vector<unsigned char> b;
    return hexTo(h, b) && b.size() == 32;
}
bool validHashHex(const std::string& h) {
    if (h.size() != 64) return false;
    for (unsigned char c : h) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}
bool validSalt(const std::string& s) {
    if (s.size() != 32) return false;
    for (unsigned char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

bool shipJson(const json& e, Ship& s) {
    if (!e.is_object()) return false;
    auto geti = [&](const char* k, int lo, int hi, int& out) -> bool {
        if (!e.contains(k) || !e[k].is_number_integer()) return false;
        out = e[k].get<int>();
        return out >= lo && out <= hi;
    };
    int t, r, c, ro;
    if (!geti("type", 0, kShipCount - 1, t)) return false;
    if (!geti("row", 0, kSize - 1, r)) return false;
    if (!geti("col", 0, kSize - 1, c)) return false;
    if (!geti("rot", 0, 3, ro)) return false;
    s.type = t; s.row = r; s.col = c; s.rot = ro;
    return true;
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
        if (!memchr(kAlphabet, c, 32)) return false;
    }
    return true;
}

std::string roomTopic(const std::string& code) { return "/basecamp-battleship/1/room-" + code + "/json"; }

std::string cleanName(const std::string& raw) {
    std::string out;
    bool lastSpace = true;
    for (unsigned char c : raw) {
        if (c < 0x20 || c == 0x7f) c = ' ';
        if (c == ' ') {
            if (lastSpace) continue;
            lastSpace = true;
        } else lastSpace = false;
        out.push_back((char)c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > 24) {
        size_t cut = 24;
        while (cut > 0 && ((unsigned char)out[cut] & 0xC0) == 0x80) cut--;
        out.resize(cut);
    }
    return out;
}

std::string newSalt() {
    unsigned char r[16] = {0};
    if (validSeed()) randombytes_buf(r, sizeof(r));
    return hexOf(r, sizeof(r));
}

std::string cellHash(const std::string& room, const std::string& pub, int index, const std::string& salt, int bit) {
    const std::string body = std::string(kPrefix) + "cell\n" + room + "\n" + pub + "\n" + std::to_string(index) + "\n" +
                             salt + "\n" + (bit ? "1" : "0");
    unsigned char h[crypto_hash_sha256_BYTES];
    crypto_hash_sha256(h, (const unsigned char*)body.data(), body.size());
    return hexOf(h, sizeof(h));
}

json makeOpen(const Keys& me, const std::string& room, const std::string& name, int64_t whenMs) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size()), n = cleanName(name);
    json j = {{"t", "bb"}, {"v", 1}, {"room", room}, {"kind", "open"}, {"pub", pub}, {"name", n}, {"when", whenMs}};
    j["sig"] = signBody(me, bodyOpen(room, pub, whenMs, n));
    return j;
}
json makeJoin(const Keys& me, const std::string& room, const std::string& name, int64_t whenMs) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size()), n = cleanName(name);
    json j = {{"t", "bb"}, {"v", 1}, {"room", room}, {"kind", "join"}, {"pub", pub}, {"name", n}, {"when", whenMs}};
    j["sig"] = signBody(me, bodyJoin(room, pub, whenMs, n));
    return j;
}
json makeStart(const Keys& creator, const std::string& room, const std::string& opponentPub, int64_t whenMs) {
    const std::string pub = hexOf(creator.pk.data(), creator.pk.size());
    json j = {{"t", "bb"}, {"v", 1}, {"room", room}, {"kind", "start"}, {"pub", pub}, {"opponent", opponentPub},
              {"when", whenMs}};
    j["sig"] = signBody(creator, bodyStart(room, pub, opponentPub, whenMs));
    return j;
}
json makeFleet(const Keys& me, const std::string& room, int64_t whenMs, const std::vector<std::string>& cells) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size());
    json j = {{"t", "bb"}, {"v", 1}, {"room", room}, {"kind", "fleet"}, {"pub", pub}, {"when", whenMs}, {"cells", cells}};
    j["sig"] = signBody(me, bodyFleet(room, pub, whenMs, cells));
    return j;
}
json makeShot(const Keys& me, const std::string& room, int64_t whenMs, int seq, int cell) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size());
    json j = {{"t", "bb"}, {"v", 1}, {"room", room}, {"kind", "shot"}, {"pub", pub}, {"when", whenMs},
              {"seq", seq}, {"cell", cell}};
    j["sig"] = signBody(me, bodyShot(room, pub, whenMs, seq, cell));
    return j;
}
json makeAnswer(const Keys& me, const std::string& room, int64_t whenMs, int seq, int cell, const std::string& salt,
                int bit) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size());
    json j = {{"t", "bb"}, {"v", 1}, {"room", room}, {"kind", "answer"}, {"pub", pub}, {"when", whenMs},
              {"seq", seq}, {"cell", cell}, {"salt", salt}, {"bit", bit}};
    j["sig"] = signBody(me, bodyAnswer(room, pub, whenMs, seq, cell, salt, bit));
    return j;
}
json makeReveal(const Keys& me, const std::string& room, int64_t whenMs, const std::vector<Ship>& ships,
                const std::vector<std::string>& salts) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size());
    json sj = json::array();
    std::vector<Ship> s = ships;
    std::sort(s.begin(), s.end(), [](const Ship& a, const Ship& b) { return a.type < b.type; });
    for (const Ship& x : s) sj.push_back({{"type", x.type}, {"row", x.row}, {"col", x.col}, {"rot", x.rot}});
    json j = {{"t", "bb"}, {"v", 1}, {"room", room}, {"kind", "reveal"}, {"pub", pub}, {"when", whenMs},
              {"ships", sj}, {"salts", salts}};
    j["sig"] = signBody(me, bodyReveal(room, pub, whenMs, shipsCanonical(s), salts));
    return j;
}

json makeForfeit(const Keys& me, const std::string& room, int64_t whenMs) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size());
    json j = {{"t", "bb"}, {"v", 1}, {"room", room}, {"kind", "forfeit"}, {"pub", pub}, {"when", whenMs}};
    j["sig"] = signBody(me, bodyForfeit(room, pub, whenMs));
    return j;
}

std::string checkMessage(const json& j, const std::string& room, int64_t nowMs) {
    if (!j.is_object()) return "not an object";
    auto str = [&](const char* k) -> std::string {
        return j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : std::string();
    };
    if (str("t") != "bb") return "not a basecamp-battleship message";
    if (!j.contains("v") || !j["v"].is_number_integer() || j["v"] != 1) return "unknown version";
    if (str("room") != room) return "another room";
    const std::string kind = str("kind"), pub = str("pub"), sig = str("sig");
    if (kind != "open" && kind != "join" && kind != "start" && kind != "fleet" && kind != "shot" &&
        kind != "answer" && kind != "reveal" && kind != "forfeit")
        return "unknown kind";
    if (!validHexKey(pub)) return "bad public key";
    if (!j.contains("when") || !j["when"].is_number_integer()) return "no time";
    const int64_t when = j["when"].get<int64_t>();
    if (when > nowMs + kFutureMs) return "message from the future";
    if (when < nowMs - kMaxAgeMs) return "message too old";

    if (kind == "open" || kind == "join") {
        if (!j.contains("name") || !j["name"].is_string()) return "no name";
        const std::string name = str("name");
        if (name.size() > 96) return "name too long";
        for (unsigned char c : name) if (c < 0x20 || c == 0x7f) return "bad name";
        const std::string body = kind == "open" ? bodyOpen(room, pub, when, name) : bodyJoin(room, pub, when, name);
        return verifyBody(body, pub, sig) ? "" : "bad signature";
    }
    if (kind == "start") {
        const std::string opp = str("opponent");
        if (!validHexKey(opp) || opp == pub) return "bad opponent";
        return verifyBody(bodyStart(room, pub, opp, when), pub, sig) ? "" : "bad signature";
    }
    if (kind == "forfeit") {
        return verifyBody(bodyForfeit(room, pub, when), pub, sig) ? "" : "bad signature";
    }
    if (kind == "fleet") {
        if (!j.contains("cells") || !j["cells"].is_array() || j["cells"].size() != (size_t)kCells) return "a fleet has 100 cell commitments";
        std::vector<std::string> cells;
        cells.reserve(kCells);
        for (const auto& c : j["cells"]) {
            if (!c.is_string() || !validHashHex(c.get<std::string>())) return "bad cell commitment";
            cells.push_back(c.get<std::string>());
        }
        return verifyBody(bodyFleet(room, pub, when, cells), pub, sig) ? "" : "bad signature";
    }
    if (kind == "shot") {
        if (!j.contains("seq") || !j["seq"].is_number_integer()) return "no seq";
        if (!j.contains("cell") || !j["cell"].is_number_integer()) return "no cell";
        const int seq = j["seq"].get<int>(), cell = j["cell"].get<int>();
        if (seq < 0 || seq >= kCells) return "bad seq";
        if (cell < 0 || cell >= kCells) return "bad cell";
        return verifyBody(bodyShot(room, pub, when, seq, cell), pub, sig) ? "" : "bad signature";
    }
    if (kind == "answer") {
        if (!j.contains("seq") || !j["seq"].is_number_integer()) return "no seq";
        if (!j.contains("cell") || !j["cell"].is_number_integer()) return "no cell";
        if (!j.contains("salt") || !j["salt"].is_string() || !validSalt(j["salt"].get<std::string>())) return "bad salt";
        if (!j.contains("bit") || !j["bit"].is_number_integer()) return "no bit";
        const int seq = j["seq"].get<int>(), cell = j["cell"].get<int>(), bit = j["bit"].get<int>();
        if (seq < 0 || seq >= kCells) return "bad seq";
        if (cell < 0 || cell >= kCells) return "bad cell";
        if (bit != 0 && bit != 1) return "bad bit";
        return verifyBody(bodyAnswer(room, pub, when, seq, cell, j["salt"].get<std::string>(), bit), pub, sig) ? ""
                                                                                                               : "bad signature";
    }
    // reveal
    if (!j.contains("ships") || !j["ships"].is_array() || j["ships"].size() != (size_t)kShipCount) return "a reveal has five ships";
    std::vector<Ship> ships;
    for (const auto& e : j["ships"]) {
        Ship s;
        if (!shipJson(e, s)) return "bad ship";
        ships.push_back(s);
    }
    if (!j.contains("salts") || !j["salts"].is_array() || j["salts"].size() != (size_t)kCells) return "a reveal has 100 salts";
    std::vector<std::string> salts;
    salts.reserve(kCells);
    for (const auto& s : j["salts"]) {
        if (!s.is_string() || !validSalt(s.get<std::string>())) return "bad salt";
        salts.push_back(s.get<std::string>());
    }
    return verifyBody(bodyReveal(room, pub, when, shipsCanonical(ships), salts), pub, sig) ? "" : "bad signature";
}

Match::Match(std::string room) : room_(std::move(room)) {
    std::fill(&shotBefore_[0][0], &shotBefore_[0][0] + 2 * kCells, false);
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

void Match::rebuild() {
    // creator: earliest valid open
    std::string creator;
    int64_t bestWhen = 0;
    for (const auto& j : opens_) {
        const std::string pub = j["pub"];
        const int64_t when = j["when"];
        if (creator.empty() || when < bestWhen || (when == bestWhen && pub < creator)) {
            creator = pub; bestWhen = when;
        }
    }
    creator_ = creator;

    // A start message is self-sufficient: if the joiner never received the creator's open
    // message (Delivery does not replay old messages; the Store may lag), the earliest start's
    // signer is the creator and the start names the opponent.
    if (creator_.empty()) {
        const json* bs = nullptr;
        for (const auto& j : starts_) {
            const int64_t when = j["when"];
            if (!bs || when < bs->at("when").get<int64_t>() ||
                (when == bs->at("when").get<int64_t>() && j["sig"].get<std::string>() < bs->at("sig").get<std::string>()))
                bs = &j;
        }
        if (bs) creator_ = (*bs)["pub"].get<std::string>();
    }

    names_.clear();
    for (const auto& j : opens_) names_[j["pub"].get<std::string>()] = j.value("name", std::string());
    for (const auto& j : joins_) {
        const std::string pub = j["pub"];
        if (!names_.count(pub)) names_[pub] = j.value("name", std::string());
    }

    joiners_.clear();
    {
        std::set<std::string> seen;
        for (const auto& j : joins_) {
            const std::string pub = j["pub"];
            if (pub == creator_ || !seen.insert(pub).second) continue;
            joiners_.push_back(pub);
        }
    }

    // start: creator's earliest start naming someone else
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

    // fleet commitments: earliest valid per player (the creator / the named opponent)
    fleet0_.clear(); fleet1_.clear();
    int64_t fleetWhen[2] = {0, 0};
    if (started_) {
        auto pick = [&](const std::string& pub, int64_t& whenOut) -> std::vector<std::string> {
            const json* best = nullptr;
            int64_t bw = 0;
            for (const auto& j : fleets_) {
                if (j["pub"] != pub) continue;
                const int64_t when = j["when"];
                if (!best || when < bw || (when == bw && j["sig"].get<std::string>() < (*best)["sig"].get<std::string>())) {
                    best = &j; bw = when;
                }
            }
            whenOut = best ? bw : 0;
            std::vector<std::string> cells;
            if (best) for (const auto& c : (*best)["cells"]) cells.push_back(c.get<std::string>());
            return cells;
        };
        fleet0_ = pick(creator_, fleetWhen[0]);
        fleet1_ = pick(opponent_, fleetWhen[1]);
    }
    auto fleetOf = [&](int idx) -> const std::vector<std::string>& { return idx == 0 ? fleet0_ : fleet1_; };

    // the shot/answer chain
    rounds_.clear();
    std::fill(&shotBefore_[0][0], &shotBefore_[0][0] + 2 * kCells, false);
    pendingSeq_ = pendingCell_ = pendingShooter_ = -1;
    int64_t lastAnswerWhen = 0;
    turnStartMs_ = 0;
    if (started_ && hasFleet(0) && hasFleet(1)) {
        turnStartMs_ = std::max(fleetWhen[0], fleetWhen[1]);
        int seq = 0;
        for (;;) {
            const int shooter = seq % 2;
            const std::string& spub = shooter == 0 ? creator_ : opponent_;
            const int target = 1 - shooter;
            const std::string& tpub = target == 0 ? creator_ : opponent_;
            // pick this player's shot for this seq (lowest signature among legal candidates)
            const json* shot = nullptr;
            for (const auto& j : shots_) {
                if (j["seq"].get<int>() != seq || j["pub"] != spub) continue;
                const int cell = j["cell"].get<int>();
                if (cell < 0 || cell >= kCells || shotBefore_[target][cell]) continue;
                if (!shot || j["sig"].get<std::string>() < shot->at("sig").get<std::string>()) shot = &j;
            }
            if (!shot) break;
            const int cell = (*shot)["cell"].get<int>();
            // find the target's valid answer for it
            const json* answer = nullptr;
            for (const auto& j : answers_) {
                if (j["seq"].get<int>() != seq || j["cell"].get<int>() != cell || j["pub"] != tpub) continue;
                const std::string salt = j["salt"].get<std::string>();
                const int bit = j["bit"].get<int>();
                if (cellHash(room_, tpub, cell, salt, bit) != fleetOf(target)[cell]) continue;
                if (!answer || j["sig"].get<std::string>() < answer->at("sig").get<std::string>()) answer = &j;
            }
            if (!answer) {
                pendingSeq_ = seq; pendingCell_ = cell; pendingShooter_ = shooter;
                break;
            }
            (void)0;
            rounds_.push_back({seq, cell, shooter, (*answer)["bit"].get<int>()});
            lastAnswerWhen = (*answer)["when"].get<int64_t>();
            shotBefore_[target][cell] = true;
            seq++;
        }
    }

    if (lastAnswerWhen > 0) turnStartMs_ = lastAnswerWhen;

    // reveals: a player may prove their fleet destroyed once every ship cell was hit
    over_ = false; winner_ = -1; revealedBy_ = -1;
    revealValid_[0] = revealValid_[1] = false;
    revealedShips_[0].clear(); revealedShips_[1].clear();
    if (started_) {
        for (int p = 0; p < 2; p++) {
            const std::string& pub = p == 0 ? creator_ : opponent_;
            if (!hasFleet(p)) continue;
            const json* best = nullptr;
            int64_t bw = 0;
            for (const auto& j : reveals_) {
                if (j["pub"] != pub) continue;
                std::vector<Ship> ships;
                for (const auto& e : j["ships"]) { Ship s; if (!shipJson(e, s)) { ships.clear(); break; } ships.push_back(s); }
                std::string why;
                if (ships.empty() || !validFleet(ships, why)) continue;
                const Bits bits = bitsOf(ships);
                bool ok = true;
                for (int i = 0; i < kCells && ok; i++) {
                    const std::string& salt = j["salts"][i].get<std::string>();
                    if (cellHash(room_, pub, i, salt, bits[i]) != fleetOf(p)[i]) ok = false;
                }
                if (!ok) continue;
                // every ship cell must have been hit by the opponent's answered shot
                for (int i = 0; i < kCells && ok; i++) {
                    if (!bits[i]) continue;
                    bool hit = false;
                    for (const auto& r : rounds_)
                        if (r.shooter == 1 - p && r.cell == i && r.bit == 1) { hit = true; break; }
                    if (!hit) ok = false;
                }
                if (!ok) continue;
                const int64_t when = j["when"];
                if (!best || when < bw || (when == bw && j["sig"].get<std::string>() < (*best)["sig"].get<std::string>())) {
                    best = &j; bw = when;
                }
            }
            if (best) {
                std::vector<Ship> ships;
                for (const auto& e : (*best)["ships"]) { Ship s; shipJson(e, s); ships.push_back(s); }
                revealValid_[p] = true;
                revealedShips_[p] = ships;
                if (revealedBy_ < 0) {
                    revealedBy_ = p; over_ = true; winner_ = 1 - p;
                }
            }
        }
    }
    // a valid forfeit ends the game in the opponent's favour (only if no reveal was accepted first)
    if (started_ && !over_) {
        const json* best = nullptr;
        int64_t bw = 0;
        for (const json& j : forfeits_) {
            if (j["pub"] != creator_ && j["pub"] != opponent_) continue;
            const int64_t when = j["when"];
            if (!best || when < bw || (when == bw && j["sig"].get<std::string>() < (*best)["sig"].get<std::string>())) {
                best = &j; bw = when;
            }
        }
        if (best) {
            const int p = (*best)["pub"] == creator_ ? 0 : 1;
            over_ = true; winner_ = 1 - p; revealedBy_ = p;
        }
    }
}

bool Match::receive(const std::string& rawJson, int64_t nowMs, std::string* why) {
    json j = json::parse(rawJson, nullptr, false);
    if (j.is_discarded()) { if (why) *why = "not JSON"; return false; }
    const std::string bad = checkMessage(j, room_, nowMs);
    if (!bad.empty()) { if (why) *why = bad; return false; }
    if (std::find(seen_.begin(), seen_.end(), rawJson) != seen_.end()) return false;
    seen_.push_back(rawJson);
    const std::string kind = j["kind"];
    if (kind == "open") opens_.push_back(j);
    else if (kind == "join") joins_.push_back(j);
    else if (kind == "start") starts_.push_back(j);
    else if (kind == "fleet") fleets_.push_back(j);
    else if (kind == "shot") shots_.push_back(j);
    else if (kind == "answer") answers_.push_back(j);
    else if (kind == "reveal") reveals_.push_back(j);
    else if (kind == "forfeit") forfeits_.push_back(j);
    rebuild();
    return true;
}

std::string Match::canShoot(const std::string& pub, int cell) const {
    if (!started_) return "the match has not started yet";
    const int me = playerIndex(pub);
    if (me < 0) return "this key is not a player in this match";
    if (over_) return "the game is over";
    if (!hasFleet(0) || !hasFleet(1)) return "fleets are still being deployed";
    if (pendingSeq_ >= 0) return "waiting for the previous shot's answer";
    if (cell < 0 || cell >= kCells) return "illegal cell";
    const int shooter = (int)(rounds_.size() % 2);
    if (shooter != me) return "not your turn";
    if (shotBefore_[1 - me][cell]) return "that cell was already fired at";
    return "";
}

json Match::start(const Keys& creator, const std::string& opponentPub, int64_t whenMs, std::string& why) {
    why.clear();
    const std::string pub = hexOf(creator.pk.data(), creator.pk.size());
    if (creator_.empty()) { why = "no open message yet"; return json(); }
    if (pub != creator_) { why = "only the room's creator can start it"; return json(); }
    if (!validHexKey(opponentPub) || opponentPub == creator_) { why = "bad opponent key"; return json(); }
    json msg = makeStart(creator, room_, opponentPub, whenMs);
    receive(msg.dump(), whenMs);
    return msg;
}

json Match::forfeit(const Keys& me, int64_t whenMs, std::string& why) {
    why.clear();
    const std::string pub = hexOf(me.pk.data(), me.pk.size());
    if (!started_) { why = "the match has not started yet"; return json(); }
    if (playerIndex(pub) < 0) { why = "this key is not a player in this match"; return json(); }
    if (over_) { why = "the game is over"; return json(); }
    json msg = makeForfeit(me, room_, whenMs);
    receive(msg.dump(), whenMs);
    return msg;
}

json Match::shoot(const Keys& me, int cell, int64_t whenMs, std::string& why) {
    const std::string pub = hexOf(me.pk.data(), me.pk.size());
    why = canShoot(pub, cell);
    if (!why.empty()) return json();
    const int seq = (int)rounds_.size();
    json msg = makeShot(me, room_, whenMs, seq, cell);
    receive(msg.dump(), whenMs);
    return msg;
}

}  // namespace bb
