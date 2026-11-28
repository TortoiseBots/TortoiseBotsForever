#pragma once

// Checked-in catalog of module whisper strings (#43), indexed by LocaleConstant:
//   0 enUS, 1 koKR, 2 frFR, 3 deDE, 4 zhCN, 5 zhTW, 6 esES, 7 esMX, 8 ruRU, 9 none (always ""), 10 ptBR, 11 itIT.
// Non-empty non-enUS cells require a source comment on the row.

#include "host/TbTextPure.h"

namespace TortoiseBots
{
namespace tbtext
{

inline constexpr TextRow kTextRows[] = {
    // R1
    { "hello", { "Hello", "", "Salut!", "Hallo", "你好！", "", "Hola", "", "Привет", "", "", "" } }, // seed: TortoiseBots ai_playerbot_texts id 1303 (mod-playerbots)
    { "tb_quest_offer", { "We're both after {1}. Want to group up? (.bot offers off stops these)", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_quest_release", { "Got what I needed, thanks!", "", "", "", "", "", "", "", "", "", "", "" } },

    // R2: host/TbHostGuildJoin.cpp
    { "tb_guild_done_invite", { "Invited {1}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_done_join", { "Joined the guild.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_done_leave", { "Left the guild.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_done_promote", { "Promoted {1}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_done_demote", { "Demoted {1}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_done_remove", { "Removed {1} from the guild.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_done_leader", { "Made {1} the guild master.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_not_in_guild", { "I am not in a guild.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_not_bot_run", { "My guild does not take members this way.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_already_in_guild", { "You are already in a guild.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_wrong_faction", { "We only take {1} members.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_too_low", { "We take members from level {1}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_declined_recently", { "You turned down our invite; ask again in a few minutes.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_full", { "Our guild is full.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_guild_busy", { "We have sent many invites lately; try again in a few minutes.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_no_officer", { "No officer of {1} is online, try later.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_invited_self", { "Sent you an invite to {1}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_req_invited_other", { "I asked {1} to invite you to {2}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_inv_ignoring", { "You are ignoring {1}, so the invite cannot reach you.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_inv_already_invited", { "You already have a guild invite; accept or decline it first.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_inv_in_guild", { "You are already in a guild.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_inv_wrong_faction", { "We only take {1} members.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_inv_no_right", { "No one in {1} can invite you right now, try later.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_inv_not_found", { "I cannot find you right now.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_inv_failed", { "I could not invite you right now.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_owner_only", { "Only my owner can manage my guild.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_guild_cannot_do", { "I cannot do that: {1}.", "", "", "", "", "", "", "", "", "", "", "" } },

    // R2: host/TbHostRitualFill.cpp
    { "tb_ritual_using", { "using {1}", "", "", "", "", "", "", "", "", "", "", "" } },

    // R2: host/TbHostGuildOrderEnchant.cpp
    { "tb_enchant_not_material", { "That is not part of this order.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_enchant_no_gold", { "I take no gold for this order.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_enchant_wrong_player", { "This trade is not for you.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_enchant_extras", { "Take your items out, this trade is only for the enchant.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_enchant_no_item", { "Put your item in Will not be traded.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_enchant_wrong_item", { "That item does not fit the enchant.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_enchant_has_enchant", { "That item already carries an enchant. Bring one without it.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_enchant_done", { "Enchanted, thank you.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_enchant_ready_alliance", { "Your enchant is ready. Meet me in Stormwind.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_enchant_ready_horde", { "Your enchant is ready. Meet me in Orgrimmar.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_enchant_trade_timeout", { "Trade timed out. Press Meet when you are ready.", "", "", "", "", "", "", "", "", "", "", "" } },

    // R2: host/TbHostAddonHint.cpp
    { "tb_addon_hint", { "TortoiseBots: this server's bots have a control panel, the TortoiseBotsForeverManager add-on. Get it at {1} (shown once).", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_addon_hint_no_url", { "TortoiseBots: this server's bots have a control panel, the TortoiseBotsForeverManager add-on. (shown once).", "", "", "", "", "", "", "", "", "", "", "" } },

    // R3: host/TbHostRaidChat.cpp
    { "tb_rc_bomb", { "{1} on me! Keep away from me.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rc_charmed", { "I'm mind controlled! Crowd-control me, don't kill me.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rc_cc", { "{1} on {2}{3}. Don't break it.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rc_cc_broke", { "{1} on {2}{3} broke!", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rc_boss_down", { "{1} down.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rc_wipe", { "Wipe. Release and run back.", "", "", "", "", "", "", "", "", "", "", "" } },

    // TBF #335: host/TbBotSay.cpp, the generic say rows (SayStrategy). The bot says one line to everyone nearby, so
    // there is no per-receiver translation to pick; the other cells stay empty like the raid chat rows.
    { "tb_say_critical_health_1", { "Heal me! Quick!", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_critical_health_2", { "Almost dead! Heal me!", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_critical_health_3", { "Somebody! Heal me!", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_low_health_1", { "Low health", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_low_health_2", { "Could somebody drop a heal on me?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_low_health_3", { "Need heal", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_low_mana_1", { "OOM", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_low_mana_2", { "Low mana", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_low_mana_3", { "I am out of mana", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_aoe_1", { "Oh god!", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_aoe_2", { "We are history", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_aoe_3", { "This is over", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_low_ammo_1", { "I have few rounds left!", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_low_ammo_2", { "I need more ammo!", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_low_ammo_3", { "Low on ammo!", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_no_ammo_1", { "That's it! No ammo!", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_no_ammo_2", { "Need ammo!", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_say_no_ammo_3", { "I am out of ammo!", "", "", "", "", "", "", "", "", "", "", "" } },

    // TBF #335: host/TbBotChat.cpp, the idle suggestion rows (EmoteStrategy) and the role-play lines (RpgStrategy).
    // Same /say rule as the say rows: one line to everyone nearby, so only the enUS cell is filled.
    { "tb_suggest_instance_1", { "Anyone up for {1}?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_instance_2", { "Any groups for {1}?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_instance_3", { "Need help with {1}?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_instance_4", { "Looking for {1}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_quest_1", { "Anyone heading to {1}?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_quest_2", { "I could use a hand with {1}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_quest_3", { "Who knows where {1} is?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_something_1", { "Anyone up for an adventure?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_something_2", { "Slow day. Anyone need a hand?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_something_3", { "I have some spare time. Anyone need help?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_sell_1", { "Selling {1} for {2}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_sell_2", { "Anyone want {1}? {2}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_suggest_sell_3", { "WTS {1}, {2}.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rpg_chat_1", { "Fine weather for it, isn't it?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rpg_chat_2", { "How's business these days?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rpg_chat_3", { "I heard there's trouble nearby.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rpg_chat_4", { "Have you been to the capital lately?", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rpg_chat_5", { "Stay safe out there.", "", "", "", "", "", "", "", "", "", "", "" } },
    { "tb_rpg_chat_6", { "Busy day, is it?", "", "", "", "", "", "", "", "", "", "", "" } },
};

} // namespace tbtext
} // namespace TortoiseBots
