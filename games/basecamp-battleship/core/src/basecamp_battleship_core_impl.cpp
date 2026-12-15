#include "basecamp_battleship_core_impl.h"
#include "bb_room.h"
#include "bb_tables.h"
#include "delivery_scores.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

using nlohmann::json;

namespace {

// Owns the identity, the one live room and the open-tables board; pumps them on its own thread so
// the blocking transport calls never run inside a module method called from the view's thread.
struct Engine {
    std::mutex m;
    std::condition_variable cv;
    std::unique_ptr<bb::Identity> id;
    std::shared_ptr<bb::Room> room;
    std::shared_ptr<bb::Tables> tables;
    std::atomic<bool> stop{false};
    std::thread worker;

    void start() {
        worker = std::thread([this] {
            int64_t lastAnnounce = 0;
            while (true) {
                {
                    std::unique_lock<std::mutex> l(m);
                    cv.wait_for(l, std::chrono::milliseconds(250), [this] { return stop.load(); });
                    if (stop) break;
                }
                std::shared_ptr<bb::Room> r;
                std::shared_ptr<bb::Tables> t;
                {
                    std::lock_guard<std::mutex> l(m);
                    r = room;
                    t = tables;
                }
                const int64_t now = bb::wallMs();
                if (r) r->pump(now);
                if (t) {
                    if (r && now - lastAnnounce >= 60000) {
                        const json st = r->state();
                        if (st.value("open", false) && st.value("you", -1) == 0 && !st.value("started", true)) {
                            t->announce(r->lastMessage());
                            lastAnnounce = now;
                        }
                    }
                    t->pump(now);
                }
            }
        });
    }

    ~Engine() {
        {
            std::lock_guard<std::mutex> l(m);
            stop = true;
        }
        cv.notify_all();
        if (worker.joinable()) worker.join();
    }
};

json err(const std::string& why) { return json{{"ok", false}, {"error", why}}; }

std::shared_ptr<bb::Room> roomOf(Engine& e) {
    std::lock_guard<std::mutex> l(e.m);
    return e.room;
}

}  // namespace

struct BasecampBattleshipCorePrivate {
    std::mutex m;
    std::unique_ptr<Engine> e;
};

BasecampBattleshipCoreImpl::BasecampBattleshipCoreImpl() : d(new BasecampBattleshipCorePrivate) {}
BasecampBattleshipCoreImpl::~BasecampBattleshipCoreImpl() { delete d; }

namespace {
// Started on first use: the module's data directory is known once its context is ready.
Engine& getEngine(std::mutex& m, std::unique_ptr<Engine>& slot, const std::string& dir) {
    std::lock_guard<std::mutex> l(m);
    if (!slot) {
        slot = std::make_unique<Engine>();
        slot->id = std::make_unique<bb::Identity>(dir);
        slot->tables = std::make_shared<bb::Tables>([] { return gk::deliveryTransport("basecamp_battleship_core"); });
        slot->room = std::make_shared<bb::Room>(*slot->id,
                                                [] { return gk::deliveryTransport("basecamp_battleship_core"); });
        // Resume the room that was open before the app closed or the machine restarted: the fleet
        // and its salts are in the identity file, the messages replay from the message pool.
        if (!slot->id->roomCode().empty()) {
            std::string why;
            if (slot->id->roomRole() == "creator") slot->room->createWithCode(slot->id->roomCode(), why);
            else slot->room->join(slot->id->roomCode(), why);
            if (!why.empty()) slot->id->clearRoom();
            else if (slot->id->roomRole() == "creator") slot->tables->announce(slot->room->lastMessage());
        }
        slot->start();
    }
    return *slot;
}
}  // namespace

std::string BasecampBattleshipCoreImpl::snapshot() { return state(); }

std::string BasecampBattleshipCoreImpl::state() {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = roomOf(e);
    if (!r) {
        json out = {{"ok", true}, {"open", false}, {"room", ""}, {"status", "idle"},
                    {"name", e.id->name()}, {"pub", e.id->pub()}};
        json visible = json::array();
        if (e.tables) {
            for (const auto& t : e.tables->list())
                if (t.value("pub", std::string()) != e.id->pub()) visible.push_back(t);
            out["net"] = e.tables->net();
        }
        out["tables"] = visible;
        return out.dump();
    }
    return r->state().dump();
}

std::string BasecampBattleshipCoreImpl::setName(const std::string& name) {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    e.id->setName(name);
    return json{{"ok", true}, {"name", e.id->name()}}.dump();
}

std::string BasecampBattleshipCoreImpl::create() {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = std::make_shared<bb::Room>(*e.id, [] { return gk::deliveryTransport("basecamp_battleship_core"); });
    std::string why;
    if (!r->create(why)) return err(why.empty() ? "could not create the room" : why).dump();
    e.id->setRoom(r->code(), "creator");
    {
        std::lock_guard<std::mutex> l(e.m);
        e.room = r;
    }
    if (e.tables) { e.tables->announce(r->lastMessage()); e.tables->pump(bb::wallMs()); }
    r->pump(bb::wallMs());
    return r->state().dump();
}

std::string BasecampBattleshipCoreImpl::join(const std::string& code) {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = std::make_shared<bb::Room>(*e.id, [] { return gk::deliveryTransport("basecamp_battleship_core"); });
    std::string why;
    if (!r->join(code, why)) return err(why.empty() ? "could not join the room" : why).dump();
    e.id->setRoom(r->code(), "joiner");
    {
        std::lock_guard<std::mutex> l(e.m);
        e.room = r;
    }
    r->pump(bb::wallMs());
    return r->state().dump();
}

std::string BasecampBattleshipCoreImpl::start(const std::string& opponentPub) {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = roomOf(e);
    if (!r) return err("no room").dump();
    std::string why;
    if (!r->start(opponentPub, why)) return err(why.empty() ? "cannot start the match" : why).dump();
    r->pump(bb::wallMs());
    return r->state().dump();
}

std::string BasecampBattleshipCoreImpl::place(const std::string& shipsJson) {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = roomOf(e);
    if (!r) return err("no room").dump();
    const json j = json::parse(shipsJson, nullptr, false);
    if (!j.is_array()) return err("expected a JSON array of ships").dump();
    std::vector<bb::Ship> ships;
    for (const auto& x : j) {
        if (!x.is_object()) return err("bad ship").dump();
        bb::Ship s;
        s.type = x.value("type", -1);
        s.row = x.value("row", -1);
        s.col = x.value("col", -1);
        s.horizontal = x.value("h", 0) == 1;
        ships.push_back(s);
    }
    std::string why;
    if (!r->placeFleet(ships, why)) return err(why.empty() ? "cannot place the fleet" : why).dump();
    r->pump(bb::wallMs());
    return r->state().dump();
}

std::string BasecampBattleshipCoreImpl::shoot(const std::string& cell) {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = roomOf(e);
    if (!r) return err("no room").dump();
    int c = -1;
    try {
        size_t used = 0;
        c = std::stoi(cell, &used);
        if (used != cell.size()) c = -1;
    } catch (...) {
        c = -1;
    }
    if (c < 0 || c >= bb::kCells) return err("illegal cell").dump();
    std::string why;
    if (!r->shoot(c, why)) return err(why.empty() ? "cannot shoot" : why).dump();
    r->pump(bb::wallMs());
    return r->state().dump();
}

std::string BasecampBattleshipCoreImpl::leave() {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = roomOf(e);
    if (r) r->leave();
    e.id->clearRoom();
    {
        std::lock_guard<std::mutex> l(e.m);
        if (e.room == r) e.room.reset();
    }
    return json{{"ok", true}, {"open", false}, {"room", ""}, {"status", "idle"}}.dump();
}

std::string BasecampBattleshipCoreImpl::deliveryReconnect() {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = roomOf(e);
    if (r) r->reconnect();
    return json{{"ok", true}}.dump();
}
