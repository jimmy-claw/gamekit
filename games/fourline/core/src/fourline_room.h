#pragma once
// Fourline's room: one active match, its transport, and this player's identity.
//
// Identity is an Ed25519 key pair plus a nickname, kept in the module's data directory
// (fourline.json, mode 0600). A Room is either a creator (posts open), a joiner (posts join), or
// nothing. All match logic lives in Match (fourline_proto.h); the Room only moves messages to and
// from a Transport and projects the state the view draws.
//
// The transport is gk::ScoreTransport: the same interface Logos Delivery's transport implements
// for game boards (and loopback implements for tests), so this layer has no Logos SDK dependency
// and is testable without a network.
//
// Threading: every public method locks; pump() does the blocking transport calls (up/history) with
// the lock released, so the transport's callback (which locks) cannot deadlock against it.

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "board.h"
#include "fourline.h"
#include "fourline_proto.h"

namespace fourline {

class Identity {
public:
    explicit Identity(std::string dir);   // "" = in memory only (tests)
    const Keys& keys() const { return keys_; }
    std::string pub() const { return hexOf(keys_.pk.data(), keys_.pk.size()); }
    std::string name() const { return name_; }
    void setName(const std::string& raw);
    void save() const;
    // The active room survives a restart (code + role "creator"/"joiner"): a turn-based match
    // spans days, and closing Basecamp must not lose it.
    std::string roomCode() const { return room_; }
    std::string roomRole() const { return role_; }
    void setRoom(const std::string& code, const std::string& role);
    void clearRoom();

private:
    void load();
    std::string dir_;
    Keys keys_;
    std::string name_;
    std::string room_, role_;
};

// Wall clock milliseconds.
int64_t wallMs();

class Room {
public:
    using TransportFactory = std::function<std::unique_ptr<gk::ScoreTransport>()>;

    Room(Identity& id, TransportFactory factory);
    ~Room();

    // Creator: make the room with a fresh code, post open, listen on the topic.
    bool create(std::string& why);
    // The same with a given code (tests, or a retry).
    bool createWithCode(const std::string& code, std::string& why);
    // Joiner: listen on the room and post join.
    bool join(const std::string& code, std::string& why);
    // Creator: pick a player from joiners and post start.
    bool start(const std::string& opponentPub, std::string& why);
    // Play a column (only the player whose turn it is).
    bool move(int col, std::string& why);
    // Leave the room (forget the match and the topic).
    void leave();
    // Ask Delivery to restart its node; the next pump brings the transport up again.
    void reconnect();

    bool open() const;
    std::string code() const;
    std::string topic() const;
    // Our last message (the signed open/join/start/turn we sent): the announceable open is this
    // before the match starts. Empty when there is no room.
    std::string lastMessage() const;
    nlohmann::json state() const;   // the view's snapshot
    nlohmann::json net() const;     // the transport's health

    // One iteration: bring the transport up, drain received messages into Match, ask the Store
    // for history now and then, flush the outbox. Called by the module's worker thread, and
    // directly by tests with a loopback transport.
    void pump(int64_t nowMs);

private:
    void onMessage(const std::vector<unsigned char>& bytes);
    void openWith(const std::string& code, const nlohmann::json& firstMsg);
    nlohmann::json stateLocked() const;

    Identity& id_;
    TransportFactory factory_;
    mutable std::mutex mu_;
    std::shared_ptr<gk::ScoreTransport> transport_;
    std::unique_ptr<Match> match_;
    std::string code_, topic_, status_ = "idle";
    bool up_ = false;
    std::deque<std::string> inbox_;
    std::deque<std::string> outbox_;
    int64_t historyNextMs_ = 0;
    std::string lastRaw_;          // our last message, re-posted while waiting for the other side
    int64_t lastRepostMs_ = 0;
};

}  // namespace fourline
