// The text-emote hook's body (see host/TbEmoteIn.h). Compiled in both builds: without the engine no bot has a brain and
// engine::RaiseTrigger answers false, so the hook is inert.
#include "host/TbEmoteIn.h"

#include "host/TbEngineBrain.h"
#include "TbBotMgr.h"

#include "ObjectAccessor.h"
#include "Opcodes.h"
#include "Player.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"

namespace TortoiseBots
{
namespace emotein
{
void OnTextEmote(Player* actor, uint32_t textEmote, uint32_t soundIndex, ObjectGuid const& target)
{
    if (!engine::Built() || !actor || target.IsEmpty() || !target.IsPlayer())
        return;
    if (BotManager::Instance().IsBot(actor->GetGUID()))
        return;
    if (!BotManager::Instance().IsBot(target))
        return;

    Player* bot = ObjectAccessor::FindPlayer(target);
    if (!bot || bot == actor || !bot->IsInWorld() || !bot->IsAlive())
        return;
    if (!actor->IsWithinDistInMap(bot, sWorld->getFloatConfig(CONFIG_LISTEN_RANGE_TEXTEMOTE)))
        return;

    // STextEmote::Write (ForeverCore src/server/game/Server/Packets/ChatPackets.cpp): SourceGUID, SourceAccountGUID,
    // EmoteID, SoundIndex, TargetGUID. The engine's emote action reads this order.
    WorldPacket packet(SMSG_TEXT_EMOTE);
    packet << actor->GetGUID();
    packet << actor->GetSession()->GetAccountGUID();
    packet << int32_t(textEmote);
    packet << int32_t(soundIndex);
    packet << target;
    engine::RaiseTrigger(bot, "receive text emote", packet);
}
}
}
