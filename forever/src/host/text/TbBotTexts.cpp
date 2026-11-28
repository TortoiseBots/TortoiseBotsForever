// The bot text table on ForeverCore: one guarded read of the module's own world table at boot, then the
// lookups the engine asks for. The rules (row shape, pick, locale fallback, placeholders) are in TbBotTextsPure.h.
#include "host/text/TbBotTexts.h"
#include "host/text/TbBotTextsPure.h"

#include "host/TbSqlNames.h"

#include "Config.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "Random.h"

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace bottexts
{
namespace
{
// A server that ran the whole Turtle seed has 1740 rows and a server that added its own may have more; the cap only
// keeps a runaway table from filling memory at boot.
constexpr std::size_t kMaxRows = 20000;

bool s_enabled = false;
Table s_table;

// The seed's only value-bearing columns: the eight locale cells are LocaleConstant 1..8.
char const* const kQuery =
    "SELECT `name`, `text`, `text_loc1`, `text_loc2`, `text_loc3`, `text_loc4`, `text_loc5`, `text_loc6`, `text_loc7`, "
    "`text_loc8` FROM `ai_playerbot_texts`";
} // namespace

bool Enabled()
{
    return s_enabled;
}

void Load()
{
    s_table.clear();
    s_enabled = sConfigMgr->GetBoolDefault("TortoiseBots.BotTexts.Enable", false);
    if (!s_enabled)
        return;

    bool schemaMissing = false;
    QueryResult result = TbSqlNames::Query(kQuery, &schemaMissing);
    if (schemaMissing)
    {
        s_enabled = false;
        TC_LOG_WARN("tortoisebots", "TortoiseBots: `ai_playerbot_texts` is missing from the world database; bot texts answer empty");
        return;
    }

    std::size_t count = 0;
    if (result)
    {
        do
        {
            if (count >= kMaxRows)
            {
                TC_LOG_WARN("tortoisebots", "TortoiseBots: `ai_playerbot_texts` read stops at {} rows", kMaxRows);
                break;
            }
            Field* fields = result->Fetch();
            std::string name = fields[0].GetString();
            Entry entry;
            entry.text = fields[1].GetString();
            for (std::size_t i = 0; i < 8; ++i)
                entry.loc[i + 1] = fields[i + 2].GetString();
            NormalizeEntry(name, entry);
            s_table[std::move(name)].push_back(std::move(entry));
            ++count;
        } while (result->NextRow());
    }

    TC_LOG_INFO("tortoisebots", "{} playerbot texts loaded", count);
}

std::string Get(std::string const& name)
{
    if (!s_enabled)
        return std::string();
    auto const it = s_table.find(name);
    if (it == s_table.end())
        return std::string();
    return Pick(it->second, urand(0, 0x7fffffff), -1);
}

std::string Get(std::string const& name, std::map<std::string, std::string> const& placeholders)
{
    std::string text = Get(name);
    if (text.empty())
    {
        // A row the table lacks answers the name: the engine passes some English lines as their own name
        // (ItemUsageValue.cpp). With the switch off, a name shaped like a table key (lower case, digits and
        // underscores) answers nothing instead, so the player is never whispered an internal key.
        if (!s_enabled && !name.empty() &&
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos)
            return std::string();
        text = name;
    }
    ReplacePlaceholders(text, placeholders);
    return text;
}

} // namespace bottexts
} // namespace TortoiseBots
