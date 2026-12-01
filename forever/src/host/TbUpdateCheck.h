// The once-per-start release lookup behind TBM:LATEST (`AiPlayerbot.UpdateCheck`): one background curl to the module's
// and the addon's GitHub "releases/latest", cached for the addon handshake. Empty when the key is off, when curl is
// missing, when the server is offline or when a lookup fails; the addon reads "-" as no update. The rule without the
// core (the release-tag parser) is host/TbUpdateCheckPure.h.
//
// Threading: Start() runs on the world thread at startup and starts at most one detached lookup thread. That thread
// touches only the mutex-guarded cache (leaked on purpose, so process exit cannot race its destructor), never the
// world. LatestModule/LatestAddon are world-thread reads of that cache.
#pragma once

#include <string>

namespace TortoiseBots
{
namespace updatecheck
{
// No-op when the engine's config is not loaded, when AiPlayerbot.UpdateCheck is off, or when the lookup already started.
void Start();

// The newest release tag without its "v", or "" when unknown.
std::string LatestModule();
std::string LatestAddon();
}
}
