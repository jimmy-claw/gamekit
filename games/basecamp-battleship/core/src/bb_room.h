#pragma once
// Basecamp Battleship's room: one active match, its transport, and this player's identity.
//
// Identity is an Ed25519 key pair plus a nickname, kept in the module's data directory (bb.json,
// mode 0600), together with the active room (code + role) and — because a fleet's salts are
// secret and must survive a restart — the local fleet (ships + 100 salts).
// All match logic lives in Match (bb_proto.h); the Room moves messages to and from a Transport,
// keeps the local fleet secrets, auto-answers shots and auto-reveals a destroyed fleet, and
// projects the state the view draws.
//
// Threading: every public method locks; the transport calls in pump() run with the lock released
// (the transport's callback locks), so they cannot deadlock against it.

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "board.h"
#include "bb.h"
#include "bb_proto.h"

namespace bb {

class Identity {
public:
    explicit Identity(std::string dir);   // "" = in memory only (tests)
    Keys keys() const;
    std::string pub() const;
    std::string name() const;
    void setName(const std::string& raw);
    void save() const;
    // The active room survives a restart.
    std::string roomCode() const;
    std::string roomRole() const;
    void setRoom(const std::string& code, const std::string& role);
    void clearRoom();
    // The local fleet (ships + salts) of the active room — secret, but must outlive the process.
    void saveFleet(const std::string& room, const std::vector<Ship>& ships, const std::vector<std::string>& salts);
    bool loadFleet(const std::string& room, std::vector<Ship>& ships, std::vector<std::string>& salts) const;
    void clearFleet();

private:
    void loadLocked();
    void saveLocked() const;
    std::string dir_;
    Keys keys_;
    std::string name_;
    std::string room_, role_;
    std::string fleetRoom_;
    std::vector<Ship> fleetShips_;
    std::vector<std::string> fleetSalts_;
    mutable std::mutex mu_;
};

// Wall clock milliseconds.
int64_t wallMs();

class Room {
public:
    using TransportFactory = std::function<std::unique_ptr<gk::ScoreTransport>()>;

    Room(Identity& id, TransportFactory factory);
    ~Room();

    bool create(std::string& why);
    bool createWithCode(const std::string& code, std::string& why);
    bool join(const std::string& code, std::string& why);
    bool start(const std::string& opponentPub, std::string& why);
    // Place my fleet (the five ships). Generates the cell commitments and posts them.
    bool placeFleet(const std::vector<Ship>& ships, std::string& why);
    // Fire at a cell of the opponent's grid.
    bool shoot(int cell, std::string& why);
    void leave();
    void reconnect();

    bool open() const;
    std::string code() const;
    std::string topic() const;
    std::string lastMessage() const;
    nlohmann::json state() const;
    nlohmann::json net() const;

    void pump(int64_t nowMs);

private:
    void onMessage(const std::vector<unsigned char>& bytes);
    void openWith(const std::string& code, const nlohmann::json& firstMsg);
    nlohmann::json stateLocked() const;
    void sendLocked(const nlohmann::json& msg);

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
    // the local fleet: ships + salts (secret) + bits
    bool hasLocalFleet_ = false;
    std::vector<Ship> localShips_;
    std::vector<std::string> localSalts_;
    Bits localBits_{};
    bool revealBuilt_ = false;
    int64_t turnSeenMs_ = 0;   // when this client first saw the current shooting turn
    int turnSeenSeq_ = -1;
};

}  // namespace bb
