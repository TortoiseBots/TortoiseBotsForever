// The playerbot help topics on ForeverCore: `ai_playerbot_help_texts`, the rows a whispered `help` answers from.
// World thread only (one read when the engine reads its configuration). The row text is formatted by the engine side
// (forever/src/slice/SliceHelpTexts.cpp), which owns the chat-link formatter.
#pragma once

#include <string>
#include <vector>

namespace TortoiseBots
{
namespace helptexts
{

struct Row
{
    std::string name;
    std::string templateText;
    std::string text;
};

// One guarded read of the module's own world table. A database without the table answers no rows and one warning.
std::vector<Row> Load();

} // namespace helptexts
} // namespace TortoiseBots
