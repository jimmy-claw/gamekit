#pragma once
// A game's leaderboard: scores (score.h) arrive over a transport (Logos Delivery in a Basecamp
// module, a loopback in tests), each is checked by replaying its game before it's listed. One
// background thread brings the transport up, checks what arrives, keeps the board on disk, sends
// this player's posts, and re-posts their best every 30 minutes (Delivery's Store hands old
// posts to a node that subscribes later; the re-posts keep them there).
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <nlohmann/json.hpp>
#include "beacon.h"
#include "game.h"
#include "pow.h"

namespace gk {

// How scores travel. up() is called (from the board's thread) until it returns true; messages
// then go to onMessage from any thread (queue them; don't call back into the transport there).
struct ScoreTransport {
    using OnMessage = std::function<void(const std::string& hash, std::vector<unsigned char> bytes)>;
    virtual ~ScoreTransport() = default;
    virtual bool up(const std::string& topic, OnMessage onMessage, std::string& status) = 0;
    virtual bool send(const std::string& topic, const std::vector<unsigned char>& bytes, std::string& why) = 0;
};

class Board {
public:
    // params, pow: what every score is checked against (the game's defaults, the same for everyone).
    // dir: where the board and this player's posts are kept ("" = memory only).
    Board(Spec spec, nlohmann::json params, Pow pow, BeaconLookup lookup, std::unique_ptr<ScoreTransport> transport, std::string dir);
    ~Board();

    // Post one of this player's scores (a makeScore message): listed at once, sent when up.
    void post(const nlohmann::json& msg);
    // {"status": starting | online | "error: …", "entries": [{"rank", "score", "ticks", "name",
    //  "when", "mine"}] (best first, top n), "count", "myBest", "checked", "refused", "pending",
    //  "lowerIsBetter", "unit"}
    nlohmann::json list(int n);

private:
    void run();
    void load();
    void save();
    void trim();
    bool better(const nlohmann::json& a, const nlohmann::json& b) const;
    void add(const nlohmann::json& verdict, bool mine);

    Spec spec_;
    nlohmann::json params_;
    Pow pow_;
    BeaconLookup lookup_;
    std::unique_ptr<ScoreTransport> transport_;
    std::string dir_, topic_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<std::pair<std::string, std::vector<unsigned char>>> inbox_;
    std::set<std::string> seen_;
    std::map<std::string, nlohmann::json> entries_;   // game id -> entry
    std::map<std::string, nlohmann::json> mine_;      // game id -> {"msg", "score"}
    std::deque<nlohmann::json> outbox_;
    std::string status_ = "starting";
    int64_t lastRepostMs_ = 0, checked_ = 0, refused_ = 0;
    bool up_ = false, dirty_ = false;
    std::atomic<bool> stop_{false};
    std::thread worker_;
};

// A transport that hands every sent message to every board on the same bus (tests, harnesses).
struct LoopbackBus {
    std::mutex m;
    std::vector<std::pair<std::string, ScoreTransport::OnMessage>> listeners;
    std::vector<std::vector<unsigned char>> sent;   // everything sent (a late joiner gets it: like Delivery's Store)
};
std::unique_ptr<ScoreTransport> loopback(std::shared_ptr<LoopbackBus> bus);

}
