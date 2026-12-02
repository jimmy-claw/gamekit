#include "arcade_core_impl.h"
#include "arcade.h"
#include "builtin_index.h"
#include "delivery_scores.h"
#include <cstdlib>
#include <memory>
#include <mutex>
#include <sodium.h>

// The Arcade's directory signer, and where newer directories are published.
static const char* const kIndexKey = "3d18e05f4d015443e39a23199280c0a8e9901fdbe75106284cdab78c137b2499";
static const char* const kIndexUrl = "https://raw.githubusercontent.com/vpavlin/gamekit/main/arcade/index/index.json";

struct ArcadeCorePrivate {
    std::mutex m;
    std::unique_ptr<arcade::Arcade> arcade;
};

ArcadeCoreImpl::ArcadeCoreImpl() : d(new ArcadeCorePrivate) {
    if (sodium_init() < 0) std::abort();
}

ArcadeCoreImpl::~ArcadeCoreImpl() { delete d; }

// Started on first use: the module's data directory is known once its context is ready.
arcade::Arcade& ArcadeCoreImpl::engine() {
    std::lock_guard<std::mutex> l(d->m);
    if (!d->arcade) {
        arcade::Config c;
        c.dataDir = [this] { return instancePersistencePath(); };
        c.transport = [] { return gk::deliveryTransport("arcade_core"); };
        c.indexKeyHex = kIndexKey;
        c.builtinIndex = kBuiltinIndex;
        c.indexUrls = {kIndexUrl};
        if (const char* e = std::getenv("ARCADE_INDEX_URL")) c.indexUrls.insert(c.indexUrls.begin(), e);
        if (const char* e = std::getenv("ARCADE_BEACON")) c.beacon = e;
        d->arcade = std::make_unique<arcade::Arcade>(c);
    }
    return *d->arcade;
}

std::string ArcadeCoreImpl::games() { return engine().games().dump(); }
std::string ArcadeCoreImpl::leaderboard(const std::string& gameId) { return engine().leaderboard(gameId, 10).dump(); }
std::string ArcadeCoreImpl::shot(const std::string& gameId) { return engine().shot(gameId).dump(); }
std::string ArcadeCoreImpl::lobby() { return engine().lobby().list().dump(); }
std::string ArcadeCoreImpl::lobbySend(const std::string& text) { return engine().lobby().send(text).dump(); }
std::string ArcadeCoreImpl::lobbyName(const std::string& name) { return engine().lobby().setName(name).dump(); }
std::string ArcadeCoreImpl::lobbyMute(const std::string& key) { return engine().lobby().mute(key).dump(); }
std::string ArcadeCoreImpl::lobbyRetry(const std::string& id) { return engine().lobby().retry(id).dump(); }
std::string ArcadeCoreImpl::deliveryReconnect() { return engine().lobby().reconnect().dump(); }
std::string ArcadeCoreImpl::refresh() { return engine().refresh().dump(); }
