// Core-free decision predicates for automatic class-spell training (forever/src/host/TbAutoTrain.cpp).
// Tested standalone by forever/tools/test_autotrain.cpp and tools/test_pool_spell_learning.cpp.
#pragma once

#include <cstdint>

namespace tbhost
{
namespace autotrain
{

// The class ids the spell tables name, from the core's SharedDefines.h; the header stays core-free for the standalone test.
enum class PlayerClass : std::uint8_t
{
    Warrior = 1,
    Paladin = 2,
    Hunter  = 3,
    Rogue   = 4,
    Priest  = 5,
    Shaman  = 7,
    Mage    = 8,
    Warlock = 9,
    Druid   = 11,
};

// Which spell sync is asking for a pool bot's class book spells. A level-up and `.tb train` always teach them;
// a login only restores them when the dropped-spell setting is on, or when the bot has none at all yet.
enum class SpellEvent : std::uint8_t
{
    Login,
    LevelUp,
    Command,
};

struct BookSpell
{
    std::uint8_t playerClass;
    std::uint8_t level;
    std::uint32_t spellId;
};

// TB's level-gated class book list (AutoLearnSpellAction::LearnDroppedSpells): the dungeon/raid book ranks and the
// class spells no trainer on the realm teaches. A row is taught once the bot reaches `level`.
inline constexpr BookSpell kBookSpells[] = {
    { std::uint8_t(PlayerClass::Warrior), 60, 25289 },
    { std::uint8_t(PlayerClass::Warrior), 60, 25288 },
    { std::uint8_t(PlayerClass::Warrior), 60, 25286 },
    { std::uint8_t(PlayerClass::Warrior), 60, 25958 },
    { std::uint8_t(PlayerClass::Paladin), 60, 25291 },
    { std::uint8_t(PlayerClass::Paladin), 60, 25290 },
    { std::uint8_t(PlayerClass::Paladin), 60, 25292 },
    { std::uint8_t(PlayerClass::Hunter),  60, 19801 },
    { std::uint8_t(PlayerClass::Hunter),  60, 25296 },
    { std::uint8_t(PlayerClass::Hunter),  60, 25294 },
    { std::uint8_t(PlayerClass::Hunter),  60, 25295 },
    { std::uint8_t(PlayerClass::Rogue),   60, 25300 },
    { std::uint8_t(PlayerClass::Rogue),   60, 25347 },
    { std::uint8_t(PlayerClass::Rogue),   60, 25302 },
    { std::uint8_t(PlayerClass::Rogue),   60, 31016 },
    { std::uint8_t(PlayerClass::Priest),  48, 21562 },
    { std::uint8_t(PlayerClass::Priest),  60, 25314 },
    { std::uint8_t(PlayerClass::Priest),  60, 25315 },
    { std::uint8_t(PlayerClass::Priest),  60, 25316 },
    { std::uint8_t(PlayerClass::Priest),  60, 21564 },
    { std::uint8_t(PlayerClass::Priest),  60, 27683 },
    { std::uint8_t(PlayerClass::Shaman),  60, 29228 },
    { std::uint8_t(PlayerClass::Shaman),  60, 25359 },
    { std::uint8_t(PlayerClass::Shaman),  60, 25357 },
    { std::uint8_t(PlayerClass::Shaman),  60, 25361 },
    { std::uint8_t(PlayerClass::Mage),    56, 23028 },
    { std::uint8_t(PlayerClass::Mage),    60, 28612 },
    { std::uint8_t(PlayerClass::Mage),    60, 28609 },
    { std::uint8_t(PlayerClass::Mage),    60, 25345 },
    { std::uint8_t(PlayerClass::Mage),    60, 25306 },
    { std::uint8_t(PlayerClass::Mage),    60, 25304 },
    { std::uint8_t(PlayerClass::Mage),    60, 28271 },
    { std::uint8_t(PlayerClass::Mage),    60, 3723 },
    { std::uint8_t(PlayerClass::Warlock), 50, 1122 },
    { std::uint8_t(PlayerClass::Warlock), 60, 18540 },
    { std::uint8_t(PlayerClass::Warlock), 60, 25311 },
    { std::uint8_t(PlayerClass::Warlock), 60, 25309 },
    { std::uint8_t(PlayerClass::Warlock), 60, 25307 },
    { std::uint8_t(PlayerClass::Warlock), 60, 28610 },
    { std::uint8_t(PlayerClass::Druid),   50, 21849 },
    { std::uint8_t(PlayerClass::Druid),   60, 31018 },
    { std::uint8_t(PlayerClass::Druid),   60, 25297 },
    { std::uint8_t(PlayerClass::Druid),   60, 25299 },
    { std::uint8_t(PlayerClass::Druid),   60, 25298 },
    { std::uint8_t(PlayerClass::Druid),   60, 21850 },
};

// The level of `spellId` in the class book table, or 0 when the class does not list it.
inline std::uint8_t BookSpellLevel(std::uint8_t playerClass, std::uint32_t spellId)
{
    for (BookSpell const& row : kBookSpells)
        if (row.playerClass == playerClass && row.spellId == spellId)
            return row.level;
    return 0;
}

// The 1.12-era spell ids of the class skill lines end below 100000; retail-era spells sit far above it.
inline constexpr uint32_t kClassicSpellIdEnd = 100000;

inline bool ShouldSkipRetailChainless(uint32_t spellId, uint32_t spellRank)
{
    return spellRank == 0 && spellId >= kClassicSpellIdEnd;
}

inline bool ShouldRemovePostTrain(uint32_t spellId, uint32_t spellRank, bool knownBefore)
{
    return !knownBefore && ShouldSkipRetailChainless(spellId, spellRank);
}

inline bool ShouldTeachClassLineSpell(uint8_t spellLevel, uint8_t botLevel,
    uint32_t spellFamily, uint32_t classFamily, bool alreadyKnown,
    uint32_t spellId, uint32_t spellRank)
{
    if (alreadyKnown || spellLevel == 0 || spellLevel > botLevel || spellFamily != classFamily)
        return false;
    return !ShouldSkipRetailChainless(spellId, spellRank);
}

inline bool ShouldAutoTrainOnEvent(bool flagEnabled, bool isBot)
{
    return flagEnabled && isBot;
}

inline bool ShouldLearnBookSpell(uint8_t bookLevel, uint8_t botLevel, bool alreadyKnown)
{
    return !alreadyKnown && botLevel >= bookLevel;
}

// A login restores only with the setting on, or on the bot's first book sync this run (a fresh or never-seeded bot,
// or one that was created before the list existed). A level-up and `.tb train` always teach the level's book spells.
inline bool ShouldRestoreDroppedSpells(bool settingOn, SpellEvent event, bool knowsAnyBookSpell)
{
    return settingOn || event != SpellEvent::Login || !knowsAnyBookSpell;
}

inline bool ShouldLearnExtraSpell(bool isPoolBot, bool spellExists, bool alreadyKnown)
{
    return isPoolBot && spellExists && !alreadyKnown;
}

inline uint32_t NetTrainerTaught(uint32_t trainerTaught, uint32_t removedCount)
{
    return trainerTaught > removedCount ? trainerTaught - removedCount : 0;
}

} // namespace autotrain
} // namespace tbhost
