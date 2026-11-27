// Portal policy unit test: city matching, refusal order, service formatting.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_mage_portal_policy.cpp -o /tmp/test_mage_portal_policy
//   /tmp/test_mage_portal_policy

#include "../ai/playerbot/MagePortalPolicy.h"

#include <cstdio>

#define CHECK(x) do { \
    if (!(x)) { \
        std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); \
        return 1; \
    } \
} while (0)

int main()
{
    // Table: 13 castable portals, 1851 excluded.
    size_t count = 0;
    ai::MagePortalSpell const* table = ai::MagePortalTable(&count);
    CHECK(count == 13);
    for (size_t i = 0; i < count; ++i)
        CHECK(table[i].spellId != 1851);

    // Exact match, any case.
    CHECK(ai::MatchPortalCity("Ironforge") == 11416);
    CHECK(ai::MatchPortalCity("ironforge") == 11416);
    CHECK(ai::MatchPortalCity("STORMWIND") == 10059);
    CHECK(ai::MatchPortalCity("Alah'Thalas") == 49004);

    // Unique prefix matches.
    CHECK(ai::MatchPortalCity("iron") == 11416);
    CHECK(ai::MatchPortalCity("thera") == 49365);
    CHECK(ai::MatchPortalCity("kara") == 28148);

    // Unknown or ambiguous queries refuse.
    CHECK(ai::MatchPortalCity("Moon") == 0);
    CHECK(ai::MatchPortalCity("") == 0);
    CHECK(ai::MatchPortalCity("   ") == 0);
    CHECK(ai::MatchPortalCity("s") == 0);

    // Refusal order: dead > combat > casting > not-mage > unknown > not-learned.
    // Moving never refuses: the caller stops the bot first.
    ai::PortalCastFacts ok;
    CHECK(ai::CheckPortalCast(ok, 11416, true) == ai::PortalRefusal::None);
    ai::PortalCastFacts dead = ok;
    dead.alive = false;
    dead.inCombat = true;
    CHECK(ai::CheckPortalCast(dead, 11416, true) == ai::PortalRefusal::Dead);
    ai::PortalCastFacts combat = ok;
    combat.inCombat = true;
    combat.casting = true;
    CHECK(ai::CheckPortalCast(combat, 11416, true) == ai::PortalRefusal::InCombat);
    ai::PortalCastFacts casting = ok;
    casting.casting = true;
    CHECK(ai::CheckPortalCast(casting, 11416, true) == ai::PortalRefusal::Casting);
    ai::PortalCastFacts nonMage = ok;
    nonMage.isMage = false;
    CHECK(ai::CheckPortalCast(nonMage, 11416, true) == ai::PortalRefusal::NotMage);
    CHECK(ai::CheckPortalCast(ok, 0, false) == ai::PortalRefusal::UnknownCity);
    CHECK(ai::CheckPortalCast(ok, 11416, false) == ai::PortalRefusal::NotLearned);
    ai::PortalCastFacts ungrouped = ok;
    ungrouped.requesterGrouped = false;
    CHECK(ai::CheckPortalCast(ungrouped, 11416, true) == ai::PortalRefusal::NotGrouped);
    CHECK(ai::CheckPortalCast(ungrouped, 11416, false) == ai::PortalRefusal::NotLearned);
    CHECK(std::string(ai::PortalRefusalCode(ai::PortalRefusal::NotGrouped)) == "group");

    // Shared decision: clean cast grants rune and stops when moving; a
    // running cast refuses with code busy; refusals grant nothing.
    ai::PortalCastDecision go = ai::DecidePortalCast(ok, 11416, true, false, true);
    CHECK(go.refusal == ai::PortalRefusal::None && go.needsRune && go.needsStop);
    ai::PortalCastDecision settled = ai::DecidePortalCast(ok, 11416, true, true, false);
    CHECK(settled.refusal == ai::PortalRefusal::None && !settled.needsRune && !settled.needsStop);
    ai::PortalCastDecision refused = ai::DecidePortalCast(casting, 11416, true, false, true);
    CHECK(refused.refusal == ai::PortalRefusal::Casting && !refused.needsRune && !refused.needsStop);

    // Refusal codes match the .bot service contract (combat, unknown, dead, busy, no-bot).
    CHECK(std::string(ai::PortalRefusalCode(ai::PortalRefusal::InCombat)) == "combat");
    CHECK(std::string(ai::PortalRefusalCode(ai::PortalRefusal::Dead)) == "dead");
    CHECK(std::string(ai::PortalRefusalCode(ai::PortalRefusal::Casting)) == "busy");
    CHECK(std::string(ai::PortalRefusalText(ai::PortalRefusal::Casting)) == "The bot is busy casting.");
    CHECK(std::string(ai::PortalRefusalCode(ai::PortalRefusal::NotLearned)) == "unknown");
    CHECK(std::string(ai::PortalRefusalCode(ai::PortalRefusal::UnknownCity)) == "unknown");

    // Service formatting: table order, spellId:City pairs, "-" when none.
    CHECK(ai::FormatServicePortals({11416, 10059}) == "10059:Stormwind,11416:Ironforge");
    CHECK(ai::FormatServicePortals({}) == "-");
    CHECK(ai::FormatServicePortals({99999}) == "-");

    // City list for the bare whisper.
    CHECK(ai::FormatPortalCityList({"Ironforge", "Stormwind"}) == "Portals: Ironforge, Stormwind");
    CHECK(std::string(ai::PortalCityName(11416)) == "Ironforge");
    CHECK(std::string(ai::PortalCityName(12345)) == "");

    // Rune item ids: Rune of Portals and Rune of Teleportation.
    CHECK(ai::PortalRuneItemId() == 17032);
    CHECK(ai::TeleportRuneItemId() == 17031);

    // Mage self-Teleport city matching reuses the same table and prefix rules.
    CHECK(ai::MatchTeleportCity("Ironforge") == 3562);
    CHECK(ai::MatchTeleportCity("ironforge") == 3562);
    CHECK(ai::MatchTeleportCity("STORMWIND") == 3561);
    CHECK(ai::MatchTeleportCity("Darnassus") == 3565);
    CHECK(ai::MatchTeleportCity("Orgrimmar") == 3567);
    CHECK(ai::MatchTeleportCity("Undercity") == 3563);
    CHECK(ai::MatchTeleportCity("Thunder Bluff") == 3566);
    CHECK(ai::MatchTeleportCity("iron") == 3562);
    CHECK(ai::MatchTeleportCity("thera") == 49359);
    CHECK(ai::MatchTeleportCity("ston") == 49358);
    CHECK(ai::MatchTeleportCity("Karazhan") == 0);
    CHECK(ai::MatchTeleportCity("Bob") == 0);
    CHECK(ai::MatchTeleportCity("s") == 0);
    CHECK(ai::MatchTeleportCity("") == 0);
    CHECK(std::string(ai::TeleportCityName(3562)) == "Ironforge");
    CHECK(std::string(ai::TeleportCityName(0)) == "");
    CHECK(std::string(ai::TeleportCityName(11416)) == "");

    // Whisper parsing for "teleport <city>".
    CHECK(ai::ParseMageTeleportWhisper("teleport ironforge") == "ironforge");
    CHECK(ai::ParseMageTeleportWhisper("  TELEPORT   Thunder Bluff  ") == "Thunder Bluff");
    CHECK(ai::ParseMageTeleportWhisper("teleport") == "");
    CHECK(ai::ParseMageTeleportWhisper("teleport   ") == "");
    CHECK(ai::ParseMageTeleportWhisper("portal ironforge") == "");
    CHECK(ai::ParseMageTeleportWhisper("teleporting ironforge") == "");
    CHECK(ai::ParseMageTeleportWhisper("") == "");

    // Routing decision for whispered "teleport <city>".
    ai::MageTeleportWhisperFacts teleOk;
    teleOk.isWhisper = true;
    teleOk.isOwnerOrGm = true;
    teleOk.isMage = true;
    teleOk.hasRune = false;
    teleOk.moving = true;

    ai::MageTeleportWhisperDecision teleGo = ai::DecideMageTeleportWhisper(teleOk, 3562, true);
    CHECK(teleGo.claimed && teleGo.spellId == 3562 && teleGo.refusal == ai::PortalRefusal::None);
    CHECK(teleGo.needsRune && teleGo.needsStop);

    // Non-whisper, non-owner, non-mage, unknown city, or unlearned spell must fall through.
    ai::MageTeleportWhisperFacts notWhisper = teleOk;
    notWhisper.isWhisper = false;
    CHECK(!ai::DecideMageTeleportWhisper(notWhisper, 3562, true).claimed);

    ai::MageTeleportWhisperFacts notOwner = teleOk;
    notOwner.isOwnerOrGm = false;
    CHECK(!ai::DecideMageTeleportWhisper(notOwner, 3562, true).claimed);

    ai::MageTeleportWhisperFacts notMage = teleOk;
    notMage.isMage = false;
    CHECK(!ai::DecideMageTeleportWhisper(notMage, 3562, true).claimed);

    CHECK(!ai::DecideMageTeleportWhisper(teleOk, 0, true).claimed);
    CHECK(!ai::DecideMageTeleportWhisper(teleOk, 3562, false).claimed);

    // Live-state refusals on a claimed mage city teleport keep the shared refusal order.
    ai::MageTeleportWhisperFacts teleDead = teleOk;
    teleDead.alive = false;
    teleDead.inCombat = true;
    ai::MageTeleportWhisperDecision deadDec = ai::DecideMageTeleportWhisper(teleDead, 3562, true);
    CHECK(deadDec.claimed && deadDec.refusal == ai::PortalRefusal::Dead && !deadDec.needsRune && !deadDec.needsStop);

    ai::MageTeleportWhisperFacts teleCombat = teleOk;
    teleCombat.inCombat = true;
    teleCombat.casting = true;
    ai::MageTeleportWhisperDecision combatDec = ai::DecideMageTeleportWhisper(teleCombat, 3562, true);
    CHECK(combatDec.claimed && combatDec.refusal == ai::PortalRefusal::InCombat && !combatDec.needsRune);

    ai::MageTeleportWhisperFacts teleCasting = teleOk;
    teleCasting.casting = true;
    ai::MageTeleportWhisperDecision castDec = ai::DecideMageTeleportWhisper(teleCasting, 3562, true);
    CHECK(castDec.claimed && castDec.refusal == ai::PortalRefusal::Casting && !castDec.needsRune);

    std::puts("  [PASS] portal and teleport city matching, refusal order, routing, service formatting");
    return 0;
}
