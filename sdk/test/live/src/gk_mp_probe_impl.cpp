#include "gk_mp_probe_impl.h"
#include "mp.h"
#include "mp_delivery.h"
#include "mp_games.h"
#include "delivery_node.h"
#include <sodium.h>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

using nlohmann::json;
namespace mp = gk::mp;

namespace {
int64_t nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
std::string hex(const unsigned char* p, size_t n) { static const char* x = "0123456789abcdef"; std::string s; for (size_t i = 0; i < n; i++) { s += x[p[i] >> 4]; s += x[p[i] & 15]; } return s; }
bool unhex(const std::string& h, unsigned char* out, size_t n) {
    if (h.size() != 2 * n) return false;
    for (size_t i = 0; i < n; i++) out[i] = (unsigned char)std::stoi(h.substr(2 * i, 2), nullptr, 16);
    return true;
}
mp::Spec specOf(const std::string& game) { return game == "highbid" ? mpt::highbidSpec() : mpt::nimSpec(); }
}

struct GkMpProbePrivate {
    std::string dir, game, room;
    mp::Key key;
    std::unique_ptr<mp::LivePlayer> live;
    std::mutex m;                     // the fields below and the bot's secrets
    json bot = json::object();        // highbid: hand, salts, bids left (kept on disk: a restart must still reveal)
    std::map<std::string, json> moves;   // message id -> {round, seat, kind, slot, when, seenAt, ms}
    std::atomic<bool> autoplay{false}, stop{false};
    std::thread watcher;
    std::mt19937 rng{std::random_device{}()};

    void saveBot() { std::ofstream(dir + "/bot-" + room + ".json") << bot.dump(); }
    void loadBot() {
        std::ifstream in(dir + "/bot-" + room + ".json");
        json b = json::parse(in, nullptr, false);
        bot = b.is_object() ? b : json::object();
    }
    // The bot's move for d, or null.
    json move(mp::Player& p, const mp::Due& d) {
        if (game == "nim") {
            const int left = static_cast<const mpt::Nim*>(p.room().game())->left();
            return {{"n", 1 + (int)(rng() % (uint32_t)std::min(3, left))}};
        }
        const std::string r = std::to_string(p.room().round());
        if (d.slot == "hand") {
            // A legal hand: `rounds` numbers in 1..max, summing to at most budget (mp_games.h's defaults).
            const json& prm = p.room().open()["body"]["params"];
            const int rounds = prm.value("rounds", 3), max = prm.value("max", 9), budget = prm.value("budget", 15);
            const int top = std::max(1, std::min(max, budget / rounds));
            json hand = json::array();
            for (int k = 0; k < rounds; k++) hand.push_back(1 + (int)(rng() % (uint32_t)top));
            bot["hand"] = hand;
            bot["left"] = hand;
            bot["handSalt"] = mp::newSalt();
            saveBot();
            return {{"c", mp::commit(mpt::Highbid::handData(hand), bot["handSalt"], room, 0, d.seat)}};
        }
        if (d.slot == "seal") {
            if (!bot.contains("seal" + r)) {
                json& left = bot["left"];
                if (!left.is_array() || left.empty()) return nullptr;
                const size_t k = rng() % left.size();
                bot["seal" + r] = {{"bid", left[k]}, {"salt", mp::newSalt()}};
                left.erase(k);
                saveBot();
            }
            const json& s = bot["seal" + r];
            return {{"c", mp::commit(std::to_string(s["bid"].get<int>()), s["salt"], room, p.room().round(), d.seat)}};
        }
        if (d.slot == "bid") {
            const json& s = bot["seal" + std::to_string(p.room().round() - 1)];
            return {{"bid", s["bid"]}, {"salt", s["salt"]}};
        }
        return {{"hand", bot["hand"]}, {"salt", bot["handSalt"]}};
    }
    void watch() {
        while (!stop) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            if (!live) continue;
            std::lock_guard<std::mutex> l(m);
            live->with([&](mp::Player& p) {
                const int64_t now = nowMs();
                for (auto& [id, msg] : p.room().messages()) {
                    if (moves.count(id) || (msg["kind"] != "act" && msg["kind"] != "skip" && msg["kind"] != "leave")) continue;
                    moves[id] = {{"round", msg["round"]}, {"seat", msg["seat"]}, {"kind", msg["kind"]}, {"slot", msg["slot"]}, {"when", msg["when"]},
                                 {"seenAt", now}, {"ms", now - msg["when"].get<int64_t>()}, {"mine", msg["pub"] == key.pub()}};
                }
                if (!autoplay || p.room().phase() != "playing") return 0;
                for (auto& d : p.room().due()) {
                    if (d.seat != p.seat()) continue;
                    json body = move(p, d);
                    std::string why;
                    if (!body.is_null() && !p.act(d.slot, body, why)) std::fprintf(stderr, "gk_mp_probe: act %s refused: %s\n", d.slot.c_str(), why.c_str());
                }
                return 0;
            });
        }
    }
    void start(const std::string& g, const std::string& r) {
        live.reset();
        game = g;
        room = r;
        live = std::make_unique<mp::LivePlayer>(specOf(game), key, mp::deliveryNet("gk_mp_probe"), dir);
    }
};

GkMpProbeImpl::GkMpProbeImpl() : d(new GkMpProbePrivate) {
    if (sodium_init() < 0) abort();
    const char* home = std::getenv("HOME");
    d->dir = std::string(home ? home : "/tmp") + "/gk_mp_probe";
    std::filesystem::create_directories(d->dir);
    std::ifstream in(d->dir + "/key");
    std::string pk, sk;
    if (in >> pk >> sk && unhex(pk, d->key.pk.data(), 32) && unhex(sk, d->key.sk.data(), 64)) {}
    else {
        d->key = mp::Key::make();
        std::ofstream(d->dir + "/key") << hex(d->key.pk.data(), 32) << "\n" << hex(d->key.sk.data(), 64) << "\n";
        std::filesystem::permissions(d->dir + "/key", std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
    }
    d->watcher = std::thread([this] { d->watch(); });
}

GkMpProbeImpl::~GkMpProbeImpl() {
    d->stop = true;
    d->watcher.join();
    d->live.reset();
    delete d;
}

std::string GkMpProbeImpl::info() { return json{{"pub", d->key.pub()}, {"dir", d->dir}, {"game", d->game}, {"room", d->room}}.dump(); }

std::string GkMpProbeImpl::create(const std::string& game, const std::string& paramsJson, const std::string& deadlineMs) {
    std::lock_guard<std::mutex> l(d->m);
    mp::OpenRules rules;
    rules.rules = specOf(game).rulesVersion;
    json p = json::parse(paramsJson, nullptr, false);
    rules.params = p.is_object() ? p : json::object();
    rules.deadlines = {{"*", std::stoll(deadlineMs.empty() ? "120000" : deadlineMs)}};
    rules.name = "probe";
    d->start(game, "");
    d->room = d->live->with([&](mp::Player& pl) { return pl.create(rules); });
    d->moves.clear();
    d->bot = json::object();
    return json{{"room", d->room}}.dump();
}

std::string GkMpProbeImpl::join(const std::string& game, const std::string& room) {
    std::lock_guard<std::mutex> l(d->m);
    d->start(game, room);
    d->loadBot();
    d->moves.clear();
    d->live->with([&](mp::Player& pl) {
        pl.join(room);
        for (auto& [id, msg] : pl.room().messages())   // from the log: no latency to measure
            d->moves[id] = {{"round", msg["round"]}, {"seat", msg["seat"]}, {"kind", msg["kind"]}, {"slot", msg["slot"]}, {"when", msg["when"]},
                            {"mine", msg["pub"] == d->key.pub()}, {"log", true}};
        return 0;
    });
    return json{{"ok", true}}.dump();
}

std::string GkMpProbeImpl::roster(const std::string& pubsJson) {
    std::lock_guard<std::mutex> l(d->m);
    if (!d->live) return json{{"ok", false}, {"why", "no room"}}.dump();
    json p = json::parse(pubsJson, nullptr, false);
    std::vector<std::string> pubs;
    if (p.is_array()) for (auto& x : p) if (x.is_string()) pubs.push_back(x);
    std::string why;
    const bool ok = d->live->with([&](mp::Player& pl) { return pl.roster(pubs, why); });
    return json{{"ok", ok}, {"why", why}}.dump();
}

std::string GkMpProbeImpl::autoplay(const std::string& on) {
    d->autoplay = on == "1" || on == "true";
    return json{{"ok", true}}.dump();
}

std::string GkMpProbeImpl::state() {
    std::lock_guard<std::mutex> l(d->m);
    if (!d->live) return json{{"phase", "no room"}, {"delivery", gk::DeliveryNode::get("gk_mp_probe").health()}}.dump();
    json out = d->live->with([&](mp::Player& pl) {
        const mp::Room& r = pl.room();
        json due = json::array();
        for (auto& x : r.due()) due.push_back({{"seat", x.seat}, {"slot", x.slot}});
        const auto& c = pl.counters();
        return json{{"game", d->game}, {"room", r.id()}, {"phase", r.phase()}, {"round", r.round()}, {"seat", pl.seat()}, {"due", due},
                    {"state", r.stateHash()}, {"winners", r.winners()}, {"messages", r.messages().size()}, {"missing", r.missing().size()},
                    {"problems", r.problems()}, {"view", r.view(pl.seat())},
                    {"counters", {{"needsSent", c.needsSent}, {"needsHeard", c.needsHeard}, {"answered", c.answered}, {"reposted", c.reposted},
                                  {"retried", c.retried}, {"catchUps", c.catchUps}}}};
    });
    json moves = json::array();
    for (auto& [id, m] : d->moves) moves.push_back(m);
    out["moves"] = moves;
    json h = gk::DeliveryNode::get("gk_mp_probe").health();
    h.erase("log");
    out["delivery"] = h;
    return out.dump();
}
