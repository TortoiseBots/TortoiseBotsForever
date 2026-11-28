
#include "playerbot/playerbot.h"
#include "host/TbItemTemplateHelpers.h"
#include "ListSpellsAction.h"
#include "DB2Stores.h"
#include "playerbot/strategy/ItemVisitors.h"
#include "playerbot/policy/class/SpellListNamePolicy.h"
#include "playerbot/ServerFacade.h"
#include "host/TbSpellHelpers.h"

using namespace ai;

std::map<uint32, SkillLineAbilityEntry const*> ListSpellsAction::skillSpells;
std::set<uint32> ListSpellsAction::vendorItems;

bool CompareSpells(std::pair<uint32, std::string>& s1, std::pair<uint32, std::string>& s2)
{
    SpellInfo const* const si1 = sSpellMgr->GetSpellInfo(s1.first, DIFFICULTY_NONE);
    SpellInfo const* const si2 = sSpellMgr->GetSpellInfo(s2.first, DIFFICULTY_NONE);
    int p1 = TbSpellHelpers::SchoolId(si1->SchoolMask) * 20000;
    int p2 = TbSpellHelpers::SchoolId(si2->SchoolMask) * 20000;

    uint32 skill1 = 0, skill2 = 0;
    uint32 skillValue1 = 0, skillValue2 = 0;
    for (uint32 j = 0; j < sSkillLineAbilityStore.GetNumRows(); ++j)
    {
        SkillLineAbilityEntry const* skillLine = sSkillLineAbilityStore.LookupEntry(j);
        if (skillLine && uint32(skillLine->Spell) == s1.first)
        {
            skill1 = skillLine->SkillLine;
            skillValue1 = uint32(skillLine->MinSkillLineRank);
        }
        if (skillLine && uint32(skillLine->Spell) == s2.first)
        {
            skill2 = skillLine->SkillLine;
            skillValue2 = uint32(skillLine->MinSkillLineRank);
        }
        if (skill1 && skill2) break;
    }

    p1 += skill1 * 500;
    p2 += skill2 * 500;

    p1 += skillValue1;
    p2 += skillValue2;

    if (p1 == p2)
    {
        return strcmp(TbSpellHelpers::SpellName(si1, LOCALE_enUS), TbSpellHelpers::SpellName(si1, LocaleConstant(1))) > 0;
    }

    return p1 > p2;
}

std::list<std::pair<uint32, std::string> > ListSpellsAction::GetSpellList(std::string filter)
{
    if (skillSpells.empty())
    {
        for (uint32 j = 0; j < sSkillLineAbilityStore.GetNumRows(); ++j)
        {
            SkillLineAbilityEntry const* skillLine = sSkillLineAbilityStore.LookupEntry(j);
            if (skillLine)
                skillSpells[uint32(skillLine->Spell)] = skillLine;
        }
    }

    if (vendorItems.empty())
    {
        auto results = WorldDatabase.PQuery("SELECT item FROM npc_vendor where maxcount = 0");
        if (results)
        {
            do
            {
                Field* fields = results->Fetch();
                vendorItems.insert(fields[0].GetUInt32());
            } while (results->NextRow());
        }
    }

    std::ostringstream posOut;
    std::ostringstream negOut;

    uint32 skill = 0;

    std::vector<std::string> ss = split(filter, ' ');
    if (!ss.empty())
    {
        skill = chat->parseSkillName(ss[0]);
        if (skill != SKILL_NONE)
        {
            filter = ss.size() > 1 ? filter = ss[1] : "";
        }

        if (ss[0] == "first" && ss[1] == "aid")
        {
            skill = SKILL_FIRST_AID;
            filter = ss.size() > 2 ? filter = ss[2] : "";
        }
    }


    const std::string ignoreList = ",Opening,Closing,Stuck,Remove Insignia,Opening - No Text,Grovel,Duel,Honorless Target,";
    std::string alreadySeenList = ",";

    int minLevel = 0, maxLevel = 0;
    if (filter.find("-") != std::string::npos)
    {
        std::vector<std::string> ff = split(filter, '-');
        minLevel = atoi(ff[0].c_str());
        maxLevel = atoi(ff[1].c_str());
        filter = "";
    }

    bool craftableOnly = false;
    if (filter.find("+") != std::string::npos)
    {
        craftableOnly = true;
        filter.erase(remove(filter.begin(), filter.end(), '+'), filter.end());
    }

    uint32 slot = chat->parseSlot(filter);
    if (slot != EQUIPMENT_SLOT_END)
        filter = "";

    std::list<std::pair<uint32, std::string> > spells;
    for (PlayerSpellMap::iterator itr = bot->GetSpellMap().begin(); itr != bot->GetSpellMap().end(); ++itr) {
        const uint32 spellId = itr->first;

        if (itr->second.state == PLAYERSPELL_REMOVED || itr->second.disabled || TbSpellHelpers::IsPassive(spellId))
            continue;

        SpellInfo const* const pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
        if (!pSpellInfo)
            continue;

        SkillLineAbilityEntry const* skillLine = skillSpells[spellId];
        if (skill != SKILL_NONE && (!skillLine || skillLine->SkillLine != skill))
            continue;

        char const* spellName = TbSpellHelpers::SpellName(pSpellInfo);
        std::string comp = spellName;
        if (ai::SpellListHasName(ignoreList, comp) || ai::SpellListHasName(alreadySeenList, comp))
            continue;

        if (!filter.empty() && !strstri(spellName, filter.c_str()))
            continue;

        bool first = true;
        int craftCount = -1;
        std::ostringstream materials;
        for (uint32 x = 0; x < MAX_SPELL_REAGENTS; ++x)
        {
            if (pSpellInfo->Reagent[x] <= 0)
            {
                continue;
            }

            uint32 itemid = uint32(pSpellInfo->Reagent[x]);
            uint32 reagentsRequired = pSpellInfo->ReagentCount[x] < 0 ? 0u : uint32(pSpellInfo->ReagentCount[x]);
            if (itemid)
            {
                ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemid);
                if (proto)
                {
                    if (first) { materials << ": "; first = false; }
                    else materials << ", ";
                    materials << chat->formatItem(proto, reagentsRequired);

                    FindItemByIdVisitor visitor(itemid);
                    uint32 reagentsInInventory = ai->InventoryGetItemCount(&visitor, IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
                    bool buyable = (vendorItems.find(itemid) != vendorItems.end());
                    if (!buyable)
                    {
                        int32 craftable = reagentsInInventory / reagentsRequired;
                        if (craftCount < 0 || craftCount > craftable)
                            craftCount = craftable;
                    }

                    if (reagentsInInventory)
                        materials << "|cffffff00(x" << reagentsInInventory << ")|r ";
                    else if (buyable)
                        materials << "|cffffff00(buy)|r ";
                }
            }
        }

        if (craftCount < 0) craftCount = 0;

        std::ostringstream out;
        bool filtered = false;
        if (skillLine)
        {
            auto const& effects = pSpellInfo->GetEffects();
            size_t const effectCount = std::min<size_t>(3, effects.size());
            for (size_t i = 0; i < effectCount; ++i)
            {
                if (effects[i].Effect == SPELL_EFFECT_CREATE_ITEM)
                {
                    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(effects[i].ItemType);
                    if (proto)
                    {
                        if (craftCount)
                            out << "|cffffff00(x" << craftCount << ")|r ";
                        out << chat->formatItem(proto);

                        uint32 const reqLevel = tbhost::GetItemRequiredLevel(proto);
                        if ((minLevel || maxLevel) && (!reqLevel || (int)reqLevel < minLevel || (int)reqLevel > maxLevel))
                        {
                            filtered = true;
                            break;
                        }

                        if (slot != EQUIPMENT_SLOT_END && !false)
                        {
                            filtered = true;
                            break;
                        }
                    }
                }
            }
        }

        if (out.str().empty())
            out << chat->formatSpell(pSpellInfo);

        if (filtered)
            continue;

        if (craftableOnly && !craftCount)
            continue;

        out << materials.str();

        if (skillLine && skillLine->SkillLine)
        {
            int GrayLevel = (int)uint32(skillLine->TrivialSkillLineRankHigh),
                GreenLevel = (int)(uint32(skillLine->TrivialSkillLineRankHigh) + uint32(skillLine->MinSkillLineRank)) / 2,
                YellowLevel = (int)uint32(skillLine->MinSkillLineRank),
                SkillValue = (int)bot->GetSkillValue(skillLine->SkillLine);

            out << " - ";
            if (SkillValue >= GrayLevel)
                out << " |cff808080gray";
            else if (SkillValue >= GreenLevel)
                out << " |cff80be80green";
            else if (SkillValue >= YellowLevel)
                out << " |cffffff00yellow";
            else
                out << " |cffff8040orange";
            out << "|r";
        }

        if (out.str().empty())
            continue;

        spells.push_back(std::pair<uint32, std::string>(spellId, out.str()));
        alreadySeenList += spellName;
        alreadySeenList += ",";
    }

    return spells;
}

bool ListSpellsAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    if (!requester)
        return false;

    std::string filter = event.GetParam();

    std::list<std::pair<uint32, std::string> > spells = GetSpellList(filter);

    ai->TellPlayer(requester, "=== Spells ===");
    spells.sort(CompareSpells);

    int count = 0;
    for (std::list<std::pair<uint32, std::string> >::iterator i = spells.begin(); i != spells.end(); ++i)
    {
        ai->TellPlayerNoFacing(requester, i->second);
        if (++count >= 50)
        {
            std::ostringstream msg; msg << (spells.size() - 50) << " more...";
            ai->TellPlayerNoFacing(requester, msg.str());
            break;
        }
    }

    return true;
}
