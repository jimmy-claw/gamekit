#include "lobby.h"
#include "claim.h"
#include "score.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sodium.h>

using nlohmann::json;
namespace fs = std::filesystem;

namespace arcade {

namespace {
int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
// What is signed: every field with its length in front, so two messages can't read the same.
std::string signedPart(const std::string& name, const std::string& text, int64_t when, const std::string& pub) {
    auto part = [](const std::string& s) { return std::to_string(s.size()) + ":" + s; };
    return "gk-lobby/v1\n" + part(pub) + std::to_string(when) + "\n" + part(name) + part(text);
}
// The lobby's topic; tests on the real network use another one (ARCADE_LOBBY_TOPIC).
std::string topic() { const char* e = std::getenv("ARCADE_LOBBY_TOPIC"); return e ? e : kLobbyTopic; }
std::string idOf(const json& m) { return m["sig"].get<std::string>().substr(0, 32); }
}

json makeLobbyMessage(const unsigned char pk[32], const unsigned char sk[64], const std::string& name, const std::string& text, int64_t when) {
    const std::string pub = gk::toHex(pk, 32), body = signedPart(name, text, when, pub);
    unsigned char sig[64];
    crypto_sign_detached(sig, nullptr, (const unsigned char*)body.data(), body.size(), sk);
    return {{"t", "gk-lobby"}, {"v", 1}, {"name", name}, {"text", text}, {"when", when}, {"pub", pub}, {"sig", gk::toHex(sig, 64)}};
}

std::string checkLobbyMessage(const json& m, int64_t now) {
    if (!m.is_object()) return "not a message";
    for (const char* k : {"t", "name", "text", "pub", "sig"}) if (!m.contains(k) || !m[k].is_string()) return "not a message";
    if (m["t"] != "gk-lobby" || !m.contains("v") || m["v"] != 1 || !m.contains("when") || !m["when"].is_number_integer()) return "not a message";
    const std::string name = m["name"], text = m["text"], pub = m["pub"], sigHex = m["sig"];
    if (text.size() > 4 * kLobbyTextMax || name.size() > 200) return "too long";
    if (text.empty() || gk::cleanText(text, kLobbyTextMax) != text || gk::cleanName(name) != name) return "bad text";
    const int64_t when = m["when"];
    if (when > now + 120000 || when < now - (int64_t)14 * 86400000) return "bad time";
    std::vector<unsigned char> pk, sig;
    if (!gk::fromHex(pub, pk) || pk.size() != 32 || gk::toHex(pk.data(), 32) != pub) return "bad key";
    if (!gk::fromHex(sigHex, sig) || sig.size() != 64 || gk::toHex(sig.data(), 64) != sigHex) return "bad signature";
    const std::string body = signedPart(name, text, when, pub);
    return crypto_sign_verify_detached(sig.data(), (const unsigned char*)body.data(), body.size(), pk.data()) == 0 ? "" : "bad signature";
}

Lobby::Lobby(std::unique_ptr<gk::ScoreTransport> transport, std::string dir) : transport_(std::move(transport)), dir_(std::move(dir)) {
    bool have = false;
    if (!dir_.empty()) {
        std::ifstream in(fs::path(dir_) / "lobby.json");
        const json j = json::parse(in, nullptr, false);
        if (j.is_object()) {
            std::vector<unsigned char> sk;
            if (j.contains("secret") && j["secret"].is_string() && gk::fromHex(j["secret"].get<std::string>(), sk) && sk.size() == 64) {
                memcpy(sk_, sk.data(), 64);
                have = crypto_sign_ed25519_sk_to_pk(pk_, sk_) == 0;
            }
            if (j.contains("name") && j["name"].is_string()) name_ = gk::cleanName(j["name"].get<std::string>());
            if (j.contains("muted") && j["muted"].is_array()) for (const auto& k : j["muted"]) if (k.is_string()) muted_.insert(k.get<std::string>());
        }
    }
    if (!have) { crypto_sign_keypair(pk_, sk_); save(); }
    worker_ = std::thread([this] { run(); });
}

Lobby::~Lobby() {
    { std::lock_guard<std::mutex> l(m_); stop_ = true; }
    cv_.notify_all();
    worker_.join();
}

void Lobby::save() {
    if (dir_.empty()) return;
    std::error_code ec;
    fs::create_directories(dir_, ec);
    const fs::path p = fs::path(dir_) / "lobby.json", tmp = fs::path(dir_) / "lobby.json.tmp";
    {
        std::ofstream o(tmp);
        fs::permissions(tmp, fs::perms::owner_read | fs::perms::owner_write, ec);   // before the key is in it
        o << json{{"secret", gk::toHex(sk_, 64)}, {"name", name_}, {"muted", muted_}}.dump();
    }
    fs::rename(tmp, p, ec);
}

void Lobby::take(const json& m, bool mine, bool sent, bool stored) {
    const std::string id = idOf(m);
    if (entries_.count(id)) { if (sent) { entries_[id].sent = true; entries_[id].error.clear(); } if (stored) entries_[id].stored = true; return; }
    const bool own = mine || m["pub"] == gk::toHex(pk_, 32);
    entries_[id] = {m, own, sent, stored};
    auto oldest = [&](const std::string& pub) {   // the oldest entry (of one key, or of all), if there are too many
        size_t n = 0;
        auto old = entries_.end();
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (!pub.empty() && it->second.msg["pub"] != pub) continue;
            n++;
            if (old == entries_.end() || it->second.msg["when"] < old->second.msg["when"]) old = it;
        }
        return n > (pub.empty() ? kLobbyKeep : kPerKey) ? old : entries_.end();
    };
    for (const std::string& pub : {m["pub"].get<std::string>(), std::string()}) {
        auto it = oldest(pub);
        if (it != entries_.end()) entries_.erase(it);
    }
}

// Green only for a round trip: peers, and a Store node that answered lately. "Connected" alone has been wrong.
json Lobby::net() const {
    const int64_t ago = storeOkMs_ ? (nowMs() - storeOkMs_) / 1000 : -1;
    const std::string n = std::to_string(peers_) + (peers_ == 1 ? " peer" : " peers");
    if (!up_) return {{"light", status_.rfind("error", 0) == 0 ? "red" : "amber"}, {"peers", 0}, {"text", status_}};
    if (peers_ == 0) return {{"light", "red"}, {"peers", 0}, {"text", "no peers: messages don't go anywhere yet"}};
    if (ago < 0 || ago > 200) return {{"light", "amber"}, {"peers", peers_}, {"text", n + ", but the network hasn't answered" + (ago < 0 ? "" : " lately")}};
    return {{"light", "green"}, {"peers", peers_}, {"text", "connected: " + n}};
}

json Lobby::list() {
    std::lock_guard<std::mutex> l(m_);
    viewedMs_ = nowMs();
    std::vector<const Entry*> all;
    for (const auto& [id, e] : entries_) if (!muted_.count(e.msg["pub"].get<std::string>())) all.push_back(&e);
    std::sort(all.begin(), all.end(), [](const Entry* a, const Entry* b) { return a->msg["when"] != b->msg["when"] ? a->msg["when"] < b->msg["when"] : a->msg["sig"] < b->msg["sig"]; });
    json out = json::array();
    for (const Entry* e : all) {
        const std::string pub = e->msg["pub"];
        out.push_back({{"id", idOf(e->msg)}, {"key", pub}, {"tag", pub.substr(0, 6)}, {"name", e->msg["name"]}, {"text", e->msg["text"]},
                       {"when", e->msg["when"]}, {"mine", e->mine}, {"sent", e->sent}, {"stored", e->stored}, {"late", e->mine && e->sent && !e->stored && e->handedMs > 0 && nowMs() - e->handedMs > 60000}, {"error", e->error}});
    }
    return {{"ok", true}, {"status", status_}, {"net", net()}, {"rln", rln_}, {"name", name_}, {"tag", gk::toHex(pk_, 3)}, {"muted", muted_.size()}, {"messages", out}};
}

json Lobby::send(const std::string& raw) {
    const std::string text = gk::cleanText(raw, kLobbyTextMax);
    if (text.empty()) return {{"ok", false}, {"error", "write something first"}};
    std::lock_guard<std::mutex> l(m_);
    const int64_t now = nowMs();
    while (!sends_.empty() && now - sends_.front() > 60000) sends_.pop_front();
    if (sends_.size() >= 6) return {{"ok", false}, {"error", "that's a lot of messages: wait a minute"}};
    sends_.push_back(now);
    const json m = makeLobbyMessage(pk_, sk_, name_, text, now);
    take(m, true, false, false);
    outbox_.push_back(idOf(m));
    cv_.notify_all();
    return {{"ok", true}, {"id", idOf(m)}};
}

json Lobby::retry(const std::string& id) {
    std::lock_guard<std::mutex> l(m_);
    auto it = entries_.find(id);
    if (it == entries_.end() || !it->second.mine) return {{"ok", false}, {"error", "no such message of yours"}};
    Entry& e = it->second;
    const bool late = e.sent && !e.stored && e.handedMs > 0 && nowMs() - e.handedMs > 60000;   // left here, but nobody stored it
    if (!late && (e.sent || e.error.empty())) return {{"ok", false}, {"error", e.sent ? "it was delivered" : "it's being sent"}};
    const int64_t now = nowMs();
    while (!sends_.empty() && now - sends_.front() > 60000) sends_.pop_front();
    if (sends_.size() >= 6) return {{"ok", false}, {"error", "that's a lot of messages: wait a minute"}};
    sends_.push_back(now);
    // The same signed message: whoever got it already sees it once.
    e.sent = false; e.error.clear(); e.deliveryId.clear(); e.handedMs = 0;
    outbox_.push_back(id);
    cv_.notify_all();
    return {{"ok", true}, {"id", id}};
}

json Lobby::setName(const std::string& name) {
    std::lock_guard<std::mutex> l(m_);
    name_ = gk::cleanName(name);
    save();
    return {{"ok", true}, {"name", name_}};
}

json Lobby::mute(const std::string& key) {
    std::lock_guard<std::mutex> l(m_);
    if (key.empty()) muted_.clear();
    else if (key == gk::toHex(pk_, 32)) return {{"ok", false}, {"error", "that's you"}};
    else if (key.size() == 64) muted_.insert(key);
    else return {{"ok", false}, {"error", "not a key"}};
    save();
    return {{"ok", true}, {"muted", muted_.size()}};
}

void Lobby::run() {
    auto into = [this](bool stored) {
        return [this, stored](const std::string&, std::vector<unsigned char> bytes) {
            std::lock_guard<std::mutex> l(m_);
            if (inbox_.size() < 1000 && bytes.size() < 8192) inbox_.push_back({std::move(bytes), stored});
            cv_.notify_all();
        };
    };
    const auto on = into(false), onStored = into(true);
    bool up = false;
    int64_t nextUp = 0, nextHistory = 0, since = 0, nextSend = 0, nextHealth = 0;
    for (;;) {
        {
            std::unique_lock<std::mutex> l(m_);
            cv_.wait_for(l, std::chrono::milliseconds(1000), [&] { return stop_ || !inbox_.empty(); });
            if (stop_) return;
            while (!inbox_.empty()) {
                const json m = json::parse(inbox_.front().first.begin(), inbox_.front().first.end(), nullptr, false);
                const bool stored = inbox_.front().second;
                inbox_.pop_front();
                if (checkLobbyMessage(m, nowMs()).empty()) take(m, false, true, stored);
            }
        }
        if (!transport_) continue;
        if (!up && nowMs() >= nextUp) {
            std::string status;
            up = transport_->up(topic(), on, status);
            nextUp = nowMs() + 10000;
            std::lock_guard<std::mutex> l(m_);
            status_ = up ? "online" : status;
            up_ = up;
            if (up) nextHealth = 0;
        }
        if (!up) continue;
        if (nowMs() >= nextHealth) {
            const int n = transport_->peers();
            nextHealth = nowMs() + (n > 0 ? 15000 : 5000);
            std::lock_guard<std::mutex> l(m_);
            peers_ = std::max(0, n);
            if (n < 0) { up = up_ = false; storeOkMs_ = 0; status_ = "reconnecting"; nextUp = 0; nextHistory = 0; continue; }   // Delivery was replaced under us
        }
        std::string id, body;
        {
            std::lock_guard<std::mutex> l(m_);
            while (!outbox_.empty() && !entries_.count(outbox_.front())) outbox_.pop_front();
            if (!outbox_.empty() && nowMs() >= nextSend) { id = outbox_.front(); body = entries_[id].msg.dump(); }
        }
        if (!id.empty()) {
            std::string why;
            const bool sent = transport_->send(topic(), std::vector<unsigned char>(body.begin(), body.end()), why);
            std::lock_guard<std::mutex> l(m_);
            // Accepted isn't delivered: outcome() says when it is on the network, or why not.
            if (sent) { outbox_.pop_front(); if (entries_.count(id)) { entries_[id].deliveryId = why; entries_[id].handedMs = nowMs(); } status_ = "online"; nextHistory = std::min(nextHistory, nowMs() + 4000); }
            else { status_ = "not sent yet (" + why + ")"; nextSend = nowMs() + 15000; }
            continue;
        }
        std::vector<std::pair<std::string, std::string>> waiting;   // entry, Delivery's id
        {
            std::lock_guard<std::mutex> l(m_);
            for (const auto& [eid, e] : entries_) if (!e.sent && e.handedMs) waiting.push_back({eid, e.deliveryId});
        }
        for (const auto& [eid, did] : waiting) {
            const std::string o = transport_->outcome(did);   // can ask other modules: not under m_
            std::lock_guard<std::mutex> l(m_);
            auto it = entries_.find(eid);
            if (it == entries_.end() || it->second.handedMs == 0 || it->second.deliveryId != did) continue;   // a retry started meanwhile
            Entry& e = it->second;
            if (o == "sent") { e.sent = true; e.error.clear(); }
            else if (!o.empty()) e.error = o;
            else if (nowMs() - e.handedMs > 60000) e.error = "no word from Delivery for a minute";
        }
        // Live messages can miss us (a node the fleet doesn't push to gets them by gossip, or not at all), so
        // while somebody is looking the Store is asked often.
        bool viewed;
        { std::lock_guard<std::mutex> l(m_); viewed = nowMs() - viewedMs_ < 15000; }
        if (viewed) nextHistory = std::min(nextHistory, nowMs() + 15000);
        if (nowMs() >= nextHistory) {
            const int64_t from = since, now = nowMs();
            since = now - 10 * 60 * 1000;
            const bool answered = transport_->history(topic(), from, onStored);
            if (!answered) since = from;
            nextHistory = nowMs() + transport_->historyEveryMs();
            const std::string rln = transport_->rln();
            std::lock_guard<std::mutex> l(m_);
            rln_ = rln;
            if (answered) storeOkMs_ = nowMs();
        }
    }
}

}
