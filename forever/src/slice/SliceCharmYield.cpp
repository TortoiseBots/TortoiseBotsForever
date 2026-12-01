// The charmed-ally hold (AiPlayerbot.DungeonRunCharmYield): while a creature charms a group member the core turns that
// member hostile for the duration, so the bot's own area blast or bolt would kill it. This is the veto the always-on
// "avoid aoe" strategy carries (CharmedAllyHoldMultiplier); the pure reach rules are in playerbot/CharmYieldPolicy.h.
// Every bot carries the multiplier, so the key alone decides on any map, with no boss row.

#include "playerbot/playerbot.h"
#include "playerbot/CharmYieldPolicy.h"
#include "playerbot/GroupMembers.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/policy/combat/AoeOffPolicy.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/strategy/actions/BossTacticsActions.h"
#include "playerbot/strategy/actions/EnemyAreaSpell.h"
#include "playerbot/strategy/actions/GenericSpellActions.h"
#include "SpellMgr.h"

using namespace ai;

namespace
{
// Whether the action damages enemies in an area: the threat mark, the shared action-name set (the thrown consumables,
// the class blasts the mark misses) or the spell's own shape (IsEnemyAreaSpell: every effect enumerating enemy units in
// an area, chains included).
bool IsAreaDamageAction(PlayerbotAI* ai, Action* action)
{
    if (!action)
        return false;
    // Heals and the melee sibling of the attacker debuff carry ACTION_THREAT_AOE (GenericSpellActions.h) but hit no
    // area: the same early returns FocusMultiplier makes before it reads the mark.
    if (dynamic_cast<CastHealingSpellAction*>(action) != nullptr)
        return false;
    if (dynamic_cast<CastMeleeDebuffSpellOnAttackerAction*>(action) != nullptr)
        return false;
    if (action->GetThreatType() == ActionThreatType::ACTION_THREAT_AOE)
        return true;
    if (IsAreaSpellAction(action->GetName()))
        return true;
    CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action);
    if (!cast)
        return false;
    AiObjectContext* context = ai->GetAiObjectContext();
    uint32 const spellId = AI_VALUE2(uint32, "spell id", cast->GetSpellName());
    return IsEnemyAreaSpell(sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE));
}

// A buff that turns the bot's own swings into an area: Sweeping Strikes and Blade Flurry copy each melee hit onto
// nearby enemies, so a held member in melee reach is damaged without the action looking like an area cast.
bool IsCleaveToggleAction(Action* action)
{
    if (!action)
        return false;
    std::string const& name = action->GetName();
    return name == "sweeping strikes" || name == "blade flurry";
}

// Whether a single-target action hurts the unit it names: an attack (a swing, an assist, a taunt, a wand shot) or a
// cast at a hostile pick (damage, interrupt, stun, silence, CC). Heals, buffs, cures and protection cast on a party
// member are not harm: their target names are "party member ..." or "self target", and healing the charmed member
// stays allowed.
bool IsHarmfulTargetedAction(Action* action)
{
    if (!action)
        return false;
    if (dynamic_cast<CastHealingSpellAction*>(action) != nullptr ||
        dynamic_cast<CastBuffSpellAction*>(action) != nullptr)
        return false;
    std::string const targetName = action->GetTargetName();
    if (targetName == "self target" || targetName.compare(0, 12, "party member") == 0)
        return false;
    return dynamic_cast<AttackAction*>(action) != nullptr ||
           dynamic_cast<CastSpellAction*>(action) != nullptr;
}

// The creature-charmed members of the bot's group, read once per AI update: the hold multiplier asks for every action
// the engine weighs, and the roster cannot change inside one update. Aura-free by design (GetCharmerGUID only): an
// aura walk here would run for every action of every bot.
constexpr std::size_t kCharmedAllyMax = 40; // a raid's member slots
struct CharmedAllyCache
{
    PlayerbotAI* ai = nullptr;
    Player* bot = nullptr;
    uint32 tick = 0;
    bool valid = false;
    std::size_t count = 0;
    Player* members[kCharmedAllyMax] = {};
};
thread_local CharmedAllyCache t_charmedAllies;

const CharmedAllyCache& CharmedAllies(PlayerbotAI* ai, Player* bot)
{
    uint32 const tick = ai->UpdateTick();
    if (t_charmedAllies.valid && t_charmedAllies.ai == ai && t_charmedAllies.bot == bot &&
        t_charmedAllies.tick == tick)
        return t_charmedAllies;
    t_charmedAllies = CharmedAllyCache();
    t_charmedAllies.ai = ai;
    t_charmedAllies.bot = bot;
    t_charmedAllies.tick = tick;
    t_charmedAllies.valid = true;
    Group* group = bot ? bot->GetGroup() : nullptr;
    if (!group)
        return t_charmedAllies;
    for (Player* member : LiveGroupMembers(group))
    {
        if (t_charmedAllies.count >= kCharmedAllyMax)
            break;
        if (!member || member == bot)
            continue;
        ObjectGuid const charmer = member->GetCharmerGUID();
        // A player charmer is the core's business (it installs its own AI); only a creature's charm leaves the bot's
        // own AI running beside the charmer's control.
        if (charmer.IsEmpty() || charmer.IsPlayer())
            continue;
        t_charmedAllies.members[t_charmedAllies.count++] = member;
    }
    return t_charmedAllies;
}

// Whether this action stands down because a creature-charmed group member would take it: a hostile ally is healable
// damage for the duration, while an ally's blast or bolt on it is not. A single-target attack, damage, interrupt or CC
// cast aimed at the member is refused by identity. An area action (class area damage, thrown explosives, a tank area
// such as Thunder Clap, the Sweeping Strikes and Blade Flurry toggles) is judged by reach: a self-centred blast has no
// point but the bot; anything else is judged at its target, and an action with nothing picked yet from the bot, the
// conservative side.
bool CharmedAllyVeto(PlayerbotAI* ai, Player* bot, Action* action)
{
    if (!sPlayerbotAIConfig.dungeonRunCharmYield || !action || !ai || !bot)
        return false;
    const CharmedAllyCache& charmed = CharmedAllies(ai, bot);
    if (charmed.count == 0)
        return false;
    bool const cleave = IsCleaveToggleAction(action);
    bool const area = !cleave && IsAreaDamageAction(ai, action);
    if (!cleave && !area)
    {
        if (!IsHarmfulTargetedAction(action))
            return false;
        Unit* const aimed = action->GetTarget();
        if (!aimed)
            return false;
        for (std::size_t i = 0; i < charmed.count; ++i)
            if (charmed.members[i] == aimed)
                return CharmedAllyVetoes(true, false, true);
        return false;
    }
    Unit* const point = cleave ? nullptr : action->GetTarget();
    bool const selfCentred = !point || point == bot || action->GetTargetName() == "self target";
    for (std::size_t i = 0; i < charmed.count; ++i)
    {
        Player* const member = charmed.members[i];
        float const toPoint = selfCentred ? 0.0f : point->GetDistance(member);
        if (CharmedAllyVetoes(true, CharmedAllyInArea(toPoint, bot->GetDistance(member), selfCentred), false))
            return true;
    }
    return false;
}
}

namespace ai
{
float CharmedAllyHoldMultiplier::GetValue(Action* action)
{
    return CharmedAllyVeto(ai, bot, action) ? 0.0f : 1.0f;
}
}
