#include "fourline_room.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>

using nlohmann::json;
namespace fs = std::filesystem;

namespace fourline {

int64_t wallMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch()).count();
}

Identity::Identity(std::string dir) : dir_(std::move(dir)) {
    load();
    if (keys_.pk.size() != 32 || keys_.sk.size() != 64) {
        keys_ = newKeys();
        if (name_.empty()) name_ = "player-" + pub().substr(0, 4);
        save();
    } else if (name_.empty()) {
        name_ = "player-" + pub().substr(0, 4);
    }
}

void Identity::load() {
    if (dir_.empty()) return;
    std::ifstream in(fs::path(dir_) / "fourline.json");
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
}

void Identity::setName(const std::string& raw) {
    name_ = cleanName(raw);
    save();
}

void Identity::setRoom(const std::string& code, const std::string& role) {
    room_ = validRoomCode(code) ? code : std::string();
    role_ = (role == "creator" || role == "joiner") ? role : std::string();
    save();
}

void Identity::clearRoom() {
    room_.clear();
    role_.clear();
    save();
}

void Identity::save() const {
    if (dir_.empty()) return;
    std::error_code ec;
    fs::create_directories(dir_, ec);
    const fs::path p = fs::path(dir_) / "fourline.json", tmp = fs::path(dir_) / "fourline.json.tmp";
    {
        std::ofstream o(tmp);
        fs::permissions(tmp, fs::perms::owner_read | fs::perms::owner_write, ec);   // before the key is in it
        json j = {{"secret", secretHexOf(keys_)}, {"name", name_}};
        if (!room_.empty()) { j["room"] = room_; j["role"] = role_; }
        o << j.dump();
    }
    fs::rename(tmp, p, ec);
}

Room::Room(Identity& id, TransportFactory factory) : id_(id), factory_(std::move(factory)) {}

Room::~Room() {
    std::lock_guard<std::mutex> l(mu_);
    transport_.reset();
}

void Room::onMessage(const std::vector<unsigned char>& bytes) {
    std::lock_guard<std::mutex> l(mu_);
    if (inbox_.size() < 500) inbox_.emplace_back(bytes.begin(), bytes.end());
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
    transport_ = factory_ ? std::shared_ptr<gk::ScoreTransport>(factory_()) : nullptr;
    lastRaw_ = firstMsg.dump();
    lastRepostMs_ = wallMs();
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
    lastRaw_ = msg.dump();
    lastRepostMs_ = wallMs();
    outbox_.push_back(lastRaw_);
    return true;
}

bool Room::move(int col, std::string& why) {
    std::lock_guard<std::mutex> l(mu_);
    if (!match_) { why = "no room"; return false; }
    json msg = match_->play(id_.keys(), id_.name(), col, wallMs(), why);
    if (msg.is_null()) return false;
    lastRaw_ = msg.dump();
    lastRepostMs_ = wallMs();
    outbox_.push_back(lastRaw_);
    return true;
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
    const State& st = match_->state();
    json out = {
        {"ok", true},
        {"open", true},
        {"room", code_},
        {"topic", topic_},
        {"status", status_},
        {"pub", me},
        {"name", id_.name()},
        {"you", you},
        {"creator", creator},
        {"creatorName", match_->nameOf(creator)},
        {"opponent", opponent},
        {"opponentName", match_->nameOf(opponent)},
        {"started", match_->started()},
        {"turn", st.toMove()},
        {"myTurn", match_->myTurn(me)},
        {"over", st.over()},
        {"winner", st.winner()},
        {"draw", st.over() && st.winner() < 0},
        {"moves", st.moves},
        {"board", boardText(st)},
    };
    const LastMove lm = lastMove(st);
    out["lastMove"] = lm.player < 0 ? json(nullptr) : json{{"player", lm.player}, {"col", lm.col}, {"row", lm.row}};
    json win = json::array();
    for (const auto& c : winningCells(st)) win.push_back({c.first, c.second});
    out["winning"] = win;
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
    // 1. Bring the transport up if it isn't yet. The shared_ptr is copied under the lock and every
    //    transport call happens WITHOUT the lock: the callback (which locks mu_) may run synchronously
    //    inside up()/history()/send() (loopback does), so holding the lock there would deadlock.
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

    // 2. Drain received messages into the match (local work, held under the lock).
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

    // 3. History from the Store now and then (may block: without the lock).
    if (up) {
        bool ask = false;
        int64_t next = 0;
        std::string topic;
        {
            std::lock_guard<std::mutex> l(mu_);
            if (nowMs >= historyNextMs_) {
                ask = true;
                topic = topic_;
                next = nowMs + (t->historyEveryMs());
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

    // 4. While we wait for the other side (not started yet, or their turn), re-post our last
    //    message every 20 s: a live message that was dropped, or a Store that has not kept it yet,
    //    then gets a second chance. The message is byte-identical, so a receiver's dedupe ignores
    //    the copy; a receiver that missed the original sees it for the first time.
    {
        std::lock_guard<std::mutex> l(mu_);
        if (up_ && match_ && !lastRaw_.empty()) {
            const std::string me = id_.pub();
            const bool waiting = !match_->started() ||
                                 (!match_->over() && !match_->myTurn(me));
            if (waiting && nowMs - lastRepostMs_ >= 20000) {
                lastRepostMs_ = nowMs;
                outbox_.push_back(lastRaw_);
            }
        }
    }

    // 5. Flush the outbox in order; a failure puts the rest back and brings the transport up again.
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
            for (size_t k = batch.size(); k > i; k--) outbox_.push_front(batch[k - 1]);   // keep their order
            up_ = false;
            historyNextMs_ = 0;
            break;
        }
    }
}

}  // namespace fourline
