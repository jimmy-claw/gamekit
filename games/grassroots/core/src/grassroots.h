#pragma once
// Grassroots: a maze chase. You are a small grassroots project in a city of corridors, hunted by
// Big Tech crawlers and Government patrols. You grow by picking up community work (commits,
// docs, meetups); every few pieces make a chunk that has to be digested (proof of work, done
// by the SDK's workers) before it counts. Collect enough digested chunks to win, then claim an
// RLN membership with the game.
//
// Deterministic by construction (gamekit rules): integers only, gk::Rng from the seed, a fixed
// tick, a fixed update order. The maze is made from the seed, so every game is a new city.
//
// Hunters:
//  - Crawler (Big Tech): knows where you were. Follows your trail by breadth-first search to
//    the cell it last learned you were in, refreshed every kCrawlerRefresh ticks. Slower than you.
//  - Patrol (Government): walks fixed beats; sees along straight corridors (line of sight). On
//    sight it chases faster than you for a while, then goes back on its beat.
// More of them join as you grow. Caught: your undigested work is lost and half of the digested
// chunks (rounded down) stay; you restart at the hideout with a moment of cover.
//
// Encrypt (unlocked at kEncryptLevel digested chunks): for kEncryptTicks nobody sees or tracks
// you, crawlers lose your trail. It burns kEncryptCost pieces of undigested work.

#include <cstdint>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "game.h"

namespace grassroots {

constexpr const char* kGameId = "grassroots";
constexpr int kRulesVersion = 2;   // 2: longer games (7 per chunk, 40 to win, >= 150 s), more hunters, sharper ones
constexpr int kTickHz = 30;

constexpr int kW = 29, kH = 21;              // maze cells (odd: walls on even coordinates)
constexpr int kSub = 12;                     // sub-steps per cell
// Input: dir (0 up, 1 right, 2 down, 3 left, 4 stop) + 8 * encrypt.
constexpr int kStop = 4, kEncryptBit = 8, kInputMax = 15;

constexpr int kCrawlerRefresh = 36;
constexpr int64_t kEncryptLevel = 6, kEncryptTicks = 120, kEncryptCost = 3, kEncryptRest = 240;
constexpr int64_t kCoverTicks = 90;          // after a restart nobody can catch you
constexpr int64_t kPatrolChaseTicks = 150, kPatrolSight = 9;

struct Params {
    int64_t chunk = 7;          // pieces of work per chunk
    int64_t goal = 40;          // digested chunks to win
    int64_t minTicks = 4500;    // 150 s
    int64_t maxTicks = 27000;   // 15 min
    int64_t maxStomach = 4;     // undigested chunks you can carry; more work is left on the ground
    nlohmann::json toJson() const;
    static bool fromJson(const nlohmann::json& j, Params& out, std::string& why);
};

enum class Kind : int { Crawler = 0, Patrol = 1 };

struct Mover {
    int x = 1, y = 1;      // cell
    int dir = kStop;       // moving towards cell + dir
    int sub = 0;           // progress into the next cell, 0..kSub-1
};

struct Hunter {
    Kind kind;
    Mover m;
    int tx = -1, ty = -1;           // where it is heading
    int64_t chase = 0;              // patrol: ticks left chasing
    int64_t refresh = 0;            // crawler: ticks until it learns your cell again
    std::vector<std::pair<int, int>> beat;   // patrol: corners it walks between
    size_t beatAt = 0;
};

class Game : public gk::Game {
public:
    Game(const std::string& seedHex, const Params& p);

    std::string step(int input, const std::vector<int64_t>& digests) override;
    int64_t tick() const override { return tick_; }
    bool over() const override { return over_; }
    bool won() const override { return won_; }
    std::string why() const override { return why_; }
    int64_t chunks() const override { return (int64_t)digested_.size(); }
    const std::vector<gk::Queued>& queue() const override { return queue_; }
    uint32_t stateHash32() const override;
    nlohmann::json summary() const override;

    bool wall(int x, int y) const { return x < 0 || y < 0 || x >= kW || y >= kH || walls_[(size_t)(y * kW + x)]; }
    int work(int x, int y) const { return work_[(size_t)(y * kW + x)]; }   // 0 none, 1 piece, 3 meetup

    Params p;
    gk::Rng rng;
    Mover me;
    int want = kStop;            // the direction asked for (turns at the next cell)
    int lastInput = kStop;       // step(-1) repeats it (the record keeps changes only)
    int64_t pieces = 0;          // work not yet a chunk
    int64_t cover = 0;           // > 0: can't be caught
    int64_t encrypt = 0;         // > 0 encrypted, < 0 resting
    int64_t deaths = 0, collected = 0;
    int64_t caughtBy[2] = {0, 0};   // deaths per hunter kind (stats only)
    int homeX = 1, homeY = 1;
    std::vector<Hunter> hunters;

private:
    void build();
    void spawnWork();
    void addHunter(Kind k);
    bool canMove(const Mover& m, int dir) const;
    template <class Decide> void advance(Mover& m, int64_t num, int64_t den, Decide decide);
    void moveHunter(Hunter& h);
    int bfsDir(int fx, int fy, int tx, int ty) const;
    bool sees(const Mover& h) const;
    void caught();
    void eatAt(int x, int y);

    std::vector<unsigned char> walls_;
    std::vector<unsigned char> work_;
    std::vector<gk::Queued> queue_;
    std::vector<gk::Queued> digested_;
    int64_t tick_ = 0;
    bool over_ = false, won_ = false;
    std::string why_;
    int lastX_ = 1, lastY_ = 1;   // where crawlers last learned you were
    int64_t maxLevel_ = 0;
    std::vector<std::pair<int, int>> spawns_;
};

// The SDK's description of the game (id, rules version, factory).
gk::Spec spec();

}
