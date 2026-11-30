#include "playerbot/playerbot.h"
#include "SkipSpellsListAction.h"
#include "playerbot/strategy/values/SkipSpellsListValue.h"

using namespace ai;

bool SkipSpellsListAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    std::string cmd = event.GetParam();
    std::set<uint32>& skipSpells = AI_VALUE(std::set<uint32>&, "skip spells list");

    if (cmd == "reset")
    {
        skipSpells.clear();
        ai->TellPlayer(requester, "The ignored spell list has been cleared");
        return true;
    }
    else if (cmd.empty() || cmd == "?")
    {
        if (skipSpells.empty())
        {
            ai->TellPlayer(requester, "Ignored spell list is empty");
        }
        else
        {
            bool first = true;
            std::ostringstream out;
            out << "Ignored spell list: ";
            for (std::set<uint32>::iterator i = skipSpells.begin(); i != skipSpells.end(); i++)
            {
                SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(*i, DIFFICULTY_NONE);
                if (!spellInfo)
                {
                    continue;
                }

                if (first) first = false; else out << ", ";
                out << chat->formatSpell(spellInfo);
            }

            ai->TellPlayer(requester, out);
        }

        return true;
    }
    else
    {
        std::vector<std::string> spells = ParseSpells(cmd);
        if (!spells.empty())
        {
            for (std::string& spell : spells)
            {
                const bool remove = spell.substr(0, 1) == "-";
                if (remove)
                {
                    // Remove the -
                    spell = spell.substr(1);
                }

                uint32 spellId = chat->parseSpell(spell);
                if (!spellId)
                {
                    spellId = AI_VALUE2(uint32, "spell id", spell);
                }

                if (!spellId)
                {
                    ai->TellError(requester, "Unknown spell " + spell);
                    continue;
                }

                SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
                if (!spellInfo)
                {
                    ai->TellError(requester, "Unknown spell " + spell);
                    continue;
                }

                if (remove)
                {
                    std::set<uint32>::iterator j = skipSpells.find(spellId);
                    if (j != skipSpells.end())
                    {
                        skipSpells.erase(j);
                        std::ostringstream out;
                        out << chat->formatSpell(spellInfo) << " removed from ignored spells";
                        ai->TellPlayer(requester, out);
                    }
                }
                else
                {
                    std::set<uint32>::iterator j = skipSpells.find(spellId);
                    if (j == skipSpells.end())
                    {
                        skipSpells.insert(spellId);
                        std::ostringstream out;
                        out << chat->formatSpell(spellInfo) << " added to ignored spells";
                        ai->TellPlayer(requester, out);
                    }
                }
            }

            return true;
        }
        else
        {
            ai->TellPlayer(requester, "Please specify one or more spells to ignore");
        }
    }

    return false;
}

std::vector<std::string> SkipSpellsListAction::ParseSpells(const std::string& text)
{
    std::vector<std::string> spells;

    size_t pos = 0;
    while (pos != std::string::npos)
    {
        size_t nextPos = text.find(',', pos);
        std::string token = text.substr(pos, nextPos - pos);
        spells.push_back(token);

        if (nextPos != std::string::npos)
        {
            pos = nextPos + 1;
        }
        else
        {
            break;
        }
    }

    return spells;
}
