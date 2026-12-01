#include "delivery_scores.h"
#include "score.h"
#include "logos_lp_client.h"
#include <mutex>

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

struct Delivery : ScoreTransport {
    std::unique_ptr<logos::LpClient> c;
    logos::LpSubscription sub;
    std::string me;

    bool up(const std::string& topic, OnMessage on, std::string& status) override {
        if (!c) c = std::make_unique<logos::LpClient>("delivery_module", me);
        logos::CallError err;
        std::string e;
        const json cfg = {{"mode", "Core"}, {"preset", "logos.test"}, {"messagingOverrides", {{"logLevel", "ERROR"}}}};
        if (!ok(c->invoke("createNode", json::array({cfg.dump()}), &err, 30000), e)) {
            std::string e2;
            if (!ok(c->invoke("getNodeInfo", json::array({"Version"}), &err, 15000), e2)) {
                status = "error: Logos Delivery isn't available (" + (e.empty() ? err.message : e) + ")";
                return false;
            }
        }
        c->invoke("start", json::array(), &err, 30000);
        if (!sub.valid()) {
            sub = c->subscribe("messageReceived", [topic, on](json a) {
                // An event callback: only hand it on (no module calls from here).
                // 0.3.x: [hash, topic, payload, ...]; other shapes: an object with contentTopic/payload.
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
        if (!ok(c->invoke("subscribe", json::array({topic}), &err, 30000), e)) {
            status = "joining";   // the node is still starting: try again shortly
            return false;
        }
        return true;
    }

    bool send(const std::string& topic, const std::vector<unsigned char>& bytes, std::string& why) override {
        logos::CallError err;
        const bool good = ok(c->invoke("send", json::array({topic, json{{"_bytes", toBase64(bytes)}}}), &err, 30000), why);
        if (!good && why.empty()) why = err.message;
        return good;
    }
};

}

std::unique_ptr<ScoreTransport> deliveryTransport(const std::string& callerModule) {
    auto d = std::make_unique<Delivery>();
    d->me = callerModule;
    return d;
}

}
