// The engine's PlayerbotHelpMgr on ForeverCore: the members move out of SliceLinkStubs.cpp; the rows and their rules
// live in host/text/TbHelpTexts.{h,cpp} and the link/list rules in host/text/TbHelpTextsPure.h.
//
// The topics stay English, which is TB's answer whenever no client locale was counted: GetLocalePriority() is -1, so
// nothing reads the locale cells. A whispered `help` asks for `help:main`; a word after it searches the topic names.
// A server without the table answers no topic, and HelpAction falls back to the command and strategy lists.
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotHelpMgr.h"
#include "playerbot/ChatHelper.h"

#include "host/text/TbHelpTexts.h"
#include "host/text/TbHelpTextsPure.h"

#include <string>
#include <vector>

PlayerbotHelpMgr::PlayerbotHelpMgr() {}
PlayerbotHelpMgr::~PlayerbotHelpMgr() {}

void PlayerbotHelpMgr::replace(std::string& text, const std::string what, const std::string with)
{
    TortoiseBots::helptexts::ReplaceAll(text, what, with);
}

std::string PlayerbotHelpMgr::makeList(std::vector<std::string>const parts, std::string partFormat, uint32 maxLength)
{
    return TortoiseBots::helptexts::MakeList(parts, partFormat, maxLength);
}

void PlayerbotHelpMgr::LoadBotHelpTexts()
{
    botHelpText.clear();
    for (TortoiseBots::helptexts::Row& row : TortoiseBots::helptexts::Load())
        botHelpText[row.name] = BotHelpEntry(row.templateText, row.text, {});
    FormatHelpTopics();
}

void PlayerbotHelpMgr::FormatHelpTopic(std::string& text)
{
    TortoiseBots::helptexts::FormatLinks(text, [](char kind, std::string const& code, std::string const& name)
    {
        if (kind == 'h')
            return ChatHelper::formatValue("help", code, name);
        return ChatHelper::formatValue("command", code, name, "0000FF00");
    });
}

void PlayerbotHelpMgr::FormatHelpTopics()
{
    for (auto& helpText : botHelpText)
    {
        if (helpText.second.m_text.empty())
            helpText.second.m_text = helpText.second.m_templateText;
        FormatHelpTopic(helpText.second.m_text);
    }
}

std::string PlayerbotHelpMgr::GetBotText(std::string name)
{
    auto const found = botHelpText.find(name);
    return found == botHelpText.end() ? std::string() : found->second.m_text;
}

bool PlayerbotHelpMgr::GetBotText(std::string name, std::string& text)
{
    text = GetBotText(name);
    return !text.empty();
}

std::vector<std::string> PlayerbotHelpMgr::FindBotText(std::string name)
{
    std::vector<std::string> found;
    for (auto const& helpText : botHelpText)
    {
        if (TortoiseBots::helptexts::NameMatches(helpText.first, name))
            found.push_back(helpText.first);
    }
    return found;
}
