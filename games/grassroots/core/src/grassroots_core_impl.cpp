#include "grassroots_core_impl.h"
#include "grassroots_host.h"

// Every method is gk::Host's (shared by all gamekit games) or the game's own, registered in
// grassroots_host.cpp; the module only forwards.
struct GrassrootsCorePrivate { std::unique_ptr<gk::Host> host = grassroots::makeHost(); };

GrassrootsCoreImpl::GrassrootsCoreImpl() : d(new GrassrootsCorePrivate) {}
GrassrootsCoreImpl::~GrassrootsCoreImpl() { delete d; }

std::string GrassrootsCoreImpl::snapshot() { return d->host->snapshot(); }
std::string GrassrootsCoreImpl::newGame(const std::string& optionsJson) { return d->host->newGame(optionsJson); }
std::string GrassrootsCoreImpl::maze(const std::string& gameId) { return d->host->call("maze", {gameId}); }
std::string GrassrootsCoreImpl::frame(const std::string& gameId, const std::string& inputJson) { return d->host->frame(gameId, inputJson); }
std::string GrassrootsCoreImpl::abandon(const std::string& gameId) { return d->host->abandon(gameId); }
std::string GrassrootsCoreImpl::record(const std::string& gameId) { return d->host->record(gameId); }
std::string GrassrootsCoreImpl::checkRecord(const std::string& seedHex, const std::string& recordJson) { return d->host->checkRecord(seedHex, recordJson); }
std::string GrassrootsCoreImpl::produce_auth(const std::string& requestJson) { return d->host->produceAuth(requestJson); }
std::string GrassrootsCoreImpl::verify_auth(const std::string& requestJson) { return d->host->verifyAuth(requestJson); }
