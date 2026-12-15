#pragma once
// Fourline's open-tables board: a creator also posts its (signed) open message on one shared
// Delivery topic, so a player with no code to type can see who is waiting and join them.
//
// An announcement is an invitation, not a reservation: the creator still chooses the opponent
// from the joiners with "start", so anyone may try to join a listed room. Entries expire after
// 15 minutes (a creator that is still waiting re-announces its open every 60 s).

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "board.h"
#include "fourline_proto.h"

namespace fourline {

constexpr const char* kTablesTopic = "/gk-fourline/1/tables/json";
constexpr int64_t kTableTtlMs = 15 * 60 * 1000;

struct TableEntry {
    std::string room, pub, name;
    int64_t when = 0;
};

// Validate an open message as seen on the tables topic. "" = ok; `out` is filled on success.
std::string parseTableOpen(const nlohmann::json& j, int64_t nowMs, TableEntry& out);

class Tables {
public:
    using TransportFactory = std::function<std::unique_ptr<gk::ScoreTransport>()>;

    explicit Tables(TransportFactory factory);
    ~Tables();

    // One iteration: bring the transport up, drain received announcements, ask the Store for
    // history now and then, flush the outbox. Called by the engine's worker thread (and tests).
    void pump(int64_t nowMs);
    // Queue this signed open message for the tables topic (sent on the next pump when up).
    void announce(const std::string& openJson);
    // Open tables, newest first, announcements older than 15 minutes dropped.
    nlohmann::json list() const;
    nlohmann::json net() const;
    std::string status() const;

private:
    void onMessage(const std::vector<unsigned char>& bytes);

    TransportFactory factory_;
    mutable std::mutex mu_;
    std::shared_ptr<gk::ScoreTransport> transport_;
    bool up_ = false;
    std::string status_ = "idle";
    std::deque<std::string> inbox_, outbox_;
    std::map<std::string, TableEntry> entries_;   // key: room + "/" + pub
    int64_t historyNextMs_ = 0;
    int64_t nowMs_ = 0;      // the pump's clock, for the 15-minute expiry in list()
};

}  // namespace fourline
