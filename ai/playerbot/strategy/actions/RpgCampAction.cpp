#include "playerbot/playerbot.h"
#include "RpgCampAction.h"
#include "playerbot/CampMgr.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/policy/rpg/CampPolicy.h"
#include "host/TbUnitHelpers.h"
#include "Timer.h"
#include "World.h"
#include <ctime>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace ai;

namespace
{
    std::mutex s_greetMutex;
    std::unordered_map<uint32, uint32> s_lastPlayerGreetMs;

    float SnapGroundZ(Player* bot, float x, float y, float z)
    {
        if (Map* map = bot ? bot->GetMap() : nullptr)
        {
            float const floor = GetHeightCompat(map, x, y, z + 5.0f);
            if (floor > INVALID_HEIGHT)
                return floor;
        }
        return z;
    }

    bool IsNightGameTime()
    {
        time_t const gameTime = GameTime::GetGameTime();
        std::tm tmBuf{};
#ifdef _WIN32
        localtime_s(&tmBuf, &gameTime);
#else
        localtime_r(&gameTime, &tmBuf);
#endif
        return TortoiseBots::IsCampNightHour(static_cast<uint32_t>(tmBuf.tm_hour));
    }

    bool HasCookableFood(PlayerbotAI* ai, AiObjectContext* context)
    {
        std::vector<uint32> spellIds = AI_VALUE(std::vector<uint32>, "craft spells");
        for (uint32 spellId : spellIds)
        {
            SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
            if (!info || info->RequiresSpellFocus != 1)
                continue;
            if (AI_VALUE2(bool, "can craft spell", spellId) && AI_VALUE2(bool, "should craft spell", spellId))
                return true;
        }
        return false;
    }

    bool TryCookRawFood(PlayerbotAI* ai, Player* bot, AiObjectContext* context)
    {
        std::vector<uint32> spellIds = AI_VALUE(std::vector<uint32>, "craft spells");
        for (size_t i = spellIds.size(); i > 1; --i)
            std::swap(spellIds[i - 1], spellIds[urand(0, static_cast<uint32>(i - 1))]);
        for (uint32 spellId : spellIds)
        {
            SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
            if (!info || info->RequiresSpellFocus != 1)
                continue;
            if (!AI_VALUE2(bool, "can craft spell", spellId))
                continue;
            if (!AI_VALUE2(bool, "should craft spell", spellId))
                continue;
            if (ai->CastSpell(spellId, bot))
                return true;
        }
        return false;
    }

    void TryGreetNearbyPlayer(PlayerbotAI* ai, Player* bot, AiObjectContext* context,
        PlayerbotAI::CampSessionState& state, uint32 now)
    {
        std::list<ObjectGuid> players = AI_VALUE(std::list<ObjectGuid>, "nearest friendly players");
        Player* target = nullptr;
        for (ObjectGuid const& guid : players)
        {
            Player* candidate = GetPlayerCompat(guid);
            if (!candidate || !candidate->IsInWorld() || !candidate->IsAlive())
                continue;
            if (!ai->IsRealPlayer(candidate))
                continue;
            if (bot->GetDistance(candidate) <= TortoiseBots::CAMP_PLAYER_GREET_RANGE_YD)
            {
                target = candidate;
                break;
            }
        }
        if (!target)
            return;

        uint32 const cooldownMs = sPlayerbotAIConfig.campGreetCooldownSec * 1000;
        uint32 lastPlayerMs = 0;
        uint32 const targetGuid = target->GetGUID().GetCounter();
        {
            std::lock_guard<std::mutex> lock(s_greetMutex);
            auto it = s_lastPlayerGreetMs.find(targetGuid);
            if (it != s_lastPlayerGreetMs.end())
                lastPlayerMs = it->second;
            if (!TortoiseBots::ShouldGreetPlayerAtCamp(now, state.lastGreetMs, lastPlayerMs, cooldownMs))
                return;
            s_lastPlayerGreetMs[targetGuid] = now;
        }

        state.lastGreetMs = now;
        bot->SetFacingTo(GetAngleCompat(bot, target));
        bot->HandleEmoteCommand(urand(0, 1) ? EMOTE_ONESHOT_WAVE : EMOTE_ONESHOT_BOW);
        if (TortoiseBots::ShouldSayCampLine(sPlayerbotAIConfig.campGreetChancePct, urand(0, 99)))
            ai->Say(TortoiseBots::PickCampGreetingLine(urand(0, 999)));
    }
}

bool RpgCampAction::isUseful()
{
    if (!ai || !bot || !bot->IsAlive())
        return false;
    return ai->GetCampState().phase != PlayerbotAI::CampPhase::Idle;
}

bool RpgCampAction::Execute(Event& /*event*/)
{
    PlayerbotAI::CampSessionState& state = ai->GetCampState();
    uint32 const now = WorldTimer::getMSTime();

    if (state.phase == PlayerbotAI::CampPhase::MovingToSpot)
    {
        if (!ai->IsAutonomousCampEligible() || bot->GetMapId() != state.mapId ||
            (!state.isJoiner && sCampMgr.FindNearestActiveCamp(state.mapId, state.x, state.y, state.z,
                TortoiseBots::CAMP_SPOT_DETECT_RANGE_YD, bot->GetGUID().GetCounter())))
        {
            ai->AbandonCamp("spot no longer valid");
            return false;
        }

        TortoiseBots::CampPoint target = state.isJoiner
            ? TortoiseBots::ComputeJoinerSeatPoint(state.x, state.y, state.z, state.orientation)
            : TortoiseBots::CampPoint{ state.x, state.y, state.z, state.orientation };
        target.z = SnapGroundZ(bot, target.x, target.y, target.z);

        float const dist2d = bot->GetDistance2d(target.x, target.y);
        uint64_t const moveElapsedMs = static_cast<uint64_t>(now - state.moveStartedMs);
        if (!TortoiseBots::ShouldFinishCampMove(dist2d, TortoiseBots::CAMP_ARRIVAL_RANGE_YD, moveElapsedMs,
                TortoiseBots::CAMP_MOVE_TIMEOUT_MS))
        {
            if (!MoveTo(state.mapId, target.x, target.y, target.z))
            {
                ai->AbandonCamp("move to spot failed");
                state.cooldownUntilMs = now + TortoiseBots::CAMP_ROLL_RETRY_COOLDOWN_MS;
                return false;
            }
            ai->SetActionDuration(1000);
            return true;
        }

        if (TortoiseBots::HasCampMoveTimedOut(moveElapsedMs, TortoiseBots::CAMP_MOVE_TIMEOUT_MS))
            sLog.outDetail("TortoiseBots: [Camp] %s: MovingToSpot timed out (dist2d=%.1f), continuing from current position.",
                CStrCompat(bot->GetName()), dist2d);

        ai->StopMoving();
        bot->SetFacingTo(target.o);

        if (state.isJoiner)
        {
            bot->HandleEmoteCommand(EMOTE_ONESHOT_WAVE);
            state.phase = PlayerbotAI::CampPhase::Camping;
            state.startedMs = now;
            state.nextEmoteMs = now + 2000;
            state.emoteStep = static_cast<uint8>(TortoiseBots::CampEmoteStep::SitEat);
            sLog.outDetail("TortoiseBots: [Camp] %s: MovingToSpot -> Camping (joiner).", CStrCompat(bot->GetName()));
            ai->SetActionDuration(2000);
            return true;
        }

        state.phase = PlayerbotAI::CampPhase::SettingUp;
        sLog.outDetail("TortoiseBots: [Camp] %s: MovingToSpot -> SettingUp.", CStrCompat(bot->GetName()));
    }

    if (state.phase == PlayerbotAI::CampPhase::SettingUp)
    {
        if (!ai->IsAutonomousCampEligible() || bot->GetMapId() != state.mapId)
        {
            ai->AbandonCamp("setting up precondition failed");
            return false;
        }
        if (!sSpellMgr->GetSpellInfo(TortoiseBots::CAMP_FIRE_SPELL_ID, DIFFICULTY_NONE))
        {
            ai->AbandonCamp("campfire spell missing");
            state.cooldownUntilMs = now + TortoiseBots::CAMP_ROLL_RETRY_COOLDOWN_MS;
            return false;
        }

        bot->SetFacingTo(state.orientation);
        bot->CastSpell(bot, TortoiseBots::CAMP_FIRE_SPELL_ID, true);

        TortoiseBots::ActiveCampInfo info;
        info.botGuid = bot->GetGUID().GetCounter();
        info.mapId = bot->GetMapId();
        info.zoneId = state.zoneId;
        info.x = state.x;
        info.y = state.y;
        info.z = state.z;
        info.orientation = state.orientation;
        info.spotName = state.spotName;
        sCampMgr.SetActiveCamp(info);

        state.startedMs = now;
        state.phase = PlayerbotAI::CampPhase::WaitingFireCast;
        sLog.outDetail("TortoiseBots: [Camp] %s: SettingUp -> WaitingFireCast.", CStrCompat(bot->GetName()));
        ai->SetActionDuration(500);
        return true;
    }

    if (state.phase == PlayerbotAI::CampPhase::WaitingFireCast)
    {
        if (!ai->IsAutonomousCampEligible() || bot->GetMapId() != state.mapId)
        {
            ai->AbandonCamp("ineligible during fire cast");
            return false;
        }

        bool const isCasting = bot->IsNonMeleeSpellCast(false, true, true);
        TortoiseBots::CampCastWaitResult const result = TortoiseBots::EvaluateSpellCastWait(
            isCasting, static_cast<uint64_t>(now - state.startedMs), TortoiseBots::CAMP_FIRE_CAST_TIMEOUT_MS);
        if (result == TortoiseBots::CampCastWaitResult::Wait)
        {
            ai->SetActionDuration(500);
            return true;
        }

        state.phase = PlayerbotAI::CampPhase::MovingToSeat;
        state.moveStartedMs = now;
        sLog.outDetail("TortoiseBots: [Camp] %s: WaitingFireCast -> MovingToSeat.", CStrCompat(bot->GetName()));
        ai->SetActionDuration(500);
        return true;
    }

    if (state.phase == PlayerbotAI::CampPhase::MovingToSeat)
    {
        if (!ai->IsAutonomousCampEligible() || bot->GetMapId() != state.mapId)
        {
            ai->AbandonCamp("ineligible moving to seat");
            return false;
        }

        TortoiseBots::CampPoint seat = TortoiseBots::ComputeOwnerSeatPoint(
            state.x, state.y, state.z, state.orientation);
        seat.z = SnapGroundZ(bot, seat.x, seat.y, seat.z);

        float const dist2d = bot->GetDistance2d(seat.x, seat.y);
        uint64_t const moveElapsedMs = static_cast<uint64_t>(now - state.moveStartedMs);
        if (!TortoiseBots::ShouldFinishCampMove(dist2d, TortoiseBots::CAMP_ARRIVAL_RANGE_YD, moveElapsedMs,
                TortoiseBots::CAMP_MOVE_TIMEOUT_MS))
        {
            if (!MoveTo(state.mapId, seat.x, seat.y, seat.z))
            {
                ai->AbandonCamp("move to seat failed");
                return false;
            }
            ai->SetActionDuration(800);
            return true;
        }

        if (TortoiseBots::HasCampMoveTimedOut(moveElapsedMs, TortoiseBots::CAMP_MOVE_TIMEOUT_MS))
            sLog.outDetail("TortoiseBots: [Camp] %s: MovingToSeat timed out (dist2d=%.1f), continuing from current position.",
                CStrCompat(bot->GetName()), dist2d);

        ai->StopMoving();
        bot->SetFacingTo(seat.o);

        state.phase = PlayerbotAI::CampPhase::Camping;
        state.startedMs = now;
        state.nextEmoteMs = now + 2000;
        state.emoteStep = static_cast<uint8>(TortoiseBots::CampEmoteStep::SitEat);
        sLog.outDetail("TortoiseBots: [Camp] %s: MovingToSeat -> Camping.", CStrCompat(bot->GetName()));
        ai->SetActionDuration(2000);
        return true;
    }

    if (state.phase == PlayerbotAI::CampPhase::Camping)
    {
        uint64_t const elapsedMs = static_cast<uint64_t>(now - state.startedMs);
        uint64_t const sitCapMs = state.stayCapMs ? static_cast<uint64_t>(state.stayCapMs)
                                                  : static_cast<uint64_t>(sPlayerbotAIConfig.campSitDurationSec) * 1000ULL;

        if (TortoiseBots::ShouldAbandonCamp(
                sServerFacade.IsInCombat(bot),
                bot->IsAlive(),
                ai->IsAutonomousCampEligible(),
                bot->GetMapId() == state.mapId,
                elapsedMs,
                sitCapMs))
        {
            char const* reason = "completed";
            if (sServerFacade.IsInCombat(bot))
                reason = "combat";
            else if (!bot->IsAlive())
                reason = "dead";
            else if (!ai->IsAutonomousCampEligible())
                reason = "ineligible";
            else if (bot->GetMapId() != state.mapId)
                reason = "map changed";
            else if (elapsedMs >= sitCapMs)
                reason = "duration cap";

            if (state.isJoiner && bot->IsAlive())
                bot->HandleEmoteCommand(EMOTE_ONESHOT_WAVE);
            ai->AbandonCamp(reason);
            return true;
        }

        TryGreetNearbyPlayer(ai, bot, context, state, now);

        if (bot->IsNonMeleeSpellCast(false, true, true))
        {
            ai->SetActionDuration(500);
            return true;
        }

        if (now >= state.nextEmoteMs)
        {
            bool const isNight = IsNightGameTime();
            auto step = static_cast<TortoiseBots::CampEmoteStep>(state.emoteStep);
            switch (step)
            {
                case TortoiseBots::CampEmoteStep::SitEat:
                    bot->HandleEmoteCommand(EMOTE_ONESHOT_NONE);
                    bot->SetStandState(UNIT_STAND_STATE_SIT);
                    bot->HandleEmoteCommand(EMOTE_ONESHOT_EAT);
                    break;
                case TortoiseBots::CampEmoteStep::Cook:
                    bot->HandleEmoteCommand(EMOTE_ONESHOT_NONE);
                    bot->SetStandState(UNIT_STAND_STATE_STAND);
                    TryCookRawFood(ai, bot, context);
                    break;
                case TortoiseBots::CampEmoteStep::ClassFlavour:
                {
                    bot->HandleEmoteCommand(EMOTE_ONESHOT_NONE);
                    bot->SetStandState(UNIT_STAND_STATE_STAND);
                    Pet* pet = bot->GetPet();
                    bool const hasPet = pet && pet->IsAlive();
                    TortoiseBots::CampFlavourSpec const spec = TortoiseBots::PickCampFlavourAction(
                        bot->GetClass(),
                        static_cast<uint32_t>(bot->GetHealthPct()),
                        hasPet,
                        urand(0, 99));
                    if (spec.spellId != 0 && sSpellMgr->GetSpellInfo(spec.spellId, DIFFICULTY_NONE))
                        bot->CastSpell(bot, spec.spellId, true);
                    if (spec.emoteId != 0)
                        bot->HandleEmoteCommand(static_cast<Emote>(spec.emoteId));
                    if (spec.petRest && hasPet)
                        pet->SetStandState(UNIT_STAND_STATE_SLEEP);
                    break;
                }
                case TortoiseBots::CampEmoteStep::Dance:
                    bot->SetStandState(UNIT_STAND_STATE_STAND);
                    bot->HandleEmoteCommand(EMOTE_STATE_DANCE);
                    break;
                case TortoiseBots::CampEmoteStep::Sleep:
                    bot->SetStandState(UNIT_STAND_STATE_STAND);
                    bot->HandleEmoteCommand(EMOTE_STATE_SLEEP);
                    break;
            }
            bool const canCook = !state.isJoiner && HasCookableFood(ai, context);
            state.emoteStep = static_cast<uint8>(TortoiseBots::NextCampEmoteStep(step, canCook, isNight));
            state.nextEmoteMs = now + TortoiseBots::CAMP_EMOTE_ROTATE_MS;
        }

        ai->SetActionDuration(2000);
        return true;
    }

    return false;
}
