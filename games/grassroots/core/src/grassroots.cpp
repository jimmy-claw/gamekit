#include "grassroots.h"
#include <algorithm>
#include <deque>

using nlohmann::json;

namespace grassroots {

namespace {
const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
int opposite(int d) { return d == kStop ? kStop : (d + 2) % 4; }

// Speeds: sub-steps per tick as num/den (a cell is kSub sub-steps).
constexpr int64_t kMeNum = 3, kMeDen = 2;            // 3.75 cells/s
constexpr int64_t kCrawlNum = 5, kCrawlDen = 4;      // 83 % of you
constexpr int64_t kBeatNum = 1, kBeatDen = 1;        // a patrol on its beat
constexpr int64_t kChaseNum = 3, kChaseDen = 2;      // a patrol chasing: as fast as you
constexpr int64_t kSpawnEvery = 20;
}

json Params::toJson() const {
    return {{"chunk", chunk}, {"goal", goal}, {"minTicks", minTicks}, {"maxTicks", maxTicks}, {"maxStomach", maxStomach}};
}

bool Params::fromJson(const json& j, Params& o, std::string& why) {
    if (j.is_null()) return true;
    if (!j.is_object()) { why = "params must be an object"; return false; }
    auto num = [&](const char* k, int64_t& v, int64_t lo, int64_t hi) {
        if (!j.contains(k)) return true;
        if (!j[k].is_number_integer() || j[k].get<int64_t>() < lo || j[k].get<int64_t>() > hi) { why = std::string(k) + " out of range"; return false; }
        v = j[k].get<int64_t>();
        return true;
    };
    return num("chunk", o.chunk, 1, 100) && num("goal", o.goal, 1, 255) && num("minTicks", o.minTicks, 0, 1000000)
        && num("maxTicks", o.maxTicks, 1, 1000000) && num("maxStomach", o.maxStomach, 1, 64);
}

Game::Game(const std::string& seedHex, const Params& params) : p(params) {
    rng.seed(seedHex);
    build();
}

void Game::build() {
    walls_.assign((size_t)(kW * kH), 1);
    work_.assign((size_t)(kW * kH), 0);
    // A maze over the odd cells (randomised depth-first), from the middle.
    auto at = [&](int x, int y) -> unsigned char& { return walls_[(size_t)(y * kW + x)]; };
    const int sx = (kW / 2) | 1, sy = (kH / 2) | 1;
    std::vector<std::pair<int, int>> stack = {{sx, sy}};
    at(sx, sy) = 0;
    while (!stack.empty()) {
        auto [x, y] = stack.back();
        int opts[4], n = 0;
        for (int d = 0; d < 4; d++) {
            const int nx = x + 2 * DX[d], ny = y + 2 * DY[d];
            if (nx > 0 && ny > 0 && nx < kW - 1 && ny < kH - 1 && at(nx, ny)) opts[n++] = d;
        }
        if (!n) { stack.pop_back(); continue; }
        const int d = opts[rng.below(n)];
        at(x + DX[d], y + DY[d]) = 0;
        at(x + 2 * DX[d], y + 2 * DY[d]) = 0;
        stack.push_back({x + 2 * DX[d], y + 2 * DY[d]});
    }
    // No dead ends (a chase into one is just a loss), and some extra loops.
    for (int y = 1; y < kH - 1; y += 2)
        for (int x = 1; x < kW - 1; x += 2) {
            int open = 0, cands[4], n = 0;
            for (int d = 0; d < 4; d++) {
                if (!at(x + DX[d], y + DY[d])) open++;
                else {
                    const int nx = x + 2 * DX[d], ny = y + 2 * DY[d];
                    if (nx > 0 && ny > 0 && nx < kW - 1 && ny < kH - 1) cands[n++] = d;
                }
            }
            if ((open <= 1 && n) || (n && rng.below(100) < 12)) {
                const int d = cands[rng.below(n)];
                at(x + DX[d], y + DY[d]) = 0;
            }
        }
    homeX = sx; homeY = sy;
    me = Mover{homeX, homeY, kStop, 0};
    lastX_ = homeX; lastY_ = homeY;
    // Work everywhere but the hideout's surroundings; four meetups (worth three) far out.
    for (int y = 1; y < kH - 1; y++)
        for (int x = 1; x < kW - 1; x++)
            if (!at(x, y) && std::abs(x - homeX) + std::abs(y - homeY) > 2 && rng.below(100) < 75) work_[(size_t)(y * kW + x)] = 1;
    const int corners[4][2] = {{1, 1}, {kW - 2, 1}, {1, kH - 2}, {kW - 2, kH - 2}};
    for (const auto& c : corners) {
        spawns_.push_back({c[0], c[1]});
        int mx = c[0] + (c[0] < kW / 2 ? 2 : -2) * (int)(1 + rng.below(2)), my = c[1] + (c[1] < kH / 2 ? 2 : -2) * (int)(1 + rng.below(2));
        mx |= 1; my |= 1;
        work_[(size_t)(my * kW + mx)] = 3;
    }
    addHunter(Kind::Crawler);
    addHunter(Kind::Patrol);
}

void Game::addHunter(Kind k) {
    Hunter h;
    h.kind = k;
    const auto& s = spawns_[hunters.size() % spawns_.size()];
    h.m = Mover{s.first, s.second, kStop, 0};
    h.refresh = kCrawlerRefresh;
    if (k == Kind::Patrol) {
        for (int i = 0; i < 4; i++) h.beat.push_back({(int)(1 + 2 * rng.below((kW - 1) / 2)), (int)(1 + 2 * rng.below((kH - 1) / 2))});
        h.tx = h.beat[0].first; h.ty = h.beat[0].second;
    } else { h.tx = lastX_; h.ty = lastY_; }
    hunters.push_back(h);
}

bool Game::canMove(const Mover& m, int dir) const {
    return dir >= 0 && dir < 4 && !wall(m.x + DX[dir], m.y + DY[dir]);
}

// Moves m by its share of sub-steps this tick; at each cell centre decide(m) picks the direction.
template <class Decide>
void Game::advance(Mover& m, int64_t num, int64_t den, Decide decide) {
    int64_t steps = (tick_ + 1) * num / den - tick_ * num / den;
    while (steps-- > 0) {
        if (m.sub == 0) {
            m.dir = decide(m);
            if (m.dir == kStop || !canMove(m, m.dir)) { m.dir = kStop; return; }
        }
        if (++m.sub == kSub) { m.x += DX[m.dir]; m.y += DY[m.dir]; m.sub = 0; if (&m == &me) eatAt(m.x, m.y); }
    }
}

// The first step of a shortest path from (fx, fy) to (tx, ty), or kStop.
int Game::bfsDir(int fx, int fy, int tx, int ty) const {
    if (fx == tx && fy == ty) return kStop;
    std::vector<int> from((size_t)(kW * kH), -1);
    std::deque<int> q;
    const int target = ty * kW + tx;
    from[(size_t)target] = 4;
    q.push_back(target);
    // Search back from the target, so the answer is the neighbour of (fx, fy) nearest to it.
    while (!q.empty()) {
        const int c = q.front(); q.pop_front();
        const int x = c % kW, y = c / kW;
        for (int d = 0; d < 4; d++) {
            const int nx = x + DX[d], ny = y + DY[d];
            if (wall(nx, ny) || from[(size_t)(ny * kW + nx)] >= 0) continue;
            from[(size_t)(ny * kW + nx)] = opposite(d);   // the way back towards the target
            if (nx == fx && ny == fy) return opposite(d);
            q.push_back(ny * kW + nx);
        }
    }
    return kStop;
}

bool Game::sees(const Mover& h) const {
    if (encrypt > 0) return false;
    if (h.x != me.x && h.y != me.y) return false;
    const int dist = std::abs(h.x - me.x) + std::abs(h.y - me.y);
    if (dist > kPatrolSight) return false;
    const int sx = (me.x > h.x) - (me.x < h.x), sy = (me.y > h.y) - (me.y < h.y);
    for (int x = h.x, y = h.y; x != me.x || y != me.y; x += sx, y += sy)
        if (wall(x, y)) return false;
    return true;
}

// Pick up the work in this cell, unless the stomach is full (then it stays on the ground).
void Game::eatAt(int x, int y) {
    unsigned char& w = work_[(size_t)(y * kW + x)];
    if (!w) return;
    const int64_t room = (p.goal - (int64_t)digested_.size() - (int64_t)queue_.size());
    if ((int64_t)queue_.size() >= p.maxStomach || room <= 0) return;
    pieces += w;
    collected += w;
    w = 0;
    while (pieces >= p.chunk && (int64_t)queue_.size() < p.maxStomach
           && (int64_t)(digested_.size() + queue_.size()) < p.goal) {
        pieces -= p.chunk;
        queue_.push_back({tick_, stateHash32()});
    }
    if ((int64_t)(digested_.size() + queue_.size()) >= p.goal) pieces = std::min(pieces, p.chunk - 1);
}

void Game::spawnWork() {
    int on = 0, open = 0;
    for (int i = 0; i < kW * kH; i++) { if (!walls_[(size_t)i]) { open++; if (work_[(size_t)i]) on++; } }
    if (on * 100 >= open * 45) return;
    for (int tries = 0; tries < 8; tries++) {
        const int x = (int)(1 + rng.below(kW - 2)), y = (int)(1 + rng.below(kH - 2));
        if (wall(x, y) || work(x, y) || std::abs(x - me.x) + std::abs(y - me.y) < 6) continue;
        work_[(size_t)(y * kW + x)] = 1;
        return;
    }
}

void Game::caught() {
    deaths++;
    queue_.clear();
    pieces = 0;
    digested_.resize(digested_.size() - digested_.size() / 4);   // a quarter is lost
    me = Mover{homeX, homeY, kStop, 0};
    want = kStop;
    cover = kCoverTicks;
    encrypt = 0;
    lastX_ = homeX; lastY_ = homeY;
    for (size_t i = 0; i < hunters.size(); i++) {
        const auto& s = spawns_[i % spawns_.size()];
        hunters[i].m = Mover{s.first, s.second, kStop, 0};
        hunters[i].chase = 0;
        hunters[i].refresh = kCrawlerRefresh;
    }
}

void Game::moveHunter(Hunter& h) {
    if (h.kind == Kind::Crawler) {
        advance(h.m, kCrawlNum, kCrawlDen, [&](const Mover& m) {
            if (m.x == h.tx && m.y == h.ty) {
                // Lost the trail: wander to a random room until it learns where you are.
                h.tx = (int)(1 + 2 * rng.below((kW - 1) / 2)); h.ty = (int)(1 + 2 * rng.below((kH - 1) / 2));
            }
            return bfsDir(m.x, m.y, h.tx, h.ty);
        });
        return;
    }
    const bool chasing = h.chase > 0;
    advance(h.m, chasing ? kChaseNum : kBeatNum, chasing ? kChaseDen : kBeatDen, [&](const Mover& m) {
        if (h.chase > 0) { h.tx = me.x; h.ty = me.y; }
        else if (m.x == h.tx && m.y == h.ty) {
            h.beatAt = (h.beatAt + 1) % h.beat.size();
            h.tx = h.beat[h.beatAt].first; h.ty = h.beat[h.beatAt].second;
        }
        return bfsDir(m.x, m.y, h.tx, h.ty);
    });
}

std::string Game::step(int input, const std::vector<int64_t>& digests) {
    if (over_) return "the game is over";
    if (input < -1 || input > kInputMax) return "bad input";

    // 1. Digestions: in stomach order.
    for (int64_t c : digests) {
        if (queue_.empty() || c != (int64_t)digested_.size()) return "digestion of chunk " + std::to_string(c) + " out of order";
        digested_.push_back(queue_.front());
        queue_.erase(queue_.begin());
    }
    maxLevel_ = std::max(maxLevel_, (int64_t)digested_.size());

    // 2. The player's input (-1 repeats the last one, encrypt bit included).
    if (input < 0) input = lastInput;
    lastInput = input;
    {
        want = input & 7;
        if (want > kStop) return "bad direction";
        if ((input & kEncryptBit) && encrypt == 0 && (int64_t)digested_.size() >= kEncryptLevel && pieces >= kEncryptCost) {
            pieces -= kEncryptCost;
            encrypt = kEncryptTicks;
            for (auto& h : hunters) h.chase = 0;
        }
    }
    // Reversing works at once, mid-cell too.
    if (me.dir != kStop && want == opposite(me.dir) && me.sub > 0) {
        me.x += DX[me.dir]; me.y += DY[me.dir];
        me.sub = kSub - me.sub;
        me.dir = want;
    }

    // 3. Movement: you, then the hunters.
    advance(me, kMeNum, kMeDen, [&](const Mover& m) {
        if (want != kStop && canMove(m, want)) return want;
        if (want == kStop) return (int)kStop;
        return canMove(m, m.dir) ? m.dir : (int)kStop;
    });
    if (encrypt <= 0 && (tick_ % kCrawlerRefresh) == 0) { lastX_ = me.x; lastY_ = me.y; }
    for (auto& h : hunters) {
        if (h.kind == Kind::Crawler && encrypt <= 0 && h.refresh-- <= 0) { h.tx = lastX_; h.ty = lastY_; h.refresh = kCrawlerRefresh; }
        if (h.kind == Kind::Patrol) {
            if (h.chase > 0) h.chase--;
            else if (h.chase < 0) h.chase++;
            else if (sees(h.m)) h.chase = kPatrolChaseTicks;
            if (h.chase == 1) h.chase = -90;   // a chase ends in a rest (blind for 3 s)
        }
        moveHunter(h);
    }

    // 4. Caught?
    if (cover > 0) cover--;
    else {
        const int64_t mx = me.x * kSub + (me.dir == kStop ? 0 : DX[me.dir] * me.sub), my = me.y * kSub + (me.dir == kStop ? 0 : DY[me.dir] * me.sub);
        for (const auto& h : hunters) {
            const int64_t hx = h.m.x * kSub + (h.m.dir == kStop ? 0 : DX[h.m.dir] * h.m.sub);
            const int64_t hy = h.m.y * kSub + (h.m.dir == kStop ? 0 : DY[h.m.dir] * h.m.sub);
            if (std::llabs(hx - mx) + std::llabs(hy - my) < kSub * 2 / 3) { caughtBy[(int)h.kind]++; caught(); break; }
        }
    }
    if (encrypt > 0 && --encrypt == 0) encrypt = -kEncryptRest;
    else if (encrypt < 0) encrypt++;

    // 5. More hunters as you grow; more work on the ground.
    static const int64_t kMore[] = {8, 16, 26};
    size_t want_h = 2;
    for (int64_t lv : kMore) if (maxLevel_ >= lv) want_h++;
    while (hunters.size() < want_h) addHunter(hunters.size() % 2 ? Kind::Patrol : Kind::Crawler);
    if (tick_ % kSpawnEvery == 0) spawnWork();

    tick_++;
    if ((int64_t)digested_.size() >= p.goal && tick_ >= p.minTicks) { over_ = won_ = true; why_ = "won"; }
    else if (tick_ >= p.maxTicks) { over_ = true; why_ = "time is up"; }
    return "";
}

uint32_t Game::stateHash32() const {
    uint32_t h = 2166136261u;
    auto mix = [&](int64_t v) { for (int i = 0; i < 8; i++) { h ^= (uint32_t)(v >> (8 * i)) & 0xff; h *= 16777619u; } };
    mix(tick_); mix(me.x); mix(me.y); mix(me.dir); mix(me.sub); mix(pieces); mix(deaths); mix(encrypt);
    mix((int64_t)queue_.size()); mix((int64_t)digested_.size());
    for (const auto& x : hunters) { mix(x.m.x); mix(x.m.y); mix(x.m.sub); mix(x.chase); }
    for (uint32_t s : rng.s) mix(s);
    return h;
}

json Game::summary() const {
    return {{"chunks", (int64_t)digested_.size()}, {"deaths", deaths}, {"collected", collected}, {"level", maxLevel_}};
}

gk::Spec spec() {
    gk::Spec s;
    s.id = kGameId;
    s.rulesVersion = kRulesVersion;
    s.make = [](const std::string& seedHex, const json& params, gk::Limits& lim, std::string& why) -> std::unique_ptr<gk::Game> {
        Params p;
        if (!Params::fromJson(params, p, why)) return nullptr;
        if (p.minTicks > p.maxTicks) { why = "minTicks > maxTicks"; return nullptr; }
        lim.goalChunks = p.goal; lim.minTicks = p.minTicks; lim.maxTicks = p.maxTicks; lim.tickHz = kTickHz;
        return std::make_unique<Game>(seedHex, p);
    };
    // The leaderboard: the time a win took (in ticks), fastest first.
    s.score = [](const gk::Game& g, int64_t& score) {
        if (!g.won()) return false;
        score = g.tick();
        return true;
    };
    s.lowerIsBetter = true;
    s.scoreUnit = "ticks";
    return s;
}

}
