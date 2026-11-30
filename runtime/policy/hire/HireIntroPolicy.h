#pragma once

// The hire's party-chat introduction: what the companion is and the tools it
// arrived with, so the player knows the build before the first pull. Pure
// shaping and class data: no core or engine headers, unit-tested standalone
// (tools/test_hire_intro_policy.cpp). The caller owns the live reads (spellbook,
// talent trees) and the party send.

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "../../HireSpecPolicy.h"

namespace TortoiseBots
{

// "My spec is frost mage (dps), talents 0/7/0." Role is omitted when empty
// (unknown), never invented.
inline std::string ComposeHireSpecLine(std::string const& specName, std::string const& className,
    std::string const& roleWord, int tree0, int tree1, int tree2)
{
    std::string line = "My spec is " + specName + " " + className;
    if (!roleWord.empty())
        line += " (" + roleWord + ")";
    line += ", talents " + std::to_string(tree0) + "/" + std::to_string(tree1) + "/" +
        std::to_string(tree2) + ".";
    return line;
}

// Join preformatted spell names for one chat line. Caps both count and bytes so
// the client never truncates it: leftovers collapse into ", and N more". At
// least one name is always kept whole; empty input yields "" (the caller posts
// the spec line alone).
inline std::string FormatHireSpellList(std::vector<std::string> const& names, std::size_t maxNames = 10,
    std::size_t maxChars = 200)
{
    if (names.empty())
        return "";
    std::size_t shown = names.size() > maxNames ? maxNames : names.size();
    std::string joined;
    auto join = [&]()
    {
        joined.clear();
        for (std::size_t i = 0; i < shown; ++i)
        {
            if (i)
                joined += ", ";
            joined += names[i];
        }
    };
    join();
    while (shown > 1 && joined.size() > maxChars)
    {
        --shown;
        join();
    }
    std::size_t omitted = names.size() - shown;
    if (omitted > 0)
        joined += ", and " + std::to_string(omitted) + " more";
    return joined;
}

// The intro goes out exactly once, and only when both ends are live. Callers
// hold the actual send; this only decides.
inline bool ShouldAnnounceHireIntro(bool introSent, bool botReady, bool masterReady)
{
    return !introSent && botReady && masterReady;
}

// Shaman tank is the one hire whose key spells differ from its class list: a
// shaman forcing the tank role must see the tank kit (taunt, shocks,
// Stormstrike, Rockbiter, Stoneclaw), not the healer chain heads.
inline bool HireIntroUseTankWishlist(uint8_t classId, uint8_t role)
{
    return classId == kHireClassShaman && role == kHireRoleTank;
}

// Rank-CHAIN heads for the key-spell line, best first, per class. The caller
// resolves each head to the highest rank the bot actually knows, so the line
// names the kit-defining spells at the hire's own level instead of whatever
// the spellbook happened to iterate first. Passives are skipped at the call
// site; every chain below is reachable through the trainer scan, the starting
// spellbook rows or the quest rows.
inline uint32_t IntroWishlist(uint8_t classId, std::size_t rank)
{
    // Warrior: Whirlwind chain head 1680 (r2 2381, r3 5120), Mortal Strike
    // 12294, Bloodthirst 23881, Shield Slam 23922, Revenge 6572, Sunder 7386,
    // Shield Block 2565, Taunt 355.
    static uint32_t const warrior[] = { 1680, 12294, 23881, 23922, 6572, 7386, 2565, 355 };
    // Paladin: Judgement 20271, Hammer of Justice 853, Divine Shield 642,
    // Hand of Protection 1022, Hand of Freedom 1044, Holy Light 635.
    static uint32_t const paladin[] = { 20271, 853, 642, 1022, 1044, 635 };
    // Hunter: Call Pet 883, Dismiss Pet 2641, Tame Beast 1515, Concussive
    // Shot 5116, Arcane Shot 3044, Serpent Sting 1978.
    static uint32_t const hunter[] = { 883, 2641, 1515, 5116, 3044, 1978 };
    // Rogue: Sinister Strike 1757, Eviscerate 2098, Gouge 1776, Kick 1766,
    // Evasion 5277, Sprint 2983, Slice and Dice 5171, Expose Armor 8647.
    static uint32_t const rogue[] = { 1757, 2098, 1776, 1766, 5277, 2983, 5171, 8647 };
    // Priest: Power Word: Shield 17, Renew 139, Flash Heal 2061, Prayer of
    // Fortitude 21562 (rank 1; the only trainer-less rank), Mind Blast 8092,
    // Shadow Word: Pain 589.
    static uint32_t const priest[] = { 17, 139, 2061, 21562, 8092, 589 };
    // Shaman: Healing Wave 331, Lesser Healing Wave 8004, Chain Heal 1064,
    // Lightning Bolt 403, Earth Shock 8042, Rockbiter Weapon 8017.
    static uint32_t const shaman[] = { 331, 8004, 1064, 403, 8042, 8017 };
    // Mage: Frost Armor 168, Fireball 133, Frostbolt 116, Polymorph 118,
    // Conjure Water 5504, Arcane Intellect 1459.
    static uint32_t const mage[] = { 168, 133, 116, 118, 5504, 1459 };
    // Warlock: Imp 688, Voidwalker 697, Succubus 712, Inferno 1122,
    // Corruption 172, Immolate 348.
    static uint32_t const warlock[] = { 688, 697, 712, 1122, 172, 348 };
    // Druid: Rejuvenation 774, Regrowth 8936, Healing Touch 5185, Aquatic
    // Form 1066, Bear Form 5487, Dire Bear Form 9634.
    static uint32_t const druid[] = { 774, 8936, 5185, 1066, 5487, 9634 };

    struct Row
    {
        uint8_t classId;
        uint32_t const* ids;
        std::size_t count;
    };
    static Row const rows[] = {
        { kHireClassWarrior, warrior, sizeof(warrior) / sizeof(warrior[0]) },
        { kHireClassPaladin, paladin, sizeof(paladin) / sizeof(paladin[0]) },
        { kHireClassHunter, hunter, sizeof(hunter) / sizeof(hunter[0]) },
        { kHireClassRogue, rogue, sizeof(rogue) / sizeof(rogue[0]) },
        { kHireClassPriest, priest, sizeof(priest) / sizeof(priest[0]) },
        { kHireClassShaman, shaman, sizeof(shaman) / sizeof(shaman[0]) },
        { kHireClassMage, mage, sizeof(mage) / sizeof(mage[0]) },
        { kHireClassWarlock, warlock, sizeof(warlock) / sizeof(warlock[0]) },
        { kHireClassDruid, druid, sizeof(druid) / sizeof(druid[0]) },
    };
    for (Row const& row : rows)
        if (row.classId == classId && rank < row.count)
            return row.ids[rank];
    return 0;
}

// Role-aware pick: the shaman tank uses its own kit list; every other
// class/role falls through to the class list. role uses the ai::BOT_ROLE bits.
inline uint32_t IntroWishlist(uint8_t classId, uint8_t role, std::size_t rank)
{
    if (HireIntroUseTankWishlist(classId, role))
    {
        // Tank shaman: Earthshaker Slam 51365, Earth Shock 8042, Stormstrike
        // 17364, Lightning Strike 51387, Rockbiter 8017, Stoneclaw 5730,
        // Lightning Shield 324, Lightning Bolt 403.
        static uint32_t const tank[] = { 51365, 8042, 17364, 51387, 8017, 5730, 324, 403 };
        return rank < sizeof(tank) / sizeof(tank[0]) ? tank[rank] : 0;
    }
    return IntroWishlist(classId, rank);
}

// Walk the class/role wishlist in rank order and collect up to maxNames names.
// knownName(head) returns the display name of the highest rank the bot knows in
// that chain, or "" when it knows none (or only a passive rank); those chains
// are skipped, not stopped on. An unknown class or an exhausted wishlist ends
// the walk, so a class with no key spells yields no line.
template <typename KnownName>
std::vector<std::string> CollectHireKeySpells(uint8_t classId, uint8_t role, KnownName&& knownName,
    std::size_t maxNames = 10)
{
    std::vector<std::string> names;
    for (std::size_t rank = 0; names.size() < maxNames; ++rank)
    {
        uint32_t const head = IntroWishlist(classId, role, rank);
        if (!head)
            break;
        std::string name = knownName(head);
        if (!name.empty())
            names.push_back(std::move(name));
    }
    return names;
}

} // namespace TortoiseBots
