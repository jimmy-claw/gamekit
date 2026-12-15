#pragma once
// Basecamp Battleship's wire: signed JSON messages on a Logos Delivery content topic.
//
// A room is a content topic derived from a short code:
//   /basecamp-battleship/1/room-<CODE>/json     (four parts: app/version/name/encoding)
// Messages (all signed with the sender's Ed25519 key):
//
//   open   {t,v,room,kind:"open",  pub,name,when,sig}     creator announces the room
//   join   {..., kind:"join", pub,name,when,sig}          a second player asks to join
//   start  {..., kind:"start", pub,opponent,when,sig}     the creator picks the opponent
//   fleet  {..., kind:"fleet", pub,when,cells:[100],sig}  commitment: one hash per cell
//   shot   {..., kind:"shot", pub,when,seq,cell,sig}      "I fire at this cell"
//   answer {..., kind:"answer",pub,when,seq,cell,salt,bit,sig}  defender reveals the result
//   reveal {..., kind:"reveal",pub,when,ships:[5],salts:[100],sig}  a destroyed player proves it
//   forfeit{..., kind:"forfeit",pub,when,sig}                     a player resigns / times out
//
// Hidden information is commit-reveal: a cell's commitment is
//   H("basecamp-battleship/v1/cell\n" room "\n" pub "\n" index "\n" salt "\n" bit).
// A shot is answered by revealing that cell's salt+bit, which anyone can check against the
// commitment; the rest of the fleet stays secret. When all 17 ship cells of a player have been
// hit, that player reveals the whole fleet (ships + all salts) to prove the loss; every reveal
// is checked deterministically against the commitments, placement rules and the answered hits.
//
// Shots alternate: the creator fires first (seq 0, 2, 4...), the opponent odd seqs. A shot is
// only valid once both fleets are committed. The answer for a shot must come from its target.
// A reveal is only valid when all of that player's ship cells were hit.

#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "bb.h"

namespace bb {

struct Keys {
    std::vector<unsigned char> pk;   // 32
    std::vector<unsigned char> sk;   // 64 (Ed25519)
};

Keys newKeys();
Keys keysFromSecretHex(const std::string& secretHex);
std::string secretHexOf(const Keys& k);
std::string hexOf(const unsigned char* p, size_t n);
bool hexTo(const std::string& h, std::vector<unsigned char>& out);

std::string newRoomCode();
bool validRoomCode(const std::string& code);
// The Delivery content topic for a room: /basecamp-battleship/1/room-<CODE>/json (4 parts).
std::string roomTopic(const std::string& code);
// The shared open-tables topic (4 parts: /gk-fourline style; app/version/name/encoding).
constexpr const char* kTablesTopic = "/basecamp-battleship/1/tables/json";

std::string cleanName(const std::string& raw);
// 16 random bytes as 32 lowercase hex characters.
std::string newSalt();
// The per-cell commitment: sha256 hex of the canonical cell body.
std::string cellHash(const std::string& room, const std::string& pub, int index, const std::string& salt, int bit);

nlohmann::json makeOpen(const Keys& me, const std::string& room, const std::string& name, int64_t whenMs);
nlohmann::json makeJoin(const Keys& me, const std::string& room, const std::string& name, int64_t whenMs);
nlohmann::json makeStart(const Keys& creator, const std::string& room, const std::string& opponentPub, int64_t whenMs);
nlohmann::json makeFleet(const Keys& me, const std::string& room, int64_t whenMs, const std::vector<std::string>& cells);
nlohmann::json makeShot(const Keys& me, const std::string& room, int64_t whenMs, int seq, int cell);
nlohmann::json makeAnswer(const Keys& me, const std::string& room, int64_t whenMs, int seq, int cell,
                          const std::string& salt, int bit);
nlohmann::json makeReveal(const Keys& me, const std::string& room, int64_t whenMs, const std::vector<Ship>& ships,
                          const std::vector<std::string>& salts);
nlohmann::json makeForfeit(const Keys& me, const std::string& room, int64_t whenMs);

// "" when well-formed, in this room, correctly signed and recent; otherwise why not.
// Does not check the chain (turn order, commitments, hits) — Match does that.
std::string checkMessage(const nlohmann::json& j, const std::string& room, int64_t nowMs);

// One answered shot: who fired at which cell and whether it hit.
struct Round {
    int seq = 0;
    int cell = 0;
    int shooter = 0;   // 0 = creator, 1 = opponent
    int bit = 0;       // 1 = hit, 0 = miss
};

class Match {
public:
    explicit Match(std::string room);
    bool receive(const std::string& rawJson, int64_t nowMs, std::string* why = nullptr);

    const std::string& room() const { return room_; }
    const std::string& creator() const { return creator_; }
    const std::string& opponent() const { return opponent_; }
    bool started() const { return started_; }
    const std::vector<std::string>& joiners() const { return joiners_; }
    std::string nameOf(const std::string& pub) const;
    int playerIndex(const std::string& pub) const;

    bool hasFleet(int idx) const { return idx == 0 ? !fleet0_.empty() : !fleet1_.empty(); }
    const std::vector<Round>& rounds() const { return rounds_; }
    bool hasPendingShot() const { return pendingSeq_ >= 0; }
    int pendingSeq() const { return pendingSeq_; }
    int pendingCell() const { return pendingCell_; }
    int pendingShooter() const { return pendingShooter_; }
    bool gameOver() const { return over_; }
    int winner() const { return winner_; }
    const std::vector<Ship>* revealedShips(int idx) const {
        return (idx == 0 || idx == 1) && revealValid_[idx] ? &revealedShips_[idx] : nullptr;
    }
    int revealedBy() const { return revealedBy_; }

    // "" if `pub` may fire at `cell` now; otherwise why not.
    std::string canShoot(const std::string& pub, int cell) const;
    // Build my shot (and apply it locally); null + why on refusal.
    nlohmann::json shoot(const Keys& me, int cell, int64_t whenMs, std::string& why);
    // Build the creator's start message (and apply it locally); null + why on refusal.
    nlohmann::json start(const Keys& creator, const std::string& opponentPub, int64_t whenMs, std::string& why);
    // Resign (or time out): ends the game in the opponent's favour.
    nlohmann::json forfeit(const Keys& me, int64_t whenMs, std::string& why);
    // When the current turn began (the signed `when` of the last chain message, or the later of
    // the two fleet commitments when the chain is empty). 0 if unknown.
    int64_t turnStartMs() const { return turnStartMs_; }

private:
    void rebuild();
    std::string room_;
    std::vector<nlohmann::json> opens_, joins_, starts_, fleets_, shots_, answers_, reveals_, forfeits_;
    std::vector<std::string> seen_;
    std::string creator_, opponent_;
    std::map<std::string, std::string> names_;
    std::vector<std::string> joiners_;
    bool started_ = false;
    std::vector<std::string> fleet0_, fleet1_;
    std::vector<Round> rounds_;
    bool shotBefore_[2][kCells];   // [target player][cell]: each grid is fired at separately
    int pendingSeq_ = -1, pendingCell_ = -1, pendingShooter_ = -1;
    bool over_ = false;
    int winner_ = -1, revealedBy_ = -1;
    bool revealValid_[2] = {false, false};
    std::vector<Ship> revealedShips_[2];
    int64_t turnStartMs_ = 0;
};

}  // namespace bb
