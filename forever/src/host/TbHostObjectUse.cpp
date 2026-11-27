// Issue #14 round 2: `use <object>`, `ritual <name>` and `soulstone [name]` (see host/TbHostObjectUse.h). The decisions are in
// host/TbObjectUsePure.h; this file reads the world (the nearest matching object, the bot's bags and spell map, the named group
// member), answers in one whisper and hands the work to host/TbHostRitualFill.cpp (the walk, the use, the stand-still).
//
// The claim runs on the world thread from chatin::Resolve before the inbox push, so an answered line never reaches the engine. A
// line this file leaves alone (a bare party `use`, an item the engine knows, another bot's name) is unchanged for the engine.
#include "compat/forever-compat-shim.h"
#include "host/TbHostObjectUse.h"

#include "host/TbHostRitualFill.h"
#include "host/TbObjectUsePure.h"


#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "World.h"

#include <list>
#include <string>
#include <vector>

#include "CellImpl.h"
#include "Config.h"
#include "GameObject.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "GroupReference.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "Map.h"
#include "ObjectGuid.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "Spell.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

#include "TbBotMgr.h"
#include "host/chat/TbChatIn.h"
#include "host/run/TbRunHooks.h"
#include "runtime/PlayerbotAIStorage.h"
#include "runtime/policy/class/WarlockSoulstonePolicy.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"

namespace tbhost
{
namespace objuse
{
namespace
{
namespace ou = TortoiseBots::objuse;

constexpr char const* kRitualSpellName = "ritual of summoning";

bool Enabled()
{
    return sConfigMgr->GetBoolDefault("TortoiseBots.ObjectUse.Commands", false, true);
}

void Tell(Player* bot, Player* to, std::string const& text)
{
    if (bot && to)
        bot->Whisper(text, LANG_UNIVERSAL, to);
}

std::string ObjectName(GameObject* go)
{
    if (!go)
        return "object";
    if (!go->GetGOInfo() || go->GetGOInfo()->name.empty())
        return std::to_string(go->GetEntry());
    return go->GetGOInfo()->name;
}

// The nearest ready object within `kObjectUseYd` whose name or entry the word names.
GameObject* FindNearestObject(Player* bot, std::string const& word)
{
    if (!bot || !bot->IsInWorld() || !bot->FindMap())
        return nullptr;
    std::list<GameObject*> objects;
    Trinity::GameObjectInRangeCheck check(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), ou::kObjectUseYd, 0);
    Trinity::GameObjectListSearcher<Trinity::GameObjectInRangeCheck> searcher(bot, objects, check);
    Cell::VisitGridObjects(bot, searcher, ou::kObjectUseYd);

    GameObject* best = nullptr;
    float bestDist = ou::kObjectUseYd + 1.0f;
    for (GameObject* go : objects)
    {
        if (!go || !go->isSpawned() || !go->GetGOInfo() || go->GetGoState() != GO_STATE_READY)
            continue;
        if (!go->InSamePhase(bot))
            continue;
        if (!ou::NameMatches(go->GetGOInfo()->name, go->GetEntry(), word))
            continue;
        float const distance = bot->GetDistance(go);
        if (distance <= ou::kObjectUseYd && distance < bestDist)
        {
            bestDist = distance;
            best = go;
        }
    }
    return best;
}

bool HasBagItemNamed(Player* bot, std::string const& word)
{
    bool found = false;
    bot->ForEachItem(ItemSearchLocation::Inventory, [&found, &word](Item* item)
    {
        if (!item)
            return ItemSearchCallbackResult::Continue;
        ItemTemplate const* tpl = item->GetTemplate();
        if (tpl && ou::NameMatches(tpl->GetName(sWorld->GetDefaultDbcLocale()), tpl->GetId(), word))
        {
            found = true;
            return ItemSearchCallbackResult::Stop;
        }
        return ItemSearchCallbackResult::Continue;
    });
    return found;
}

// The ritual template's caster count (a data table, never a constant): the object the spell summons is one of its effects' GO
// entry, and the object the cast just created is the fallback. The two summon-object effects are the ones a ritual portal uses.
std::uint32_t RitualCasters(Player* bot, SpellInfo const* info, std::uint32_t spellId)
{
    if (info)
        for (SpellEffectInfo const& effect : info->GetEffects())
        {
            if (effect.Effect != SPELL_EFFECT_TRANS_DOOR && effect.Effect != SPELL_EFFECT_SUMMON_OBJECT_WILD)
                continue;
            GameObjectTemplate const* tpl = sObjectMgr->GetGameObjectTemplate(static_cast<std::uint32_t>(effect.MiscValue));
            if (tpl && tpl->type == GAMEOBJECT_TYPE_RITUAL)
                return tpl->ritual.casters;
        }
    if (GameObject* go = bot->GetGameObject(spellId))
        if (go->GetGOInfo() && go->GetGoType() == GAMEOBJECT_TYPE_RITUAL)
            return go->GetGOInfo()->ritual.casters;
    return 0;
}

Player* FindGroupMember(Player* bot, std::string const& name)
{
    std::string wanted = name;
    if (!normalizePlayerName(wanted))
        return nullptr;
    if (bot->GetName() == wanted)
        return bot;
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;
    for (GroupReference const& reference : group->GetMembers())
    {
        Player* member = reference.GetSource();
        if (member && member->IsInWorld() && member->GetName() == wanted)
            return member;
    }
    return nullptr;
}

// `use <name|entry>`: the owner's nearest match walks and uses it. A type-18 object obeys the fill's count, so the bot that
// arrives after the last free user is told so instead of being held for nothing.
bool HandleUse(Player* bot, Player* sender, bool party, ou::UseWord const& word)
{
    if (!ritualfill::OwnedBy(bot, sender))
    {
        Tell(bot, sender, "not-yours");            // a group member is not the bot's owner
        return true;                               // and the engine never sees the line
    }
    if (TortoiseBots::run::BotInRunningRun(bot))
    {
        Tell(bot, sender, "in-run");               // the run drives this bot's next move, a hold would freeze it
        return true;
    }
    GameObject* go = FindNearestObject(bot, word.what);
    if (!go)
    {
        if (party || HasBagItemNamed(bot, word.what))
            return false;                          // the engine's item use, unchanged
        Tell(bot, sender, "no '" + word.what + "' within " + std::to_string(int(ou::kObjectUseYd)) + " yards of me");
        return true;
    }

    std::uint32_t casters = 0;
    if (go->GetGoType() == GAMEOBJECT_TYPE_RITUAL && go->GetGOInfo())
        casters = go->GetGOInfo()->ritual.casters;
    bool const already = ritualfill::HoldsObject(bot, go);
    if (!already && casters >= 2 && !ritualfill::HasRoomForUser(go, casters))
    {
        Tell(bot, sender, "the " + ObjectName(go) + " has all its users");
        return true;
    }
    if (!ritualfill::HoldNamed(bot, go, sender, casters))
    {
        Tell(bot, sender, "busy");
        return true;
    }
    return true;
}

// `ritual <name>`: the warlock bot channels the summoning ritual on a group member; the fill brings the clickers.
bool HandleRitual(Player* bot, Player* sender, std::string const& name)
{
    ou::RitualFacts facts;
    facts.authorized = ritualfill::OwnedBy(bot, sender);
    facts.inRun = TortoiseBots::run::BotInRunningRun(bot);
    facts.warlock = bot->GetClass() == CLASS_WARLOCK;

    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    std::uint32_t spellId = 0;
    SpellInfo const* info = nullptr;
    if (ai && ai->GetAiObjectContext())
    {
        spellId = ai->GetAiObjectContext()->GetValue<std::uint32_t>("spell id", kRitualSpellName)->Get();
        if (spellId)
            info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    }
    facts.known = info != nullptr;
    facts.inCombat = bot->IsInCombat();
    facts.battleground = bot->InBattleground() || bot->InArena();

    Player* target = facts.warlock && facts.known ? FindGroupMember(bot, name) : nullptr;
    facts.targetInGroup = target != nullptr && target != bot && bot->GetGroup() && bot->GetGroup()->IsMember(target->GetGUID());
    facts.targetIsSelf = target != nullptr && target == bot;
    facts.sameMapWithin40 = target && target != bot && target->GetMapId() == bot->GetMapId()
        && bot->GetDistance(target) <= ou::kRitualAlreadyHereYd;
    facts.canEnter = !target || target == bot || !bool(Map::PlayerCannotEnter(bot->GetMapId(), target));
    facts.casters = info ? RitualCasters(bot, info, spellId) : 0;

    ou::RitualVerdict const verdict = ou::JudgeRitual(facts);
    if (!verdict.ok)
    {
        Tell(bot, sender, verdict.code);
        return true;
    }
    if (!facts.casters || facts.casters < 2)
    {
        Tell(bot, sender, "failed template");
        return true;
    }

    bot->SetSelection(target->GetGUID());
    SpellCastResult const result = bot->CastSpell(target, spellId, false);
    if (result != SPELL_CAST_OK)
    {
        Tell(bot, sender, "failed " + std::to_string(std::uint32_t(result)));
        return true;
    }
    Tell(bot, sender, "summoning " + std::string(target->GetName()) + ": " + std::to_string(verdict.more) + " more needed");
    // With the fill off nobody joins the portal by itself: the word itself holds your bots there once the cast is done.
    if (!ritualfill::FillEnabled())
        ritualfill::WantRitualFill(bot, sender);
    return true;
}

// `soulstone [name]`: the core's own item cast (the call a client's use-item packet ends in).
bool HandleSoulstone(Player* bot, Player* sender, std::string const& name)
{
    ou::SoulstoneFacts facts;
    facts.authorized = ritualfill::OwnedBy(bot, sender);
    facts.inRun = TortoiseBots::run::BotInRunningRun(bot);
    facts.warlock = bot->GetClass() == CLASS_WARLOCK;

    Item* item = nullptr;
    std::uint32_t spellId = 0;
    if (facts.warlock)
    {
        std::uint32_t const itemId = TortoiseBots::PickSoulstoneItem(bot->GetLevel(), [bot](std::uint32_t entry)
        {
            return bot->GetItemCount(entry);
        });
        if (itemId)
            item = bot->GetItemByEntry(itemId, ItemSearchLocation::Inventory);
    }
    if (item)
        for (ItemEffectEntry const* effect : item->GetEffects())
            if (effect->SpellID > 0 && effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE)
            {
                spellId = std::uint32_t(effect->SpellID);
                break;
            }
    facts.hasStone = item != nullptr && spellId != 0;
    facts.inCombat = bot->IsInCombat();

    Unit* chosen = nullptr;
    if (!name.empty())
        chosen = FindGroupMember(bot, name);
    else
        chosen = sender->GetSelectedUnit() ? sender->GetSelectedUnit() : sender;
    Player* target = chosen && chosen->GetTypeId() == TYPEID_PLAYER ? chosen->ToPlayer() : nullptr;
    facts.targetExists = chosen != nullptr;
    facts.targetAlive = chosen && chosen->IsAlive();
    facts.targetInGroup = target != nullptr && (target == bot || (bot->GetGroup() && bot->GetGroup()->IsMember(target->GetGUID())));
    facts.inRange = chosen && chosen->GetMapId() == bot->GetMapId() && bot->GetDistance(chosen) <= ou::kSoulstoneYd;
    facts.spellReady = spellId != 0 && bot->GetSpellHistory() && !bot->GetSpellHistory()->HasCooldown(spellId);

    ou::SoulstoneVerdict const verdict = ou::JudgeSoulstone(facts);
    if (!verdict.ok)
    {
        Tell(bot, sender, verdict.code);
        return true;
    }

    SpellCastTargets targets;
    targets.SetUnitTarget(chosen);
    bot->CastItemUseSpell(item, spellId, targets, ObjectGuid::Empty, { 0, 0, 0 });
    Tell(bot, sender, "soulstone on " + std::string(chosen->GetName()));
    return true;
}
}

bool HandleChat(Player* bot, Player* sender, bool party, std::string const& text)
{
    if (!bot || !sender || bot == sender)
        return false;
    if (TortoiseBots::BotMgr::Instance().IsBot(sender->GetGUID()))
        return false;

    // An explicit order from the bot's owner ends its hold, named or the fill's (a bare party order included). Holds exist under
    // both settings, so this runs before the commands switch; the line itself still reaches the engine, which runs the order.
    ou::VerbWord const verb = ou::ParseVerbWord(party, text, bot->GetName());
    if (verb.kind == ou::VerbWord::Kind::Order)
    {
        if (ou::OrderReleasesHold(true, ritualfill::OwnedBy(bot, sender)))
            ritualfill::ReleaseForOrder(bot);
        return false;
    }
    if (!Enabled())
        return false;

    if (verb.kind == ou::VerbWord::Kind::Ritual)
        return HandleRitual(bot, sender, verb.arg);
    if (verb.kind == ou::VerbWord::Kind::Soulstone)
        return HandleSoulstone(bot, sender, verb.arg);

    ou::UseWord const word = ou::ParseObjectWord(party, text, bot->GetName());
    if (!word.claimed)
        return false;
    return HandleUse(bot, sender, party, word);
}
}
}
