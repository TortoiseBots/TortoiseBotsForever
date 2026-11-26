// Standalone test of the pure spell-school choice policy (ai/playerbot/policy/combat/SpellSchoolChoicePolicy.h; issue #48,
// school-switch round 1):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_spell_school_choice.cpp -o /tmp/test_spell_school_choice && /tmp/test_spell_school_choice
//
// The school indexes are the core's SpellEntry::School (normal 0, holy 1, fire 2, nature 3, frost 4, shadow 5, arcane 6); a
// taken percent of 100 is plain damage, 150 is half again as much (the Death Talon frost vulnerability).
#include "ai/playerbot/policy/combat/SpellSchoolChoicePolicy.h"

#include <cstdint>
#include <cstdio>
#include <string>

namespace P = ai;

namespace
{
int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

constexpr int Fire = 2, Frost = 4, Shadow = 5, Arcane = 6;
constexpr int NotSchool = -1;

std::uint8_t Bit(int school)
{
    return std::uint8_t(1u << school);
}

// Every school takes plain damage: the state of a creature with no immunity and no damage-taken aura.
P::SchoolState Plain()
{
    P::SchoolState state{};
    for (int school = 0; school < 7; ++school)
        state.takenPct[school] = 100;
    return state;
}

// The mage fire kit: fire is the main school, frost and arcane are the fallbacks.
constexpr std::uint8_t MageFire = 0x40 | 0x10 | 0x04;   // arcane | frost | fire

void MainImmuneSwitchesToBestKnown()
{
    // A template-immune fire mage must not stand idle on its main school: any known school the target takes is better, and
    // with every school equal the first fallback row (frost, the lower school index) wins.
    P::SchoolState state = Plain();
    state.immuneMask = Bit(Fire);
    CHECK(P::PickSchool(state, MageFire, Fire, 10) == Frost);

    // The best known fallback wins over the row order when it takes more damage.
    state.takenPct[Arcane] = 120;
    CHECK(P::PickSchool(state, MageFire, Fire, 10) == Arcane);
}

void VulnerableBelowGainStays()
{
    // The Death Talon case: one point below the gain the Fire mage keeps Fireball (the switch costs the main school's
    // talents and cooldowns for a gain too small to be worth it).
    P::SchoolState state = Plain();
    state.takenPct[Frost] = 109;
    CHECK(P::PickSchool(state, MageFire, Fire, 10) == NotSchool);
}

void VulnerableAtGainSwitches()
{
    // At exactly the gain the switch happens (>=, not >).
    P::SchoolState state = Plain();
    state.takenPct[Frost] = 110;
    CHECK(P::PickSchool(state, MageFire, Fire, 10) == Frost);
}

void AllKnownImmuneStays()
{
    // Nothing to switch to: a frost mage on a frost- and fire-immune target stays (the rotation falls through on its own).
    P::SchoolState state = Plain();
    state.immuneMask = Bit(Fire) | Bit(Frost) | Bit(Arcane);
    CHECK(P::PickSchool(state, MageFire, Frost, 10) == NotSchool);

    // A creature immune to every school the bot's spec knows: still no pick, and no school outside the mask is ever picked.
    state.immuneMask = 0x7F;
    CHECK(P::PickSchool(state, 0, Fire, 10) == NotSchool);
}

void TieKeepsCsvOrder()
{
    // Frost and arcane take the same amount: the row that comes first in school-nukes.csv wins, and the rows are written in
    // school order (frost 4 before arcane 6) after the main row.
    P::SchoolState state = Plain();
    state.takenPct[Frost] = 150;
    state.takenPct[Arcane] = 150;
    CHECK(P::PickSchool(state, MageFire, Fire, 10) == Frost);

    // The same rule on the immunity path.
    state.immuneMask = Bit(Fire);
    CHECK(P::PickSchool(state, MageFire, Fire, 10) == Frost);
}

void UnknownSchoolsAreNotPicked()
{
    // Only the schools in knownMask are candidates, however good another school looks.
    P::SchoolState state = Plain();
    state.takenPct[Frost] = 200;
    CHECK(P::PickSchool(state, Bit(Fire) | Bit(Arcane), Fire, 10) == NotSchool);

    // A main school that is not a school at all has no baseline: no pick.
    CHECK(P::PickSchool(state, MageFire, NotSchool, 10) == NotSchool);
}

void ImmuneCandidatesAreSkipped()
{
    // The vulnerability path never picks a school the target is immune to, even at the larger gain.
    P::SchoolState state = Plain();
    state.takenPct[Frost] = 180;
    state.takenPct[Arcane] = 130;
    state.immuneMask = Bit(Frost);
    CHECK(P::PickSchool(state, MageFire, Fire, 10) == Arcane);

    // A main school the aura says is immune is the immune case, minGainPct and all: frost's 105 is not the baseline then.
    state = Plain();
    state.immuneMask = Bit(Fire);
    state.takenPct[Frost] = 105;
    CHECK(P::PickSchool(state, MageFire, Fire, 10) == Frost);
}

void PointsGainOnAScaledMainSchool()
{
    // The main school already takes more than plain damage, so a relative gain would demand a bigger fallback than the rule
    // does. 160 is a 10 point gain over 150 and switches; at 10 % relative it would not (150 + 10 % = 165).
    std::uint8_t const warlock = Bit(Shadow) | Bit(Fire);
    P::SchoolState state = Plain();
    state.takenPct[Shadow] = 150;
    state.takenPct[Fire] = 160;
    CHECK(P::PickSchool(state, warlock, Shadow, 10) == Fire);

    // One point below the points bar stays.
    state.takenPct[Fire] = 159;
    CHECK(P::PickSchool(state, warlock, Shadow, 10) == NotSchool);

    // A larger main percent does not widen the bar either: 200 switches to 210, where 10 % relative would ask for 220.
    state.takenPct[Shadow] = 200;
    state.takenPct[Fire] = 210;
    CHECK(P::PickSchool(state, warlock, Shadow, 10) == Fire);
}

void SpecOfTheCachedTalentSpecValue()
{
    // The engine caches the bot's spec as PlayerTalentSpec ((class * 3 - 2) + tab, PlayerbotAI::UpdateTalentSpec). The cast's
    // trigger and action get that cached value, not the talent scan, so the slot must map back to the kit's tab.
    CHECK(std::string(P::SpecNameOfTalentSpec(8, 22)) == "arcane");      // mage arcane
    CHECK(std::string(P::SpecNameOfTalentSpec(8, 23)) == "fire");        // mage fire
    CHECK(std::string(P::SpecNameOfTalentSpec(8, 24)) == "frost");       // mage frost
    CHECK(std::string(P::SpecNameOfTalentSpec(9, 25)) == "affliction");  // warlock affliction
    CHECK(std::string(P::SpecNameOfTalentSpec(9, 27)) == "destruction");
    CHECK(std::string(P::SpecNameOfTalentSpec(5, 15)) == "shadow");      // priest shadow
    CHECK(std::string(P::SpecNameOfTalentSpec(11, 31)) == "balance");    // druid balance
    CHECK(std::string(P::SpecNameOfTalentSpec(7, 19)) == "elemental");   // shaman elemental

    // Not a spec value of this class: invalid, a slot past the third tab, and a value below the class's first slot.
    CHECK(std::string(P::SpecNameOfTalentSpec(8, 0)).empty());
    CHECK(std::string(P::SpecNameOfTalentSpec(8, 25)).empty());
    CHECK(std::string(P::SpecNameOfTalentSpec(8, 21)).empty());

    // A class with no rows has no spec name, however valid its slot.
    CHECK(std::string(P::SpecNameOfTalentSpec(1, 1)).empty());   // warrior arms
    CHECK(std::string(P::SpecNameOfTalentSpec(4, 10)).empty());  // rogue assassination
}

void SpellNamesMatchLikeTheCsvAndTheAction()
{
    // The suppression compares the table's row name with the action's spell name, written in the other case.
    CHECK(P::SameSpellName("Fireball", "fireball"));
    CHECK(P::SameSpellName("frostbolt", "Frostbolt"));
    CHECK(P::SameSpellName("Smite", "smite"));
    CHECK(P::SameSpellName("Mind Blast", "mind blast"));
    CHECK(!P::SameSpellName("Fireball", "Frostbolt"));
    CHECK(!P::SameSpellName("Fireball", "Fireballs"));
    CHECK(!P::SameSpellName("Fireball", "firebal"));

    // No row means no claim: a null or empty side never matches.
    CHECK(!P::SameSpellName("", ""));
    CHECK(!P::SameSpellName("", "fireball"));
    CHECK(!P::SameSpellName("fireball", ""));
    CHECK(!P::SameSpellName(nullptr, "fireball"));
}

void TheChoiceTakesTheMainNukesOwnSlot()
{
    // Round 2: the switch adds no row. The main nuke's action asks this, so its answer is only ever "the fallback in my
    // slot", "my own spell", or, while my school is immune and nothing can replace the cast, "no cast".
    CHECK(P::CastChoice(false, false) == P::kSchoolCastMain);

    // A vulnerable target with a castable fallback (Death Talon): the fallback takes the filler's turn.
    CHECK(P::CastChoice(false, true) == P::kSchoolCastFallback);

    // The main school immune is the stronger case; a fallback castable now is still the answer.
    CHECK(P::CastChoice(true, true) == P::kSchoolCastFallback);

    // The main school immune and the fallback uncastable (cooldown, mana, range): stand the slot down rather than cast into
    // an immunity; the kit's other rows decide.
    CHECK(P::CastChoice(true, false) == P::kSchoolStepAside);
}

void TheMemoLastsAQuarterSecond()
{
    // One reading per bot per interval: the trigger-equivalent cast, its reach prerequisite and its action log all ask in a
    // tick, and a target aura that changes the answer must be seen within 250 ms ("aura gone -> back to normal").
    CHECK(P::kSchoolMemoMs == 250);
    CHECK(P::MemoFresh(7, 23, 1000, 7, 23, 1000));
    CHECK(P::MemoFresh(7, 23, 1000, 7, 23, 1249));

    // Expiry: the 250th millisecond is already stale, and a new target or spec never reuses the old answer.
    CHECK(!P::MemoFresh(7, 23, 1000, 7, 23, 1250));
    CHECK(!P::MemoFresh(7, 23, 1000, 8, 23, 1010));
    CHECK(!P::MemoFresh(7, 23, 1000, 7, 24, 1010));

    // The engine's millisecond counter wraps; a reading from just before the wrap is still fresh just after it.
    CHECK(P::MemoFresh(7, 23, 0xFFFFFFE0u, 7, 23, 0x00000010u));   // 48 ms across the wrap

    // The key is the whole unit identity, not the guid counter: a player and a creature (or two creatures of different
    // generators) share the counter, and the answer names a spell to cast at THAT unit.
    CHECK(!P::MemoFresh(0x0000000100000005ull, 23, 1000, 0x0000000200000005ull, 23, 1010));
    CHECK(P::MemoFresh(0x0000000100000005ull, 23, 1000, 0x0000000100000005ull, 23, 1010));
}

void TheFillerRowIsTheOnlyRowWithAFillerName()
{
    // The switch rewrites one row per kit, the filler, queued as "<spell> filler". The engine derives that row's node from the
    // plain action's node, so the base name must come back exactly, and no plain action name may look like a filler row.
    CHECK(P::SchoolFillerBase("shadow bolt filler") == "shadow bolt");
    CHECK(P::SchoolFillerBase("arcane missiles filler") == "arcane missiles");
    CHECK(P::SchoolFillerBase("mind blast").empty());
    CHECK(P::SchoolFillerBase("mind flay").empty());
    CHECK(P::SchoolFillerBase("filler").empty());
    CHECK(P::SchoolFillerBase(" filler").empty());
    CHECK(P::SchoolFillerBase("").empty());
    CHECK(P::SchoolFillerBase("fireball filler extra").empty());
}

void TheFillerKeepsItsTurnAgainstAnImmuneTarget()
{
    // With the switch off a kit's filler row is the plain row's cast, so one queue entry holds both ("shadow bolt filler" and
    // "shadow bolt"), as dev's merge by name did: a plain row that failed this tick does not leave the filler retrying the same
    // spell. Only the filler row's own name carries the suffix.
    CHECK(P::QueueEntry("shadow bolt filler", false) == "shadow bolt");
    CHECK(P::QueueEntry("shadow bolt", false) == "shadow bolt");
    CHECK(P::QueueEntry("mind flay filler", false) == "mind flay");
    CHECK(P::QueueEntry("arcane missiles filler", false) == "arcane missiles");
    CHECK(P::QueueEntry("fireball", false) == "fireball");
    CHECK(P::QueueEntry("filler", false) == "filler");
    CHECK(P::QueueEntry(" filler", false) == " filler");
    CHECK(P::QueueEntry("fireball filler extra", false) == "fireball filler extra");
    CHECK(P::QueueEntry("", false) == "");
    CHECK(P::QueueEntry(std::string("shadow bolt filler"), false) == std::string_view("shadow bolt"));

    // With it on the filler is a different cast (it may cast another school's nuke), so it keeps its own entry.
    CHECK(P::QueueEntry("shadow bolt filler", true) == "shadow bolt filler");
    CHECK(P::QueueEntry("fireball filler", true) == "fireball filler");
    CHECK(P::QueueEntry("fireball", true) == "fireball");
    CHECK(P::QueueEntry("fireball filler extra", true) == "fireball filler extra");

    // The tick this case is about: a fire mage against a fire-immune target. The plain Fireball row (the debuff row,
    // ACTION_NORMAL + 1) is queued and cannot land, so with the switch on the two entries differ and the plain row's refusal
    // leaves the filler its turn; its own answer for the same target is the fallback, so the filler casts Frostbolt.
    P::SchoolState state = Plain();
    state.immuneMask = Bit(Fire);
    CHECK(P::QueueEntry("fireball filler", true) != P::QueueEntry("fireball", true));
    CHECK(P::PickSchool(state, MageFire, Fire, 10) == Frost);
    CHECK(P::CastChoice(true, true) == P::kSchoolCastFallback);

    // With the switch off the two requests share one entry, the plain row owns it and no filler action is chosen at all: the
    // tick that failed live.
    CHECK(P::QueueEntry("fireball filler", false) == P::QueueEntry("fireball", false));
}

void GainIsTheMainSchoolsPercentPlusMin()
{
    // Warlock: shadow main at 100, Searing Pain (fire) at 150. A 60 point minimum refuses the row, a 50 point one takes it
    // (the test is >=, exactly at the gain).
    std::uint8_t const warlock = Bit(Shadow) | Bit(Fire);
    P::SchoolState state = Plain();
    state.takenPct[Fire] = 150;
    CHECK(P::PickSchool(state, warlock, Shadow, 60) == NotSchool);
    CHECK(P::PickSchool(state, warlock, Shadow, 50) == Fire);

    // The main school's own damage-taken aura raises the bar with it: shadow at 150 needs fire at 210 for a 60 point gain.
    state.takenPct[Shadow] = 150;
    state.takenPct[Fire] = 200;
    CHECK(P::PickSchool(state, warlock, Shadow, 60) == NotSchool);
    CHECK(P::PickSchool(state, warlock, Shadow, 50) == Fire);   // 200 >= 150 + 50
    state.takenPct[Fire] = 210;
    CHECK(P::PickSchool(state, warlock, Shadow, 60) == Fire);
}
}

int main()
{
    MainImmuneSwitchesToBestKnown();
    VulnerableBelowGainStays();
    VulnerableAtGainSwitches();
    AllKnownImmuneStays();
    TieKeepsCsvOrder();
    UnknownSchoolsAreNotPicked();
    ImmuneCandidatesAreSkipped();
    PointsGainOnAScaledMainSchool();
    GainIsTheMainSchoolsPercentPlusMin();
    SpecOfTheCachedTalentSpecValue();
    SpellNamesMatchLikeTheCsvAndTheAction();
    TheChoiceTakesTheMainNukesOwnSlot();
    TheMemoLastsAQuarterSecond();
    TheFillerRowIsTheOnlyRowWithAFillerName();
    TheFillerKeepsItsTurnAgainstAnImmuneTarget();
    if (g_fail)
    {
        std::printf("%d of %d checks FAILED\n", g_fail, g_checks);
        return 1;
    }
    std::printf("all %d checks passed\n", g_checks);
    return 0;
}
