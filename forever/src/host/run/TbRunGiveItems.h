// The run's needed items (item-leg skip): the start check, the give and take-back of the item instances the run creates, the
// per-tick glue, and the read the policy's door/leg gates use (runtime/RunItemNeedPolicy.h and RunItemNeedFacts.h decide).
//
// The party's bags are read once per check, never per bot tick: a start (one read), then the tick only when the run gives items
// (the leg's needs of the current step) or when the give ledger has to change. A key the run created is recorded in
// `ai_run_given_item` before the bot holds it, so a crash leaves the row for the bot's next login to clean.
#pragma once

#include "host/run/TbRun.h"
#include "runtime/RunItemNeedPolicy.h"

#include <string>
#include <vector>

class Player;

namespace TortoiseBots
{
namespace DungeonRun
{
struct Facts;
}
namespace run
{
// What a start's item check answered: refuse (a bot-only party with an unmakeable blocking need nobody carries and
// AiPlayerbot.DungeonRunGiveItems = 0), a warning for a run with a real player, and the items to hand to the bots it names.
struct NeedStart
{
    std::string code;       // empty = may start; requirement = the refusal below
    std::string detail;
    std::string warn;
    std::vector<RunItemNeed::GiveOrder> give;
    std::vector<uint32> items;   // the plan's needed ids from the start step: the start's bag cleanup never throws one out
    bool giveRun = false;   // the run hands items out (bot-only, or DungeonRunBotKeysForPlayers = 1)
};

// The start's check over the leader's party (`leader` in the world; its group's members are read from the world). Nothing is changed.
NeedStart CheckStartNeeds(Player* leader, ai::DungeonPlan const& plan, size_t fromStep);

// The run's item facts for the current step (the policy's door and leg gates): the party's bags read once for the leg's items, then
// Runtime RunItemNeed::FillLegNeedFacts. `f.botKeysForPlayers` is set from the live key.
void ReadNeedFacts(RunRec& rec, Player* lead, DungeonRun::Facts& f);

// Hands `orders` to the party's bots: one soulbound instance per (bot, item), recorded before it is stored. A bot that already
// carries the item gets nothing.
void GiveNeeded(RunRec& rec, Player* lead, std::vector<RunItemNeed::GiveOrder> const& orders);

// Takes back exactly the instances the run created: for `bot` (or every bot when the guid is empty). A bot out of the world keeps
// its ledger rows for its login cleanup; the run's record goes either way.
void TakeGiven(RunRec& rec, ObjectGuid bot = ObjectGuid::Empty);

// The per-tick give ledger (RunItemNeed::DecideGiveTick): a bot that left the party, a real player joining, the run ending, then a
// give again from the current step when nothing is held any more.
// True when it took the run's items back this tick for a real player who joined a running run (DecideGiveTick rule 4, its pauseForPlayer):
// the caller pauses for it unless its own join pause does (TickRun).
bool TickGiven(RunRec& rec, Player* lead, bool realPlayer);

// The crash ledger's login cleanup: destroys the run-given instances `player` still holds and deletes their rows (this module's
// PlayerScript::OnLogin calls it; a live run that still owns them keeps them).
void CleanupGivenOnLogin(Player* player);
}
}
