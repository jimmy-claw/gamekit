#include "fourline_tables.h"
#include <algorithm>

using nlohmann::json;

namespace fourline {

std::string parseTableOpen(const json& j, int64_t nowMs, TableEntry& out) {
    if (!j.is_object()) return "not an object";
    if (j.value("kind", std::string()) != "open") return "not an open message";
    const std::string room = j.value("room", std::string());
    if (!validRoomCode(room)) return "bad room code";
    const std::string bad = checkMessage(j, room, nowMs);
    if (!bad.empty()) return bad;
    out.room = room;
    out.pub = j.value("pub", std::string());
    out.name = j.value("name", std::string());
    out.when = j.value("when", (int64_t)0);
    return "";
}

Tables::Tables(TransportFactory factory) : factory_(std::move(factory)) {
    std::lock_guard<std::mutex> l(mu_);
    transport_ = factory_ ? std::shared_ptr<gk::ScoreTransport>(factory_()) : nullptr;
    status_ = transport_ ? "connecting" : "idle";
}

Tables::~Tables() {
    std::lock_guard<std::mutex> l(mu_);
    transport_.reset();
}

void Tables::onMessage(const std::vector<unsigned char>& bytes) {
    std::lock_guard<std::mutex> l(mu_);
    if (inbox_.size() < 500) inbox_.emplace_back(bytes.begin(), bytes.end());
}

void Tables::announce(const std::string& openJson) {
    std::lock_guard<std::mutex> l(mu_);
    if (outbox_.size() < 20) outbox_.push_back(openJson);
}

void Tables::pump(int64_t nowMs) {
    std::shared_ptr<gk::ScoreTransport> t;
    {
        std::lock_guard<std::mutex> l(mu_);
        t = transport_;
    }
    if (!t) return;

    bool needUp = false;
    {
        std::lock_guard<std::mutex> l(mu_);
        needUp = !up_;
    }
    if (needUp) {
        auto onMessage = [this](const std::string&, std::vector<unsigned char> bytes) { this->onMessage(bytes); };
        std::string status;
        const bool ok = t->up(kTablesTopic, onMessage, status);
        std::lock_guard<std::mutex> l(mu_);
        if (ok) { up_ = true; status_ = "online"; }
        else status_ = status.empty() ? "connecting" : status;
    }

    {
        std::lock_guard<std::mutex> l(mu_);
        nowMs_ = nowMs;
    }
    // Drain received bytes into the table map (all local, under the lock).
    auto drain = [this, nowMs]() {
        std::vector<std::string> batch;
        {
            std::lock_guard<std::mutex> l(mu_);
            while (!inbox_.empty()) { batch.push_back(std::move(inbox_.front())); inbox_.pop_front(); }
        }
        for (const auto& raw : batch) {
            const json j = json::parse(raw, nullptr, false);
            if (j.is_discarded()) continue;
            TableEntry e;
            if (!parseTableOpen(j, nowMs, e).empty()) continue;
            std::lock_guard<std::mutex> l(mu_);
            entries_[e.room + "/" + e.pub] = e;
        }
    };
    drain();

    bool up = false;
    {
        std::lock_guard<std::mutex> l(mu_);
        up = up_;
    }
    if (up) {
        bool ask = false;
        int64_t next = 0;
        {
            std::lock_guard<std::mutex> l(mu_);
            if (nowMs >= historyNextMs_) { ask = true; next = nowMs + t->historyEveryMs(); }
        }
        if (ask) {
            auto onMessage = [this](const std::string&, std::vector<unsigned char> bytes) { this->onMessage(bytes); };
            const bool answered = t->history(kTablesTopic, 0, onMessage);
            drain();
            std::lock_guard<std::mutex> l(mu_);
            historyNextMs_ = answered ? next : nowMs + 10000;
        }
    }

    // Flush announcements (the same open message, re-announced every minute while waiting).
    std::deque<std::string> batch;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!up_) return;
        batch.swap(outbox_);
    }
    for (size_t i = 0; i < batch.size(); i++) {
        std::string why;
        const bool ok = t->send(kTablesTopic, std::vector<unsigned char>(batch[i].begin(), batch[i].end()), why);
        if (!ok) {
            std::lock_guard<std::mutex> l(mu_);
            status_ = "error: send failed (" + why + ")";
            for (size_t k = batch.size(); k > i; k--) outbox_.push_front(batch[k - 1]);
            up_ = false;
            historyNextMs_ = 0;
            break;
        }
    }
    // Loopback hands a send back to this same listener (a real node does not hand its own message
    // back to modules on it); drain again so our own announcement is listed immediately.
    drain();
}

json Tables::list() const {
    std::lock_guard<std::mutex> l(mu_);
    std::vector<TableEntry> v;
    for (const auto& [k, e] : entries_) {
        if (nowMs_ > 0 && nowMs_ - e.when > kTableTtlMs) continue;   // a 15-minute-old announcement is stale
        v.push_back(e);
    }
    std::sort(v.begin(), v.end(), [](const TableEntry& a, const TableEntry& b) { return a.when > b.when; });
    json out = json::array();
    for (const auto& e : v) {
        if (out.size() >= 30) break;
        out.push_back({{"room", e.room}, {"pub", e.pub}, {"name", e.name}, {"when", e.when}});
    }
    return out;
}

json Tables::net() const {
    std::lock_guard<std::mutex> l(mu_);
    if (!transport_) return json{{"light", "red"}, {"text", "no transport"}, {"fix", ""}};
    return transport_->health();
}

std::string Tables::status() const {
    std::lock_guard<std::mutex> l(mu_);
    return status_;
}

}  // namespace fourline
