#pragma once
// gamekit's test kit: what every game's tests check, given the rules and a bot.
//  - the bot plays games; each record replays to the live game's state (JSON and binary too);
//  - a won game passes the full check; tampering (an input, a nonce, a missing proof, another
//    seed) is refused;
//  - a win's claim fits the allocator's request and passes the gifter's check (native verifier,
//    a fake beacon); a re-aimed claim, a too-early one, a higher price and a game that isn't on
//    the allowlist are refused.
// Build with the game's rules and sdk/gk (record, check, pow, claim, beacon) + libsodium.
#include <functional>
#include <string>
#include <nlohmann/json.hpp>
#include "game.h"
#include "pow.h"
#include "record.h"

namespace gk::test {

struct Options {
    nlohmann::json params = nlohmann::json::object();   // the rules the checks run under
    nlohmann::json scoreParams;     // the rules scores are played under, if not params (Bubble: endless)
    Pow pow{3, 64};                 // cheap proofs for tests
    int digestTicks = 45;           // how long the workers take per chunk (1.5 s at 30 Hz)
    int botEvery = 1;               // the bot decides every N ticks (-1 = keep the input in between)
    std::function<int(const Game&)> bot;
    int games = 6;
    bool show = false;              // a line per game
    int minWins = 1;                // fewer and the rules are too hard for the bot
    std::string vectorsOut;         // write recorded games for the WASM comparison here ("" = don't)
};

struct Played {
    std::string seed;
    Record rec;
    uint32_t hash = 0;
    bool won = false;
    int64_t ticks = 0;
    nlohmann::json summary;
};

// One game: the bot plays it to the end, proofs arriving digestTicks apart.
Played play(const Spec& spec, const std::string& seedHex, const Options& o);
std::string randomSeed();

// Plays o.games games and runs every check; prints a summary. Returns the number of failures.
int run(const Spec& spec, const Options& o);

// Plays n games under these params and prints the bot's results (no checks): for the defaults
// a person plays, which a bot may not win.
void report(const Spec& spec, const Options& o, int n, const char* label);

}
