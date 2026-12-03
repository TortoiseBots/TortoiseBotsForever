#pragma once

#include <string>
#include <vector>

namespace TortoiseBots
{
namespace addonorders
{
// Registers the `order` verb and the guild-order capability tokens on the
// addon channel. No-op in a build without the legacy slice, where the order
// store and the `.tb guildorder` verbs do not exist.
void RegisterAddonVerbsOrders();

// Adds the guild-order tokens that depend on live config, at handshake time:
// `guild-order-nobuy` while player Buy orders are refused. The addon hides
// its Buy option on that token, so it must follow the switch, not startup.
void AppendDynamicOrderCaps(std::vector<std::string>& caps);
} // namespace addonorders
} // namespace TortoiseBots
