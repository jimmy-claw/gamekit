#pragma once
// Is Logos Delivery working? One answer for people, from what the node's keeper measured (delivery_node.h).
//   green   everything works, checked: peers, a Store node answered lately, messages arrive live
//   orange  it may work: starting, reconnecting, slow or unconfirmed
//   red     messages don't get through
// Every orange and red says what happens now, or what to do (fix).
#include <string>
#include <nlohmann/json.hpp>

namespace gk {

struct DeliveryFacts {
    std::string phase = "starting";   // the transport's: starting | adopting | ready | reconnecting | error: ...
    int phaseSecs = 0;                // for how long
    int silentSecs = 0;               // since Delivery last answered anything
    int peers = -1;                   // -1 = not known yet
    int peerlessSecs = 0;             // at 0 peers for how long
    int heard = 0, late = 0;          // other people's messages in the last 10 minutes: came live; came only from the Store
    int storeSecs = -1;               // since a Store node last answered; -1 = never
    bool storeTried = false;
    std::string sendError;            // the last send's failure, "" when the last one got out
    std::string subscribeError;       // a topic we couldn't subscribe to
    std::string rlnTrouble;           // why this node's RLN can't send ("" = fine or off)
};

inline nlohmann::json deliveryHealth(const DeliveryFacts& f) {
    auto say = [](const char* light, const std::string& text, const std::string& fix) { return nlohmann::json{{"light", light}, {"text", text}, {"fix", fix}}; };
    const std::string n = std::to_string(f.peers) + (f.peers == 1 ? " peer" : " peers");
    if (f.phase.rfind("error", 0) == 0)
        return say("red", "Delivery isn't running (" + f.phase.substr(f.phase.size() > 7 ? 7 : 0) + ")",
                   "Trying again every 15 seconds. If it stays: check in the Package Manager that Delivery Module is 0.4 or newer, then restart Basecamp.");
    if (f.silentSecs >= 30) return say("red", "Delivery stopped answering " + std::to_string(f.silentSecs) + " s ago", "Restart Basecamp. Messages you send now wait until then.");
    if (f.silentSecs >= 15) return say("orange", "Delivery hasn't answered for " + std::to_string(f.silentSecs) + " s", "Checking on it. If it stays: restart Basecamp.");
    if (f.phase == "reconnecting") return say("orange", "reconnecting", f.phaseSecs > 60 ? "This is taking long: restart Basecamp." : "Nothing to do: it takes up to a minute.");
    if (f.phase != "ready") return say(f.phaseSecs > 120 ? "red" : "orange", f.phase == "adopting" ? "joining the Delivery another app started" : "starting Delivery",
                                       f.phaseSecs > 120 ? "It should have started by now: restart Basecamp." : "Nothing to do: it takes up to a minute.");
    if (f.peers < 0) return say("orange", "started, looking for peers", "Nothing to do: it takes a few seconds.");
    if (f.peers == 0)
        return say(f.peerlessSecs > 20 ? "red" : "orange", "no peers: nothing gets in or out",
                   "It dials the network again by itself. If it stays: check the internet connection, press Reconnect, then restart Basecamp.");
    if (!f.rlnTrouble.empty() && !f.sendError.empty()) return say("red", "can't send: " + f.rlnTrouble, "A new membership needs Basecamp restarted. Without one: win a game and claim it. Otherwise press copy details and tell us.");
    if (!f.subscribeError.empty()) return say("red", "can't receive (" + f.subscribeError + ")", "Trying again every few seconds. If it stays: press Reconnect.");
    const bool store = f.storeSecs >= 0 && f.storeSecs <= 200;
    if (!f.sendError.empty()) return say(store ? "orange" : "red", "the last message wasn't delivered (" + f.sendError + ")", "Retry it. If that fails too: press Reconnect, then restart Basecamp.");
    if (!store) return say("orange", n + (f.storeTried ? ", but the network didn't answer our last question" : ", checking the network"), f.storeTried ? "Asking again by itself. If it stays for minutes: press Reconnect." : "Nothing to do: it takes a few seconds.");
    if (f.late > 0 && f.late * 4 > f.heard)
        return say("orange", "works, but slowly: " + std::to_string(f.late) + " of the last " + std::to_string(f.late + f.heard) + " messages didn't arrive live", "Nothing to do: what is missed live is fetched within 15 seconds while you're here. If it stays: press Reconnect.");
    return say("green", "everything works: " + n, "");
}

}
