#include "delivery_scores.h"
#include "rln_claim.h"
#include "score.h"
#include "logos_lp_client.h"
#include <sodium.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

using nlohmann::json;

namespace gk {

namespace {

json parseReply(const json& r) {
    if (r.is_string()) { json v = json::parse(r.get<std::string>(), nullptr, false); if (!v.is_discarded()) return v; }
    return r;
}

// A Delivery reply: {"success", "value", "error"} or a bare value.
bool ok(const json& r, std::string& error) {
    const json v = parseReply(r);
    if (v.is_object() && v.contains("success")) {
        error = v.contains("error") && v["error"].is_string() ? v["error"].get<std::string>() : (v.value("success", false) ? "" : v.dump());
        return v.value("success", false);
    }
    error = v.is_null() ? "no answer" : "";
    return !v.is_null();
}

// Delivery hands bytes over as {"_bytes": base64}, a byte array or a string.
bool bytesOf(const json& p, std::vector<unsigned char>& out) {
    out.clear();
    if (p.is_object() && p.contains("_bytes") && p["_bytes"].is_string()) return fromBase64(p["_bytes"].get<std::string>(), out);
    if (p.is_object() && p.contains("payload")) return bytesOf(p["payload"], out);
    if (p.is_array()) {
        for (const auto& v : p) { if (!v.is_number_integer()) return false; out.push_back((unsigned char)v.get<int>()); }
        return true;
    }
    if (p.is_string()) { const std::string& t = p.get_ref<const std::string&>(); out.assign(t.begin(), t.end()); return true; }
    return false;
}

// logos.test's fleet (keys rotated 2026-11-27): entry nodes, and the Store nodes we ask for history.
const json kFleet = json::array({
                "/dns4/node-01.do-ams3.logos.test.status.im/tcp/30303/p2p/16Uiu2HAmN2cCRGr3UWnuvrguHWGPbey2KjCwiCRHE1ELYiPob9uH",
                "/dns4/node-02.do-ams3.logos.test.status.im/tcp/30303/p2p/16Uiu2HAmPafWwkUdmfNmm9agyNaKhHPkwLKRJx2WzP4YxCtZpsGT",
                "/dns4/node-01.gc-us-central1-a.logos.test.status.im/tcp/30303/p2p/16Uiu2HAmF2zynDrd5N4C3feScpojZy7B7guRcqtVhvynTrmUWqcG",
                "/dns4/node-02.gc-us-central1-a.logos.test.status.im/tcp/30303/p2p/16Uiu2HAmNaXL7SXLyAyqAPxpBDayVnD9R9S5AyMZUhoK6C2L5uEc",
                "/dns4/node-01.ac-cn-hongkong-c.logos.test.status.im/tcp/30303/p2p/16Uiu2HAmLMrXFsmuf8vB9hffn9DuKmjeY1uTsCjZwDrVyBtcBB45",
                "/dns4/node-02.ac-cn-hongkong-c.logos.test.status.im/tcp/30303/p2p/16Uiu2HAmUZVardTBhqmmTK6wHUAm3SB66mEv5SdfoKwf2X77wTk9"});

// The pubsub topic Delivery's autosharding puts a content topic on (/app/version/name/encoding):
// shard = the last 8 bytes of sha256(app + version), big-endian, mod the network's 8 shards.
std::string pubsubTopicOf(const std::string& contentTopic) {
    std::vector<std::string> parts;
    size_t i = 1;
    while (i <= contentTopic.size()) { size_t j = contentTopic.find('/', i); if (j == std::string::npos) j = contentTopic.size(); parts.push_back(contentTopic.substr(i, j - i)); i = j + 1; }
    if (parts.size() < 2) return "";
    const std::string key = parts[0] + parts[1];
    unsigned char h[crypto_hash_sha256_BYTES];
    crypto_hash_sha256(h, (const unsigned char*)key.data(), key.size());
    uint64_t v = 0;
    for (int k = 24; k < 32; k++) v = (v << 8) | h[k];
    return "/waku/2/rs/2/" + std::to_string(v % 8);
}

// One node bring-up per process at a time: a module follows several boards (the Arcade: one per
// game), and two start() calls at once leave Delivery 0.4 "Disconnected" for good (the second
// fails "cannot start while a start is in progress" and the first never finishes).
std::mutex gBringUp;
bool gStarted = false;   // this process created and started a node

// Why the node has the RLN setting it has, for people to read (rln()). Until this process makes the
// node itself, somebody else did.
std::mutex gNoteMu;
std::string gNote = "another app started Delivery";
void note(const std::string& s) { std::lock_guard<std::mutex> l(gNoteMu); gNote = s; }

// Does this Basecamp's rln_module hold an active membership for logos.test's relay? Its own records
// first, then the live registry: a record can still say "pending" when the membership is active.
bool hasMembership(const std::string& me) {
    logos::LpClient rln("rln_module", me);
    logos::CallError err;
    auto ask = [&](const char* method, const json& args) {
        json r = parseReply(rln.invoke(method, args, &err, 15000));
        if (r.is_object() && r.contains("value") && !r.contains("memberships") && !r.contains("state")) r = parseReply(r["value"]);
        return r;
    };
    auto state = [](const json& m) { return m.is_object() && m.contains("state") && m["state"].is_string() ? m["state"].get<std::string>() : std::string(); };
    const json all = ask("get_memberships", json::array({kLogosTestRegistry}));
    if (all.is_null()) { note("rln_module didn't answer" + (err.message.empty() ? std::string() : ": " + err.message)); return false; }
    std::string seen;
    if (all.is_object() && all.contains("memberships") && all["memberships"].is_array())
        for (const auto& m : all["memberships"]) {
            if (state(m) == "active") { note("active membership"); return true; }
            seen += (seen.empty() ? "" : ", ") + state(m);
        }
    const std::string live = state(ask("get_membership_state", json::array({kLogosTestRegistry, kLogosRlnIdentifier})));
    if (live == "active") { note("active membership"); return true; }
    note(seen.empty() && (live.empty() || live == "unknown") ? "no membership on this Basecamp" : "membership not active: " + (live.empty() ? seen : live));
    return false;
}

// What Delivery said later about messages it had accepted, by hash (this process's, the latest few hundred).
std::mutex gOutMu;
std::map<std::string, std::string> gOutcome;
std::deque<std::string> gOutOrder;
void outcomeIs(const std::string& hash, const std::string& o) {
    if (hash.empty()) return;
    std::lock_guard<std::mutex> l(gOutMu);
    if (!gOutcome.count(hash)) { gOutOrder.push_back(hash); if (gOutOrder.size() > 400) { gOutcome.erase(gOutOrder.front()); gOutOrder.pop_front(); } }
    std::string& cur = gOutcome[hash];
    if (cur != "sent") cur = o;      // once it's on the network, "no Store node confirmed it" changes nothing here
}

struct Delivery : ScoreTransport {
    std::unique_ptr<logos::LpClient> c;
    logos::LpSubscription sub, subOk, subSent, subErr;
    std::string me;
    std::string node;      // the node's peer id when we subscribed: another one has none of our subscriptions
    int silent = 0;        // checks in a row it didn't answer

    void forget() { c.reset(); sub = {}; subOk = {}; subSent = {}; subErr = {}; node.clear(); silent = 0; }

    std::string info(const char* what) {
        logos::CallError err;
        const json r = parseReply(c->invoke("getNodeInfo", json::array({what}), &err, 15000));
        if (!r.is_object() || !r.value("success", false) || !r.contains("value")) return "";
        return r["value"].is_string() ? r["value"].get<std::string>() : r["value"].dump();
    }

    int peers() override {
        if (!c) return -1;
        const std::string id = info("MyPeerId");
        if (id.empty()) {
            if (++silent < 2) return 0;
            forget();
            std::lock_guard<std::mutex> l(gBringUp);
            gStarted = false;   // whatever we started is gone; up() looks for a node before it makes one
            return -1;
        }
        silent = 0;
        if (node.empty()) node = id;
        else if (node != id) { forget(); return -1; }
        std::string m = info("Metrics");
        for (const char* key : {"\nlibp2p_peers ", "\\nlibp2p_peers "}) {   // the text can come escaped
            const size_t at = m.find(key);
            if (at != std::string::npos) return std::max(0, (int)std::strtod(m.c_str() + at + std::string(key).size(), nullptr));
        }
        return 0;
    }

    bool up(const std::string& topic, OnMessage on, std::string& status) override {
        // A client made before delivery_module was loaded never recovers: make a fresh one each
        // time we're not up.
        if (!c) { c = std::make_unique<logos::LpClient>("delivery_module", me); sub = {}; subOk = {}; subSent = {}; subErr = {}; }
        logos::CallError err;
        std::string e;
        if (!sub.valid()) {
            sub = c->subscribe("messageReceived", [topic, on](json a) {
                // An event callback: only hand it on (no module calls from here).
                // 0.3.x/0.4: [hash, topic, payload, ...]; other shapes: an object with contentTopic/payload.
                std::string hash, t;
                json payload;
                if (a.is_array() && a.size() == 1 && a[0].is_object()) a = a[0];
                if (a.is_array()) {
                    for (size_t i = 0; i < a.size(); i++) {
                        if (a[i].is_string() && a[i].get<std::string>() == topic) { t = topic; if (i + 1 < a.size()) payload = a[i + 1]; if (i > 0 && a[0].is_string()) hash = a[0]; break; }
                    }
                } else if (a.is_object()) {
                    t = a.value("contentTopic", a.value("topic", std::string()));
                    payload = a.contains("payload") ? a["payload"] : a;
                    hash = a.value("messageHash", a.value("hash", std::string()));
                }
                if (t != topic) return;
                std::vector<unsigned char> bytes;
                if (bytesOf(payload, bytes)) on(hash, std::move(bytes));
            });
        }
        if (!subErr.valid()) {
            auto str = [](const json& a, size_t i) { return a.is_array() && a.size() > i && a[i].is_string() ? a[i].get<std::string>() : std::string(); };
            subOk = c->subscribe("messagePropagated", [str](json a) { outcomeIs(str(a, 0), "sent"); });
            subSent = c->subscribe("messageSent", [str](json a) { outcomeIs(str(a, 0), "sent"); });
            subErr = c->subscribe("messageError", [str](json a) { outcomeIs(str(a, 0), str(a, 1).rfind("0x", 0) == 0 ? str(a, 2) : str(a, 1) + ": " + str(a, 2)); });   // 0.3: [request, hash, error]; 0.4: [hash, kind, error]
        }
        // A running node (Chat's, Loam's, ours from before): subscribing is all it takes.
        if (ok(c->invoke("subscribe", json::array({topic}), &err, 30000), e)) return true;
        // None yet: make one (once per process), or wait for the one being started.
        std::lock_guard<std::mutex> lock(gBringUp);
        if (ok(c->invoke("subscribe", json::array({topic}), &err, 30000), e)) return true;
        // None: make one on logos.test. With an active membership, the network's preset, RLN on: every
        // message carries its proof. Without one, the same network with RLN off (logos-delivery's
        // LogosTestConf; the fleet's keys rotated 2026-11-27): the network doesn't require proofs
        // yet. Mix stays off: it needs the LEZ chain just to start. All as loam_core 0.8.0 does. A node
        // keeps the config it was made with, so a new membership counts from Basecamp's next start.
        if (!gStarted && !ok(c->invoke("getNodeInfo", json::array({"Version"}), &err, 15000), e)) {
            const json off = {{"mode", "Core"}, {"preset", ""}, {"clusterId", 2}, {"numShardsInNetwork", 8}, {"maxMessageSize", "150KiB"},
                              {"discv5Discovery", true}, {"enableKadDiscovery", true}, {"reliabilityEnabled", true}, {"tcpPort", 0},
                              {"discv5UdpPort", 0}, {"logLevel", "ERROR"}, {"entryNodes", kFleet}};
            const json on_ = {{"mode", "Core"}, {"preset", "logos.test"}, {"mix", false}, {"tcpPort", 0}, {"discv5UdpPort", 0}, {"logLevel", "ERROR"},
                              {"entryNodes", kFleet}};   // the preset's own go stale: Delivery 0.3's are from before the fleet's keys changed (0 peers)
            const json cfg = (std::getenv("GK_FORCE_RLN") || hasMembership(me)) ? on_ : off;
            if (!ok(c->invoke("createNode", json::array({cfg.dump()}), &err, 30000), e)) {
                status = "error: Logos Delivery isn't available (" + (e.empty() ? err.message : e) + ")";
                c.reset(); sub = {}; subOk = {}; subSent = {}; subErr = {};
                return false;
            }
            // Start only a node we made: someone else's is started by them, and a second start()
            // while one runs wedges it.
            c->invoke("start", json::array(), &err, 30000);
            gStarted = true;
        }
        // Delivery 0.4 starts in the background: subscribe once it has.
        for (int i = 0; i < 15; i++) {
            std::this_thread::sleep_for(std::chrono::seconds(2));
            if (ok(c->invoke("subscribe", json::array({topic}), &err, 30000), e)) return true;
        }
        status = "joining";
        return false;
    }

    std::string rln() override {
        if (!c) return "";
        logos::CallError err;
        json r = parseReply(c->invoke("rlnState", json::array(), &err, 10000));
        if (r.is_object() && r.contains("value")) r = parseReply(r["value"]);
        if (!r.is_object() || !r.contains("state") || !r["state"].is_string()) return "";
        // A membership counts only in the registry this Delivery proves on (0.3 and 0.4 use different ones).
        if (r.contains("registryId") && r["registryId"].is_string() && r["registryId"] != kLogosTestRegistry)
            return r["state"].get<std::string>() + " (this Delivery checks another membership registry: update Delivery Module to 0.4)";
        std::lock_guard<std::mutex> l(gNoteMu);
        return r["state"].get<std::string>() + " (" + gNote + ")";
    }

    // From a fleet Store node (the first that answers; some refuse dials at times), at most 14 days
    // back, newest first, up to 450 messages (the board keeps 500 waiting).
    bool history(const std::string& topic, int64_t sinceMs, OnMessage on) override {
        if (!c) return false;
        const std::string pubsub = pubsubTopicOf(topic);
        if (pubsub.empty()) return true;
        const int64_t oldest = (int64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count() - (int64_t)14 * 86400 * 1000000000LL;
        const int64_t since = std::max(oldest, sinceMs * 1000000);
        std::string cursor;
        for (int page = 0, got = 0; page < 10 && got < 450; page++) {
            json q = {{"requestId", "gk-history-" + std::to_string(page)}, {"includeData", true}, {"paginationForward", false},
                      {"pubsubTopic", pubsub}, {"contentTopics", json::array({topic})}, {"timeStart", since}, {"paginationLimit", 100}};
            if (!cursor.empty()) q["paginationCursor"] = cursor;
            json resp;
            for (const auto& peer : kFleet) {
                logos::CallError err;
                const json r = parseReply(c->invoke("storeQuery", json::array({q.dump(), peer, 15000}), &err, 30000));
                if (!r.is_object() || !r.value("success", false)) continue;
                resp = r.contains("value") ? parseReply(r["value"]) : json();
                if (resp.is_object()) break;
            }
            if (!resp.is_object() || !resp.contains("messages") || !resp["messages"].is_array()) return false;
            for (const auto& m : resp["messages"]) {
                if (!m.is_object() || !m.contains("message") || !m["message"].is_object()) continue;
                const json& msg = m["message"];
                std::vector<unsigned char> bytes;
                if (msg.contains("payload") && msg["payload"].is_string() && fromBase64(msg["payload"].get<std::string>(), bytes)) {
                    on(m.value("messageHash", std::string()), std::move(bytes));
                    got++;
                }
            }
            cursor = resp.value("paginationCursor", std::string());
            if (cursor.empty()) return true;
        }
        return true;
    }

    bool send(const std::string& topic, const std::vector<unsigned char>& bytes, std::string& why) override {
        logos::CallError err;
        const json r = c->invoke("send", json::array({topic, json{{"_bytes", toBase64(bytes)}}}), &err, 30000);
        const bool good = ok(r, why);
        if (!good && why.empty()) why = err.message;
        if (good) { const json v = parseReply(r); why = v.is_object() && v.contains("value") && v["value"].is_string() ? v["value"].get<std::string>() : v.is_string() ? v.get<std::string>() : std::string(); }
        return good;
    }

    std::string outcome(const std::string& id) override {
        {
            std::lock_guard<std::mutex> l(gOutMu);
            auto it = gOutcome.find(id);
            if (it == gOutcome.end()) return "";
            if (it->second == "sent" || it->second.find(" | RLN ") != std::string::npos) return it->second;
        }
        // Delivery only says it wasn't propagated. With RLN on, a proof may be what's missing: ask for the reason.
        const std::string why = proofTrouble();
        std::lock_guard<std::mutex> l(gOutMu);
        std::string& o = gOutcome[id];
        if (o != "sent" && !why.empty() && o.find(" | RLN ") == std::string::npos) o += " | RLN " + why;
        return o;
    }

    // Can this Basecamp's membership make a proof right now? "active" doesn't say: that is read without
    // the keystore, a proof needs it unlocked, the Merkle path and some of the epoch's messages left. Makes
    // one proof that goes nowhere (it uses one message of the epoch), at most every 10 minutes.
    std::string proofTrouble() {
        if (rln().rfind("Disabled", 0) == 0) return "is off";
        static std::mutex mu;
        static std::string last;
        static std::chrono::steady_clock::time_point at;
        std::lock_guard<std::mutex> l(mu);
        if (!last.empty() && std::chrono::steady_clock::now() - at < std::chrono::minutes(10)) return last;
        logos::LpClient m("rln_module", me);
        logos::CallError err;
        std::string e;
        const std::string now = std::to_string(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
        const json r = m.invoke("generate_proof", json::array({kLogosTestRegistry, kLogosRlnIdentifier, "67616d656b69742070726f6265", now}), &err, 60000);
        if (ok(r, e)) last = "proofs work here";
        else {
            if (e.empty() || e == "no answer") e = err.message.empty() ? "no answer" : err.message;
            const json j = json::parse(e, nullptr, false);   // the module's error is JSON text: {"class","kind","message"}
            if (j.is_object() && j.contains("message") && j["message"].is_string()) e = (j.contains("kind") && j["kind"].is_string() ? j["kind"].get<std::string>() + ": " : "") + j["message"].get<std::string>();
            last = "can't make a proof: " + e.substr(0, 300);
        }
        at = std::chrono::steady_clock::now();
        return last;
    }
};

}

std::unique_ptr<ScoreTransport> deliveryTransport(const std::string& callerModule) {
    auto d = std::make_unique<Delivery>();
    d->me = callerModule;
    return d;
}

}
