#pragma once
// gamekit multiplayer (gk::mp): turn-based games between seated players, over any transport that
// carries bytes on a topic. The design and its reasons: docs/multiplayer.md.
//
// Every player keeps the same set of signed messages and rebuilds the game from it. The rebuild
// is a pure function of that set, so the order messages arrive in doesn't matter. A room is named
// by the hash of its signed `open`. The creator signs the roster once. After that, every message
// fills one slot (round, slot, seat). Two different messages for one slot are equivocation: the
// pair is the proof, and that seat is out from that round on.
//
// Not here yet (steps 3 and 4 of the design): the Delivery binding, Store paging, `need` messages
// and the lobby. Net::history and Room::missing() are where they plug in.
//
// Message (JSON, at most kMaxBytes):
//   {"v": 1, "game", "room", "kind": open|roster|act|skip|leave|remove, "round", "slot", "seat",
//    "pub", "prev", "state", "when", "body", "sig"}
//   sig = Ed25519 over canonical(msg) = "gk-mp/1\n" + the JSON without "sig", keys sorted, no spaces.
//   An open has room "" and seat 0; the room id is sha256(canonical(open)).
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace gk::mp {

constexpr const char* kDomain = "gk-mp/1";
constexpr size_t kMaxBytes = 4096;         // a message, as sent
constexpr int64_t kSkewMs = 60 * 1000;     // clock tolerance: future dates, back-dating in a chain
constexpr int64_t kDefaultDeadlineMs = 2 * 60 * 1000;
constexpr int kDefaultUnresponsive = 3;    // skipped dues in a row before a seat may be removed

// An Ed25519 key pair (libsodium).
struct Key {
    std::array<unsigned char, 32> pk{};
    std::array<unsigned char, 64> sk{};
    static Key make();
    std::string pub() const;   // 64 hex
};

// ---- Envelope ----

// The bytes a signature covers, or "" if the message can't be made canonical (floats, bad UTF-8).
std::string canonical(const nlohmann::json& msg);
// sha256(canonical(msg)), 64 hex. The message's id; an open's id is its room id.
std::string msgId(const nlohmann::json& msg);
// Sets pub and sig.
void sign(nlohmann::json& msg, const Key& k);
// The shape (all fields, their types, nothing else) and the signature. "" = fine.
std::string checkEnvelope(const nlohmann::json& msg);
// The topic a room's messages go on.
std::string roomTopic(const std::string& game, const std::string& room);

// What an open says. body() is its JSON.
struct OpenRules {
    int rules = 1;                  // the game's rulesVersion
    nlohmann::json params = nlohmann::json::object();
    int minSeats = 2, maxSeats = 2;
    nlohmann::json deadlines = {{"*", kDefaultDeadlineMs}};   // per slot name, ms; "*" = the rest
    int unresponsive = kDefaultUnresponsive;
    std::string nonce;              // "" = random
    std::string name;               // the creator's display name (plain text, at most 32 chars)
    nlohmann::json body() const;
};
// A signed open. Its room id is msgId() of it.
nlohmann::json makeOpen(const Key& creator, const std::string& game, const OpenRules& rules, int64_t whenMs);

// ---- Commitments ----

std::string newSalt();   // 32 random bytes, 64 hex
// sha256("gk-mp/1/commit" || room || u64 round || u64 seat || salt || data), 64 hex. Bound to the
// room, round and seat, so a commitment can't be replayed in another game, round or seat.
std::string commit(const std::string& data, const std::string& saltHex, const std::string& room, int64_t round, int seat);
bool openCommit(const std::string& commitHex, const std::string& data, const std::string& saltHex,
                const std::string& room, int64_t round, int seat);

// ---- The game ----

struct Due { int seat; std::string slot; };   // who must act, in what slot

// A game's rules. Deterministic: no clocks, files, threads or floats. The layer calls resolve()
// once per round, so a game can count rounds itself (round 0 is the first).
class TurnGame {
public:
    virtual ~TurnGame() = default;
    virtual std::vector<Due> due() const = 0;           // empty = over
    // One input against the current state; "" = acceptable.
    virtual std::string check(const Due& d, const nlohmann::json& body) const = 0;
    // Every due slot filled or skipped: apply them. d is in seat order; skipped[i] = that seat
    // passes (its body is null). "" = fine; anything else voids the room (a bug in the rules).
    virtual std::string resolve(const std::vector<Due>& d, const std::vector<nlohmann::json>& bodies,
                                const std::vector<bool>& skipped) = 0;
    virtual void eliminate(int seat) = 0;               // equivocated, resigned, timed out or removed
    virtual uint32_t stateHash32() const = 0;
    virtual bool over() const = 0;
    virtual std::vector<int> winners() const = 0;
    virtual nlohmann::json view(int seat) const = 0;    // what this seat may see; -1 = a spectator
};

struct Spec {
    std::string id;           // [a-z0-9-], 1..32
    int rulesVersion = 1;
    int minSeats = 2, maxSeats = 2;
    // room: the room id (64 hex), for commitments. nullptr + why if the params are refused.
    std::function<std::unique_ptr<TurnGame>(const nlohmann::json& params, int seats, const std::string& room,
                                            std::string& why)> make;
};

// ---- The room ----

struct Equivocation { int seat; int64_t round; nlohmann::json a, b; };   // the proof: two signed messages

// One room's messages and the game rebuilt from them. Not thread-safe: feed it from one thread.
class Room {
public:
    // log: an append-only file of every message kept ("" = memory only). It is read back here.
    Room(Spec spec, std::string room, std::string log = "");

    // A received message. "" = kept; "duplicate"; else why it was dropped. nowMs: the local clock,
    // for the future-date check (a message more than kSkewMs ahead is dropped).
    std::string add(const std::string& bytes, int64_t nowMs);

    // This seat's next message for the current round, signed (not added, not sent).
    // kind act: slot + body. skip: slot is filled in from target's due slot. leave. remove: target.
    nlohmann::json compose(const Key& k, const std::string& kind, const std::string& slot, const nlohmann::json& body,
                           int target, int64_t nowMs, std::string& why) const;
    // A signed roster (the creator only): the seated public keys, the creator first.
    nlohmann::json composeRoster(const Key& k, const std::vector<std::string>& pubs, int64_t nowMs, std::string& why) const;

    const std::string& id() const { return id_; }
    // "waiting for the open" | "waiting for the roster" | "playing" | "over" | "void"
    const std::string& phase() const { return phase_; }
    const std::string& why() const { return why_; }   // why it's void
    bool over() const { return phase_ == "over" || phase_ == "void"; }
    bool isVoid() const { return phase_ == "void"; }
    int64_t round() const { return round_; }
    std::vector<Due> due() const { return waiting_; }   // due slots not filled yet
    std::vector<int> winners() const { return winners_; }
    const std::vector<bool>& live() const { return live_; }
    const std::vector<std::string>& roster() const { return roster_; }
    int seatOf(const std::string& pub) const;
    std::string stateHash() const { return state_; }   // at the start of the current round
    nlohmann::json view(int seat) const;
    const nlohmann::json& open() const { return open_; }
    const TurnGame* game() const { return game_.get(); }

    // Deadlines: a skip of d is valid from dueSince(d) + deadline(d.slot).
    int64_t deadline(const std::string& slot) const;
    int64_t dueSince(int seat) const;
    int skipStreak(int seat) const { return seat >= 0 && seat < (int)streak_.size() ? streak_[(size_t)seat] : 0; }

    const std::vector<Equivocation>& equivocations() const { return equivocations_; }
    const std::vector<std::string>& problems() const { return problems_; }   // messages the rebuild set aside, and why
    // prev ids some message points at that aren't here: what a `need` asks for (step 3).
    const std::vector<std::string>& missing() const { return missing_; }
    // Every message kept (by id): what to re-send, or to feed another room.
    const std::map<std::string, nlohmann::json>& messages() const { return msgs_; }

private:
    std::string keep(const nlohmann::json& m, bool fromLog);
    void rebuild();
    void voidRoom(const std::string& why);
    std::string hashState() const;

    Spec spec_;
    std::string id_, log_;
    std::map<std::string, nlohmann::json> msgs_;
    // rebuilt
    nlohmann::json open_;
    std::unique_ptr<TurnGame> game_;
    std::string phase_ = "waiting for the open", why_, state_, rosterId_;
    std::vector<std::string> roster_, head_;
    std::vector<int64_t> lastWhen_, headWhen_;
    std::vector<int> streak_;
    std::vector<bool> live_;
    int64_t round_ = 0, roundStart_ = 0;
    std::vector<Due> waiting_;
    std::vector<int> winners_;
    std::vector<Equivocation> equivocations_;
    std::vector<std::string> problems_, missing_;
};

// ---- Transport ----

// What the layer needs from a network. Delivery (step 3) adapts gk::ScoreTransport to this.
struct Net {
    using OnMessage = std::function<void(const std::string& bytes)>;
    virtual ~Net() = default;
    virtual void subscribe(const std::string& topic, OnMessage on) = 0;
    virtual bool send(const std::string& topic, const std::string& bytes, std::string& why) = 0;
    // Messages already on the topic since sinceMs (Delivery's Store), handed to on.
    virtual void history(const std::string& topic, int64_t sinceMs, OnMessage on) { (void)topic; (void)sinceMs; (void)on; }
};

// A loopback network for tests. Sends wait in a queue until deliver(), so a test decides when
// and in what order they arrive. history() hands out everything ever sent on the topic.
struct LoopbackHub {
    struct Sub { std::string topic; Net::OnMessage on; };
    std::vector<Sub> subs;
    std::vector<std::pair<std::string, std::string>> queue, sent;   // (topic, bytes)
    size_t deliver();   // hands every queued message to every subscriber; returns how many it handed
};
std::unique_ptr<Net> loopback(std::shared_ptr<LoopbackHub> hub);

// One player in one room: a Room, a key, a network, a clock. Everything it signs it keeps
// first and sends second, so its own state never waits for the network.
class Player {
public:
    using Clock = std::function<int64_t()>;
    // dir: where room logs go (dir/mp/<room>.log); "" = memory only.
    Player(Spec spec, Key key, std::unique_ptr<Net> net, std::string dir, Clock clock);
    std::string create(const OpenRules& rules);   // signs and sends an open, joins the room; returns its id
    void join(const std::string& room);           // reads the log, subscribes, asks history
    bool roster(const std::vector<std::string>& pubs, std::string& why);
    bool act(const std::string& slot, const nlohmann::json& body, std::string& why);
    bool skip(int target, std::string& why);      // target's due slot this round, if its deadline passed
    bool leave(std::string& why);
    bool remove(int target, std::string& why);
    bool post(const nlohmann::json& msg, std::string& why);   // keep, then send (any signed message)
    Room& room() { return *room_; }
    const Key& key() const { return key_; }
    int seat() const { return room_ ? room_->seatOf(key_.pub()) : -1; }

private:
    Spec spec_;
    Key key_;
    std::unique_ptr<Net> net_;
    std::string dir_;
    Clock clock_;
    std::unique_ptr<Room> room_;
};

}
