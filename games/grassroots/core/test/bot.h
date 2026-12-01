#pragma once
// Grassroots's bot: plays the game for the tests (sdk/test/testkit) and drives the view harness
// (sdk/harness). Decides from the game's state; returns the game's input.
#include "game.h"

namespace grassroots {
int bot(const gk::Game& g);
constexpr int kBotEvery = 3;   // decides every N ticks
}
