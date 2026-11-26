// The resistance-gear hold's own translation unit (forever/src/host/TbResistGear.cpp) against a fake core
// (forever/tools/resist_gear_host_fakes: Player equipment/bags with the core's in-place swap, a characters database
// with ForeverCore's row and transaction contract, the item and spell mirrors, the logger). It runs the paths a review
// found: a recovery record that cannot be written before the swap, a fresh set the world tick must leave on (and a
// wipe that keeps it), a full bag that outlasts the fast retries, switching the feature off while the bot cannot put its
// pieces back, an own piece parked in the bank, a store with the feature off, and a logout that hands its hold to the
// next login. Round 2 (#314): the tick puts the set back when the bot left the group, sits in a bot-only group or left
// the raid map, and a hold table of the old shape says so once. Round 3: the two-school run (fire on, fire off and shadow
// on at the shadow boss, no flapping between them), the armed boss whose grid the core dropped (unknown is alive; a
// recorded respawn releases), the nearest-listed-boss walk, the held school's boss facts, and a cast deferring the swap.
//
//   g++ -std=c++17 -O1 -Wall -Wextra -DTB_RESIST_GEAR_TEST -I forever/tools/resist_gear_host_fakes -I forever/src -I .
//       forever/tools/resist_gear_host_check.cpp forever/src/host/TbResistGear.cpp -o /tmp/resist_gear_host_check
//   /tmp/resist_gear_host_check
#include "host/TbResistGear.h"

#include "Bag.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Group.h"
#include "Item.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectGuid.h"
#include "Player.h"

#include "TbBotMgr.h"
#include "SpellMgr.h"
#include "host/TbItemTemplateHelpers.h"
#include "host/data/TbResistData.gen.h"
#include "ai/playerbot/policy/raid/ResistArmPolicy.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace R = TortoiseBots::resistgear;

namespace
{
int g_checks = 0;
int g_fail = 0;

#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

uint64 g_nextItem = 1000;
uint32 g_nextEntry = 9000;

FakeConfigMgr g_config;
Map g_raid(true);
Group g_group;

std::vector<std::unique_ptr<Map>> g_maps;
std::vector<std::unique_ptr<Player>> g_players;
std::vector<std::unique_ptr<Creature>> g_creatures;
std::vector<std::unique_ptr<Item>> g_items;
std::vector<std::unique_ptr<ItemTemplate>> g_templates;

uint32 const kFireNeckEntry = 5001;   // a fire-resist neck (40 fire resistance)
uint32 const kShadowNeckEntry = 5002; // a shadow-resist neck (40 shadow resistance)
uint32 const kJunkEntry = 5099;       // an item with no resistance: it only takes a bag row
// The data table's own rows: the cases name bosses, never numbers, so a table change cannot leave them testing a boss
// that no longer exists.
uint32 BossEntry(char const* name)
{
    for (size_t i = 0; i < tbdata::resist::kResistRowCount; ++i)
        if (std::string(tbdata::resist::kBossResist[i].name) == name)
            return tbdata::resist::kBossResist[i].entry;
    return 0;
}

int BossSchool(uint32 entry)
{
    for (size_t i = 0; i < tbdata::resist::kResistRowCount; ++i)
        if (tbdata::resist::kBossResist[i].entry == entry)
            return int(tbdata::resist::kBossResist[i].school);
    return 0;
}

uint32 const kFireBossEntry = BossEntry("Onyxia");
uint32 const kShadowBossEntry = BossEntry("Gehennas");
uint32 const kOtherFireBossEntry = BossEntry("Magmadar");

// The fire set, armed for the table's fire boss: the shape most cases use.
bool ArmFire(Player* bot)
{
    return R::Apply(bot, BossSchool(kFireBossEntry), kFireBossEntry);
}

void Reset()
{
    CharacterDatabase.rows.clear();
    CharacterDatabase.availableColumns = 7;
    CharacterDatabase.failWrites = false;
    CharacterDatabase.selects = 0;
    CharacterDatabase.probes = 0;
    CharacterDatabase.holdReads = 0;
    CharacterDatabase.writes = 0;
    LogLines().clear();
    ConnectedPlayers().clear();
    TortoiseBots::BotMgr::Bots().clear();
    R::ResetForTest();
    g_players.clear();
    g_maps.clear();
    g_creatures.clear();
    g_items.clear();
    g_templates.clear();
    g_group = Group();
    g_raid.ClearCreatures();

    auto neck = std::make_unique<ItemTemplate>();
    neck->equipSlot = 1;   // neck
    g_templates.push_back(std::move(neck));
    auto junk = std::make_unique<ItemTemplate>();
    junk->equipSlot = 1;
    g_templates.push_back(std::move(junk));
    auto fireNeck = std::make_unique<ItemTemplate>();
    fireNeck->equipSlot = 1;
    fireNeck->fireRes = 40;
    g_templates.push_back(std::move(fireNeck));
    auto shadowNeck = std::make_unique<ItemTemplate>();
    shadowNeck->equipSlot = 1;
    shadowNeck->shadowRes = 40;
    g_templates.push_back(std::move(shadowNeck));
}

ItemTemplate const* NeckTemplate() { return g_templates[0].get(); }
ItemTemplate const* JunkTemplate() { return g_templates[1].get(); }
ItemTemplate const* FireNeckTemplate() { return g_templates[2].get(); }
ItemTemplate const* ShadowNeckTemplate() { return g_templates[3].get(); }

Item* NewItem(uint32 entry, ItemTemplate const* tmpl)
{
    g_items.push_back(std::make_unique<Item>(g_nextItem++, entry, tmpl));
    return g_items.back().get();
}

Item* ResistNeck(Player* bot, uint8 slot)
{
    Item* item = NewItem(kFireNeckEntry, FireNeckTemplate());
    bot->Place(item, INVENTORY_SLOT_BAG_0, slot);
    return item;
}

Item* ShadowNeck(Player* bot, uint8 slot)
{
    Item* item = NewItem(kShadowNeckEntry, ShadowNeckTemplate());
    bot->Place(item, INVENTORY_SLOT_BAG_0, slot);
    return item;
}

// A creature in the world of a raid map: a boss entry from the table, or an ordinary one (5099). Its spawn id is
// 8000 + its index, the key the map's respawn record uses.
Creature* NewCreatureOn(Map* map, uint32 entry, float x, float y, float z = 0.0f)
{
    g_creatures.push_back(std::make_unique<Creature>(uint64(7000 + g_creatures.size()), entry, x, y, z));
    map->AddCreature(uint64(8000 + g_creatures.size()), g_creatures.back().get());
    return g_creatures.back().get();
}

Creature* NewCreature(uint32 entry, float x, float y, float z = 0.0f)
{
    return NewCreatureOn(&g_raid, entry, x, y, z);
}

// The grid unloaded: the creature is no longer in the map's store (the core keeps only the respawn record then).
void UnloadCreature(Creature* creature)
{
    auto& store = g_raid.GetCreatureBySpawnIdStore();
    for (auto it = store.begin(); it != store.end();)
        it = it->second == creature ? store.erase(it) : std::next(it);
}

// The generated table checked against sSpellMgr agreeing with every row: the index the boss facts need.
void SeedSpellMirror()
{
    sSpellMgr->Table().clear();
    for (size_t i = 0; i < tbdata::resist::kResistRowCount; ++i)
    {
        tbdata::resist::BossResistRow const& row = tbdata::resist::kBossResist[i];
        SpellInfo& info = sSpellMgr->Table()[row.evidenceSpell];
        info.Id = row.evidenceSpell;
        info.SchoolMask = 1u << uint32(row.school);
    }
    R::BuildIndex();
}

Item* Junk(Player* bot, uint8 slot)
{
    Item* item = NewItem(kJunkEntry + g_nextEntry++, JunkTemplate());
    bot->Place(item, INVENTORY_SLOT_BAG_0, slot);
    return item;
}

// A grouped host bot (a real player in the group, on a raid map): the shape `Apply` arms for.
Player* MakeBot(uint64 key, char const* name = "Bot", Map* map = nullptr)
{
    g_players.push_back(std::make_unique<Player>(key, name));
    Player* bot = g_players.back().get();
    bot->SetMap(map ? map : &g_raid);
    bot->SetGroup(&g_group);
    ConnectedPlayers()[key] = bot;
    TortoiseBots::BotMgr::Bots().insert(key);
    return bot;
}

Player* MakeRealPlayer(uint64 key)
{
    g_players.push_back(std::make_unique<Player>(key, "Human"));
    return g_players.back().get();
}

uint64 nextHuman() { return 900 + g_nextItem; }

void JoinGroup(Player* bot)
{
    g_group.AddMember(bot->GetGUID());
    g_group.AddMember(MakeRealPlayer(nextHuman())->GetGUID());
}

void Enable(int value)
{
    g_config.Set("TortoiseBots.RaidResistGear.Enable", value);
    R::LoadConfig();
}

void Tick(uint32 seconds)
{
    for (uint32 second = 0; second < seconds; ++second)
        R::Update(1000);
}

// The brain's two non-combat rows, as the trigger asks them once: a holding bot asks the release policy with the host's
// boss facts and restores when it is due; a bot holding nothing arms the nearest listed boss's set. Answers 0 for
// nothing, 1 for an arm and 2 for a release, and counts both in the caller's totals.
int BrainStep(Player* bot, ai::ReleaseState& state, int& arms, int& releases)
{
    uint32 const armRange = R::Range();
    ai::ReleaseFacts facts;
    facts.now = R::NowSeconds();
    facts.enabled = R::Enabled();
    facts.eligible = R::Eligible(bot);
    facts.alive = bot->IsAlive();
    facts.inCombat = bot->IsInCombat();
    facts.holding = R::Holding(bot);
    facts.releaseSeconds = R::ReleaseSeconds();
    if (facts.holding)
    {
        R::HeldBossFacts const bosses = R::HeldBossFactsFor(bot, armRange, ai::ReleaseRangeYd(armRange));
        facts.listedBossAlive = bosses.alive;
        facts.bossWithinReleaseRange = bosses.withinReleaseRange;
        facts.armedBossUnloaded = bosses.unloaded;
        facts.otherSchoolBossInArmRange = bosses.otherSchoolNearest;
        facts.mapChanged = bosses.mapChanged;
        facts.wiped = R::Wiped(bot);
        bool const due = state.Due(facts);
        if (facts.clearWiped)
            R::ClearWiped(bot);
        if (due && R::Restore(bot, "release"))
        {
            ++releases;
            return 2;
        }
        return 0;
    }
    state.Reset();
    R::BossInRange const near = R::NearestListedBossWithin(bot, armRange);
    if (!near.school || !ai::MayArm(R::Enabled(), bot->IsAlive(), bot->IsInCombat(), false, R::Eligible(bot), true))
        return 0;
    if (R::Apply(bot, near.school, near.entry))
    {
        ++arms;
        return 1;
    }
    return 0;
}

int CountLogs(std::string const& needle)
{
    int count = 0;
    for (LogLine const& line : LogLines())
        if (line.message.find(needle) != std::string::npos)
            ++count;
    return count;
}

// The normal path: a resist neck goes on, the module holds it and stores it, and the release puts the bot's own piece
// back and clears the store. Every case below leans on this working.
void BaselineSwapAndRestore()
{
    Reset();
    Enable(1);
    Player* bot = MakeBot(101, "Base");
    JoinGroup(bot);

    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    Item* resist = ResistNeck(bot, 23);

    CHECK(ArmFire(bot));
    CHECK(R::Holding(bot));
    CHECK(!R::Releasing(bot));          // a fresh set is HELD: nothing asked for a restore
    CHECK(R::HeldCount(bot) == 1);
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == resist);
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 23) == own);
    CHECK(CharacterDatabase.rows.size() == 1);

    CHECK(R::Restore(bot, "release"));
    CHECK(!R::Holding(bot));
    CHECK(!R::Releasing(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);
    CHECK(CharacterDatabase.rows.empty());
}

// A store that is not there (missing migration, no CREATE right) refuses the swap before any piece moves: nothing is
// worn without a durable record of it. An applied store is not cached as missing either.
void MissingStoreRefusesTheSwap()
{
    Reset();
    Enable(1);
    Player* bot = MakeBot(201, "NoStore");
    JoinGroup(bot);
    Item* resist = ResistNeck(bot, 23);

    CharacterDatabase.availableColumns = 0;
    CHECK(!ArmFire(bot));
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == nullptr);
    CHECK(bot->GetItemByGuid(resist->GetGUID()) != nullptr);
    CHECK(CharacterDatabase.rows.empty());
    CHECK(CountLogs("could not be written") == 1);

    // The migration was applied and the config reloaded: the one more probe sees it.
    CharacterDatabase.availableColumns = 7;
    Enable(1);
    CHECK(ArmFire(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == resist);
    CHECK(CharacterDatabase.rows.size() == 1);
    CHECK(R::Restore(bot, "release"));
}

// The write itself does not land: the read-back catches it, so the swap is refused and no item moves.
void RefusedWriteBlocksTheSwap()
{
    Reset();
    Enable(1);
    Player* bot = MakeBot(301, "Refused");
    JoinGroup(bot);
    Item* resist = ResistNeck(bot, 23);

    CharacterDatabase.failWrites = true;
    CHECK(!ArmFire(bot));
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == nullptr);
    CHECK(bot->GetItemByGuid(resist->GetGUID()) != nullptr);
    CHECK(CharacterDatabase.rows.empty());
    CHECK(CountLogs("could not be written") == 1);
    CHECK(CharacterDatabase.writes >= 1);    // the record (and, the first time, the CREATE) was attempted...
    CHECK(CharacterDatabase.selects >= 1);   // ...and read back, which is how the drop was noticed

    CharacterDatabase.failWrites = false;
    CHECK(ArmFire(bot));
    CHECK(R::HeldCount(bot) == 1);
}

// A full bag outlasts the fast retries: the hold waits, and the bag row that frees up later still gets the set back.
void BagSpaceFreesAfterTheRetriesRanOut()
{
    Reset();
    Enable(1);
    Player* bot = MakeBot(401, "Bagged");
    JoinGroup(bot);

    for (uint8 slot = 24; slot < 39; ++slot)
        Junk(bot, slot);
    Item* resist = ResistNeck(bot, 23);
    CHECK(ArmFire(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == resist);
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 23) == nullptr);   // the swap freed its bag row

    // Loot takes the row the swap freed: the set can no longer come off. The release is asked for and cannot finish,
    // so the hold goes to RELEASING and the tick keeps trying.
    Item* loot = Junk(bot, 23);
    CHECK(!R::Restore(bot, "release"));
    CHECK(R::Holding(bot));
    CHECK(R::Releasing(bot));            // the restore was asked for: the world tick owns the passes now

    // Far past the fast retries (5 s each): the hold is still ours and the piece is still worn.
    Tick(200);
    CHECK(R::Holding(bot));
    CHECK(R::HeldCount(bot) == 1);
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == resist);
    CHECK(CountLogs("no free bag slot") >= 6);   // the fast passes, then the slow ones
    CHECK(CharacterDatabase.rows.size() == 1);

    // The loot leaves again: the next pass (a minute apart at this point) takes the piece off.
    bot->Remove(loot);
    Tick(61);
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == nullptr);
    CHECK(bot->GetItemByGuid(resist->GetGUID()) != nullptr);
    CHECK(!R::Holding(bot));
    CHECK(!R::Releasing(bot));
    CHECK(CharacterDatabase.rows.empty());
}

// Switching the feature off while the bot is fighting or dead does not drop the recovery record: the hold stays until
// the normal set is really back, and then it clears.
void DisableKeepsAnUnrestorableHold()
{
    Reset();
    Enable(1);
    Player* bot = MakeBot(501, "Fighting");
    JoinGroup(bot);
    Item* resist = ResistNeck(bot, 23);
    CHECK(ArmFire(bot));

    bot->SetInCombat(true);
    Enable(0);
    CHECK(R::Holding(bot));                                  // in combat: the release could not run
    CHECK(R::HeldCount(bot) == 1);
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == resist);
    CHECK(CharacterDatabase.rows.size() == 1);               // still recoverable from the characters store

    bot->SetInCombat(false);
    Tick(61);
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == nullptr);
    CHECK(CharacterDatabase.rows.empty());

    Enable(1);
    Player* dead = MakeBot(502, "Dead");
    JoinGroup(dead);
    Item* deadResist = ResistNeck(dead, 23);
    CHECK(ArmFire(dead));

    dead->SetAlive(false);
    Enable(0);
    CHECK(R::Holding(dead));                                 // dead: every piece stays recorded
    CHECK(R::HeldCount(dead) == 1);
    CHECK(dead->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == deadResist);
    CHECK(CharacterDatabase.rows.size() == 1);

    dead->SetAlive(true);
    Tick(61);
    CHECK(!R::Holding(dead));
    CHECK(dead->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == nullptr);
    CHECK(CharacterDatabase.rows.empty());
}
// A fresh set is HELD: the world tick must not take it off, however long the bot wears it. This is the pull window
// (the bot arms before the pull and the set must stay through it), and a wipe with the boss still up keeps it too.
// Only a release that was asked for writes the state and is retried.
void TheTickLeavesAFreshSetAlone()
{
    Reset();
    Enable(1);
    Player* bot = MakeBot(601, "Armed");
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    Item* resist = ResistNeck(bot, 23);

    CHECK(ArmFire(bot));
    CHECK(R::Holding(bot));
    CHECK(CharacterDatabase.rows.size() == 1);
    CHECK(!CharacterDatabase.rows[0].releasing);   // the durable record says HELD
    int const writes = CharacterDatabase.writes;
    int const statements = CharacterDatabase.selects;

    Tick(30);
    CHECK(R::Holding(bot));
    CHECK(R::HeldCount(bot) == 1);
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == resist);
    CHECK(CharacterDatabase.writes == writes);     // no on/off cycle, no database write, no state change
    CHECK(CharacterDatabase.selects == statements);
    CHECK(CountLogs("put back") == 0);

    // A wipe: dead through the tick, then raised. The set stays on.
    bot->SetAlive(false);
    Tick(30);
    bot->SetAlive(true);
    Tick(30);
    CHECK(R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == resist);
    CHECK(CharacterDatabase.writes == writes);
    CHECK(CharacterDatabase.rows.size() == 1);

    // The release is the only thing that takes it off.
    CHECK(R::Restore(bot, "release"));
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);
    CHECK(CharacterDatabase.rows.empty());
}

// The bot's own piece sits somewhere a swap cannot take it from (the bank): the hold is kept, the log says why, and
// putting the piece back in the bags lets the next pass restore the set.
void ABankPieceKeepsTheHold()
{
    Reset();
    Enable(1);
    Player* bot = MakeBot(701, "Banked");
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    Item* resist = ResistNeck(bot, 23);
    CHECK(ArmFire(bot));

    // The bot's own neck goes to the bank: a position outside the bags (the backpack and the four worn bags).
    bot->Remove(own);
    bot->Place(own, INVENTORY_SLOT_BAG_0, 50);

    CHECK(!R::Restore(bot, "release"));
    CHECK(R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == resist);
    CHECK(CountLogs("not in the bags") == 1);
    CHECK(CharacterDatabase.rows.size() == 1);

    // Back in a bag row: the next retry puts the set back.
    bot->Remove(own);
    bot->Place(own, INVENTORY_SLOT_BAG_0, 23);
    Tick(6);
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);
    CHECK(CharacterDatabase.rows.empty());
}

// With the feature off and no store, startup and logins make one existence question and nothing else: no CREATE, no
// row read, no query per login, no warning.
void DisabledWithoutAStoreDoesNothing()
{
    Reset();
    Enable(0);
    CharacterDatabase.availableColumns = 0;

    R::LoadAtStartup();
    CHECK(CharacterDatabase.writes == 0);       // never a CREATE when off
    CHECK(CharacterDatabase.holdReads == 0);
    CHECK(CharacterDatabase.probes == 1);       // "is there a table?" once, then remembered
    CHECK(CountLogs("tortoise_bots_resist_hold") == 0);

    int const statements = CharacterDatabase.selects;
    Player* bot = MakeBot(801, "Idle");
    JoinGroup(bot);
    R::RecoverLogin(bot);
    Tick(30);
    CHECK(CharacterDatabase.selects == statements);   // no login query, no tick query
    CHECK(CharacterDatabase.writes == 0);
    CHECK(!R::Holding(bot));
}

// A hold stored while the feature was on is still restored with the feature off: one startup read, then the login
// takes the snapshot (never a query of its own) and puts the bot's pieces back.
void DisabledStillRestoresAStoredHold()
{
    Reset();
    Enable(0);

    Item* own = NewItem(5000, NeckTemplate());
    Item* resist = NewItem(kFireNeckEntry, NeckTemplate());
    CharacterDatabase.rows.push_back(HoldRow{ 901, 1, 2, 0, own->GetGUID().GetCounter(), resist->GetGUID().GetCounter(), true });

    R::LoadAtStartup();
    CHECK(CharacterDatabase.holdReads == 1);     // the one startup read
    CHECK(CharacterDatabase.writes == 0);        // off: no CREATE, nothing written yet
    CHECK(CharacterDatabase.probes == 1);
    int const statements = CharacterDatabase.selects;

    Player* bot = MakeBot(901, "Stored");
    JoinGroup(bot);
    bot->Place(resist, INVENTORY_SLOT_BAG_0, 1);   // the bot logs in still wearing the set
    bot->Place(own, INVENTORY_SLOT_BAG_0, 23);

    R::RecoverLogin(bot);
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);
    CHECK(bot->GetItemByGuid(resist->GetGUID()) != nullptr);
    CHECK(CharacterDatabase.holdReads == 1);     // the login asked nothing: the snapshot answered
    CHECK(CharacterDatabase.selects == statements);
    CHECK(CharacterDatabase.rows.empty());
}

// A hold written after startup whose bot logs out with pieces left is kept for that character's next login, which
// restores it from memory (never a query). The hold that could not finish is not lost and no login pays a read.
void ALogoutHandsTheHoldToTheNextLogin()
{
    Reset();
    Enable(1);
    Player* bot = MakeBot(951, "Leaving");
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    Item* resist = ResistNeck(bot, 23);
    CHECK(ArmFire(bot));

    // The logout pass cannot put the piece back (its own neck is in the bank), so the hold is handed to the next login.
    bot->Remove(own);
    bot->Place(own, INVENTORY_SLOT_BAG_0, 50);
    CHECK(!R::Restore(bot, "logout"));
    CHECK(!R::Holding(bot));
    CHECK(CharacterDatabase.rows.size() == 1);
    int const reads = CharacterDatabase.holdReads;

    // The same character logs in again, its own neck back in the bags.
    Player* again = MakeBot(951, "Leaving");
    JoinGroup(again);
    again->Place(resist, INVENTORY_SLOT_BAG_0, 1);
    bot->Remove(own);
    again->Place(own, INVENTORY_SLOT_BAG_0, 23);

    R::RecoverLogin(again);
    CHECK(!R::Holding(again));
    CHECK(again->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);
    CHECK(again->GetItemByGuid(resist->GetGUID()) != nullptr);
    CHECK(CharacterDatabase.holdReads == reads);   // the login asked nothing
    CHECK(CharacterDatabase.rows.empty());
}

// Ticket 314: the conditions a set was armed under are not permanent. A bot that left the group (or sits in a group of
// bots only) must not keep a resist piece it will never be asked to wear again: the world tick asks the same questions
// the swap asked and puts the bot's own pieces back, with the store cleared.
void LeavingTheGroupPutsTheSetBack()
{
    Reset();
    Enable(1);
    Player* bot = MakeBot(1101, "LeftGroup");
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    Item* resist = ResistNeck(bot, 23);
    CHECK(ArmFire(bot));
    CHECK(CharacterDatabase.rows.size() == 1);

    bot->SetGroup(nullptr);
    Tick(10);
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);
    CHECK(bot->GetItemByGuid(resist->GetGUID()) != nullptr);
    CHECK(CharacterDatabase.rows.empty());
    CHECK(CountLogs("no longer in a raid group") == 1);
}

// A group of bots only is not a raid a real player leads: the set comes back the same way.
void ABotOnlyGroupPutsTheSetBack()
{
    Reset();
    Enable(1);
    Group botsOnly;
    Player* bot = MakeBot(1201, "BotsOnly");
    bot->SetGroup(&botsOnly);
    botsOnly.AddMember(bot->GetGUID());
    botsOnly.AddMember(MakeBot(1202, "Other")->GetGUID());
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    Item* resist = ResistNeck(bot, 23);

    // Nothing to arm for: Apply already refuses a group without a real player.
    CHECK(!ArmFire(bot));
    CHECK(!R::Holding(bot));

    // And a set that was on when the real player left goes back on the next tick.
    bot->SetGroup(&g_group);
    JoinGroup(bot);
    CHECK(ArmFire(bot));
    CHECK(R::Holding(bot));
    bot->SetGroup(&botsOnly);
    Tick(10);
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);
    CHECK(bot->GetItemByGuid(resist->GetGUID()) != nullptr);
    CHECK(CharacterDatabase.rows.empty());
}

// The bot left the raid map (the instance, or a teleport out of it): the set comes back.
void LeavingTheRaidMapPutsTheSetBack()
{
    Reset();
    Enable(1);
    static Map openWorld(false);
    Player* bot = MakeBot(1301, "LeftMap");
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    Item* resist = ResistNeck(bot, 23);
    CHECK(ArmFire(bot));
    CHECK(CharacterDatabase.rows.size() == 1);

    bot->SetMap(&openWorld);
    Tick(10);
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);
    CHECK(bot->GetItemByGuid(resist->GetGUID()) != nullptr);
    CHECK(CharacterDatabase.rows.empty());
}

// The release's boss facts follow the held school: a boss of another school is not this set's boss, an ordinary creature
// is not a boss, and a corpse is not alive. The walk behind them is cached for a second, which is what keeps the brain's
// per-tick question off the map.
void TheBossFactsFollowTheHeldSchool()
{
    Reset();
    Enable(1);
    SeedSpellMirror();
    Player* bot = MakeBot(1401, "Facts");
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    ResistNeck(bot, 23);
    bot->SetPosition(0.0f, 0.0f, 0.0f);

    R::HeldBossFacts held = R::HeldBossFactsFor(bot, 60, 80);
    CHECK(!held.alive);                         // nothing is held: no facts

    Creature* onyxia = NewCreature(kFireBossEntry, 50.0f, 0.0f);
    NewCreature(5099u, 5.0f, 0.0f);             // an ordinary creature is not a boss
    NewCreature(kShadowBossEntry, 55.0f, 0.0f);
    Tick(1);

    CHECK(ArmFire(bot));
    held = R::HeldBossFactsFor(bot, 60, 80);
    CHECK(held.alive);
    CHECK(held.withinReleaseRange);
    CHECK(!held.otherSchoolNearest);            // the fire boss (50 yd) is nearer than the shadow one (55 yd)

    // The kill: the corpse stays in the world, so the fire boss stops being alive; the shadow boss is another school.
    onyxia->SetAlive(false);
    Tick(1);
    held = R::HeldBossFactsFor(bot, 60, 80);
    CHECK(!held.alive);
    CHECK(!held.withinReleaseRange);
    CHECK(held.otherSchoolNearest);

    // A second fire boss elsewhere on the map is the same school: alive, but not within the release range.
    NewCreature(kOtherFireBossEntry, 300.0f, 0.0f);
    Tick(1);
    held = R::HeldBossFactsFor(bot, 60, 80);
    CHECK(held.alive);
    CHECK(!held.withinReleaseRange);
    CHECK(held.otherSchoolNearest);             // the shadow boss (55 yd) is the nearest alive one now
}

// The arming scan and the release's "wrong school" reason name the same boss: the nearest listed one inside the range,
// not the first one the walk lists.
void TheNearestListedBossWins()
{
    Reset();
    Enable(1);
    SeedSpellMirror();
    Player* bot = MakeBot(1901, "Nearest");
    JoinGroup(bot);
    bot->SetPosition(0.0f, 0.0f, 0.0f);

    NewCreature(kFireBossEntry, 50.0f, 0.0f);      // fire at 50 yd, listed first
    NewCreature(kShadowBossEntry, 20.0f, 0.0f);    // shadow at 20 yd
    Tick(1);
    R::BossInRange const near = R::NearestListedBossWithin(bot, 60);
    CHECK(near.school == BossSchool(kShadowBossEntry));
    CHECK(near.entry == kShadowBossEntry);

    bot->SetPosition(200.0f, 0.0f, 0.0f);
    Tick(1);
    CHECK(R::NearestListedBossWithin(bot, 60).school == 0);
}

// L4: a swap never starts mid-cast; the arming row asks again on a later tick.
void ACastDefersTheSwap()
{
    Reset();
    Enable(1);
    SeedSpellMirror();
    Player* bot = MakeBot(1801, "Casting");
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    Item* resist = ResistNeck(bot, 23);
    NewCreature(kFireBossEntry, 40.0f, 0.0f);

    bot->SetCasting(true);
    CHECK(!ArmFire(bot));
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByGuid(resist->GetGUID()) != nullptr);

    bot->SetCasting(false);
    CHECK(ArmFire(bot));
    CHECK(R::Holding(bot));
}

// M1 end to end, as the brain runs it: the raid kills Magmadar (fire) and walks on to Gehennas (shadow). The fire set
// comes off at the shadow boss and the shadow set goes on, with no flapping while the raid walks between them.
void TheTwoSchoolRunPutsTheRightSetOnAtTheNextBoss()
{
    Reset();
    Enable(1);
    SeedSpellMirror();
    Player* bot = MakeBot(1601, "Schools");
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    ResistNeck(bot, 23);
    ShadowNeck(bot, 24);

    Creature* magmadar = NewCreature(kOtherFireBossEntry, 0.0f, 0.0f);     // the fire boss the bot dies on
    NewCreature(kFireBossEntry, 400.0f, 0.0f);                             // a fire boss alive in another wing
    Creature* gehennas = NewCreature(kShadowBossEntry, 100.0f, 0.0f);      // the shadow boss the raid walks to

    ai::ReleaseState state;
    int arms = 0;
    int releases = 0;
    bot->SetPosition(20.0f, 0.0f, 0.0f);
    Tick(1);
    CHECK(BrainStep(bot, state, arms, releases) == 1);
    CHECK(R::HeldSchool(bot) == BossSchool(kFireBossEntry));
    CHECK(arms == 1);

    // The pull goes wrong: the bot dies with the set on and the boss dies too. The ghost waits at the entrance.
    bot->SetAlive(false);
    Tick(1);
    bot->SetAlive(true);
    bot->SetPosition(-300.0f, 0.0f, 0.0f);
    Tick(1);
    for (int step = 0; step < 10; ++step)
    {
        Tick(1);
        CHECK(BrainStep(bot, state, arms, releases) == 0);   // the fire boss elsewhere on the map keeps the set
    }
    CHECK(R::Holding(bot));
    CHECK(releases == 0);

    // The run to Gehennas: the fire boss is far, the shadow boss is at the arming distance. The fire set comes off and
    // the next tick arms shadow: one release, one arm.
    bot->SetPosition(85.0f, 0.0f, 0.0f);
    Tick(1);
    CHECK(BrainStep(bot, state, arms, releases) == 2);
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);    // the bot's own neck is back
    Tick(1);
    CHECK(BrainStep(bot, state, arms, releases) == 1);
    CHECK(R::HeldSchool(bot) == BossSchool(kShadowBossEntry));
    CHECK(arms == 2);
    CHECK(releases == 1);

    // Pacing between the two bosses does not flap: the wider release range keeps the shadow set while Gehennas is near.
    for (float x = 90.0f; x >= 25.0f; x -= 5.0f)
    {
        bot->SetPosition(x, 0.0f, 0.0f);
        Tick(1);
        BrainStep(bot, state, arms, releases);
    }
    for (float x = 25.0f; x <= 90.0f; x += 5.0f)
    {
        bot->SetPosition(x, 0.0f, 0.0f);
        Tick(1);
        BrainStep(bot, state, arms, releases);
    }
    CHECK(arms == 2);
    CHECK(releases == 1);
    CHECK(R::HeldSchool(bot) == BossSchool(kShadowBossEntry));

    // Both fire bosses die and Gehennas too: with every listed boss of the map gone the set comes off after the delay.
    magmadar->SetAlive(false);
    gehennas->SetAlive(false);
    Tick(1);
    BrainStep(bot, state, arms, releases);   // the clock starts on the first tick that sees them gone
    Tick(15);
    CHECK(BrainStep(bot, state, arms, releases) == 2);
    CHECK(!R::Holding(bot));
}

// L3: the boss-fact walk is kept per map and instance for a second, for every raid instance that asks. Twenty raids
// asking in the same second, twice each and in a different order, walk their maps once in all: no table size makes the
// twentieth raid walk its map per ask. A map nobody asked about for a minute is dropped, and asking it again walks it.
void ManyRaidsKeepTheirOwnWalk()
{
    Reset();
    Enable(1);
    SeedSpellMirror();

    std::vector<Map*> maps;
    std::vector<Player*> bots;
    int const raids = 20;
    for (int i = 0; i < raids; ++i)
    {
        g_maps.push_back(std::make_unique<Map>(true, uint32(409 + i), uint32(i + 1)));
        Map* map = g_maps.back().get();
        maps.push_back(map);
        NewCreatureOn(map, kFireBossEntry, 20.0f, 0.0f);
        Player* bot = MakeBot(uint64(2000 + i), "Raider", map);
        JoinGroup(bot);
        ResistNeck(bot, 23);
        CHECK(ArmFire(bot));
        bots.push_back(bot);
    }

    // The next second: every raid asks, the last one first, then every raid asks again in its own order.
    Tick(1);                                       // the walks done while arming are a second old now
    for (Map* map : maps)
        map->storeWalks = 0;
    for (auto it = bots.rbegin(); it != bots.rend(); ++it)
        (void)R::HeldBossFactsFor(*it, 60, 80);
    for (Player* bot : bots)
        (void)R::HeldBossFactsFor(bot, 60, 80);
    int walks = 0;
    for (Map* map : maps)
    {
        walks += map->storeWalks;
        CHECK(map->storeWalks == 1);               // one walk, then the second ask answered from it
    }
    CHECK(walks == raids);

    // A minute without a question: the entries are gone, so the next ask walks that map once and caches it again.
    Tick(61);
    for (Map* map : maps)
        map->storeWalks = 0;
    (void)R::HeldBossFactsFor(bots[0], 60, 80);
    CHECK(maps[0]->storeWalks == 1);
    (void)R::HeldBossFactsFor(bots[0], 60, 80);
    CHECK(maps[0]->storeWalks == 1);               // answered from the walk just made
    for (size_t i = 1; i < maps.size(); ++i)
        CHECK(maps[i]->storeWalks == 0);
}

// R4: the hold names the map and instance the set went on for. A brain rebuilt mid-hold (a role or master change builds
// a new release trigger) must not adopt the new location as the arming one: the armed boss is not loaded on the new
// instance, and unknown reads as alive, so the set would stay on for a fight it does not belong to.
void AReinstancedHoldReleasesWithAFreshBrain()
{
    Reset();
    Enable(1);
    SeedSpellMirror();

    g_maps.push_back(std::make_unique<Map>(true, 249u, 1u));
    Map* first = g_maps.back().get();
    g_maps.push_back(std::make_unique<Map>(true, 249u, 2u));
    Map* second = g_maps.back().get();
    NewCreatureOn(first, kFireBossEntry, 20.0f, 0.0f);
    Player* bot = MakeBot(2300, "Reset", first);
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    ResistNeck(bot, 23);
    CHECK(R::Apply(bot, BossSchool(kFireBossEntry), kFireBossEntry));
    CHECK(R::Holding(bot));

    // The reset: the same raid, a new instance, nothing of the old fight loaded, and a fresh release trigger.
    bot->SetMap(second);
    Tick(1);                                       // the world tick leaves it: the bot is still eligible
    CHECK(R::Holding(bot));
    ai::ReleaseState fresh;
    int arms = 0;
    int releases = 0;
    CHECK(BrainStep(bot, fresh, arms, releases) == 2);
    CHECK(releases == 1);
    CHECK(!R::Holding(bot));
}

// M2: the core drops an empty grid while the whole raid waits outside, so the armed boss is not loaded. Unknown is
// alive: the set stays. A recorded respawn (the boss died in this instance) is the answer that lets it come off.
void AnUnloadedBossKeepsTheSet()
{
    Reset();
    Enable(1);
    SeedSpellMirror();
    Player* bot = MakeBot(1701, "Unloaded");
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    ResistNeck(bot, 23);

    Creature* onyxia = NewCreature(kFireBossEntry, 300.0f, 0.0f);
    ai::ReleaseState state;
    int arms = 0;
    int releases = 0;
    Tick(1);
    CHECK(ArmFire(bot));       // the boss is loaded, so the hold learns its spawn
    CHECK(R::Holding(bot));

    // Five minutes of no player near Onyxia: the core drops the grid.
    UnloadCreature(onyxia);
    Tick(1);
    for (int step = 0; step < 40; ++step)          // ten minutes at the entrance
    {
        Tick(15);
        CHECK(BrainStep(bot, state, arms, releases) == 0);
    }
    CHECK(R::Holding(bot));
    CHECK(releases == 0);

    // The spawn now has a respawn time: the boss died in this instance, so the delay decides.
    g_raid.SetCreatureRespawnTime(onyxia->GetSpawnId(), 86400);
    Tick(1);
    CHECK(BrainStep(bot, state, arms, releases) == 0);   // the clock starts on the first tick that sees it dead
    Tick(15);
    CHECK(BrainStep(bot, state, arms, releases) == 2);
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);
}

// A death with the set on is remembered and keeps the hold: the tick never asks for the pieces while the bot is dead or
// after it stands up, and only the brain's "back at the fight" clears the flag (so the graveyard run is not a release).
void ADeathWithTheSetOnIsRemembered()
{
    Reset();
    Enable(1);
    Player* bot = MakeBot(1501, "Wipe");
    JoinGroup(bot);
    Item* own = NewItem(5000, NeckTemplate());
    bot->Place(own, INVENTORY_SLOT_BAG_0, 1);
    Item* resist = ResistNeck(bot, 23);
    CHECK(ArmFire(bot));
    CHECK(!R::Wiped(bot));

    bot->SetAlive(false);
    Tick(30);
    CHECK(R::Wiped(bot));
    CHECK(R::Holding(bot));                     // a wipe is not a release
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == resist);
    CHECK(CharacterDatabase.rows.size() == 1);

    // Raised at the graveyard and running back: still held, still remembered.
    bot->SetAlive(true);
    Tick(30);
    CHECK(R::Wiped(bot));
    CHECK(R::Holding(bot));

    // Back at the fight: the brain clears it, and a later walk-away is a normal distance release.
    R::ClearWiped(bot);
    CHECK(!R::Wiped(bot));
    CHECK(R::Holding(bot));
    CHECK(R::Restore(bot, "release"));
    CHECK(!R::Holding(bot));
    CHECK(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, 1) == own);
}

// A server whose hold table is an older shape (the five-column round-1 table, or the six of the state migration that is
// still missing `boss_entry`) ignores its stored holds; with the feature off that must not happen silently, and the line
// names both migrations, once, whatever the reloads.
void AnOldTableShapeIsLoggedOnce()
{
    Reset();
    Enable(0);
    CharacterDatabase.availableColumns = 5;

    R::LoadAtStartup();
    CHECK(CharacterDatabase.probes == 1);        // one question, as before
    CHECK(CharacterDatabase.holdReads == 0);     // and no read: a statement naming the missing column would abort the world
    CHECK(CountLogs("2026_11_25_00_tb_resist_hold_state.sql") == 1);
    CHECK(CountLogs("2026_11_25_10_tb_resist_hold_boss.sql") == 1);

    R::LoadAtStartup();
    Enable(0);                                   // a reload probes again (the migrations may have been applied since)...
    R::LoadAtStartup();
    CHECK(CountLogs("2026_11_25_00_tb_resist_hold_state.sql") == 1);   // ...and still says it once

    // The state migration only: the table still lacks the boss entry, and the same line says so once.
    CharacterDatabase.availableColumns = 6;
    Enable(0);
    R::LoadAtStartup();
    CHECK(CharacterDatabase.holdReads == 0);
    CHECK(CountLogs("2026_11_25_10_tb_resist_hold_boss.sql") == 1);

    // Both migrations applied: the store answers again and nothing more is logged.
    CharacterDatabase.availableColumns = 7;
    Enable(0);
    R::LoadAtStartup();
    CHECK(CountLogs("2026_11_25_00_tb_resist_hold_state.sql") == 1);
}

} // namespace

int main()
{
    sConfigMgr = &g_config;

    // First: ResetForTest forgets the store probe, so every scenario asks its own question; the missing-store one runs
    // first anyway, with no store at all.
    MissingStoreRefusesTheSwap();
    BaselineSwapAndRestore();
    RefusedWriteBlocksTheSwap();
    TheTickLeavesAFreshSetAlone();
    BagSpaceFreesAfterTheRetriesRanOut();
    DisableKeepsAnUnrestorableHold();
    ABankPieceKeepsTheHold();
    DisabledWithoutAStoreDoesNothing();
    DisabledStillRestoresAStoredHold();
    ALogoutHandsTheHoldToTheNextLogin();
    LeavingTheGroupPutsTheSetBack();
    ABotOnlyGroupPutsTheSetBack();
    LeavingTheRaidMapPutsTheSetBack();
    TheBossFactsFollowTheHeldSchool();
    TheNearestListedBossWins();
    ACastDefersTheSwap();
    TheTwoSchoolRunPutsTheRightSetOnAtTheNextBoss();
    AnUnloadedBossKeepsTheSet();
    ManyRaidsKeepTheirOwnWalk();
    AReinstancedHoldReleasesWithAFreshBrain();
    ADeathWithTheSetOnIsRemembered();
    AnOldTableShapeIsLoggedOnce();

    std::printf("resist_gear_host_check: %d checks, %d failed\n", g_checks, g_fail);
    std::printf("RESULT: %s\n", g_fail == 0 ? "PASS" : "FAIL");
    return g_fail == 0 ? 0 : 1;
}
