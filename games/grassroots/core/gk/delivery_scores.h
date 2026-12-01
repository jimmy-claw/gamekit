#pragma once
// The leaderboard's transport in a Basecamp module: this Basecamp's Logos Delivery node
// (delivery_module, called by name: not declared in metadata.json, so the game doesn't pull in
// the Delivery stack; it works whenever Delivery runs, for Chat, Loam or another app). Brings the
// node up the way Chat does (createNode; if there is one already, join it), subscribes to the
// score topic, sends with send(). Without Delivery the leaderboard says so and stays offline.
// Needs the Logos SDK (logos_lp_client.h): list this file only in the module's build.
#include <memory>
#include <string>
#include "board.h"

namespace gk {
std::unique_ptr<ScoreTransport> deliveryTransport(const std::string& callerModule);
}
