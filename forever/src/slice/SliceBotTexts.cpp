// The engine's PlayerbotTextMgr on ForeverCore: the members move out of SliceLinkStubs.cpp; the rows and their rules live
// in host/text/TbBotTexts.{h,cpp} and host/text/TbBotTextsPure.h.
//
// The texts stay English, which is TB's answer whenever no client locale was counted: GetLocalePriority() is -1, so
// nothing reads the locale cells. With TortoiseBots.BotTexts.Enable = 0 every lookup answers what the stand-in answered:
// the empty text, and the name itself (placeholders replaced) for the two-argument form.
#include "playerbot/PlayerbotTextMgr.h"

#include "host/text/TbBotTexts.h"
#include "host/text/TbBotTextsPure.h"

#include <map>
#include <string>

PlayerbotTextMgr::PlayerbotTextMgr() {}
PlayerbotTextMgr::~PlayerbotTextMgr() {}

void PlayerbotTextMgr::ReplaceAll(std::string& str, std::string const& from, std::string const& to)
{
    TortoiseBots::bottexts::ReplaceAll(str, from, to);
}

void PlayerbotTextMgr::ReplacePlaceholders(std::string& text, std::map<std::string, std::string> const& placeholders)
{
    TortoiseBots::bottexts::ReplacePlaceholders(text, placeholders);
}

void PlayerbotTextMgr::LoadBotTexts()
{
    TortoiseBots::bottexts::Load();
}

std::string PlayerbotTextMgr::GetBotText(std::string name)
{
    return TortoiseBots::bottexts::Get(name);
}

std::string PlayerbotTextMgr::GetBotText(std::string name, std::map<std::string, std::string> placeholders)
{
    return TortoiseBots::bottexts::Get(name, placeholders);
}

int32 PlayerbotTextMgr::GetLocalePriority()
{
    return -1;
}

// No client locale is ever counted (GetLocalePriority() answers -1 whatever these two did), so they keep the members
// defined for the engine and change nothing.
void PlayerbotTextMgr::AddLocalePriority(int32) {}

void PlayerbotTextMgr::ResetLocalePriority() {}
