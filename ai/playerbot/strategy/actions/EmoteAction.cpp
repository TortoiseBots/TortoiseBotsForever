
#include "playerbot/playerbot.h"
#include "EmoteAction.h"
#include "playerbot/PlayerbotTextMgr.h"

#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "host/TbPoolHelpers.h"
#include "host/TbTextEmote.h"
using namespace ai;

std::map<std::string, uint32> EmoteActionBase::emotes;
std::map<std::string, uint32> EmoteActionBase::textEmotes;
char *strstri(const char *haystack, const char *needle);

EmoteActionBase::EmoteActionBase(PlayerbotAI* ai, std::string name) : Action(ai, name)
{
    if (emotes.empty()) InitEmotes();
}

EmoteAction::EmoteAction(PlayerbotAI* ai) : EmoteActionBase(ai, "emote"), Qualified()
{
}

void EmoteActionBase::InitEmotes()
{
    emotes["dance"] = EMOTE_ONESHOT_DANCE;
    emotes["drown"] = EMOTE_ONESHOT_DROWN;
    emotes["land"] = EMOTE_ONESHOT_LAND;
    emotes["liftoff"] = EMOTE_ONESHOT_LIFTOFF;
    emotes["loot"] = EMOTE_ONESHOT_LOOT;
    emotes["no"] = EMOTE_ONESHOT_NO;
    emotes["roar"] = EMOTE_STATE_ROAR;
    emotes["salute"] = EMOTE_ONESHOT_SALUTE;
    emotes["stomp"] = EMOTE_ONESHOT_STOMP;
    emotes["train"] = EMOTE_ONESHOT_TRAIN;
    emotes["yes"] = EMOTE_ONESHOT_YES;
    emotes["applaud"] = EMOTE_ONESHOT_APPLAUD;
    emotes["beg"] = EMOTE_ONESHOT_BEG;
    emotes["bow"] = EMOTE_ONESHOT_BOW;
    emotes["cheer"] = EMOTE_ONESHOT_CHEER;
    emotes["chicken"] = EMOTE_ONESHOT_CHICKEN;
    emotes["cry"] = EMOTE_ONESHOT_CRY;
    emotes["dance"] = EMOTE_STATE_DANCE;
    emotes["eat"] = EMOTE_ONESHOT_EAT;
    emotes["exclamation"] = EMOTE_ONESHOT_EXCLAMATION;
    emotes["flex"] = EMOTE_ONESHOT_FLEX;
    emotes["kick"] = EMOTE_ONESHOT_KICK;
    emotes["kiss"] = EMOTE_ONESHOT_KISS;
    emotes["kneel"] = EMOTE_ONESHOT_KNEEL;
    emotes["laugh"] = EMOTE_ONESHOT_LAUGH;
    emotes["point"] = EMOTE_ONESHOT_POINT;
    emotes["question"] = EMOTE_ONESHOT_QUESTION;
    emotes["ready1h"] = EMOTE_ONESHOT_READY1H;
    emotes["roar"] = EMOTE_ONESHOT_ROAR;
    emotes["rude"] = EMOTE_ONESHOT_RUDE;
    emotes["shout"] = EMOTE_ONESHOT_SHOUT;
    emotes["shy"] = EMOTE_ONESHOT_SHY;
    emotes["sleep"] = EMOTE_STATE_SLEEP;
    emotes["talk"] = EMOTE_ONESHOT_TALK;
    emotes["wave"] = EMOTE_ONESHOT_WAVE;
    emotes["wound"] = EMOTE_ONESHOT_WOUND;

    textEmotes["bored"] = TEXT_EMOTE_BORED;
    textEmotes["bye"] = TEXT_EMOTE_BYE;
    textEmotes["cheer"] = TEXT_EMOTE_CHEER;
    textEmotes["congratulate"] = TEXT_EMOTE_CONGRATULATE;
    textEmotes["hello"] = TEXT_EMOTE_HELLO;
    textEmotes["no"] = TEXT_EMOTE_NO;
    textEmotes["nod"] = TEXT_EMOTE_NOD; // yes
    textEmotes["sigh"] = TEXT_EMOTE_SIGH;
    textEmotes["thank"] = TEXT_EMOTE_THANK;
    textEmotes["welcome"] = TEXT_EMOTE_WELCOME; // you are welcome
    textEmotes["whistle"] = TEXT_EMOTE_WHISTLE;
    textEmotes["yawn"] = TEXT_EMOTE_YAWN;
    textEmotes["oom"] = 323;
    textEmotes["follow"] = 324;
    textEmotes["wait"] = 325;
    textEmotes["healme"] = 326;
    textEmotes["openfire"] = 327;
    textEmotes["helpme"] = 303;
    textEmotes["flee"] = 306;
    textEmotes["danger"] = 304;
    textEmotes["charge"] = 305;
    textEmotes["help"] = 307;
    textEmotes["train"] = 264;
    textEmotes["joke"] = TEXT_EMOTE_JOKE;
    textEmotes["silly"] = TEXT_EMOTE_JOKE;
    textEmotes["anecdote"] = TEXT_EMOTE_JOKE;
    textEmotes["cry"] = TEXT_EMOTE_CRY;
    textEmotes["jk"] = TEXT_EMOTE_JK;
    textEmotes["introduce"] = TEXT_EMOTE_INTRODUCE;
    textEmotes["hug"] = TEXT_EMOTE_HUG;
    textEmotes["kneel"] = TEXT_EMOTE_KNEEL;
    textEmotes["kiss"] = TEXT_EMOTE_KISS;
    textEmotes["point"] = TEXT_EMOTE_POINT;
    textEmotes["roar"] = TEXT_EMOTE_ROAR;
    textEmotes["rude"] = TEXT_EMOTE_RUDE;
    textEmotes["chicken"] = TEXT_EMOTE_CHICKEN;
    textEmotes["flirt"] = TEXT_EMOTE_FLIRT;
}

bool EmoteActionBase::Emote(Unit* target, uint32 type, bool textEmote)
{
    if (target && !sServerFacade.isInFront(bot, target, sPlayerbotAIConfig.sightDistance, M_PI_F))
        sServerFacade.SetFacingTo(bot, target);

    ObjectGuid oldSelection = bot->GetTarget();
    if (target)
    {
        bot->SetSelection(target->GetGUID());
        Player* player = dynamic_cast<Player*>(target);
        if (player && PlayerbotAIStorage::Instance().GetAI(player) && !sServerFacade.isInFront(player, bot, sPlayerbotAIConfig.sightDistance, M_PI_F))
            sServerFacade.SetFacingTo(player, bot);
    }

    if (textEmote)
    {
        uint32 variant = urand(0, GetNumberOfEmoteVariants((TextEmotes)type, bot->GetRace(), bot->GetGender()) - 1);
        ObjectGuid const selection = bot->GetTarget();
        tbhost::chat::SendTextEmote(bot, type, (!selection.IsEmpty() && urand(0, 1)) ? selection : ObjectGuid());
    }
    else
        bot->HandleEmoteCommand((::Emote)type);

    if (!oldSelection.IsEmpty())
        bot->SetSelection(oldSelection);

    return true;
}

Unit* EmoteActionBase::GetTarget()
{
    Unit* target = NULL;

    std::list<ObjectGuid> nfp = *context->GetValue<std::list<ObjectGuid> >("nearest friendly players");
    std::vector<Unit*> targets;
    for (std::list<ObjectGuid>::iterator i = nfp.begin(); i != nfp.end(); ++i)
    {
        Unit* unit = ai->GetUnit(*i);
        // Emotes are aimed at real players. Aiming one at another pool bot is
        // invisible to any human, and with hundreds of bots in one zone the two
        // sides emote at each other forever.
        if (unit && !TortoiseBots::BotManager::Instance().IsBot(unit->GetGUID()) &&
            sServerFacade.GetDistance2d(bot, unit) < sPlayerbotAIConfig.tooCloseDistance)
            targets.push_back(unit);
    }

    if (!targets.empty())
        target = targets[urand(0, targets.size() - 1)];

    return target;
}

bool EmoteActionBase::ReceiveEmote(Player* requester, Player* source, uint32 emote)
{
    uint32 emoteId = 0;
    uint32 textEmote = 0;
    switch (emote)
    {
    case TEXT_EMOTE_BONK:
        emoteId = EMOTE_ONESHOT_CRY;
        textEmote = TEXT_EMOTE_CRY;
        break;
    case TEXT_EMOTE_SALUTE:
        emoteId = EMOTE_ONESHOT_SALUTE;
        textEmote = TEXT_EMOTE_SALUTE;
        break;
    case 325:
        if (requester == source)
        {
            ai->ChangeStrategy("-follow,+stay", BotState::BOT_STATE_NON_COMBAT);
            ai->TellPlayerNoFacing(requester, "Fine.. I'll stay right here..", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }
        break;
    case TEXT_EMOTE_BECKON:
    case 324:
        if (requester == source)
        {
            ai->ChangeStrategy("+follow", BotState::BOT_STATE_NON_COMBAT);
            ai->TellPlayerNoFacing(requester, "Wherever you go, I'll follow..", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
        }
        break;
    case TEXT_EMOTE_WAVE:
    case TEXT_EMOTE_GREET:
    case TEXT_EMOTE_HAIL:
    case TEXT_EMOTE_HELLO:
    case TEXT_EMOTE_WELCOME:
    case TEXT_EMOTE_INTRODUCE:
        emoteId = EMOTE_ONESHOT_WAVE;
        textEmote = TEXT_EMOTE_HELLO;
        break;
    case TEXT_EMOTE_DANCE:
        emoteId = EMOTE_ONESHOT_DANCE;
        textEmote = TEXT_EMOTE_DANCE;
        break;
    case TEXT_EMOTE_FLIRT:
    case TEXT_EMOTE_KISS:
    case TEXT_EMOTE_HUG:
    case TEXT_EMOTE_BLUSH:
    case TEXT_EMOTE_SMILE:
    case TEXT_EMOTE_LOVE:
        //case TEXTEMOTE_HOLDHAND:
        emoteId = EMOTE_ONESHOT_SHY;
        textEmote = TEXT_EMOTE_SHY;
        break;
    case TEXT_EMOTE_FLEX:
        emoteId = EMOTE_ONESHOT_APPLAUD;
        textEmote = TEXT_EMOTE_APPLAUD;
        break;
    case TEXT_EMOTE_ANGRY:
        //case TEXTEMOTE_FACEPALM:
    case TEXT_EMOTE_GLARE:
    case TEXT_EMOTE_BLAME:
        //case TEXTEMOTE_FAIL:
        //case TEXTEMOTE_REGRET:
        //case TEXTEMOTE_SCOLD:
        //case TEXTEMOTE_CROSSARMS:
        emoteId = EMOTE_ONESHOT_QUESTION;
        textEmote = TEXT_EMOTE_SHRUG;
        break;
    case TEXT_EMOTE_FART:
    case TEXT_EMOTE_BURP:
    case TEXT_EMOTE_GASP:
    case TEXT_EMOTE_NOSEPICK:
    case TEXT_EMOTE_SNIFF:
    case TEXT_EMOTE_STINK:
        emoteId = EMOTE_ONESHOT_POINT;
        textEmote = TEXT_EMOTE_POINT;
        break;
    case TEXT_EMOTE_JOKE:
        emoteId = EMOTE_ONESHOT_LAUGH;
        textEmote = TEXT_EMOTE_LAUGH;
        break;
    case TEXT_EMOTE_CHICKEN:
        emoteId = EMOTE_ONESHOT_RUDE;
        textEmote = TEXT_EMOTE_RUDE;
        break;
    case TEXT_EMOTE_APOLOGIZE:
        emoteId = EMOTE_ONESHOT_POINT;
        textEmote = TEXT_EMOTE_APOLOGIZE;
        break;
    case TEXT_EMOTE_APPLAUD:
    case TEXT_EMOTE_CLAP:
    case TEXT_EMOTE_CONGRATULATE:
    case TEXT_EMOTE_HAPPY:
        //case TEXTEMOTE_GOLFCLAP:
        emoteId = EMOTE_ONESHOT_BOW;
        textEmote = TEXT_EMOTE_BOW;
        break;
    case TEXT_EMOTE_BEG:
    case TEXT_EMOTE_GROVEL:
    case TEXT_EMOTE_PLEAD:
        emoteId = EMOTE_ONESHOT_NO;
        textEmote = TEXT_EMOTE_NO;
        break;
    case TEXT_EMOTE_BITE:
    case TEXT_EMOTE_POKE:
    case TEXT_EMOTE_SCRATCH:
        //case TEXTEMOTE_PINCH:
        //case TEXTEMOTE_PUNCH:
        emoteId = EMOTE_ONESHOT_ROAR;
        textEmote = TEXT_EMOTE_ROAR;
        break;
    case TEXT_EMOTE_BORED:
        emoteId = EMOTE_ONESHOT_NO;
        textEmote = TEXT_EMOTE_NO;
        break;
    case TEXT_EMOTE_BOW:
    case TEXT_EMOTE_CURTSEY:
        emoteId = EMOTE_ONESHOT_BOW;
        textEmote = TEXT_EMOTE_BOW;
        break;
    case TEXT_EMOTE_BRB:
    case TEXT_EMOTE_SIT:
        emoteId = EMOTE_ONESHOT_EAT;
        textEmote = TEXT_EMOTE_EAT;
        break;
    case TEXT_EMOTE_AGREE:
    case TEXT_EMOTE_NOD:
        emoteId = EMOTE_ONESHOT_EXCLAMATION;
        textEmote = TEXT_EMOTE_NOD;
        break;
    case TEXT_EMOTE_AMAZE:
    case TEXT_EMOTE_COWER:
    case TEXT_EMOTE_CRINGE:
    case TEXT_EMOTE_EYE:
    case TEXT_EMOTE_KNEEL:
    case TEXT_EMOTE_PEER:
    case TEXT_EMOTE_SURRENDER:
    case TEXT_EMOTE_PRAISE:
    case TEXT_EMOTE_SCARED:
    case TEXT_EMOTE_COMMEND:
        //case TEXTEMOTE_AWE:
        //case TEXTEMOTE_JEALOUS:
        //case TEXTEMOTE_PROUD:
        emoteId = EMOTE_ONESHOT_FLEX;
        textEmote = TEXT_EMOTE_FLEX;
        break;
    case TEXT_EMOTE_BLEED:
    case TEXT_EMOTE_MOURN:
    case TEXT_EMOTE_FLOP:
        //case TEXTEMOTE_FAINT:
        //case TEXTEMOTE_PULSE:
        emoteId = EMOTE_ONESHOT_KNEEL;
        textEmote = TEXT_EMOTE_KNEEL;
        break;
    case TEXT_EMOTE_BLINK:
        emoteId = EMOTE_ONESHOT_KICK;
        break;
    case TEXT_EMOTE_BOUNCE:
    case TEXT_EMOTE_BARK:
        emoteId = EMOTE_ONESHOT_POINT;
        textEmote = TEXT_EMOTE_POINT;
        break;
    case TEXT_EMOTE_BYE:
        emoteId = EMOTE_ONESHOT_WAVE;
        textEmote = TEXT_EMOTE_WAVE;
        break;
    case TEXT_EMOTE_CACKLE:
    case TEXT_EMOTE_LAUGH:
    case TEXT_EMOTE_CHUCKLE:
    case TEXT_EMOTE_GIGGLE:
    case TEXT_EMOTE_GUFFAW:
    case TEXT_EMOTE_ROFL:
    case TEXT_EMOTE_SNICKER:
        //case TEXTEMOTE_SNORT:
        emoteId = EMOTE_ONESHOT_LAUGH;
        textEmote = TEXT_EMOTE_LAUGH;
        break;
    case TEXT_EMOTE_CONFUSED:
    case TEXT_EMOTE_CURIOUS:
    case TEXT_EMOTE_FIDGET:
    case TEXT_EMOTE_FROWN:
    case TEXT_EMOTE_SHRUG:
    case TEXT_EMOTE_SIGH:
    case TEXT_EMOTE_STARE:
    case TEXT_EMOTE_TAP:
    case TEXT_EMOTE_SURPRISED:
    case TEXT_EMOTE_WHINE:
    case TEXT_EMOTE_BOGGLE:
    case TEXT_EMOTE_LOST:
    case TEXT_EMOTE_PONDER:
    case TEXT_EMOTE_SNUB:
    case TEXT_EMOTE_SERIOUS:
    case TEXT_EMOTE_EYEBROW:
        emoteId = EMOTE_ONESHOT_QUESTION;
        textEmote = TEXT_EMOTE_SHRUG;
        break;
    case TEXT_EMOTE_COUGH:
    case TEXT_EMOTE_DROOL:
    case TEXT_EMOTE_SPIT:
    case TEXT_EMOTE_LICK:
    case TEXT_EMOTE_BREATH:
        //case TEXTEMOTE_SNEEZE:
        //case TEXTEMOTE_SWEAT:
        emoteId = EMOTE_ONESHOT_POINT;
        textEmote = TEXT_EMOTE_POINT;
        break;
    case TEXT_EMOTE_CRY:
        emoteId = EMOTE_ONESHOT_CRY;
        textEmote = TEXT_EMOTE_CRY;
        break;
    case TEXT_EMOTE_CRACK:
        emoteId = EMOTE_ONESHOT_ROAR;
        textEmote = TEXT_EMOTE_ROAR;
        break;
    case TEXT_EMOTE_EAT:
    case TEXT_EMOTE_DRINK:
        emoteId = EMOTE_ONESHOT_EAT;
        textEmote = TEXT_EMOTE_EAT;
        break;
    case TEXT_EMOTE_GLOAT:
    case TEXT_EMOTE_MOCK:
    case TEXT_EMOTE_TEASE:
    case TEXT_EMOTE_EMBARRASS:
        emoteId = EMOTE_ONESHOT_CRY;
        textEmote = TEXT_EMOTE_CRY;
        break;
    case TEXT_EMOTE_HUNGRY:
        emoteId = EMOTE_ONESHOT_EAT;
        textEmote = TEXT_EMOTE_EAT;
        break;
    case TEXT_EMOTE_LAYDOWN:
    case TEXT_EMOTE_TIRED:
    case TEXT_EMOTE_YAWN:
        emoteId = EMOTE_ONESHOT_KNEEL;
        textEmote = TEXT_EMOTE_KNEEL;
        break;
    case TEXT_EMOTE_MOAN:
    case TEXT_EMOTE_MOON:
    case TEXT_EMOTE_SEXY:
    case TEXT_EMOTE_SHAKE:
    case TEXT_EMOTE_WHISTLE:
    case TEXT_EMOTE_CUDDLE:
    case TEXT_EMOTE_PURR:
    case TEXT_EMOTE_SHIMMY:
    case TEXT_EMOTE_SMIRK:
    case TEXT_EMOTE_WINK:
        //case TEXTEMOTE_CHARM:
        emoteId = EMOTE_ONESHOT_NO;
        textEmote = TEXT_EMOTE_NO;
        break;
    case TEXT_EMOTE_NO:
    case TEXT_EMOTE_VETO:
    case TEXT_EMOTE_DISAGREE:
    case TEXT_EMOTE_DOUBT:
        emoteId = EMOTE_ONESHOT_QUESTION;
        textEmote = TEXT_EMOTE_SHRUG;
        break;
    case TEXT_EMOTE_PANIC:
        emoteId = EMOTE_ONESHOT_EXCLAMATION;
        textEmote = TEXT_EMOTE_CALM;
        break;
    case TEXT_EMOTE_POINT:
        emoteId = EMOTE_ONESHOT_POINT;
        textEmote = TEXT_EMOTE_POINT;
        break;
    case TEXT_EMOTE_RUDE:
    case TEXT_EMOTE_RASP:
        emoteId = EMOTE_ONESHOT_RUDE;
        textEmote = TEXT_EMOTE_RASP;
        break;
    case TEXT_EMOTE_ROAR:
    case TEXT_EMOTE_THREATEN:
    case TEXT_EMOTE_CALM:
    case TEXT_EMOTE_DUCK:
    case TEXT_EMOTE_TAUNT:
    case TEXT_EMOTE_PITY:
    case TEXT_EMOTE_GROWL:
        //case TEXTEMOTE_TRAIN:
        //case TEXTEMOTE_INCOMING:
        //case TEXTEMOTE_CHARGE:
        //case TEXTEMOTE_FLEE:
        //case TEXTEMOTE_ATTACKMYTARGET:
    case TEXT_EMOTE_OPENFIRE:
    case TEXT_EMOTE_ENCOURAGE:
    case TEXT_EMOTE_ENEMY:
        //case TEXTEMOTE_CHALLENGE:
        //case TEXTEMOTE_REVENGE:
        //case TEXTEMOTE_SHAKEFIST:
        emoteId = EMOTE_ONESHOT_ROAR;
        textEmote = TEXT_EMOTE_ROAR;
        break;
    case TEXT_EMOTE_TALK:
        emoteId = EMOTE_ONESHOT_TALK;
        textEmote = TEXT_EMOTE_LISTEN;
        break;
    case TEXT_EMOTE_TALKEX:
        emoteId = EMOTE_ONESHOT_YES;
        textEmote = TEXT_EMOTE_AGREE;
        break;
    case TEXT_EMOTE_TALKQ:
    case TEXT_EMOTE_LISTEN:
        emoteId = EMOTE_ONESHOT_TALK;
        textEmote = TEXT_EMOTE_TALKQ;
        break;
    case TEXT_EMOTE_THANK:
        emoteId = EMOTE_ONESHOT_BOW;
        textEmote = TEXT_EMOTE_BOW;
        break;
    case TEXT_EMOTE_VICTORY:
    case TEXT_EMOTE_CHEER:
    case TEXT_EMOTE_TOAST:
        //case TEXTEMOTE_HIGHFIVE:
        //case TEXTEMOTE_DING:
        emoteId = EMOTE_ONESHOT_CHEER;
        textEmote = TEXT_EMOTE_CHEER;
        break;
    case TEXT_EMOTE_COLD:
    case TEXT_EMOTE_SHIVER:
    case TEXT_EMOTE_THIRSTY:
        //case TEXTEMOTE_OOM:
        //case TEXTEMOTE_HEALME:
        //case TEXTEMOTE_POUT:
        emoteId = EMOTE_ONESHOT_QUESTION;
        textEmote = TEXT_EMOTE_PUZZLE;
        break;
    case TEXT_EMOTE_COMFORT:
    case TEXT_EMOTE_SOOTHE:
    case TEXT_EMOTE_PAT:
        emoteId = EMOTE_ONESHOT_CRY;
        textEmote = TEXT_EMOTE_CRY;
        break;
    case TEXT_EMOTE_INSULT:
        emoteId = EMOTE_ONESHOT_CRY;
        textEmote = TEXT_EMOTE_CRY;
        break;
    case TEXT_EMOTE_JK:
        emoteId = EMOTE_ONESHOT_POINT;
        textEmote = TEXT_EMOTE_POINT;
        break;
    case TEXT_EMOTE_RAISE:
        emoteId = EMOTE_ONESHOT_POINT;
        textEmote = TEXT_EMOTE_POINT;
        break;
    case TEXT_EMOTE_READY:
        emoteId = EMOTE_ONESHOT_SALUTE;
        textEmote = TEXT_EMOTE_SALUTE;
        break;
    case TEXT_EMOTE_SHOO:
        emoteId = EMOTE_ONESHOT_KICK;
        textEmote = TEXT_EMOTE_SHOO;
        break;
    case TEXT_EMOTE_SLAP:
        //case TEXTEMOTE_SMACK:
        emoteId = EMOTE_ONESHOT_CRY;
        textEmote = TEXT_EMOTE_CRY;
        break;
    case TEXT_EMOTE_STAND:
        emoteId = EMOTE_ONESHOT_NONE;
        textEmote = TEXT_EMOTE_STAND;
        break;
    case TEXT_EMOTE_TICKLE:
        emoteId = EMOTE_ONESHOT_LAUGH;
        textEmote = TEXT_EMOTE_GIGGLE;
        break;
    case TEXT_EMOTE_VIOLIN:
        emoteId = EMOTE_ONESHOT_TALK;
        textEmote = TEXT_EMOTE_SIGH;
        break;
        //case TEXTEMOTE_HELPME:
        //    bot->HandleEmoteCommand(EMOTE_ONESHOT_POINT);
        //    bot->Yell("Quick! Someone HELP!", LANG_UNIVERSAL);
        //    break;
    case TEXT_EMOTE_GOODLUCK:
        //case TEXTEMOTE_LUCK:
        emoteId = EMOTE_ONESHOT_TALK;
        textEmote = TEXT_EMOTE_THANK;
        break;
    case TEXT_EMOTE_BRANDISH:
        //case TEXTEMOTE_MERCY:
        emoteId = EMOTE_ONESHOT_BEG;
        textEmote = TEXT_EMOTE_BEG;
        break;
        /*case TEXTEMOTE_BADFEELING:
            bot->HandleEmoteCommand(EMOTE_ONESHOT_QUESTION);
            bot->Say("I'm just waiting for the ominous music now...", LANG_UNIVERSAL);
            break;
        case TEXTEMOTE_MAP:
            bot->HandleEmoteCommand(EMOTE_ONESHOT_NO);
            bot->Say("Noooooooo.. you just couldn't ask for directions, huh?", LANG_UNIVERSAL);
            break;
        case TEXTEMOTE_IDEA:
        case TEXTEMOTE_THINK:
            bot->HandleEmoteCommand(EMOTE_ONESHOT_NO);
            bot->Say("Oh boy.. another genius idea...", LANG_UNIVERSAL);
            break;
        case TEXTEMOTE_OFFER:
            bot->HandleEmoteCommand(EMOTE_ONESHOT_NO);
            bot->Say("No thanks.. I had some back at the last village", LANG_UNIVERSAL);
            break;
        case TEXTEMOTE_PET:
            bot->HandleEmoteCommand(EMOTE_ONESHOT_ROAR);
            bot->Say("Do I look like a dog to you?!", LANG_UNIVERSAL);
            break;
        case TEXTEMOTE_ROLLEYES:
            bot->HandleEmoteCommand(EMOTE_ONESHOT_POINT);
            bot->Say("Keep doing that and I'll roll those eyes right out of your head..", LANG_UNIVERSAL);
            break;
        case TEXTEMOTE_SING:
            bot->HandleEmoteCommand(EMOTE_ONESHOT_APPLAUD);
            bot->Say("Lovely... just lovely..", LANG_UNIVERSAL);
            break;
        case TEXTEMOTE_COVEREARS:
            bot->HandleEmoteCommand(EMOTE_ONESHOT_EXCLAMATION);
            bot->Yell("You think that's going to help you?!", LANG_UNIVERSAL);
            break;*/
    default:
        //return false;
        //bot->HandleEmoteCommand(EMOTE_ONESHOT_QUESTION);
        //bot->Say("Mmmmmkaaaaaay...", LANG_UNIVERSAL);
        break;
    }

    if (source && !sServerFacade.isMoving(bot) && !sServerFacade.isInFront(bot, source, sPlayerbotAIConfig.farDistance, M_PI_F))
        sServerFacade.SetFacingTo(bot, source);

    if (textEmote)
    {
        uint32 variant = urand(0, GetNumberOfEmoteVariants((TextEmotes)textEmote, bot->GetRace(), bot->GetGender()) - 1);
        tbhost::chat::SendTextEmote(bot, textEmote, (source && urand(0, 1)) ? source->GetGUID() : ObjectGuid());
    }
    else
    {
        if (emoteId)
            bot->HandleEmoteCommand((::Emote)emoteId);
    }

    return true;
}

bool EmoteAction::Execute(Event& event)
{
    Player* requester = event.GetOwner() ? event.GetOwner() : GetMaster();
    WorldPacket p(event.GetPacket());
    uint32 emote = 0;
    Player* pSource = NULL;
    bool isReact = false;
    bool isTarget = false;
    if (!p.empty() && p.GetOpcode() == SMSG_TEXT_EMOTE)
    {
        isReact = true;
        // STextEmote::Write (ForeverCore src/server/game/Server/Packets/ChatPackets.cpp:263-272): SourceGUID,
        // SourceAccountGUID, int32 EmoteID, int32 SoundIndex, TargetGUID. The host builds this packet itself for a text
        // emote aimed at the bot (host/TbEmoteIn.cpp), so it is the one layout that arrives here.
        ObjectGuid source;
        ObjectGuid sourceAccount;
        ObjectGuid target;
        int32 text_emote = 0;
        int32 emote_num = 0;
        p.rpos(0);
        p >> source >> sourceAccount >> text_emote >> emote_num >> target;

        isTarget = !target.IsEmpty() && target == bot->GetGUID();

        pSource = ObjectAccessor::FindPlayer(source);

        bool allowEmote = true;

        if (text_emote == TEXT_EMOTE_TALKQ)
            allowEmote = false;

        if (text_emote == TEXT_EMOTE_TALK)
            allowEmote = false;

        if (text_emote == TEXT_EMOTE_TALKEX)
            allowEmote = false;

        if (text_emote == TEXT_EMOTE_EAT)
            allowEmote = false;

        if (allowEmote && pSource && (pSource->GetGUID() != bot->GetGUID()) &&
            !TortoiseBots::BotManager::Instance().IsBot(pSource->GetGUID()))
        {
            sLog.outDetail("Bot #%d %s:%d <%s> received SMSG_TEXT_EMOTE %d from player #%d <%s>", uint32(bot->GetGUID().GetCounter()), bot->GetTeam() == ALLIANCE ? "A" : "H", bot->GetLevel(), (bot->GetName()).c_str(), text_emote, uint32(pSource->GetGUID().GetCounter()), (pSource->GetName()).c_str());
            emote = text_emote;
        }
    }

    if (!p.empty() && p.GetOpcode() == SMSG_EMOTE)
    {
        isReact = true;
        ObjectGuid source;
        uint32 emoteId;
        p.rpos(0);
        p >> emoteId >> source;

        pSource = ObjectAccessor::FindPlayer(source);
        // A pool bot emoting is not something to react to: with hundreds of
        // bots close together that is a permanent emote conversation nobody
        // reads. Real players still get a reaction.
        if (pSource && pSource != bot && !TortoiseBots::BotManager::Instance().IsBot(pSource->GetGUID()) &&
            sServerFacade.GetDistance2d(bot, pSource) < sPlayerbotAIConfig.farDistance && emoteId != EMOTE_ONESHOT_NONE)
        {
            if ((pSource->GetGUID() != bot->GetGUID()) && (pSource->GetTarget() == bot->GetGUID() || (urand(0, 1) && sServerFacade.isInFront(pSource, bot, 10.0f, M_PI_F))))
            {
                sLog.outDetail("Bot #%d %s:%d <%s> received SMSG_EMOTE %d from player #%d <%s>", uint32(bot->GetGUID().GetCounter()), bot->GetTeam() == ALLIANCE ? "A" : "H", bot->GetLevel(), (bot->GetName()).c_str(), emoteId, uint32(pSource->GetGUID().GetCounter()), (pSource->GetName()).c_str());
                std::vector<uint32> types;
                for (int32 i = sEmotesTextStore.GetNumRows(); i >= 0; --i)
                {
                    EmotesTextEntry const* em = sEmotesTextStore.LookupEntry(uint32(i));
                    if (!em)
                        continue;

                    if ((em)->EmoteID == EMOTE_ONESHOT_TALK)
                        continue;

                    if ((em)->EmoteID == EMOTE_ONESHOT_QUESTION)
                        continue;

                    if((em)->EmoteID == EMOTE_ONESHOT_EXCLAMATION)
                        continue;

                    if ((em)->EmoteID == EMOTE_ONESHOT_EAT)
                        continue;

                    if ((em)->EmoteID == emoteId)
                    {
                        types.push_back((em)->ID);
                    }
                }
                if (types.size())
                    emote = types[urand(0, types.size() - 1)];
            }
        }
    }

    if (isReact && !emote)
        return false;

    // less often emotes
    if (isReact && pSource)
    {
        time_t lastEmote = AI_VALUE2(time_t, "last emote", qualifier);
        bool isPaused = time(0) < lastEmote;

        // A player who aims the emote at this bot gets the answer; the host delivers only targeted text emotes, within
        // the emote range (host/TbEmoteIn.cpp). The old random chance was licensed for an emote the bot merely overheard,
        // where hundreds of pool bots answering one player would be a wall of waves; it also silenced a bot whose master
        // is a real player - which is exactly the bot an owner waves at here. The `last emote` stamp still spaces replies.
        bool shouldReply = isTarget && !isPaused;

        if (!isTarget && !isPaused)
        {
            bool const isRandomBot = sPlayerbotAIConfig.IsInRandomAccountList(pSource->GetSession()->GetAccountId());
            if (isRandomBot)
                shouldReply = !urand(0, 20) && !urand(0, 30);
            else
                shouldReply = !ai->HasRealPlayerMaster() && !urand(0, 4);
        }

        if (!shouldReply)
            return false;
    }

    std::string param = event.GetParam();
    if ((!isReact && param.empty()) || emote)
    {
        time_t lastEmote = AI_VALUE2(time_t, "last emote", qualifier);
        ai->GetAiObjectContext()->GetValue<time_t>("last emote", qualifier)->Set(time(0) + urand(5, 25));
        param = qualifier;
    }

    if (emote)
        return ReceiveEmote(requester, pSource, emote);

    if (param.find("sound") == 0)
    {
        return ai->PlaySound(atoi(param.substr(5).c_str()));
    }

    if (!param.empty() && textEmotes.find(param) != textEmotes.end())
    {
        uint32 variant = urand(0, GetNumberOfEmoteVariants((TextEmotes)textEmotes[param], bot->GetRace(), bot->GetGender()) - 1);
        ObjectGuid const selection = bot->GetTarget();
        tbhost::chat::SendTextEmote(bot, textEmotes[param], (!selection.IsEmpty() && urand(0, 1)) ? selection : ObjectGuid());

        if (emotes.find(param) != emotes.end())
            bot->HandleEmoteCommand((::Emote)emotes[param]);

        return true;
    }

    Unit* target = GetTarget();

    if (param.empty() || emotes.find(param) == emotes.end())
    {
        // Random emote: only with a real player there to see it. GetTarget()
        // never returns a pool bot, so an audience of bots means no emote at
        // all instead of an endless emote exchange no human ever reads.
        if (!target)
            return false;

        int index = rand() % emotes.size();
        for (std::map<std::string, uint32>::iterator i = emotes.begin(); i != emotes.end() && index; ++i, --index)
            emote = i->second;
    }
    else
    {
        emote = emotes[param];
    }

    if (param.find("text") == 0)
    {
        emote = atoi(param.substr(4).c_str());
    }

    return Emote(target, emote);
}

bool EmoteAction::isUseful()
{
    if (!ai->AllowActivity())
        return false;

    time_t lastEmote = AI_VALUE2(time_t, "last emote", qualifier);
    return time(0) >= lastEmote;
}


bool TalkAction::Execute(Event& event)
{
    Unit* target = ai->GetUnit(AI_VALUE(ObjectGuid, "talk target"));
    if (!target)
        target = GetTarget();

    if (!urand(0, 100))
    {
        target = NULL;
        context->GetValue<ObjectGuid>("talk target")->Set(ObjectGuid());
        return true;
    }

    if (target)
    {
        Player* player = dynamic_cast<Player*>(target);
        if (player && PlayerbotAIStorage::Instance().GetAI(player))
            PlayerbotAIStorage::Instance().GetAI(player)->GetAiObjectContext()->GetValue<ObjectGuid>("talk target")->Set(bot->GetGUID());

        context->GetValue<ObjectGuid>("talk target")->Set(target->GetGUID());
        //return Emote(target, GetRandomEmote(target, true), true);
        uint32 emote = GetRandomEmote(target, true);
        uint32 variant = urand(0, GetNumberOfEmoteVariants((TextEmotes)emote, bot->GetRace(), bot->GetGender()) - 1);
        tbhost::chat::SendTextEmote(bot, emote, (target && urand(0, 1)) ? target->GetGUID() : ObjectGuid());
        return true;
    }

    return false;
}

uint32 TalkAction::GetRandomEmote(Unit* unit, bool textEmote)
{
    std::vector<uint32> types;
    if (textEmote)
    {
        if (!urand(0, 20))
        {
            // expressions
            types.push_back(TEXT_EMOTE_BOW);
            types.push_back(TEXT_EMOTE_RUDE);
            types.push_back(TEXT_EMOTE_CRY);
            types.push_back(TEXT_EMOTE_LAUGH);
            types.push_back(TEXT_EMOTE_POINT);
            types.push_back(TEXT_EMOTE_CHEER);
            types.push_back(TEXT_EMOTE_SHY);
            types.push_back(TEXT_EMOTE_JOKE);
        }
        else
        {
            // talk
            types.push_back(TEXT_EMOTE_TALK);
            types.push_back(TEXT_EMOTE_TALKEX);
            types.push_back(TEXT_EMOTE_TALKQ);
            if (unit && (((unit) && (unit)->HasNpcFlag(static_cast<NPCFlags>(UNIT_NPC_FLAG_TRAINER))) || ((unit) && (unit)->HasNpcFlag(static_cast<NPCFlags>(UNIT_NPC_FLAG_QUESTGIVER)))))
            {
                types.push_back(TEXT_EMOTE_SALUTE);
            }
        }
        return types[urand(0, types.size() - 1)];
    }

    if (!urand(0, 20))
    {
        // expressions
        types.push_back(EMOTE_ONESHOT_BOW);
        types.push_back(EMOTE_ONESHOT_RUDE);
        types.push_back(EMOTE_ONESHOT_CRY);
        types.push_back(EMOTE_ONESHOT_LAUGH);
        types.push_back(EMOTE_ONESHOT_POINT);
        types.push_back(EMOTE_ONESHOT_CHEER);
        types.push_back(EMOTE_ONESHOT_SHY);
    }
    else
    {
        // talk
        types.push_back(EMOTE_ONESHOT_TALK);
        types.push_back(EMOTE_ONESHOT_EXCLAMATION);
        types.push_back(EMOTE_ONESHOT_QUESTION);
        if (unit && (((unit) && (unit)->HasNpcFlag(static_cast<NPCFlags>(UNIT_NPC_FLAG_TRAINER))) || ((unit) && (unit)->HasNpcFlag(static_cast<NPCFlags>(UNIT_NPC_FLAG_QUESTGIVER)))))
        {
            types.push_back(EMOTE_ONESHOT_SALUTE);
        }
    }
    return types[urand(0, types.size() - 1)];
}

uint32 EmoteActionBase::GetNumberOfEmoteVariants(TextEmotes emote, uint8 Race, uint8 Gender)
{
    if (emote == 304) // Incoming
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_DWARF:
        case RACE_NIGHTELF:
        case RACE_UNDEAD_PLAYER:
        case RACE_TROLL:
        {
            return 2;
        }
        case RACE_GNOME:
        {
            return 1;
        }
        case RACE_ORC:
        {
            if (Gender == GENDER_MALE)
                return 3;
            return 2;
        }
        case RACE_TAUREN:
        {
            if (Gender == GENDER_MALE)
                return 2;
            return 3;
        }
        }
    }
    else if (emote == 305) // Charge
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_DWARF:
        case RACE_UNDEAD_PLAYER:
        case RACE_TROLL:
        {
            return 2;
        }
        case RACE_NIGHTELF:
        {
            if (Gender == GENDER_MALE)
                return 2;
            return 3;
        }
        case RACE_GNOME:
        case RACE_TAUREN:
        {
            if (Gender == GENDER_MALE)
                return 3;
            return 2;
        }
        case RACE_ORC:
        {
            return 3;
        }
        }
    }
    else if (emote == 306) // Flee
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_NIGHTELF:
        case RACE_ORC:
        case RACE_UNDEAD_PLAYER:
        case RACE_TAUREN:
        case RACE_TROLL:
        {
            return 2;
        }
        case RACE_DWARF:
        {
            if (Gender == GENDER_MALE)
                return 3;
            return 2;
        }
        case RACE_GNOME:
        {
            return 3;
        }
        }
    }
    else if (emote == TEXT_EMOTE_HELLO)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_DWARF:
        case RACE_GNOME:
        {
            if (Gender == GENDER_MALE)
                return 4;
            return 3;
        }
        case RACE_NIGHTELF:
        {
            if (Gender == GENDER_MALE)
                return 3;
            return 4;
        }
        case RACE_ORC:
        case RACE_UNDEAD_PLAYER:
        case RACE_TAUREN:
        case RACE_TROLL:
        {
            return 3;
        }
        }
    }
    else if (emote == 323) // OOM
    {
        return 2;
    }
    else if (emote == 324) // Follow
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_NIGHTELF:
        case RACE_ORC:
        case RACE_UNDEAD_PLAYER:
        case RACE_TAUREN:
        case RACE_TROLL:
        {
            return 2;
        }
        case RACE_DWARF:
        {
            if (Gender == GENDER_MALE)
                return 3;
            return 2;
        }
        case RACE_GNOME:
        {
            if (Gender == GENDER_MALE)
                return 2;
            return 1;
        }
        }
    }
    else if (emote == 325) // Wait
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_TROLL:
        {
            return 3;
        }
        case RACE_DWARF:
        case RACE_TAUREN:
        {
            if (Gender == GENDER_MALE)
                return 3;
            return 2;
        }
        case RACE_NIGHTELF:
        case RACE_GNOME:
        case RACE_ORC:
        case RACE_UNDEAD_PLAYER:
        {
            return 2;
        }
        }
    }
    else if (emote == 326) // Heal me
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_NIGHTELF:
        case RACE_GNOME:
        case RACE_ORC:
        case RACE_UNDEAD_PLAYER:
        case RACE_TAUREN:
        {
            return 2;
        }
        case RACE_DWARF:
        case RACE_TROLL:
        {
            return 3;
        }
        }
    }
    else if (emote == TEXT_EMOTE_CHEER)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_NIGHTELF:
        case RACE_GNOME:
        case RACE_ORC:
        case RACE_UNDEAD_PLAYER:
        case RACE_TAUREN:
        {
            return 2;
        }
        case RACE_DWARF:
        case RACE_TROLL:
        {
            if (Gender == GENDER_MALE)
                return 3;
            return 2;
        }
        }
    }
    else if (emote == TEXT_EMOTE_OPENFIRE)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_DWARF:
        case RACE_NIGHTELF:
        case RACE_UNDEAD_PLAYER:
        case RACE_TAUREN:
        case RACE_TROLL:
        case RACE_GNOME:
        {
            return 2;
        }
        case RACE_ORC:
        {
            if (Gender == GENDER_MALE)
                return 2;
            return 3;
        }
        }
    }
    else if (emote == TEXT_EMOTE_BYE)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_DWARF:
        case RACE_NIGHTELF:
        case RACE_ORC:
        case RACE_UNDEAD_PLAYER:
        case RACE_TAUREN:
        case RACE_TROLL:
        {
            return 3;
        }
        case RACE_GNOME:
        {
            return 4;
        }
        }
    }
    else if (emote == TEXT_EMOTE_NOD)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_NIGHTELF:
        case RACE_GNOME:
        case RACE_UNDEAD_PLAYER:
        case RACE_TAUREN:
        {
            return 3;
        }
        case RACE_DWARF:
        case RACE_TROLL:
        {
            if (Gender == GENDER_MALE)
                return 4;
            return 3;
        }
        case RACE_ORC:
        {
            return 4;
        }
        }
    }
    else if (emote == TEXT_EMOTE_NO)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_DWARF:
        case RACE_TROLL:
        {
            if (Gender == GENDER_MALE)
                return 4;
            return 3;
        }
        case RACE_NIGHTELF:
        case RACE_GNOME:
        case RACE_ORC:
        case RACE_UNDEAD_PLAYER:
        case RACE_TAUREN:
        {
            return 3;
        }
        }
    }
    else if (emote == TEXT_EMOTE_THANK)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_NIGHTELF:
        case RACE_GNOME:
        case RACE_ORC:
        case RACE_UNDEAD_PLAYER:
        case RACE_TROLL:
        {
            return 3;
        }
        case RACE_DWARF:
        {
            return 4;
        }
        case RACE_TAUREN:
        {
            if (Gender == GENDER_MALE)
                return 4;
            return 3;
        }
        }
    }
    else if (emote == TEXT_EMOTE_WELCOME)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_DWARF:
        case RACE_NIGHTELF:
        case RACE_GNOME:
        case RACE_ORC:
        case RACE_TAUREN:
        case RACE_TROLL:
        {
            return 3;
        }
        case RACE_UNDEAD_PLAYER:
        {
            if (Gender == GENDER_MALE)
                return 2;
            return 3;
        }
        }
    }
    else if (emote == TEXT_EMOTE_CONGRATULATE)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        case RACE_NIGHTELF:
        case RACE_ORC:
        case RACE_TAUREN:
        case RACE_TROLL:
        {
            return 3;
        }
        case RACE_DWARF:
        {
            if (Gender == GENDER_MALE)
                return 5;
            return 4;
        }
        case RACE_GNOME:
        case RACE_UNDEAD_PLAYER:
        {
            if (Gender == GENDER_MALE)
                return 3;
            return 4;
        }
        }
    }
    else if (emote == TEXT_EMOTE_FLIRT)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        {
            if (Gender == GENDER_MALE)
                return 6;
            return 3;
        }
        case RACE_DWARF:
        case RACE_TAUREN:
        {
            if (Gender == GENDER_MALE)
                return 6;
            return 5;
        }
        case RACE_NIGHTELF:
        {
            if (Gender == GENDER_MALE)
                return 5;
            return 4;
        }
        case RACE_GNOME:
        case RACE_TROLL:
        {
            if (Gender == GENDER_MALE)
                return 4;
            return 5;
        }
        case RACE_ORC:
        case RACE_UNDEAD_PLAYER:
        {
            return 6;
        }
        }
    }
    else if (emote == TEXT_EMOTE_JOKE)
    {
        switch (Race)
        {
        case RACE_HUMAN:
        {
            if (Gender == GENDER_MALE)
                return 5;
            return 6;
        }
        case RACE_DWARF:
        {
            if (Gender == GENDER_MALE)
                return 6;
            return 5;
        }
        case RACE_NIGHTELF:
        {
            if (Gender == GENDER_MALE)
                return 7;
            return 4;
        }
        case RACE_GNOME:
        {
            if (Gender == GENDER_MALE)
                return 5;
            return 3;
        }
        case RACE_ORC:
        {
            return 5;
        }
        case RACE_TAUREN:
        {
            if (Gender == GENDER_MALE)
                return 4;
            return 3;
        }
        case RACE_TROLL:
        {
            if (Gender == GENDER_MALE)
                return 5;
            return 4;
        }
        case RACE_UNDEAD_PLAYER:
        {
            if (Gender == GENDER_MALE)
                return 4;
            return 7;
        }
        }
    }
    return 1;
}

bool MountAnimAction::isUseful()
{
    return AI_VALUE2(bool, "mounted", "self target") && !AI_VALUE2(bool, "moving", "self target");
}

bool MountAnimAction::Execute(Event& event)
{
    WorldPackets::Misc::MountSpecial packet{ WorldPacket(CMSG_MOUNT_SPECIAL_ANIM) };
    bot->GetSession()->HandleMountSpecialAnimOpcode(packet);

    return true;
}
