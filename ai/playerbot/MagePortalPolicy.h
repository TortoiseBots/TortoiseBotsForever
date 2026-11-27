#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// Mage portal + warlock/mage service data shared by the whisper command
// (Task A) and `.bot service` (Task B). The refusal/cast rules live here so
// both surfaces answer identically; the callers only map them onto chat lines
// and the TBM protocol. No DB, no world scan: fixed tables in, plain
// strings/ids out.

namespace ai
{

// One portal spell the mage may know. spellId is the spellbook id; EffectItemType in
// tw_world_spell_template confirms every row below is a castable portal (the
// teach rows 1142x/4936x point AT these ids). 1851 is the teach wrapper for
// 10059, not a portal itself, so it stays out.
struct MagePortalSpell
{
    uint32_t spellId;
    char const* city;
    uint32_t teleportSpellId = 0;
};

inline MagePortalSpell const* MagePortalTable(size_t* outCount = nullptr)
{
    static MagePortalSpell const kPortals[] = {
        {10059, "Stormwind", 3561},
        {11416, "Ironforge", 3562},
        {11419, "Darnassus", 3565},
        {11417, "Orgrimmar", 3567},
        {11418, "Undercity", 3563},
        {11420, "Thunder Bluff", 3566},
        {49365, "Theramore", 49359},
        {49362, "Stonard", 49358},
        {49004, "Alah'Thalas", 0},
        {49002, "Amani'Alor", 0},
        {49001, "Sparkwater Port", 0},
        {49000, "Gurubashi Arena", 0},
        {28148, "Karazhan", 0},
    };
    if (outCount)
        *outCount = sizeof(kPortals) / sizeof(kPortals[0]);
    return kPortals;
}

// Rune of Portals, consumed by every portal cast. Bots get it free: the cast
// path grants one when missing so the cast never fails for lack of a rune.
inline uint32_t PortalRuneItemId() { return 17032; }

// Rune of Teleportation, consumed by mage self-Teleport casts.
inline uint32_t TeleportRuneItemId() { return 17031; }

// Conjure/Create lines for the service query. Any rank counts as known.
inline char const* ConjureFoodSpellName() { return "conjure food"; }
inline char const* ConjureWaterSpellName() { return "conjure water"; }
inline char const* CreateHealthstoneSpellName() { return "create healthstone"; }

inline bool CaseInsensitiveStartsWith(char const* text, char const* prefix)
{
    while (*prefix)
    {
        char a = *text ? static_cast<char>(tolower(static_cast<unsigned char>(*text))) : '\0';
        char b = static_cast<char>(tolower(static_cast<unsigned char>(*prefix)));
        if (a != b)
            return false;
        ++text;
        ++prefix;
    }
    return true;
}

// Match a city query against the table: exact name first, then a unique
// prefix ("iron" -> Ironforge). Returns the matching row, or nullptr when the
// query is unknown or ambiguous.
inline MagePortalSpell const* MatchMageCityRow(MagePortalSpell const* table, size_t count, std::string const& query)
{
    std::string lowered = query;
    for (char& c : lowered)
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    while (!lowered.empty() && (lowered.front() == ' ' || lowered.front() == '\t'))
        lowered.erase(lowered.begin());
    while (!lowered.empty() && (lowered.back() == ' ' || lowered.back() == '\t'))
        lowered.pop_back();
    if (lowered.empty())
        return nullptr;

    // Exact city name wins over prefix matches.
    for (size_t i = 0; i < count; ++i)
    {
        std::string city = table[i].city;
        for (char& c : city)
            c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        if (city == lowered)
            return &table[i];
    }

    MagePortalSpell const* match = nullptr;
    uint32_t matches = 0;
    for (size_t i = 0; i < count; ++i)
    {
        std::string city = table[i].city;
        for (char& c : city)
            c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        if (city.compare(0, lowered.size(), lowered) == 0)
        {
            match = &table[i];
            if (++matches > 1)
                return nullptr;
        }
    }
    return matches == 1 ? match : nullptr;
}

// Match a city query against the table: exact name first, then a unique
// prefix ("iron" -> Ironforge). Returns the spell id, or 0 when the query is
// unknown or ambiguous.
inline uint32_t MatchPortalCity(MagePortalSpell const* table, size_t count, std::string const& query)
{
    MagePortalSpell const* row = MatchMageCityRow(table, count, query);
    return row ? row->spellId : 0;
}

inline uint32_t MatchPortalCity(std::string const& query)
{
    size_t count = 0;
    MagePortalSpell const* table = MagePortalTable(&count);
    return MatchPortalCity(table, count, query);
}

// Match a city query to its mage self-Teleport spell id, reusing the same
// city table and prefix rules. Returns 0 when unknown, ambiguous, or the city
// has no self-Teleport spell.
inline uint32_t MatchTeleportCity(MagePortalSpell const* table, size_t count, std::string const& query)
{
    MagePortalSpell const* row = MatchMageCityRow(table, count, query);
    return row ? row->teleportSpellId : 0;
}

inline uint32_t MatchTeleportCity(std::string const& query)
{
    size_t count = 0;
    MagePortalSpell const* table = MagePortalTable(&count);
    return MatchTeleportCity(table, count, query);
}

// Refusal reasons for a portal cast, shared by both surfaces. Order matters:
// the first failing check answers, so group/combat state precedes spell
// knowledge.
enum class PortalRefusal
{
    None = 0,
    Dead,
    InCombat,
    Casting,
    NotMage,
    UnknownCity,
    NotLearned,
    NotGrouped,
};

// The caller's live-state probe: everything the policy needs about the bot
// and the request, without touching Player/AI types.
struct PortalCastFacts
{
    bool alive = true;
    bool inCombat = false;
    bool casting = false;
    bool isMage = true;
    bool hasRune = true;
    // A portal only teleports the mage's own party or raid.
    bool requesterGrouped = true;
};

inline PortalRefusal CheckPortalCast(PortalCastFacts const& facts, uint32_t spellId, bool knowsSpell)
{
    if (!facts.alive)
        return PortalRefusal::Dead;
    if (facts.inCombat)
        return PortalRefusal::InCombat;
    if (facts.casting)
        return PortalRefusal::Casting;
    if (!facts.isMage)
        return PortalRefusal::NotMage;
    if (!spellId)
        return PortalRefusal::UnknownCity;
    if (!knowsSpell)
        return PortalRefusal::NotLearned;
    if (!facts.requesterGrouped)
        return PortalRefusal::NotGrouped;
    return PortalRefusal::None;
}

inline char const* PortalRefusalCode(PortalRefusal refusal)
{
    switch (refusal)
    {
        case PortalRefusal::None: return "";
        case PortalRefusal::Dead: return "dead";
        case PortalRefusal::InCombat: return "combat";
        case PortalRefusal::Casting: return "busy";
        case PortalRefusal::NotMage: return "unknown";
        case PortalRefusal::UnknownCity: return "unknown";
        case PortalRefusal::NotLearned: return "unknown";
        case PortalRefusal::NotGrouped: return "group";
    }
    return "unknown";
}

inline char const* PortalRefusalText(PortalRefusal refusal)
{
    switch (refusal)
    {
        case PortalRefusal::None: return "";
        case PortalRefusal::Dead: return "The bot is dead.";
        case PortalRefusal::InCombat: return "The bot is in combat.";
        case PortalRefusal::Casting: return "The bot is busy casting.";
        case PortalRefusal::NotMage: return "That bot is not a mage.";
        case PortalRefusal::UnknownCity: return "Unknown portal city.";
        case PortalRefusal::NotLearned: return "The bot has not learned that portal.";
        case PortalRefusal::NotGrouped: return "Only the mage's group can use its portal. Invite the bot first.";
    }
    return "Unknown portal city.";
}

// City name for a spell id, for the confirm line. Empty when not a portal.
inline char const* PortalCityName(uint32_t spellId)
{
    size_t count = 0;
    MagePortalSpell const* table = MagePortalTable(&count);
    for (size_t i = 0; i < count; ++i)
        if (table[i].spellId == spellId)
            return table[i].city;
    return "";
}

// City name for a self-Teleport spell id. Empty when not a mage Teleport.
inline char const* TeleportCityName(uint32_t teleportSpellId)
{
    if (!teleportSpellId)
        return "";
    size_t count = 0;
    MagePortalSpell const* table = MagePortalTable(&count);
    for (size_t i = 0; i < count; ++i)
        if (table[i].teleportSpellId == teleportSpellId)
            return table[i].city;
    return "";
}

// "spellId:City Name" pairs for the TBM:SERVICE portals field, in table
// order; "-" when the bot knows none.
inline std::string FormatServicePortals(std::vector<uint32_t> const& knownIds)
{
    size_t count = 0;
    MagePortalSpell const* table = MagePortalTable(&count);
    std::string out;
    for (size_t i = 0; i < count; ++i)
    {
        bool known = false;
        for (uint32_t id : knownIds)
            if (id == table[i].spellId)
            {
                known = true;
                break;
            }
        if (!known)
            continue;
        if (!out.empty())
            out += ",";
        out += std::to_string(table[i].spellId);
        out += ":";
        out += table[i].city;
    }
    return out.empty() ? "-" : out;
}

// City list for the bare `portal` whisper answer ("Portals: A, B, C").
inline std::string FormatPortalCityList(std::vector<std::string> const& cities)
{
    std::string out = "Portals: ";
    for (size_t i = 0; i < cities.size(); ++i)
    {
        if (i)
            out += ", ";
        out += cities[i];
    }
    return out;
}

// Shared cast outcome: the single decision both surfaces run. The caller
// probes its live bot into facts, decides, and only then touches the world
// (rune grant, stop, engine cast). Moving never refuses: the caller stops
// the bot first (ai->StopMoving clears the motion master and parks it) and
// casts. Refuse only while a cast is already running.
struct PortalCastDecision
{
    PortalRefusal refusal = PortalRefusal::None;
    bool needsRune = false;
    bool needsStop = false;
};
inline PortalCastDecision DecidePortalCast(PortalCastFacts const& facts, uint32_t spellId, bool knowsSpell,
    bool hasRune, bool moving)
{
    PortalCastDecision decision;
    decision.refusal = CheckPortalCast(facts, spellId, knowsSpell);
    if (decision.refusal != PortalRefusal::None)
        return decision;
    decision.needsRune = !hasRune;
    decision.needsStop = moving;
    return decision;
}

// Extract the city tail from a "teleport <city>" whisper. Returns empty when
// the text is not a teleport command with a non-empty argument (bare "teleport"
// falls through to the existing command path).
inline std::string ParseMageTeleportWhisper(std::string const& text)
{
    size_t begin = text.find_first_not_of(" \t");
    if (begin == std::string::npos)
        return {};
    size_t end = text.find_last_not_of(" \t");
    std::string trimmed = text.substr(begin, end - begin + 1);
    size_t sep = trimmed.find_first_of(" \t");
    if (sep == std::string::npos)
        return {};
    std::string head = trimmed.substr(0, sep);
    for (char& c : head)
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    if (head != "teleport")
        return {};
    size_t tailBegin = trimmed.find_first_not_of(" \t", sep);
    if (tailBegin == std::string::npos)
        return {};
    return trimmed.substr(tailBegin);
}

struct MageTeleportWhisperFacts
{
    bool isWhisper = false;
    bool isOwnerOrGm = false;
    bool isMage = false;
    bool alive = true;
    bool inCombat = false;
    bool casting = false;
    bool hasRune = true;
    bool moving = false;
};

struct MageTeleportWhisperDecision
{
    bool claimed = false;
    uint32_t spellId = 0;
    PortalRefusal refusal = PortalRefusal::None;
    bool needsRune = false;
    bool needsStop = false;
};

// Decide whether a whisper should be claimed as a mage city-Teleport cast.
// Only claims when the sender is the owner or a GM, the bot is a mage, the
// tail resolves to a known city Teleport spell, and the mage knows that spell;
// every other case returns claimed=false so the existing "teleport" path stays
// untouched.
inline MageTeleportWhisperDecision DecideMageTeleportWhisper(
    MageTeleportWhisperFacts const& facts, uint32_t matchedTeleportSpellId, bool knowsSpell)
{
    MageTeleportWhisperDecision out;
    if (!facts.isWhisper || !facts.isOwnerOrGm || !facts.isMage || !matchedTeleportSpellId || !knowsSpell)
        return out;

    out.claimed = true;
    out.spellId = matchedTeleportSpellId;

    PortalCastFacts castFacts;
    castFacts.alive = facts.alive;
    castFacts.inCombat = facts.inCombat;
    castFacts.casting = facts.casting;
    castFacts.isMage = true;
    castFacts.hasRune = facts.hasRune;
    castFacts.requesterGrouped = true;

    PortalCastDecision cast = DecidePortalCast(castFacts, matchedTeleportSpellId, true, facts.hasRune, facts.moving);
    out.refusal = cast.refusal;
    out.needsRune = cast.needsRune;
    out.needsStop = cast.needsStop;
    return out;
}

} // namespace ai
