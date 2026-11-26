#include "host/TbText.h"
#include "host/TbTextCatalog.h"
#include "host/TbTextPure.h"

#include "TbBotMgr.h"

#include "Common.h"
#include "Config.h"
#include "CreatureData.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "WorldSession.h"

#include <iterator>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace TortoiseBots
{
namespace tbtext
{
namespace
{
bool s_localize = false;

std::unordered_set<uint32_t>& EnglishAccounts()
{
    static std::unordered_set<uint32_t> accounts;
    return accounts;
}

std::unordered_set<std::string>& LoggedUnknownKeys()
{
    static std::unordered_set<std::string> keys;
    return keys;
}
} // namespace

void LoadConfig()
{
    s_localize = sConfigMgr->GetBoolDefault("TortoiseBots.Texts.Localize", false);
}

bool Enabled()
{
    return s_localize;
}

uint8_t LocaleOf(Player const* receiver)
{
    if (!s_localize || !receiver)
        return LOCALE_enUS;
    WorldSession const* session = receiver->GetSession();
    if (!session)
        return LOCALE_enUS;
    if (BotMgr::Instance().IsKnownBot(receiver->GetGUID()))
        return LOCALE_enUS;
    if (English(session->GetBattlenetAccountId()))
        return LOCALE_enUS;
    return static_cast<uint8_t>(session->GetSessionDbLocaleIndex());
}

std::string For(Player const* receiver, std::string_view key, std::vector<std::string> const& args)
{
    TextRow const* row = Find(kTextRows, std::size(kTextRows), key);
    if (!row)
    {
        std::string keyStr(key);
        if (LoggedUnknownKeys().insert(keyStr).second)
            TC_LOG_WARN("tortoisebots", "tbtext: unknown key {}", keyStr);
        return keyStr;
    }
    return Fill(Pick(*row, LocaleOf(receiver)), args);
}

void Whisper(Player* bot, Player* receiver, std::string_view key, std::vector<std::string> const& args)
{
    if (!bot || !receiver || !receiver->IsInWorld())
        return;
    bot->Whisper(For(receiver, key, args), LANG_UNIVERSAL, receiver);
}

std::string CreatureName(uint32_t entry, uint8_t locale)
{
    CreatureTemplate const* tpl = sObjectMgr->GetCreatureTemplate(entry);
    if (!tpl)
        return std::string();
    std::string name = tpl->Name;
    if (locale < TOTAL_LOCALES && locale != LOCALE_none && locale != LOCALE_enUS)
    {
        if (CreatureLocale const* cl = sObjectMgr->GetCreatureLocale(entry))
            ObjectMgr::GetLocaleString(cl->Name, static_cast<LocaleConstant>(locale), name);
    }
    return name;
}

void SetEnglish(uint32_t bnet, bool en)
{
    if (!bnet)
        return;
    if (en)
        EnglishAccounts().insert(bnet);
    else
        EnglishAccounts().erase(bnet);
}

bool English(uint32_t bnet)
{
    if (!bnet)
        return false;
    return EnglishAccounts().count(bnet) != 0;
}

} // namespace tbtext
} // namespace TortoiseBots
