// The ready check's host half: the answer packet, the readiness report, and the entry point `.bot action ready` / the
// addon's ready button share with the incoming check's engine action.
//
// The core-only half compiles into both builds (the command surface exists without the engine and refuses with a
// reason). The engine half is behind TORTOISEBOTS_SLICE1, the same split as host/TbCc.cpp.
#include "host/TbReadyCheck.h"

#include <array>
#include <string>
#include <utility>

#include "Group.h"
#include "Language.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "PartyPackets.h"

#include "TbBotSession.h"

namespace TortoiseBots
{
namespace readycheck
{
bool Report(Player* bot, Player* requester, Facts const& facts)
{
    // A bot's own session has no socket, so the whisper goes to the requester's session; a bot requester (a commander
    // bot, say) is not told.
    if (!bot || !bot->IsInWorld() || !requester || requester == bot || !requester->GetSession() ||
        requester->GetSession()->IsBot())
        return false;
    bot->Whisper(ReportLine(facts), LANG_UNIVERSAL, requester);
    return true;
}

bool Defer(Player* bot, Check const& check)
{
    if (!bot || !check.serial)
        return false;
    auto* session = dynamic_cast<TortoiseBots::BotSession*>(bot->GetSession());
    return session && session->DeferReadyCheckStart(check.serial);
}

Outcome Answer(Player* bot, Player* requester, Facts const& facts, Limits const& limits, Check const& check,
    bool report)
{
    Outcome out;
    Verdict const verdict = Judge(facts, limits);
    out.ready = verdict.ready;
    out.failed = verdict.failed;
    out.reason = ReasonOf(verdict.failed);

    if (!bot || !bot->IsInWorld())
        return out;

    WorldSession* session = bot->GetSession();
    auto* botSession = dynamic_cast<TortoiseBots::BotSession*>(session);
    Group* group = GroupOf(bot, check.partyIndex);

    // An incoming check's event can wait in the engine's queue behind another action, and the bot can leave the party
    // or the check end in that time. The answer is for the exact check the event was raised from: the session must
    // still hold that start (it is consumed here, so one check gets one answer) and the bot must still be in that
    // party with a check running. Anything else is a stale event: nothing is reported and nothing is answered.
    if (check.serial)
    {
        bool const held = botSession && botSession->ConsumeReadyCheckStart(check.serial);
        if (!held || !group || group->GetGUID() != check.party || !group->IsReadyCheckStarted())
            return out;
        // The report goes to the player who started the check, and only while that player is still in the party.
        if (!requester || !group->IsMember(requester->GetGUID()))
            requester = nullptr;
    }
    else if (botSession && group)
    {
        // A manual order answers the check running in the bot's group. The automatic answer still waiting for that same
        // check is retired here, or it would vote a second time: the core broadcasts every response while a check stays
        // open, and that later vote judges from a different requester than the player's order did. The other group
        // category's check keeps waiting.
        botSession->ConsumeReadyCheckCategory(uint8_t(group->GetGroupCategory()));
    }

    // TB whispers the report to the requester (ReportReadiness -> TellPlayer).
    if (report)
        out.reported = Report(bot, requester, facts);

    // The answer, in the shape the core's reader expects (ReadyCheckResponseClient::Read) and through the handler a
    // client's CMSG_READY_CHECK_RESPONSE lands in (WorldSession::HandleReadyCheckResponseOpcode). No running check means
    // the core drops it on its own (Group::SetMemberReadyCheck), so `answered` names only the real case.
    if (group && session && group->IsReadyCheckStarted())
    {
        std::array<uint8_t, 2> const payload = AnswerPayload(verdict.ready, uint8_t(group->GetGroupCategory()));
        WorldPacket packet(CMSG_READY_CHECK_RESPONSE);
        packet.append(payload.data(), payload.size());
        WorldPackets::Party::ReadyCheckResponseClient response(std::move(packet));
        response.Read();
        session->HandleReadyCheckResponseOpcode(response);
        out.answered = true;
    }

    return out;
}

Outcome Reply(Player* bot, Facts const& facts, Limits const& limits)
{
    Outcome out;
    if (!bot || !bot->IsInWorld())
        return out;
    auto* session = dynamic_cast<TortoiseBots::BotSession*>(bot->GetSession());
    if (!session)
        return out;

    ReadyCheckStart start;
    uint64_t serial = 0;
    while (session->PeekDeferredReadyCheckStart(start, serial))
    {
        Group* group = GroupOf(bot, start.partyIndex);
        // A start whose check ended (or whose party the bot left) can never be answered: drop it and take the next.
        if (!group || group->GetGUID() != start.party || !group->IsReadyCheckStarted())
        {
            session->ConsumeReadyCheckStart(serial);
            continue;
        }
        Check check;
        check.partyIndex = start.partyIndex;
        check.party = start.party;
        check.initiator = start.initiator;
        check.serial = serial;
        // Each held check is judged from its own initiator, the player Answer would have reported to.
        Player* requester = start.initiator.IsEmpty() ? nullptr : ObjectAccessor::FindConnectedPlayer(start.initiator);
        if (requester && !group->IsMember(start.initiator))
            requester = nullptr;
        Facts checkFacts = facts;
        FillRequester(checkFacts, bot, requester);
        Outcome const one = Answer(bot, requester, checkFacts, limits, check, false);
        out.reported = out.reported || one.reported;
        out.answered = out.answered || one.answered;
        out.ready = one.ready;
        out.failed = one.failed;
        out.reason = one.reason;
    }
    return out;
}

} // namespace readycheck
} // namespace TortoiseBots

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbCoreGlue.h"

#include "playerbot/PlayerbotAI.h"
#include "PlayerbotAIStorage.h"

namespace TortoiseBots
{
namespace readycheck
{
bool Run(Player* bot, Player* requester, std::string& code, std::string& detail)
{
    code.clear();
    detail.clear();
    if (!bot || !bot->IsInWorld())
    {
        code = "not-found";
        detail = "That bot is not in the world.";
        return false;
    }
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot->GetGUID());
    if (!ai || ai->GetBot() != bot || !ai->GetAiObjectContext())
    {
        code = "no-engine";
        detail = "The bot has no brain right now: the engine is off for it or its brain is still loading.";
        return false;
    }
    // The same action the incoming check fires (the engine's "ready check" action). The source is the player's word, so
    // .bot why files it as an order; the owner is the requester, which the action reports readiness to.
    if (!ai->DoSpecificAction("ready check", ai::Event("ready", std::string(), requester), true))
    {
        code = "failed";
        detail = "The readiness check did not run.";
        return false;
    }
    return true;
}
} // namespace readycheck
} // namespace TortoiseBots

#else

namespace TortoiseBots
{
namespace readycheck
{
bool Run(Player* /*bot*/, Player* /*requester*/, std::string& code, std::string& detail)
{
    code = "engine-not-built";
    detail = "The bot engine is not built into this server.";
    return false;
}
} // namespace readycheck
} // namespace TortoiseBots

#endif
