#include "skyway_core_impl.h"
#include "skyway_host.h"

// Every method is gk::Host's (shared by all gamekit games) or the game's own, registered in
// skyway_host.cpp; the module only forwards.
struct SkywayCorePrivate { std::unique_ptr<gk::Host> host = skyway::makeHost(); };

SkywayCoreImpl::SkywayCoreImpl() : d(new SkywayCorePrivate) {}
SkywayCoreImpl::~SkywayCoreImpl() { delete d; }

std::string SkywayCoreImpl::snapshot() { return d->host->snapshot(); }
std::string SkywayCoreImpl::newGame(const std::string& optionsJson) { return d->host->newGame(optionsJson); }
std::string SkywayCoreImpl::track(const std::string& gameId) { return d->host->call("track", {gameId}); }
std::string SkywayCoreImpl::frame(const std::string& gameId, const std::string& inputJson) { return d->host->frame(gameId, inputJson); }
std::string SkywayCoreImpl::abandon(const std::string& gameId) { return d->host->abandon(gameId); }
std::string SkywayCoreImpl::record(const std::string& gameId) { return d->host->record(gameId); }
std::string SkywayCoreImpl::checkRecord(const std::string& seedHex, const std::string& recordJson) { return d->host->checkRecord(seedHex, recordJson); }
std::string SkywayCoreImpl::produce_auth(const std::string& requestJson) { return d->host->produceAuth(requestJson); }
std::string SkywayCoreImpl::verify_auth(const std::string& requestJson) { return d->host->verifyAuth(requestJson); }
