// The playerbot help topics on ForeverCore: one guarded read of the module's own world table at boot. The row rules and
// the link formatter live in TbHelpTextsPure.h; the engine side builds the manager's map from these rows.
#include "host/text/TbHelpTexts.h"

#include "host/TbSqlNames.h"

#include "DatabaseEnv.h"
#include "Log.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace helptexts
{
namespace
{
// A server that loaded the Turtle help dataset has a few thousand rows; the cap only keeps a runaway table from
// filling memory at boot.
constexpr std::size_t kMaxRows = 50000;

char const* const kQuery =
    "SELECT `name`, `template_text`, `text` FROM `ai_playerbot_help_texts`";
} // namespace

std::vector<Row> Load()
{
    std::vector<Row> rows;

    if (!TbSqlNames::SchemaHas("ai_playerbot_help_texts", { "name", "template_text", "text" }))
    {
        TC_LOG_WARN("tortoisebots", "TortoiseBots: `ai_playerbot_help_texts` is missing from the world database; help topics answer nothing");
        return rows;
    }

    bool schemaMissing = false;
    QueryResult result = TbSqlNames::Query(kQuery, &schemaMissing);
    if (schemaMissing)
        return rows;

    if (result)
    {
        do
        {
            if (rows.size() >= kMaxRows)
            {
                TC_LOG_WARN("tortoisebots", "TortoiseBots: `ai_playerbot_help_texts` read stops at {} rows", kMaxRows);
                break;
            }
            Field* fields = result->Fetch();
            Row row;
            row.name = fields[0].GetString();
            row.templateText = fields[1].GetString();
            row.text = fields[2].GetString();
            rows.push_back(std::move(row));
        } while (result->NextRow());
    }

    TC_LOG_INFO("tortoisebots", "{} playerbot help texts loaded", rows.size());
    return rows;
}

} // namespace helptexts
} // namespace TortoiseBots
