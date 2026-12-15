#pragma once
// Fourline's wire: a turn-based match carried as signed JSON messages on a Logos Delivery topic.
//
// No server, no authority. A match is a content topic derived from a short room code:
//   /gk-fourline/1/room-<CODE>/json     (four parts: app/version/name/encoding)
// Messages (all signed with the sender's Ed25519 key):
//
//   open   {t,v,room,kind:"open", pub, name, when, sig}         the creator announces the room
//   join   {..., kind:"join", pub, name, when, sig}             a second player asks to join
//   start  {..., kind:"start", pub, opponent, when, sig}        the creator picks the opponent
//   turn   {..., kind:"turn", pub, when, sig,
//           moves:[{i,c,p,s}]}                                  the full move chain so far
//
// Every move inside the chain is signed by the player who made it (not only the outer message),
// so one message carries everything needed to reconstruct and prove the position: sender, turn,
// column, and the fact that the same two keys alternated from move 0. A missing, duplicate or
// out-of-order message therefore costs nothing — the longest valid chain wins, independently of
// arrival order, and with a deterministic tie-break if a player ever signs two moves for the same
// turn. Delivery's Store supplies the history when someone opens the room later.

#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "fourline.h"

namespace fourline {

struct Keys {
    std::vector<unsigned char> pk;   // 32
    std::vector<unsigned char> sk;   // 64 (Ed25519)
};

// A fresh Ed25519 key pair (libsodium). Fails (empty vectors) only if sodium init fails.
Keys newKeys();
// The key pair for a stored 64-byte Ed25519 secret (hex), deriving the public key from it.
Keys keysFromSecretHex(const std::string& secretHex);
std::string secretHexOf(const Keys& k);

std::string hexOf(const unsigned char* p, size_t n);
bool hexTo(const std::string& h, std::vector<unsigned char>& out);

// A room code: 8 characters from an unambiguous alphabet (no 0/O/1/I). The Delivery content topic
// is derived from it. Must stay in step with the view's input.
std::string newRoomCode();
bool validRoomCode(const std::string& code);
std::string roomTopic(const std::string& code);

// Clean a nickname the way the rest of the SDK does: no control characters, trimmed, at most 24
// characters (UTF-8 aware enough for the byte limit).
std::string cleanName(const std::string& raw);

struct MoveRecord {
    int index = 0;      // 0-based move number
    int col = 0;        // 0..6
    std::string pub;    // hex Ed25519 public key of the player who made the move
    std::string sig;    // hex signature over the move body
};

// Message builders (return a signed json object ready to be dumped and sent).
nlohmann::json makeOpen(const Keys& me, const std::string& room, const std::string& name, int64_t whenMs);
nlohmann::json makeJoin(const Keys& me, const std::string& room, const std::string& name, int64_t whenMs);
nlohmann::json makeStart(const Keys& creator, const std::string& room, const std::string& opponentPub, int64_t whenMs);
nlohmann::json makeTurn(const Keys& me, const std::string& room, const std::vector<MoveRecord>& chain, int64_t whenMs);

// Sign one move (the chain entry), independent of the turn message that carries it.
MoveRecord signMove(const Keys& me, const std::string& room, int index, int col);

// "" when the message is well-formed, in the expected room, correctly signed and recent; otherwise
// why it is refused. Does NOT check turn order or the chain against the board (Match does that).
std::string checkMessage(const nlohmann::json& j, const std::string& room, int64_t nowMs);

// One room's state, derived deterministically from the messages seen so far. Order of arrival
// does not matter: everything is re-derived from the pool on every receive().
class Match {
public:
    explicit Match(std::string room);

    // Feed one raw message. Returns true when the derived state changed (chain or players).
    bool receive(const std::string& rawJson, int64_t nowMs, std::string* why = nullptr);

    const std::string& room() const { return room_; }
    const std::string& creator() const { return creator_; }    // "" until an open arrived
    const std::string& opponent() const { return opponent_; }  // "" until the creator started
    bool started() const { return started_; }
    const std::vector<std::string>& joiners() const { return joiners_; }   // candidate opponents
    // The nickname a key announced in its open/join message ("" if it never did).
    std::string nameOf(const std::string& pub) const;
    const std::vector<MoveRecord>& chain() const { return chain_; }
    const State& state() const { return state_; }
    bool over() const { return state_.over(); }
    int winner() const { return state_.winner(); }

    // Is pub one of the two players, and if so which colour (0 = creator, 1 = opponent)?
    int playerIndex(const std::string& pub) const;
    bool myTurn(const std::string& pub) const;

    // Build my next move's turn message (and apply it locally). On failure returns a null json
    // and sets why.
    nlohmann::json play(const Keys& me, const std::string& name, int col, int64_t whenMs, std::string& why);

    // The creator's start. Returns the signed start message, or null + why.
    nlohmann::json start(const Keys& creator, const std::string& joinerPub, int64_t whenMs, std::string& why);

private:
    void rebuild();
    // Validate one chain against the two players; returns the valid prefix (indices signed by the
    // right player and legal on the board, stopping at the first bad move or at game over).
    std::vector<MoveRecord> validPrefix(const nlohmann::json& moves, const std::string& creator, const std::string& opponent);

    std::string room_;
    std::vector<nlohmann::json> opens_, joins_, starts_, turns_;
    std::vector<std::string> seen_;          // raw messages already ingested (dedupe)
    std::string creator_, opponent_;
    std::map<std::string, std::string> names_;
    std::vector<std::string> joiners_;
    bool started_ = false;
    std::vector<MoveRecord> chain_;
    State state_;
};

}  // namespace fourline
