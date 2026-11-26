#pragma once

// Localized module whispers (#43). Compiles in both SLICE1=ON and SLICE1=OFF builds.
// World thread only (config load, whispers, and `.bot language` opt-outs).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

class Player;

namespace TortoiseBots
{
namespace tbtext
{

void LoadConfig();
bool Enabled();
uint8_t LocaleOf(Player const* receiver);
std::string For(Player const* receiver, std::string_view key, std::vector<std::string> const& args = {});
void Whisper(Player* bot, Player* receiver, std::string_view key, std::vector<std::string> const& args = {});
std::string CreatureName(uint32_t entry, uint8_t locale);
void SetEnglish(uint32_t bnet, bool en);
bool English(uint32_t bnet);

} // namespace tbtext
} // namespace TortoiseBots
