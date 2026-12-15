#include "fourline_core_impl.h"
#include "fourline_room.h"
#include "fourline_tables.h"
#include "delivery_scores.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

using nlohmann::json;

namespace {

// Owns the identity and the one live room, and pumps the room on its own thread so the blocking
// transport calls (up/history) never run inside a module method called from the view's thread.
struct Engine {
    std::mutex m;
    std::condition_variable cv;
    std::unique_ptr<fourline::Identity> id;
    std::shared_ptr<fourline::Room> room;
    std::shared_ptr<fourline::Tables> tables;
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
                std::shared_ptr<fourline::Room> r;
                std::shared_ptr<fourline::Tables> t;
                {
                    std::lock_guard<std::mutex> l(m);
                    r = room;
                    t = tables;
                }
                const int64_t now = fourline::wallMs();
                if (r) r->pump(now);
                if (t) {
                    // While we are the creator waiting for someone to join, keep the open message
                    // fresh on the tables topic (entries expire after 15 minutes).
                    if (r && now - lastAnnounce >= 60000) {
                        const nlohmann::json st = r->state();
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

std::shared_ptr<fourline::Room> roomOf(Engine& e) {
    std::lock_guard<std::mutex> l(e.m);
    return e.room;
}

}  // namespace

struct FourlineCorePrivate {
    std::mutex m;
    std::unique_ptr<Engine> e;
};

FourlineCoreImpl::FourlineCoreImpl() : d(new FourlineCorePrivate) {}
FourlineCoreImpl::~FourlineCoreImpl() { delete d; }

namespace {
// Started on first use: the module's data directory is known once its context is ready.
Engine& getEngine(std::mutex& m, std::unique_ptr<Engine>& slot, const std::string& dir) {
    std::lock_guard<std::mutex> l(m);
    if (!slot) {
        slot = std::make_unique<Engine>();
        slot->id = std::make_unique<fourline::Identity>(dir);
        slot->tables = std::make_shared<fourline::Tables>([] { return gk::deliveryTransport("fourline_core"); });
        slot->room = std::make_shared<fourline::Room>(*slot->id,
                                                      [] { return gk::deliveryTransport("fourline_core"); });
        // Resume the room that was open before the app closed or the machine restarted: a
        // turn-based match can span days, and its history replays from the message pool.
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

std::string FourlineCoreImpl::snapshot() { return state(); }

std::string FourlineCoreImpl::state() {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = roomOf(e);
    if (!r) {
        nlohmann::json out = {{"ok", true}, {"open", false}, {"room", ""}, {"status", "idle"},
                              {"name", e.id->name()}, {"pub", e.id->pub()}};
        nlohmann::json visible = nlohmann::json::array();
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

std::string FourlineCoreImpl::setName(const std::string& name) {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    e.id->setName(name);
    return json{{"ok", true}, {"name", e.id->name()}}.dump();
}

std::string FourlineCoreImpl::create() {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = std::make_shared<fourline::Room>(*e.id, [] { return gk::deliveryTransport("fourline_core"); });
    std::string why;
    if (!r->create(why)) return err(why.empty() ? "could not create the room" : why).dump();
    e.id->setRoom(r->code(), "creator");
    {
        std::lock_guard<std::mutex> l(e.m);
        e.room = r;
    }
    if (e.tables) { e.tables->announce(r->lastMessage()); e.tables->pump(fourline::wallMs()); }
    r->pump(fourline::wallMs());
    return r->state().dump();
}

std::string FourlineCoreImpl::join(const std::string& code) {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = std::make_shared<fourline::Room>(*e.id, [] { return gk::deliveryTransport("fourline_core"); });
    std::string why;
    if (!r->join(code, why)) return err(why.empty() ? "could not join the room" : why).dump();
    e.id->setRoom(r->code(), "joiner");
    {
        std::lock_guard<std::mutex> l(e.m);
        e.room = r;
    }
    r->pump(fourline::wallMs());
    return r->state().dump();
}

std::string FourlineCoreImpl::start(const std::string& opponentPub) {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = roomOf(e);
    if (!r) return err("no room").dump();
    std::string why;
    if (!r->start(opponentPub, why)) return err(why.empty() ? "cannot start the match" : why).dump();
    r->pump(fourline::wallMs());
    return r->state().dump();
}

std::string FourlineCoreImpl::move(const std::string& col) {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = roomOf(e);
    if (!r) return err("no room").dump();
    int c = -1;
    try {
        size_t used = 0;
        c = std::stoi(col, &used);
        if (used != col.size()) c = -1;
    } catch (...) {
        c = -1;
    }
    if (c < 0 || c >= fourline::kCols) return err("illegal column").dump();
    std::string why;
    if (!r->move(c, why)) return err(why.empty() ? "cannot move" : why).dump();
    r->pump(fourline::wallMs());
    return r->state().dump();
}

std::string FourlineCoreImpl::leave() {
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

std::string FourlineCoreImpl::deliveryReconnect() {
    Engine& e = getEngine(d->m, d->e, instancePersistencePath());
    auto r = roomOf(e);
    if (r) r->reconnect();
    return json{{"ok", true}}.dump();
}
