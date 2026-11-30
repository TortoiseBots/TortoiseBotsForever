#pragma once

namespace TortoiseBots
{
namespace addonorders
{
// Registers the `order` verb and the guild-order capability tokens on the
// addon channel. No-op in a build without the legacy slice, where the order
// store and the `.tb guildorder` verbs do not exist.
void RegisterAddonVerbsOrders();

// The server's player-Buy switch, read once the engine config has loaded.
// The handshake appends the `guild-order-nobuy` capability while it is off,
// and the give/preview/search gates use the same answer.
bool PlayerBuyOrdersEnabled();
} // namespace addonorders
} // namespace TortoiseBots
