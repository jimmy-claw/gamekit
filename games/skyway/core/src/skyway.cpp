#include "skyway.h"
#include <algorithm>

using nlohmann::json;

namespace skyway {

namespace {
constexpr int64_t kTop = 1152;          // top speed, undamaged
constexpr int64_t kGravity = 32;
constexpr int64_t kSteer = 400;         // sideways per tick at top speed
constexpr int64_t kBend = 11944;        // curve pull: curve * v * v / kBend
constexpr int64_t kBraking = 40;
constexpr int64_t kSoftLanding = 400;   // impacts below this don't hurt
constexpr int64_t kHardLanding = 820;   // impacts above this crash
constexpr int64_t kFallCrash = 24000;   // this far under the road: crashed
constexpr int64_t kBaseH = 96000, kMinH = 48000, kMaxH = 200000;
}

json Params::toJson() const {
    return {{"goal", goal}, {"minTicks", minTicks}, {"maxTicks", maxTicks}, {"length", length}};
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
    return num("goal", o.goal, 1, 255) && num("minTicks", o.minTicks, 0, 1000000) && num("maxTicks", o.maxTicks, 1, 1000000)
        && num("length", o.length, 120, 1200);
}

Game::Game(const std::string& seedHex, const Params& params) : p(params) {
    rng.seed(seedHex);
    build();
}

// ── the track
void Game::build() {
    struct S { int curve; int64_t dh; int flags; };
    std::vector<S> t;
    int64_t h = kBaseH;
    auto add = [&](int n, int curve, int64_t dh, int flags) {
        for (int i = 0; i < n; i++) { t.push_back({curve, dh, flags}); h += dh; }
    };
    auto bend = [&](int n, int c, int flags) {   // eases in and out over 4 segments
        for (int i = 0; i < n; i++) {
            const int ease = (int)std::min<int64_t>({(int64_t)i + 1, 4, (int64_t)(n - i)});
            t.push_back({c * ease / 4, 0, flags});
        }
    };
    auto hill = [&](int n, int64_t amp, int flags) {   // a parabola up and down
        int64_t prev = 0;
        for (int i = 1; i <= n; i++) {
            const int64_t y = amp * 4 * i * (n - i) / (n * n);
            t.push_back({0, y - prev, flags});
            h += y - prev;
            prev = y;
        }
    };
    const int64_t L = p.length;
    add(12, 0, 0, kRail);   // the start straight
    while ((int64_t)t.size() < L - 40) {
        const bool high = h > kMaxH - 30000, low = h < kMinH + 20000;
        const int64_t r = rng.below(100);
        const int sgn = rng.below(2) ? 1 : -1;
        if (low && r < 50) { add(10 + (int)rng.below(6), 0, 1024, kRail); continue; }               // climb
        if (high && r < 50) { add(8, 0, -1434, kRail); add(4, 0, 0, kRail); continue; }             // drop
        // (One draw per statement: the order of a call's arguments is up to the compiler, and the
        // native and wasm builds must make the same track.)
        if (r < 22) {                                                                                // a hard bend (some without rails)
            const int len = 14 + (int)rng.below(16);
            const int c = sgn * (3 + (int)rng.below(5));
            const int fl = rng.below(4) ? kRail : 0;
            bend(len, c, fl);
        }
        else if (r < 30) { bend(8, sgn * 4, kRail); bend(8, -sgn * 4, kRail); }                     // chicane
        else if (r < 37) {                                                                           // an open bend: no rails
            const int len = 16 + (int)rng.below(9);
            const int c = sgn * (3 + (int)rng.below(2));
            bend(len, c, 0);
        }
        else if (r < 46) {                                                                           // a hill
            const int len = 16 + (int)rng.below(14);
            const int64_t amp = 6000 + rng.below(8000);
            hill(len, amp, kRail);
        }
        else if (r < 54) { add(6, 0, 1229, kRail); add(8, 0, -1229, kRail); add(3, 0, 0, kRail); }  // a crest jump
        else if (r < 66) {                                                                           // a ramp over a gap
            const int gap = 2 + (int)rng.below(3);
            const int64_t drop = 2048 * rng.below(3);
            add(6, 0, 0, kRail);
            add(3, 0, 1843, kRail | kKicker);
            for (int i = 0; i < gap; i++) add(1, 0, -drop / gap - (i < drop % gap ? 1 : 0), kGap);
            add(5, 0, -820, kRail);
            add(4, 0, 0, kRail);
        }
        else if (r < 73) { for (int k = 3 + (int)rng.below(3); k > 0; k--) hill(5, 2000, kRail); add(3, 0, 0, kRail); }  // rollers
        else if (r < 80) {                                                                           // a narrow bridge
            const int len = 12 + (int)rng.below(9);
            const int c = (int)rng.below(3) - 1;
            bend(len, c, kNarrow);
        }
        else if (r < 86) { add(8, 0, -1434, kRail); add(4, 0, 0, kRail); }                          // a drop
        else if (r < 91) add(10, 0, 1024, kRail);                                                    // a climb
        else add(8 + (int)rng.below(12), 0, 0, kRail);                                                // a straight
    }
    // Back to the start's height (at most a quarter slope), then straight to the line.
    const int64_t back = kBaseH - h;
    const int n = (int)std::max<int64_t>(10, (std::llabs(back) + 1023) / 1024);
    for (int i = 0; i < n; i++) add(1, 0, back / n + (i < std::llabs(back % n) ? (back < 0 ? -1 : 1) : 0), kRail);
    while ((int64_t)t.size() < L) add(1, 0, 0, kRail);

    track_.resize(t.size());
    int64_t y = kBaseH;
    for (size_t i = 0; i < t.size(); i++) { track_[i] = {t[i].curve, y, t[i].flags}; y += t[i].dh; }

    // Relay gates: gate 0 is the start line; the others near each eighth of the lap, where the
    // next 18 segments have no gap (a crash puts you back at a gate, and you need a run-up).
    const int64_t n2 = (int64_t)track_.size();
    gates_.assign(kGates, 4);
    auto clear = [&](int64_t s) {
        for (int64_t k = -1; k < 18; k++) if (track_[(size_t)((s + k + n2) % n2)].flags & (kGap | kKicker)) return false;
        return true;
    };
    for (int k = 1; k < kGates; k++) {
        int64_t s = std::max(gates_[(size_t)k - 1] + 8, n2 * k / kGates);
        while (s < n2 - 10 && !clear(s)) s++;
        gates_[(size_t)k] = std::min(s, n2 - 10);
    }
    for (int64_t g : gates_) track_[(size_t)g].flags |= kGateF;
    placeItems();

    car = Car{};
    car.z = gates_[0] * kSeg;
    car.y = ground(car.z);
    lastGateZ = car.z;
    nextGate = 1;
    nextGateZ = gates_[1] * kSeg;
}

// Boosters and obstacles: one every 18 to 27 segments (about 14 a lap), three in five of them
// obstacles; repair is the rarest booster;
// never on a gap, a ramp, near a gate or at the start.
void Game::placeItems() {
    const int64_t n = (int64_t)track_.size();
    itemAt_.assign((size_t)n, -1);
    int64_t s = 16;
    while (true) {
        const int64_t step = 18 + rng.below(10);
        s += step;
        if (s >= n - 8) break;
        bool ok = !(track_[(size_t)s].flags & (kGap | kKicker));
        for (int64_t g : gates_) if (std::llabs(g - s) <= 3) ok = false;
        const int64_t good = rng.below(100);
        const int64_t pick = good < 40 ? rng.below(100) : 3 + rng.below(4);
        const int64_t which = good >= 40 ? pick : pick < 45 ? kNitro : pick < 80 ? kShield : kRepair;
        const int64_t lane = rng.below(5) - 2;
        const int64_t variant = rng.below(4);
        if (!ok) continue;
        Item it;
        it.seg = s;
        it.kind = (int)which;
        it.variant = (int)variant;
        it.x = lane * (track_[(size_t)s].half() - kItemHalf) / 3;
        itemAt_[(size_t)s] = (int)items_.size();
        items_.push_back(it);
    }
}

// The items whose middle the car passed this tick, if it's close enough across and not flying over.
void Game::takeItems(int64_t zOld) {
    const int64_t n = (int64_t)track_.size(), T = n * kSeg;
    for (int64_t k = zOld / kSeg; k <= car.z / kSeg; k++) {
        const int64_t mid = k * kSeg + kSeg / 2;
        if (!(zOld < mid && mid <= car.z)) continue;
        const int at = itemAt_[(size_t)(k % n)];
        if (at < 0) continue;
        Item& it = items_[(size_t)at];
        if (it.takenLap == mid / T) continue;
        if (std::llabs(car.x - it.x) >= kCarHalf + kItemHalf) continue;
        if (car.y - ground(mid) > 2500) continue;   // jumped over it
        it.takenLap = mid / T;
        take(it);
    }
}

void Game::take(Item& it) {
    lastItem = (int)(&it - items_.data());
    itemTick = tick_;
    picked[it.kind]++;
    const bool shielded = shield > 0;
    switch (it.kind) {
        case kNitro: nitro = 120; break;
        case kShield: shield = 150; break;
        case kRepair: damage = std::max<int64_t>(0, damage - 100); break;
        case kOil: if (!shielded) { spin = 24; car.v = car.v * 4 / 5; } break;
        case kBlock: if (!shielded) { car.v = car.v / 2; damage += 70; } break;
        case kTracker: if (!shielded) slow = 100; break;
        case kPhish: if (!shielded) reverse = 60; break;
    }
}

const Segment& Game::seg(int64_t z) const {
    const int64_t n = (int64_t)track_.size();
    return track_[(size_t)(((z / kSeg) % n + n) % n)];
}

int64_t Game::ground(int64_t z) const {
    const int64_t n = (int64_t)track_.size();
    const int64_t i = ((z / kSeg) % n + n) % n, f = ((z % kSeg) + kSeg) % kSeg;
    const int64_t h0 = track_[(size_t)i].h, h1 = track_[(size_t)((i + 1) % n)].h;
    return h0 + (h1 - h0) * f / kSeg;
}

int64_t Game::vmax() const {
    int64_t v = kTop - damage / 8;
    if (nitro > 0) v += kTop / 5;
    if (slow > 0) v -= kTop / 4;
    return v;
}

void Game::crash(const char* why) {
    crashes++;
    damage += kCrashDamage;
    lost += (int64_t)queue_.size();
    queue_.clear();
    car.crane = kCraneTicks;
    car.v = 0; car.vx = 0;
    nitro = shield = slow = reverse = spin = 0;
    lastCrash = why;
    if (damage >= kWreck) { damage = kWreck; over_ = true; why_ = "wrecked"; }
}

void Game::passGates() {
    while (car.z >= nextGateZ) {
        if ((int64_t)(proven_.size() + queue_.size()) < p.goal) { queue_.push_back({tick_, stateHash32()}); stamps++; }
        lastGateZ = nextGateZ;
        if (nextGate == 0) {
            const int64_t lapTicks = tick_ - lapStartTick;
            if (bestLapTicks == 0 || lapTicks < bestLapTicks) bestLapTicks = lapTicks;
            lapStartTick = tick_;
        }
        const int from = nextGate;
        nextGate = (nextGate + 1) % kGates;
        int64_t d = gates_[(size_t)nextGate] - gates_[(size_t)from];
        if (d <= 0) d += (int64_t)track_.size();
        nextGateZ += d * kSeg;
    }
}

std::string Game::step(int input, const std::vector<int64_t>& digests) {
    if (over_) return "the game is over";
    if (input < -1 || input > kInputMax) return "bad input";

    // 1. Proofs: in queue order.
    for (int64_t c : digests) {
        if (queue_.empty() || c != (int64_t)proven_.size()) return "proof of stamp " + std::to_string(c) + " out of order";
        proven_.push_back(queue_.front());
        queue_.erase(queue_.begin());
    }

    // 2. Input (-1 repeats the last one).
    if (input < 0) input = lastInput;
    lastInput = input;
    scrape = 0;

    if (car.crane > 0) {
        // Crashed: the crane puts you back at the last gate.
        if (--car.crane == 0) {
            car.z = lastGateZ; car.x = 0; car.v = 0; car.vx = 0; car.vy = 0; car.air = false;
            car.y = ground(car.z);
        }
    } else {
        const Segment& s0 = seg(car.z);
        const int64_t vm = vmax();
        // 3. Speed.
        if (!car.air) {
            if ((input & kBrake)) car.v -= kBraking;
            else if ((input & kGas) && car.v < vm) car.v += (vm - car.v) / (nitro > 0 ? 24 : 64) + (nitro > 0 ? 6 : 2);
            else car.v -= car.v / 256 + 1;
            if (car.v > vm) car.v -= (car.v - vm) / 16 + 1;
            const int64_t n = (int64_t)track_.size();
            const int64_t i = ((car.z / kSeg) % n + n) % n;
            car.v -= (track_[(size_t)((i + 1) % n)].h - s0.h) * kGravity / kSeg;   // uphill slows, downhill speeds up
            car.v = std::clamp<int64_t>(car.v, 0, vm * 5 / 4);
        }
        // 4. Across: steering (on the road only) and the bend's pull (the road turns under you).
        int steer = ((input & kRight) ? 1 : 0) - ((input & kLeft) ? 1 : 0);
        if (reverse > 0) steer = -steer;   // phished: the controls aren't yours
        if (spin > 0) {                    // on oil: sliding, no grip
            car.vx = ((spin / 6) % 2 ? 1 : -1) * 260;
            car.v -= car.v / 40;
        } else if (!car.air) car.vx = steer * kSteer * car.v / kTop;
        car.x += car.vx - (int64_t)s0.curve * car.v * car.v / kBend;

        // 5. Along.
        const int64_t zOld = car.z;
        car.z += car.v;

        // 6. Up and down.
        const Segment& s = seg(car.z);
        const int64_t half = s.half();
        const bool rails = (s.flags & kRail) && !(s.flags & kGap);
        if (rails && !car.air && std::llabs(car.x) > half - kCarHalf) {
            car.x = car.x > 0 ? half - kCarHalf : -(half - kCarHalf);
            if (car.v > 300 && shield <= 0) damage += car.v / 160;
            car.v -= car.v / 16;
            scrape = 1;
        }
        const bool road = !(s.flags & kGap) && (std::llabs(car.x) <= half || (rails && std::llabs(car.x) <= half + 4 * kCarHalf));
        const int64_t g = ground(car.z);
        if (!car.air) {
            const int64_t roadVy = g - car.y;
            if (!road || roadVy < car.vy - kGravity) {   // off the edge, into a gap, or thrown by a crest
                car.air = true;
                car.vy -= kGravity;
                car.y += car.vy;
            } else { car.y = g; car.vy = roadVy; }
        } else {
            car.vy -= kGravity;
            const int64_t yNew = car.y + car.vy;
            if (road && yNew <= g) {
                if (car.y >= ground(zOld) - 1024) {
                    const int64_t n = (int64_t)track_.size();
                    const int64_t i = ((car.z / kSeg) % n + n) % n;
                    const int64_t roadVy = (track_[(size_t)((i + 1) % n)].h - s.h) * car.v / kSeg;
                    const int64_t impact = std::max<int64_t>(0, roadVy - car.vy);
                    lastImpact = impact;
                    landTick = tick_;
                    car.air = false;
                    car.y = g;
                    car.vy = roadVy;
                    if (std::llabs(car.x) > half) car.x = car.x > 0 ? half - kCarHalf : -(half - kCarHalf);
                    if (shield > 0) {}   // encrypted: the landing doesn't hurt
                    else if (impact > kHardLanding) crash("landed too hard");
                    else if (impact > kSoftLanding) damage += (impact - kSoftLanding) / 8;
                } else crash((s.flags & kGap) || (seg(zOld).flags & kGap) ? "short of the landing" : "fell off the skyway");
            } else {
                car.y = yNew;
                if (car.y < g - kFallCrash) crash((seg(car.z).flags & kGap) ? "fell into the gap" : "fell off the skyway");
            }
        }
        if (car.crane == 0) takeItems(zOld);
        for (int64_t* t : {&nitro, &shield, &slow, &reverse, &spin}) if (*t > 0) (*t)--;
        if (damage >= kWreck && !over_) { damage = kWreck; over_ = true; why_ = "wrecked"; }
        if (car.crane == 0) passGates();
    }

    tick_++;
    if (!over_) {
        if ((int64_t)proven_.size() >= p.goal && tick_ >= p.minTicks) { over_ = won_ = true; why_ = "won"; }
        else if (tick_ >= p.maxTicks) { over_ = true; why_ = "time is up"; }
    }
    return "";
}

uint32_t Game::stateHash32() const {
    uint32_t h = 2166136261u;
    auto mix = [&](int64_t v) { for (int i = 0; i < 8; i++) { h ^= (uint32_t)(v >> (8 * i)) & 0xff; h *= 16777619u; } };
    mix(tick_); mix(car.z); mix(car.x); mix(car.y); mix(car.v); mix(car.vy); mix(car.vx); mix(car.air); mix(car.crane);
    mix(damage); mix(crashes); mix(nextGate); mix(lastGateZ); mix((int64_t)queue_.size()); mix((int64_t)proven_.size());
    mix(nitro); mix(shield); mix(slow); mix(reverse); mix(spin);
    for (const auto& it : items_) { mix(it.seg); mix(it.x); mix(it.kind); mix(it.takenLap); }
    for (uint32_t s : rng.s) mix(s);
    return h;
}

json Game::summary() const {
    return {{"stamps", (int64_t)proven_.size()}, {"crashes", crashes}, {"damage", damage}, {"laps", lap()},
            {"bestLapTicks", bestLapTicks}, {"lost", lost},
            {"picked", std::vector<int64_t>(picked, picked + kItemKinds)}};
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
