#pragma once

#include "Spell.h"
#include "WorldPacket.h"
#include "LootMgr.h"
#include "GossipDef.h"
#include "Chat.h"
#include "Common.h"
#include "World.h"
#include "SpellMgr.h"
#include "ObjectMgr.h"
#include "Unit.h"
#include "SharedDefines.h"
#include "MotionMaster.h"
#include "SpellAuras.h"
#include "Guild.h"
#include "compat/forever-compat-shim.h"

#include "playerbotDefs.h"
#include "playerbot/PlayerbotAIAware.h"
#include "playerbot/RandomBotFacade.h"
#include "ChatHelper.h"
#include "PlayerbotAI.h"
#include "PlayerbotDbStore.h"

#define MANGOSBOT_VERSION 2

std::vector<std::string> split(std::string const& s, char delim);
void split(std::vector<std::string>& dest, std::string const& str, char const* delim);
#ifndef WIN32
int strcmpi(std::string s1, std::string s2);
#endif

// Redirect all sLog calls in bot translation units to BotLog so the main
// server log stays clean. BotLog routes to logs/bots.log when
// AiPlayerbot.BotLogFile is set, and falls back to Log::Instance() otherwise.
#include "BotLog.h"
#undef sLog
#define sLog BotLog::Instance()
