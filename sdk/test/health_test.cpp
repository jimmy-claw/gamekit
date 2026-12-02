// The Delivery light: each state people can be in, and what it tells them.
#include <cstdio>
#include "delivery_health.h"
using gk::DeliveryFacts;
static int fails = 0;
static void is(const char* what, DeliveryFacts f, const char* light) {
    const auto h = gk::deliveryHealth(f);
    const bool ok = h["light"] == light && (h["light"] == "green" || !h["fix"].get<std::string>().empty());
    if (!ok) fails++;
    printf("%s %-22s %s: %s\n     %s\n", ok ? "  " : "BAD", what, h["light"].get<std::string>().c_str(), h["text"].get<std::string>().c_str(), h["fix"].get<std::string>().c_str());
}
int main() {
    DeliveryFacts good; good.phase = "ready"; good.phaseSecs = 99; good.peers = 6; good.heard = 5; good.storeSecs = 5; good.storeTried = true;
    is("all good", good, "green");
    DeliveryFacts f; is("starting", f, "orange");
    f.phaseSecs = 200; is("starting too long", f, "red");
    f = good; f.phase = "error: createNode: module not loaded"; is("not loaded", f, "red");
    f.startError = "node failed to start: cannot listen on 0.0.0.0:60000: (98) Address already in use"; is("port taken", f, "red");
    f.phase = "adopting"; is("port taken, again", f, "red");
    f = good; f.startError = "old"; is("started after all", f, "green");
    f = good; f.phase = "reconnecting"; f.stuck = true; is("stop hangs", f, "red");
    f = good; f.storeSecs = 300; f.storeSilentSecs = 180; f.heard = 0; is("deaf", f, "red");
    f.heard = 3; is("Store silent, live works", f, "orange");
    f = good; f.phase = "reconnecting"; f.phaseSecs = 10; is("reconnecting", f, "orange");
    f = good; f.silentSecs = 20; is("slow to answer", f, "orange");
    f.silentSecs = 45; is("stopped answering", f, "red");
    f = good; f.peers = -1; is("just started", f, "orange");
    f = good; f.peers = 0; f.peerlessSecs = 5; is("peers gone", f, "orange");
    f.peerlessSecs = 60; is("peers gone long", f, "red");
    f = good; f.late = 1; is("one of many late", f, "green");
    f.late = 4; is("half of them late", f, "orange");
    f = good; f.heard = 0; is("nobody wrote", f, "green");
    f = good; f.storeSecs = -1; f.storeTried = false; is("not checked yet", f, "orange");
    f = good; f.storeSecs = 500; is("Store silent", f, "orange");
    f = good; f.sendError = "NotPropagated"; is("last send failed", f, "orange");
    f.storeSecs = -1; is("send and Store fail", f, "red");
    f = good; f.sendError = "NotPropagated"; f.rlnTrouble = "can't make a proof: locked"; is("RLN can't prove", f, "red");
    f = good; f.subscribeError = "no answer"; is("can't subscribe", f, "red");
    printf("%d failures\n", fails);
    return fails != 0;
}
