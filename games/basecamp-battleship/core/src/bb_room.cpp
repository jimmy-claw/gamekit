#include "bb_room.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>

using nlohmann::json;
namespace fs = std::filesystem;

namespace bb {

namespace {
constexpr int64_t kTurnTimeoutMs = 120000;   // 2 minutes to fire
}

int64_t wallMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch()).count();
}

// ── Identity

Identity::Identity(std::string dir) : dir_(std::move(dir)) {
    {
        std::lock_guard<std::mutex> l(mu_);
        loadLocked();
        if (keys_.pk.size() != 32 || keys_.sk.size() != 64) {
            keys_ = newKeys();
            if (name_.empty()) name_ = "player-" + hexOf(keys_.pk.data(), 2);
            saveLocked();
        } else if (name_.empty()) {
            name_ = "player-" + hexOf(keys_.pk.data(), 2);
        }
    }
}

void Identity::loadLocked() {
    if (dir_.empty()) return;
    std::ifstream in(fs::path(dir_) / "bb.json");
    if (!in) return;
    const json j = json::parse(in, nullptr, false);
    if (!j.is_object()) return;
    if (j.contains("secret") && j["secret"].is_string()) {
        Keys k = keysFromSecretHex(j["secret"].get<std::string>());
        if (k.pk.size() == 32 && k.sk.size() == 64) keys_ = std::move(k);
    }
    if (j.contains("name") && j["name"].is_string()) name_ = cleanName(j["name"].get<std::string>());
    if (j.contains("room") && j["room"].is_string() && validRoomCode(j["room"].get<std::string>())) {
        room_ = j["room"].get<std::string>();
        if (j.contains("role") && j["role"].is_string() && (j["role"] == "creator" || j["role"] == "joiner"))
            role_ = j["role"].get<std::string>();
        else room_.clear();
    }
    if (j.contains("fleet") && j["fleet"].is_object()) {
        const json& f = j["fleet"];
        if (f.contains("room") && f["room"].is_string()) fleetRoom_ = f["room"].get<std::string>();
        if (f.contains("ships") && f["ships"].is_array() && f.contains("salts") && f["salts"].is_array() &&
            f["salts"].size() == (size_t)kCells) {
            for (const auto& s : f["ships"]) {
                if (!s.is_object()) { fleetShips_.clear(); break; }
                Ship sh;
                sh.type = s.value("type", -1);
                sh.row = s.value("row", -1);
                sh.col = s.value("col", -1);
                sh.rot = s.value("rot", 0);
                fleetShips_.push_back(sh);
            }
            for (const auto& s : f["salts"]) {
                if (!s.is_string()) { fleetSalts_.clear(); break; }
                fleetSalts_.push_back(s.get<std::string>());
            }
            if (fleetShips_.size() != (size_t)kShipCount || fleetSalts_.size() != (size_t)kCells) {
                fleetShips_.clear(); fleetSalts_.clear(); fleetRoom_.clear();
            }
        }
    }
}

void Identity::saveLocked() const {
    if (dir_.empty()) return;
    std::error_code ec;
    fs::create_directories(dir_, ec);
    const fs::path p = fs::path(dir_) / "bb.json", tmp = fs::path(dir_) / "bb.json.tmp";
    {
        std::ofstream o(tmp);
        fs::permissions(tmp, fs::perms::owner_read | fs::perms::owner_write, ec);
        json j = {{"secret", secretHexOf(keys_)}, {"name", name_}};
        if (!room_.empty()) { j["room"] = room_; j["role"] = role_; }
        if (!fleetRoom_.empty() && fleetSalts_.size() == (size_t)kCells) {
            json sj = json::array();
            for (const Ship& s : fleetShips_) sj.push_back({{"type", s.type}, {"row", s.row}, {"col", s.col}, {"rot", s.rot}});
            j["fleet"] = {{"room", fleetRoom_}, {"ships", sj}, {"salts", fleetSalts_}};
        }
        o << j.dump();
    }
    fs::rename(tmp, p, ec);
}

Keys Identity::keys() const { std::lock_guard<std::mutex> l(mu_); return keys_; }
std::string Identity::pub() const {
    std::lock_guard<std::mutex> l(mu_);
    return hexOf(keys_.pk.data(), keys_.pk.size());
}
std::string Identity::name() const { std::lock_guard<std::mutex> l(mu_); return name_; }

void Identity::setName(const std::string& raw) {
    std::lock_guard<std::mutex> l(mu_);
    name_ = cleanName(raw);
    saveLocked();
}

void Identity::save() const { std::lock_guard<std::mutex> l(mu_); saveLocked(); }

std::string Identity::roomCode() const { std::lock_guard<std::mutex> l(mu_); return room_; }
std::string Identity::roomRole() const { std::lock_guard<std::mutex> l(mu_); return role_; }

void Identity::setRoom(const std::string& code, const std::string& role) {
    std::lock_guard<std::mutex> l(mu_);
    if (code != room_) { fleetRoom_.clear(); fleetShips_.clear(); fleetSalts_.clear(); }
    room_ = validRoomCode(code) ? code : std::string();
    role_ = (role == "creator" || role == "joiner") ? role : std::string();
    saveLocked();
}

void Identity::clearRoom() {
    std::lock_guard<std::mutex> l(mu_);
    room_.clear(); role_.clear();
    fleetRoom_.clear(); fleetShips_.clear(); fleetSalts_.clear();
    saveLocked();
}

void Identity::saveFleet(const std::string& room, const std::vector<Ship>& ships, const std::vector<std::string>& salts) {
    std::lock_guard<std::mutex> l(mu_);
    fleetRoom_ = room; fleetShips_ = ships; fleetSalts_ = salts;
    saveLocked();
}

bool Identity::loadFleet(const std::string& room, std::vector<Ship>& ships, std::vector<std::string>& salts) const {
    std::lock_guard<std::mutex> l(mu_);
    if (fleetRoom_ != room || fleetShips_.size() != (size_t)kShipCount || fleetSalts_.size() != (size_t)kCells) return false;
    ships = fleetShips_; salts = fleetSalts_;
    return true;
}

void Identity::clearFleet() {
    std::lock_guard<std::mutex> l(mu_);
    fleetRoom_.clear(); fleetShips_.clear(); fleetSalts_.clear();
    saveLocked();
}

// ── Room

Room::Room(Identity& id, TransportFactory factory) : id_(id), factory_(std::move(factory)) {}

Room::~Room() {
    std::lock_guard<std::mutex> l(mu_);
    transport_.reset();
}

void Room::onMessage(const std::vector<unsigned char>& bytes) {
    std::lock_guard<std::mutex> l(mu_);
    if (inbox_.size() < 500) inbox_.emplace_back(bytes.begin(), bytes.end());
}

void Room::sendLocked(const json& msg) {
    lastRaw_ = msg.dump();
    lastRepostMs_ = wallMs();
    outbox_.push_back(lastRaw_);
}

void Room::openWith(const std::string& code, const json& firstMsg) {
    std::lock_guard<std::mutex> l(mu_);
    transport_.reset();
    match_ = std::make_unique<Match>(code);
    match_->receive(firstMsg.dump(), wallMs());
    code_ = code;
    topic_ = roomTopic(code);
    status_ = "connecting";
    up_ = false;
    inbox_.clear();
    outbox_.clear();
    historyNextMs_ = 0;
    hasLocalFleet_ = false;
    localShips_.clear();
    localSalts_.clear();
    localBits_ = Bits{};
    revealBuilt_ = false;
    turnSeenMs_ = 0;
    turnSeenSeq_ = -1;
    transport_ = factory_ ? std::shared_ptr<gk::ScoreTransport>(factory_()) : nullptr;
    lastRaw_ = firstMsg.dump();
    lastRepostMs_ = wallMs();
    // restore the fleet placed for this room before a restart
    std::vector<Ship> ships;
    std::vector<std::string> salts;
    if (id_.loadFleet(code, ships, salts)) {
        localShips_ = ships;
        localSalts_ = salts;
        localBits_ = bitsOf(ships);
        hasLocalFleet_ = true;
    }
    outbox_.push_back(lastRaw_);
}

bool Room::create(std::string& why) { return createWithCode(newRoomCode(), why); }

bool Room::createWithCode(const std::string& code, std::string& why) {
    why.clear();
    if (!validRoomCode(code)) { why = "bad room code"; return false; }
    const json open = makeOpen(id_.keys(), code, id_.name(), wallMs());
    openWith(code, open);
    return true;
}

bool Room::join(const std::string& code, std::string& why) {
    why.clear();
    if (!validRoomCode(code)) { why = "bad room code"; return false; }
    const json j = makeJoin(id_.keys(), code, id_.name(), wallMs());
    openWith(code, j);
    return true;
}

bool Room::start(const std::string& opponentPub, std::string& why) {
    why.clear();
    std::lock_guard<std::mutex> l(mu_);
    if (!match_) { why = "no room"; return false; }
    const auto& js = match_->joiners();
    if (std::find(js.begin(), js.end(), opponentPub) == js.end()) { why = "that player has not asked to join"; return false; }
    std::string w;
    json msg = match_->start(id_.keys(), opponentPub, wallMs(), w);
    if (msg.is_null()) { why = w.empty() ? "cannot start the match" : w; return false; }
    sendLocked(msg);
    return true;
}

bool Room::placeFleet(const std::vector<Ship>& ships, std::string& why) {
    why.clear();
    std::lock_guard<std::mutex> l(mu_);
    if (!match_) { why = "no room"; return false; }
    if (!match_->started()) { why = "the match has not started yet"; return false; }
    const std::string me = id_.pub();
    const int meIdx = match_->playerIndex(me);
    if (meIdx < 0) { why = "this key is not a player in this match"; return false; }
    if (match_->hasFleet(meIdx)) { why = "your fleet is already deployed"; return false; }
    if (!validFleet(ships, why)) return false;
    const Keys keys = id_.keys();
    const Bits bits = bitsOf(ships);
    std::vector<std::string> salts, cells;
    salts.reserve(kCells); cells.reserve(kCells);
    for (int i = 0; i < kCells; i++) {
        salts.push_back(newSalt());
        cells.push_back(cellHash(code_, me, i, salts[i], bits[i]));
    }
    const int64_t now = wallMs();
    json msg = makeFleet(keys, code_, now, cells);
    match_->receive(msg.dump(), now);
    localShips_ = ships;
    localSalts_ = salts;
    localBits_ = bits;
    hasLocalFleet_ = true;
    revealBuilt_ = false;
    id_.saveFleet(code_, ships, salts);
    sendLocked(msg);
    return true;
}

bool Room::shoot(int cell, std::string& why) {
    why.clear();
    std::lock_guard<std::mutex> l(mu_);
    if (!match_) { why = "no room"; return false; }
    json msg = match_->shoot(id_.keys(), cell, wallMs(), why);
    if (msg.is_null()) return false;
    sendLocked(msg);
    return true;
}

void Room::leave() {
    std::lock_guard<std::mutex> l(mu_);
    transport_.reset();
    match_.reset();
    code_.clear();
    topic_.clear();
    status_ = "idle";
    up_ = false;
    inbox_.clear();
    outbox_.clear();
    historyNextMs_ = 0;
    lastRaw_.clear();
    lastRepostMs_ = 0;
    hasLocalFleet_ = false;
    localShips_.clear();
    localSalts_.clear();
    localBits_ = Bits{};
    revealBuilt_ = false;
    turnSeenMs_ = 0;
    turnSeenSeq_ = -1;
}

void Room::reconnect() {
    std::shared_ptr<gk::ScoreTransport> t;
    {
        std::lock_guard<std::mutex> l(mu_);
        t = transport_;
        up_ = false;
        status_ = "reconnecting";
        historyNextMs_ = 0;
    }
    if (t) t->reconnect();
}

bool Room::open() const { std::lock_guard<std::mutex> l(mu_); return match_ != nullptr; }
std::string Room::code() const { std::lock_guard<std::mutex> l(mu_); return code_; }
std::string Room::topic() const { std::lock_guard<std::mutex> l(mu_); return topic_; }
std::string Room::lastMessage() const { std::lock_guard<std::mutex> l(mu_); return lastRaw_; }

json Room::stateLocked() const {
    if (!match_) return json{{"ok", true}, {"open", false}, {"room", ""}, {"status", "idle"}};
    const std::string me = id_.pub();
    const std::string creator = match_->creator(), opponent = match_->opponent();
    const int you = match_->playerIndex(me);
    json out = {
        {"ok", true}, {"open", true}, {"room", code_}, {"topic", topic_}, {"status", status_},
        {"pub", me}, {"name", id_.name()}, {"you", you},
        {"creator", creator}, {"creatorName", match_->nameOf(creator)},
        {"opponent", opponent}, {"opponentName", match_->nameOf(opponent)},
        {"started", match_->started()},
        {"over", match_->gameOver()}, {"winner", match_->winner()},
        {"fleetCommitted", json::array({match_->hasFleet(0), match_->hasFleet(1)})},
    };
    std::string phase = "wait";
    if (match_->gameOver()) phase = "over";
    else if (!match_->started()) phase = "lobby";
    else if (!hasLocalFleet_) phase = "place";
    else if (!match_->hasFleet(0) || !match_->hasFleet(1)) phase = "waiting_fleet";
    else if (match_->hasPendingShot()) phase = (match_->pendingShooter() == you) ? "wait" : "answer";
    else phase = ((int)(match_->rounds().size() % 2) == you) ? "shoot" : "wait";
    out["phase"] = phase;
    out["myTurn"] = (phase == "shoot");
    int64_t turnStart = match_->turnStartMs();
    if (phase == "shoot" && turnSeenMs_ > turnStart) turnStart = turnSeenMs_;
    out["turnStartMs"] = turnStart;
    out["turnTimeoutMs"] = kTurnTimeoutMs;

    json myShips = json::array();
    if (hasLocalFleet_)
        for (const Ship& s : localShips_)
            myShips.push_back({{"type", s.type}, {"row", s.row}, {"col", s.col}, {"rot", s.rot}});
    out["myShips"] = myShips;

    json shots = json::array(), incoming = json::array(), outgoing = json::array();
    for (const auto& r : match_->rounds()) {
        shots.push_back({{"seq", r.seq}, {"cell", r.cell}, {"by", r.shooter}, {"answered", true}, {"hit", r.bit}});
        if (r.shooter == you) outgoing.push_back({{"cell", r.cell}, {"hit", r.bit}});
        else incoming.push_back({{"cell", r.cell}, {"hit", r.bit}});
    }
    if (match_->hasPendingShot()) {
        const int by = match_->pendingShooter();
        shots.push_back({{"seq", match_->pendingSeq()}, {"cell", match_->pendingCell()}, {"by", by}, {"answered", false}, {"hit", nullptr}});
        if (by == you) outgoing.push_back({{"cell", match_->pendingCell()}, {"hit", nullptr}});
    }
    out["shots"] = shots;
    out["incoming"] = incoming;
    out["outgoing"] = outgoing;

    const std::vector<Ship>* enemy = nullptr;
    if (you == 0) enemy = match_->revealedShips(1);
    else if (you == 1) enemy = match_->revealedShips(0);
    json es = json::array();
    if (enemy)
        for (const Ship& s : *enemy)
            es.push_back({{"type", s.type}, {"row", s.row}, {"col", s.col}, {"rot", s.rot}});
    out["enemyShips"] = es;

    json js = json::array();
    for (const auto& p : match_->joiners()) js.push_back({{"pub", p}, {"name", match_->nameOf(p)}});
    out["joiners"] = js;
    json players = json::array();
    if (!creator.empty()) players.push_back({{"pub", creator}, {"name", match_->nameOf(creator)}, {"you", you == 0}});
    if (match_->started()) players.push_back({{"pub", opponent}, {"name", match_->nameOf(opponent)}, {"you", you == 1}});
    out["players"] = players;
    out["net"] = transport_ ? transport_->health() : json{{"light", "red"}, {"text", "no transport"}, {"fix", ""}};
    return out;
}

json Room::state() const {
    std::lock_guard<std::mutex> l(mu_);
    return stateLocked();
}

json Room::net() const {
    std::lock_guard<std::mutex> l(mu_);
    if (!transport_) return json{{"light", "red"}, {"text", "no transport"}, {"fix", ""}};
    return transport_->health();
}

void Room::pump(int64_t nowMs) {
    // 1. bring the transport up if it isn't yet (no lock held across the call)
    std::shared_ptr<gk::ScoreTransport> t;
    bool needUp = false;
    {
        std::lock_guard<std::mutex> l(mu_);
        t = transport_;
        needUp = match_ != nullptr && t != nullptr && !up_;
    }
    if (needUp) {
        std::string topic, status;
        {
            std::lock_guard<std::mutex> l(mu_);
            topic = topic_;
        }
        auto onMessage = [this](const std::string&, std::vector<unsigned char> bytes) { this->onMessage(bytes); };
        const bool ok = t->up(topic, onMessage, status);
        std::lock_guard<std::mutex> l(mu_);
        if (ok) { up_ = true; status_ = "online"; }
        else status_ = status.empty() ? "connecting" : status;
    }

    // 2. drain received messages into the match
    {
        std::lock_guard<std::mutex> l(mu_);
        while (!inbox_.empty() && match_) {
            const std::string raw = std::move(inbox_.front());
            inbox_.pop_front();
            match_->receive(raw, nowMs);
        }
    }

    bool up = false;
    {
        std::lock_guard<std::mutex> l(mu_);
        up = up_ && match_ != nullptr && t != nullptr;
    }

    // 3. history from the Store now and then (may block: without the lock)
    if (up) {
        bool ask = false;
        int64_t next = 0;
        std::string topic;
        {
            std::lock_guard<std::mutex> l(mu_);
            if (nowMs >= historyNextMs_) {
                ask = true;
                topic = topic_;
                next = nowMs + t->historyEveryMs();
            }
        }
        if (ask) {
            auto onMessage = [this](const std::string&, std::vector<unsigned char> bytes) { this->onMessage(bytes); };
            const bool answered = t->history(topic, 0, onMessage);
            std::lock_guard<std::mutex> l(mu_);
            while (!inbox_.empty() && match_) {
                const std::string raw = std::move(inbox_.front());
                inbox_.pop_front();
                match_->receive(raw, nowMs);
            }
            historyNextMs_ = answered ? next : nowMs + 10000;
        }
    }

    // 4. local work: answer a shot at me, reveal a destroyed fleet, re-post while waiting
    {
        std::lock_guard<std::mutex> l(mu_);
        if (up && match_) {
            const std::string me = id_.pub();
            const int meIdx = match_->playerIndex(me);
            // the creator starts as soon as somebody has joined (no Start button in the way)
            if (match_->started() == false && match_->creator() == me && !match_->joiners().empty()) {
                std::string w;
                json st = match_->start(id_.keys(), match_->joiners()[0], wallMs(), w);
                if (!st.is_null()) sendLocked(st);
            }
            if (!match_->started()) { /* nothing else to do before the start */ }
            else {
            // answer a shot aimed at my fleet
            if (meIdx >= 0 && hasLocalFleet_ && match_->hasPendingShot() && match_->pendingShooter() != meIdx) {
                const int cell = match_->pendingCell();
                if (cell >= 0 && cell < kCells && localSalts_[cell].size() == 32) {
                    const int64_t now = wallMs();
                    json ans = makeAnswer(id_.keys(), code_, now, match_->pendingSeq(), cell,
                                          localSalts_[cell], localBits_[cell]);
                    match_->receive(ans.dump(), nowMs);
                    sendLocked(ans);
                }
            }
            // reveal my fleet once every ship cell has been hit
            if (meIdx >= 0 && hasLocalFleet_ && !match_->gameOver() && !revealBuilt_) {
                bool destroyed = true;
                for (int i = 0; i < kCells && destroyed; i++) {
                    if (!localBits_[i]) continue;
                    bool hit = false;
                    for (const auto& r : match_->rounds())
                        if (r.shooter == 1 - meIdx && r.cell == i && r.bit == 1) { hit = true; break; }
                    if (!hit) destroyed = false;
                }
                if (destroyed) {
                    const int64_t now = wallMs();
                    json rev = makeReveal(id_.keys(), code_, now, localShips_, localSalts_);
                    match_->receive(rev.dump(), nowMs);
                    sendLocked(rev);
                    revealBuilt_ = true;
                }
            }
            // turn timeout: if it is my turn to fire and I have not done so within 2 minutes
            // (counting from when this client first saw the turn, so reopening later is not an
            // instant loss), forfeit the game in the opponent's favour.
            if (meIdx >= 0 && !match_->gameOver() && !match_->hasPendingShot() &&
                match_->hasFleet(0) && match_->hasFleet(1)) {
                const int nextSeq = (int)match_->rounds().size();
                if (nextSeq % 2 == meIdx) {
                    if (turnSeenSeq_ != nextSeq) { turnSeenSeq_ = nextSeq; turnSeenMs_ = nowMs; }
                    const int64_t start = std::max(match_->turnStartMs(), turnSeenMs_);
                    if (nowMs - start > kTurnTimeoutMs) {
                        json f = makeForfeit(id_.keys(), code_, wallMs());
                        match_->receive(f.dump(), nowMs);
                        sendLocked(f);
                    }
                }
            }
            }  // match_->started()
            // re-post our last message while the match is still open (also before the start: the
            // creator's open / the joiner's join, so a lost message or a lagging Store gets a second chance)
            if (!lastRaw_.empty() && !match_->gameOver() && nowMs - lastRepostMs_ >= 20000) {
                lastRepostMs_ = nowMs;
                outbox_.push_back(lastRaw_);
            }
        }
    }

    // 5. flush the outbox in order
    std::deque<std::string> batch;
    std::string topic;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!up_ || !match_ || !t) return;
        batch.swap(outbox_);
        topic = topic_;
    }
    for (size_t i = 0; i < batch.size(); i++) {
        const std::string& body = batch[i];
        std::string why;
        const bool ok = t->send(topic, std::vector<unsigned char>(body.begin(), body.end()), why);
        if (!ok) {
            std::lock_guard<std::mutex> l(mu_);
            status_ = "error: send failed (" + why + ")";
            for (size_t k = batch.size(); k > i; k--) outbox_.push_front(batch[k - 1]);
            up_ = false;
            historyNextMs_ = 0;
            break;
        }
    }
}

}  // namespace bb
