#pragma once
// Skyway's bot: plays the game for the tests (sdk/test/testkit) and drives the view harness
// (sdk/harness). Decides from the game's state; returns the game's input.
#include "game.h"

namespace skyway {
int bot(const gk::Game& g);
constexpr int kBotEvery = 2;   // decides every N ticks
}
