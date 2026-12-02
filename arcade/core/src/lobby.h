#pragma once
// The Arcade's lobby: one public chat topic on Logos Delivery. Anyone can read it and write to it.
//
// A message is signed with an Ed25519 key made on this machine. The name is only a nickname, so each
// message also has a tag, the start of its key: the same tag is the same key. What keeps spam down is
// small: a length limit, at most kPerKey messages shown from one key, a local mute, and RLN where
// the network enforces it.
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <nlohmann/json.hpp>
#include "board.h"

namespace arcade {

constexpr const char* kLobbyTopic = "/gk-arcade/1/lobby/json";
constexpr size_t kLobbyTextMax = 280, kLobbyKeep = 200, kPerKey = 40;

// {"t": "gk-lobby", "v": 1, "name", "text", "when", "pub", "sig"}
nlohmann::json makeLobbyMessage(const unsigned char pk[32], const unsigned char sk[64], const std::string& name, const std::string& text, int64_t whenMs);
// "" or why it isn't shown: the form, the length, the time (14 days back, 2 minutes ahead), the signature.
std::string checkLobbyMessage(const nlohmann::json& m, int64_t nowMs);

class Lobby {
public:
    Lobby(std::unique_ptr<gk::ScoreTransport> transport, std::string dir);   // dir: the key, the name, who is muted
    ~Lobby();
    // {"ok", "status", "rln", "name", "tag", "muted", "messages": [{"id", "key", "tag", "name", "text", "when", "mine", "sent", "stored", "error"}],
    //  "net": {"light": "green" | "orange" | "red", "text", "fix", "peers", "log", ...}: gk/delivery_health.h}, oldest first. sent = it reached a peer;
    //  stored = the network's Store has it, so everyone gets it
    nlohmann::json list();
    nlohmann::json send(const std::string& text);
    nlohmann::json retry(const std::string& id);      // send one of yours that wasn't delivered again
    nlohmann::json reconnect();                       // stop and start Delivery's node
    nlohmann::json setName(const std::string& name);
    nlohmann::json mute(const std::string& keyHex);   // "" = unmute everyone

private:
    struct Entry { nlohmann::json msg; bool mine = false, sent = true, stored = false; std::string deliveryId, error; int64_t handedMs = 0; };
    void run();
    void take(const nlohmann::json& m, bool mine, bool sent, bool stored);   // under m_
    void save();                                                // under m_
    std::unique_ptr<gk::ScoreTransport> transport_;
    std::string dir_, name_, status_ = "starting", rln_;
    unsigned char pk_[32], sk_[64];
    std::map<std::string, Entry> entries_;                      // by the signature's start
    std::set<std::string> muted_;
    std::deque<std::pair<std::vector<unsigned char>, bool>> inbox_;   // bytes, from the Store
    nlohmann::json net_ = {{"light", "orange"}, {"text", "starting"}, {"fix", ""}};
    int64_t viewedMs_ = 0;
    std::deque<std::string> outbox_;                            // ids
    std::deque<int64_t> sends_;
    std::mutex m_;
    std::condition_variable cv_;
    bool stop_ = false;
    std::thread worker_;
};

}
