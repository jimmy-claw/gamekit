#include "gamekit_gifter_impl.h"
#include "gifter.h"
#include <filesystem>
#include <memory>
#include <mutex>
#include <sodium.h>

struct GamekitGifterPrivate {
    std::mutex m;
    std::unique_ptr<gk::Gifter> gifter;
};

GamekitGifterImpl::GamekitGifterImpl() : d(new GamekitGifterPrivate) {
    if (sodium_init() < 0) std::abort();
}

GamekitGifterImpl::~GamekitGifterImpl() { delete d; }

// Started on first use: the module's data directory is known once its context is ready.
static gk::Gifter& gifterOf(GamekitGifterPrivate* d, const std::string& dataDir) {
    std::lock_guard<std::mutex> l(d->m);
    if (!d->gifter) d->gifter = std::make_unique<gk::Gifter>(dataDir.empty() ? std::string() : (std::filesystem::path(dataDir) / "verifiers").string());
    return *d->gifter;
}

std::string GamekitGifterImpl::verify_auth(const std::string& requestJson) {
    return gifterOf(d, instancePersistencePath()).verifyAuth(requestJson);
}

std::string GamekitGifterImpl::status() {
    return gifterOf(d, instancePersistencePath()).status();
}
