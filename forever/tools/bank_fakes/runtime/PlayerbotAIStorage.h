#pragma once
#include "Player.h"

class PlayerbotAI;

// The AI registry the host word asks for the bot's brain; the fake Player carries its own.
class PlayerbotAIStorage
{
public:
    static PlayerbotAIStorage& Instance()
    {
        static PlayerbotAIStorage storage;
        return storage;
    }

    PlayerbotAI* GetAI(Player* player) const { return player ? player->ai : nullptr; }
};
