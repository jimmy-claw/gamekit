#pragma once
// A greedy bot: chase the best nearby food, run from anything bigger, keep off the walls (from
// Bubble's own tests). Decides every kBotEvery ticks, like a person steering does.
#include "game.h"
namespace bubble {
constexpr int kBotEvery = 6;
int bot(const gk::Game& g);
}
