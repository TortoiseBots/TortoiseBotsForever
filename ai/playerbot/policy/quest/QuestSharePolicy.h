#pragma once

namespace ai
{
    // Which bots answer a quest a party member shares. The core keeps a share pending on the bot until it is answered
    // and refuses every later share to that bot as busy, so a bot that never answers is stuck for good. Every bot a
    // player commands (an owned alt, a hire, a pool bot in a real player's party) carries the answer row: an alt takes
    // the quest, a hire turns it down (HireMayDoQuests), and either answer clears the offer. A free bot with no real
    // player master keeps its world kit as it is.
    inline bool KitAnswersQuestShares(bool isFreeBot, bool hasRealPlayerMaster)
    {
        return !isFreeBot || hasRealPlayerMaster;
    }
}
