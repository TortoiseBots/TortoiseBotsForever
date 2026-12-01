#include "playerbot/playerbot.h"
#include "CastCustomSpellAction.h"

#include "playerbot/CastRequestPolicy.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/strategy/ItemVisitors.h"
#include "forever/src/host/TbSpellTargetingPure.h"

#include "GameObject.h"

#include <algorithm>

using namespace ai;

namespace
{
    // The rpg step has already faced and selected its target before it runs the action; a direct call still names the
    // object in the event, as the legacy rows did.
    void ResolveRoleplayTarget(PlayerbotAI* ai, Player* bot, Player* requester, std::string const& name,
        Unit*& unit, GameObject*& go)
    {
        unit = nullptr;
        go = nullptr;

        for (ObjectGuid const& guid : ChatHelper::parseGameobjects(name))
            if ((unit = ai->GetUnit(guid)) || (go = ai->GetGameObject(guid)))
                return;

        ObjectGuid const selection = bot->GetTarget();
        if (!selection.IsEmpty())
            if ((unit = ai->GetUnit(selection)) || (go = ai->GetGameObject(selection)))
                return;

        if (requester && !requester->GetTarget().IsEmpty())
            unit = ai->GetUnit(requester->GetTarget());
    }

    // A generic craft must not eat reagents a guild order is waiting for.
    bool SpellEatsGuildOrderStock(Player* bot, SpellInfo const* info)
    {
        if (!bot->GetGuildId() || !info)
            return false;

        for (uint8 i = 0; i < MAX_SPELL_REAGENTS; ++i)
            if (info->ReagentCount[i] > 0 && info->Reagent[i] &&
                GuildOrderConsumesItem(bot, uint32(info->Reagent[i])))
                return true;

        return false;
    }
}

// The `cast` the two `.bot service` paths and the whisper word run. It takes
// a spell id (or a name the bot knows) and one cast attempt, through the same
// PlayerbotAI::CastSpell the addon's service verb uses, so both surfaces share
// the game's own checks: known spell, cooldown, global cooldown and a cast
// already running. A `.bot service` cast always lands on the bot itself; a
// whisper follows the caller's target.
bool CastCustomSpellAction::Execute(Event& event)
{
    if (!bot || !bot->IsInWorld())
        return false;

    std::string const qualifier = getQualifier();
    std::string const word = castreq::SpellWord(qualifier.empty() ? event.GetParam() : qualifier);
    if (word.empty())
        return false;

    uint32 spellId = castreq::SpellIdWord(word);
    if (!spellId)
        spellId = AI_VALUE2(uint32, "spell id", word);
    if (!spellId)
        return false;

    if (!bot->IsAlive())
        return false;

    Unit* target = nullptr;
    if (!castreq::CastsOnSelf(event.getSource()))
    {
        Player* requester = event.GetOwner();
        if (requester && !requester->GetTarget().IsEmpty())
            target = ai->GetUnit(requester->GetTarget());
        if (!target)
            target = GetTarget();
    }
    if (!target)
        target = bot;

    // Stand and stop before the attempt: the game refuses a moving cast, and a
    // seated bot (drinking) stands up and loses its one attempt.
    if (bot->isMoving())
        ai->StopMoving();
    if (bot->GetStandState() != UNIT_STAND_STATE_STAND)
        bot->SetStandState(UNIT_STAND_STATE_STAND);

    return ai->CastSpell(spellId, target);
}

// The town role-play cast: one random spell the bot knows, chosen from the ones the game lets it cast on the unit
// or object the rpg step picked, else on itself.
bool CastRandomSpellAction::Execute(Event& event)
{
    if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->IsInCombat())
        return false;

    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();

    Unit* unit = nullptr;
    GameObject* go = nullptr;
    ResolveRoleplayTarget(ai, bot, requester, event.GetParam(), unit, go);

    struct Candidate
    {
        uint32 spellId;
        uint32 priority;
        WorldObject* target;
    };

    std::vector<Candidate> candidates;
    for (auto const& known : GetSpellList())
    {
        uint32 const spellId = known.first;
        SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
        if (!pSpellInfo || !AcceptSpell(pSpellInfo))
            continue;

        uint32 const priority = GetSpellPriority(pSpellInfo);
        if (!priority)
            continue;

        // A unit and the bot itself pass the core's target gate, which refuses a harmful spell on a friendly target.
        // A ground cast has no such gate, so the role-play row never aims a harmful one at a town object.
        if (unit && ai->CanCastSpell(spellId, unit, 0))
            candidates.push_back({ spellId, priority, unit });

        if (go && !TortoiseBots::spelltarget::TargetsEnemy(spellId, pSpellInfo->IsPositive()) &&
            ai->CanCastSpell(spellId, go->GetPositionX(), go->GetPositionY(), go->GetPositionZ(), 0))
            candidates.push_back({ spellId, priority, go });

        Item* item = nullptr;
        if (pSpellInfo->Targets & TARGET_FLAG_ITEM)
            item = AI_VALUE2(Item*, "item for spell", pSpellInfo->Id);

        if (ai->CanCastSpell(spellId, bot, 0, true, item))
            candidates.push_back({ spellId, priority, bot });
    }

    if (candidates.empty())
        return false;

    // Mixed priorities keep the best quarter; a single-priority list (the default here) is picked from whole.
    bool const allTheSame = std::all_of(candidates.begin(), candidates.end(),
        [&](Candidate const& candidate) { return candidate.priority == candidates.front().priority; });

    if (!allTheSame)
        std::sort(candidates.begin(), candidates.end(),
            [](Candidate const& first, Candidate const& second) { return first.priority > second.priority; });

    uint32 bound = uint32(candidates.size() - 1);
    if (!allTheSame)
        bound = std::min<uint32>(bound / 4, 10);

    Candidate const& pick = candidates[urand(0, bound)];
    return castSpell(pick.spellId, pick.target, requester);
}

bool CastRandomSpellAction::castSpell(uint32 spellId, WorldObject* wo, Player* /*requester*/)
{
    SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!pSpellInfo)
        return false;

    uint32 spellDuration = sPlayerbotAIConfig.globalCoolDown;
    bool executed = false;

    Item* spellItem = AI_VALUE2(Item*, "item for spell", spellId);
    if (spellItem)
        executed = ai->CastSpell(spellId, bot, spellItem, false, &spellDuration);

    if (!executed && wo)
    {
        if (pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
            executed = ai->CastSpell(spellId, wo->GetPositionX(), wo->GetPositionY(), wo->GetPositionZ(), nullptr, false, &spellDuration);
        else if (Unit* targetUnit = wo->ToUnit())
            executed = ai->CastSpell(spellId, targetUnit, nullptr, false, &spellDuration);
        else if (GameObject* targetGo = wo->ToGameObject())
            executed = ai->CastSpell(spellId, targetGo, nullptr, false, &spellDuration);
        else
            executed = ai->CastSpell(spellId, wo->GetPositionX(), wo->GetPositionY(), wo->GetPositionZ(), nullptr, false, &spellDuration);
    }

    if (!executed)
        executed = ai->CastSpell(spellId, bot, nullptr, false, &spellDuration);

    if (executed)
        SetDuration(spellDuration);

    return executed;
}

// The town role-play craft: one recipe the bot can pay for and still wants, at the bench the rpg step picked when the
// recipe needs one. The core finds the matching spell focus itself, so the cast lands on the bot.
bool CraftRandomItemAction::Execute(Event& event)
{
    if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->IsInCombat())
        return false;

    std::vector<uint32> spellIds = AI_VALUE(std::vector<uint32>, "craft spells");
    if (spellIds.empty())
        return false;

    GameObject* focus = nullptr;
    for (ObjectGuid const& guid : ChatHelper::parseGameobjects(event.GetParam()))
        if ((focus = ai->GetGameObject(guid)))
            break;

    if (!focus)
    {
        ObjectGuid const selection = bot->GetTarget();
        if (!selection.IsEmpty())
            focus = ai->GetGameObject(selection);
    }

    uint32 const first = urand(0, uint32(spellIds.size() - 1));
    for (size_t step = 0; step < spellIds.size(); ++step)
    {
        uint32 const spellId = spellIds[(first + step) % spellIds.size()];
        SpellInfo const* pSpellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
        if (!pSpellInfo)
            continue;

        GameObjectTemplate const* templateInfo = focus ? focus->GetGOInfo() : nullptr;
        bool const targetIsFocus = templateInfo && templateInfo->type == GAMEOBJECT_TYPE_SPELL_FOCUS;

        if (!rpgtown::CraftFitsTarget(pSpellInfo->RequiresSpellFocus != 0, pSpellInfo->RequiresSpellFocus,
                targetIsFocus, targetIsFocus ? templateInfo->spellFocus.spellFocusType : 0,
                AI_VALUE2(bool, "can craft spell", spellId), AI_VALUE2(bool, "should craft spell", spellId),
                SpellEatsGuildOrderStock(bot, pSpellInfo)))
            continue;

        uint32 spellDuration = sPlayerbotAIConfig.globalCoolDown;

        // The core refuses a moving or seated cast; a craft is a full cast, so stand still for it.
        if (bot->isMoving())
            ai->StopMoving();
        if (bot->GetStandState() != UNIT_STAND_STATE_STAND)
            bot->SetStandState(UNIT_STAND_STATE_STAND);

        if (!ai->CastSpell(spellId, bot, nullptr, false, &spellDuration))
            continue;

        SetDuration(spellDuration);
        return true;
    }

    return false;
}
