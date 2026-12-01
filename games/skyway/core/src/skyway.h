#pragma once
// Skyway: an 8-bit stunt racer on gamekit. The track is a raised road (a skyway) made from the
// game seed: curves, crests that throw you in the air, ramps over gaps, rollers, drops and
// narrow bridges without rails. Fall off, miss a gap or land too hard and you crash: the crane
// puts you back at the last relay gate, and your car takes damage. Too much damage and it's a
// wreck.
//
// Every relay gate you pass stamps your run. A stamp counts once your machine has proven it
// (proof of work, done by the SDK's workers); a crash loses the stamps not yet proven. Collect
// the goal's stamps to win (by default 3 laps of 8 gates without losing any), then claim an RLN
// membership with the game.
//
// Deterministic by construction (gamekit rules): integers only, gk::Rng from the seed, a fixed
// tick, a fixed update order.
//
// Units: a segment is kSeg long; x is across the road (0 = the middle, +-kHalfWidth = the
// edges); heights are in the same units as the length.

#include <cstdint>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "game.h"

namespace skyway {

constexpr const char* kGameId = "skyway";
constexpr int kRulesVersion = 4;   // 2: boosters and obstacles; 3: fewer, gentler; 4: ~14 a lap, more obstacles, less repair
constexpr int kTickHz = 30;

constexpr int64_t kSeg = 4096;           // segment length
constexpr int64_t kHalfWidth = 10240;    // half the road's width
constexpr int64_t kNarrowHalf = 6400;    // half a narrow bridge's width
constexpr int64_t kCarHalf = 1800;       // half the car's width
constexpr int kGates = 8;                // relay gates per lap (gate 0 is the start line)

// Input bits: 1 left, 2 right, 4 gas, 8 brake.
constexpr int kLeft = 1, kRight = 2, kGas = 4, kBrake = 8, kInputMax = 15;

// Segment flags.
constexpr int kRail = 1;     // guard rails (hit them and you scrape; without them you fall off)
constexpr int kGap = 2;      // no road
constexpr int kNarrow = 4;   // a narrow bridge
constexpr int kGateF = 8;    // a relay gate at the start of this segment
constexpr int kKicker = 16;  // a ramp's kicker (drawn striped)

constexpr int64_t kCraneTicks = 75;      // a crash: 2.5 s until you're back on the road
constexpr int64_t kCrashDamage = 150;    // of kWreck
constexpr int64_t kWreck = 1000;

struct Params {
    int64_t goal = 24;          // stamps to win (3 laps of 8 gates)
    int64_t minTicks = 2700;    // 90 s
    int64_t maxTicks = 18000;   // 10 min
    int64_t length = 300;       // segments per lap
    nlohmann::json toJson() const;
    static bool fromJson(const nlohmann::json& j, Params& out, std::string& why);
};

struct Segment {
    int curve = 0;        // -8..8: how hard the road bends (+ = right)
    int64_t h = 0;        // height at the segment's start
    int flags = 0;
    int64_t half() const { return (flags & kNarrow) ? kNarrowHalf : kHalfWidth; }
};

// Items on the road (rules 2): boosters are good practice, obstacles bad practice (the view tells
// the lesson). One every 18 to 27 segments, at a segment's middle; they come back every lap. Jump over one
// and it doesn't touch you.
enum ItemKind : int {
    kNitro = 0,     // "run your own node": more top speed and grip on the gas for a while
    kShield = 1,    // "end-to-end encryption": no damage, no obstacle bites, for a while
    kRepair = 2,    // "keys backed up offline": a tenth of the damage repaired
    kOil = 3,       // "a reused password": you slide, and can't steer, for a moment
    kBlock = 4,     // "a single central server": a roadblock, half your speed and some damage
    kTracker = 5,   // "a tracking pixel": slower for a while
    kPhish = 6,     // "a phishing link": steering swapped for two seconds
};
constexpr int kItemKinds = 7;
constexpr int64_t kItemHalf = 1500;      // half an item's width
struct Item {
    int64_t seg = 0;      // the segment it sits on (at its middle)
    int64_t x = 0;        // across the road
    int kind = 0;
    int variant = 0;      // which lesson the view tells (0..3)
    int64_t takenLap = -1;
};

struct Car {
    int64_t z = 0;        // distance driven along the track (grows over laps)
    int64_t x = 0;        // across the road
    int64_t y = 0;        // height
    int64_t v = 0;        // speed along the track, per tick
    int64_t vy = 0;       // vertical speed, per tick
    int64_t vx = 0;       // sideways speed, per tick (kept in the air)
    bool air = false;
    int64_t crane = 0;    // > 0: crashed, being put back
};

class Game : public gk::Game {
public:
    Game(const std::string& seedHex, const Params& p);

    std::string step(int input, const std::vector<int64_t>& digests) override;
    int64_t tick() const override { return tick_; }
    bool over() const override { return over_; }
    bool won() const override { return won_; }
    std::string why() const override { return why_; }
    int64_t chunks() const override { return (int64_t)proven_.size(); }
    const std::vector<gk::Queued>& queue() const override { return queue_; }
    uint32_t stateHash32() const override;
    nlohmann::json summary() const override;

    const std::vector<Segment>& track() const { return track_; }
    int64_t trackLength() const { return (int64_t)track_.size() * kSeg; }
    const Segment& seg(int64_t z) const;          // the segment at distance z
    int64_t ground(int64_t z) const;              // road height at z (gaps too: the line the road would take)
    int64_t vmax() const;                         // top speed (less when damaged)
    int64_t lap() const { return car.z / trackLength(); }
    int64_t gateSeg(int k) const { return gates_[(size_t)k]; }
    const std::vector<Item>& items() const { return items_; }
    int itemAt(int64_t segIndex) const { return itemAt_[(size_t)segIndex]; }   // -1 = none

    Params p;
    gk::Rng rng;
    Car car;
    int lastInput = 0;
    int64_t damage = 0, crashes = 0, stamps = 0, lost = 0;
    int64_t nextGateZ = 0, lastGateZ = 0;
    int nextGate = 1;
    int64_t bestLapTicks = 0, lapStartTick = 0;
    std::string lastCrash;      // why the last crash happened (for the view)
    int64_t lastImpact = 0;     // the last landing's hardness (for the view)
    int64_t landTick = -100;    // when it landed
    int scrape = 0;             // touching a rail this tick
    // Item effects: ticks left.
    int64_t nitro = 0, shield = 0, slow = 0, reverse = 0, spin = 0;
    int lastItem = -1;          // the last item taken (index), for the view
    int64_t itemTick = -100;    // when
    int64_t picked[kItemKinds] = {0};

private:
    void build();
    void crash(const char* why);
    void passGates();
    void placeItems();
    void takeItems(int64_t zOld);
    void take(Item& it);

    std::vector<Segment> track_;
    std::vector<int64_t> gates_;
    std::vector<Item> items_;
    std::vector<int> itemAt_;
    std::vector<gk::Queued> queue_;
    std::vector<gk::Queued> proven_;
    int64_t tick_ = 0;
    bool over_ = false, won_ = false;
    std::string why_;
};

gk::Spec spec();

}
