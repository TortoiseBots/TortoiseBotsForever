#pragma once

// Parsing and gate decision for the AiPlayerbot.WorldBuff key family: the
// server-configured buffs a bot gives itself out of combat. Plain inputs and
// outputs, no core includes:
// tools/test_world_buff_policy.cpp exercises it standalone.
//
// Key form: AiPlayerbot.WorldBuff[.Faction[.Class[.Spec[.MinLevel[.MaxLevel[.EventId]]]]]]
// Value:    one or more spell ids, comma separated.
// A field that is absent or 0 does not gate; faction 1 is the Alliance side
// (friendly to the human faction template) and 2 everything else.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ai
{
namespace worldbuff
{
    struct Entry
    {
        uint32_t spellId = 0;
        uint32_t factionId = 0;
        uint32_t classId = 0;
        uint32_t specId = 0;
        uint32_t minLevel = 0;
        uint32_t maxLevel = 0;
        uint32_t eventId = 0;
    };

    // What the gates are compared against. specId is the 1-based talent tab
    // (AiFactory::GetPlayerSpecTab + 1).
    struct Bot
    {
        uint32_t factionId = 0;
        uint32_t classId = 0;
        uint32_t specId = 0;
        uint32_t level = 0;
    };

    struct KeyFields
    {
        uint32_t factionId = 0;
        uint32_t classId = 0;
        uint32_t specId = 0;
        uint32_t minLevel = 0;
        uint32_t maxLevel = 0;
        uint32_t eventId = 0;
    };

    inline std::vector<std::string> Split(std::string const& text, char delimiter)
    {
        std::vector<std::string> parts;
        std::string part;
        for (char c : text)
        {
            if (c == delimiter)
            {
                parts.push_back(part);
                part.clear();
            }
            else
            {
                part.push_back(c);
            }
        }
        parts.push_back(part);
        return parts;
    }

    inline std::string Trim(std::string const& text)
    {
        std::size_t first = 0;
        while (first < text.size() && (text[first] == ' ' || text[first] == '\t' || text[first] == '\r' || text[first] == '\n'))
            ++first;
        std::size_t last = text.size();
        while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t' || text[last - 1] == '\r' || text[last - 1] == '\n'))
            --last;
        return text.substr(first, last - first);
    }

    // Decimal digits only: a sign, spaces or a letter make the field malformed
    // (atoi used to turn them into a wrong number).
    inline bool ParseUint32(std::string const& text, uint32_t& value)
    {
        if (text.empty())
            return false;
        uint64_t parsed = 0;
        for (char c : text)
        {
            if (c < '0' || c > '9')
                return false;
            parsed = parsed * 10 + static_cast<uint64_t>(c - '0');
            if (parsed > 0xFFFFFFFFull)
                return false;
        }
        value = static_cast<uint32_t>(parsed);
        return true;
    }

    // The key after "AiPlayerbot.WorldBuff": empty or ".2" / ".0.9.0.1.10" / ...
    inline bool ParseKeySuffix(std::string const& suffix, KeyFields& key, std::string& error)
    {
        key = KeyFields();
        if (suffix.empty())
            return true;
        if (suffix[0] != '.')
        {
            error = "the key does not continue AiPlayerbot.WorldBuff with a dot";
            return false;
        }

        std::vector<std::string> const fields = Split(suffix.substr(1), '.');
        if (fields.size() > 6)
        {
            error = "more than six fields (faction, class, spec, minimum level, maximum level, event id)";
            return false;
        }

        uint32_t* values[6] = { &key.factionId, &key.classId, &key.specId, &key.minLevel, &key.maxLevel, &key.eventId };
        for (std::size_t i = 0; i < fields.size(); ++i)
        {
            if (!ParseUint32(fields[i], *values[i]))
            {
                error = "field '" + fields[i] + "' is not a number";
                return false;
            }
        }
        return true;
    }

    // One configured line: the key suffix and the spell-id list. Appends one
    // Entry per distinct spell. Returns false (and names the reason) for a line
    // the loader must log once and ignore.
    inline bool ParseLine(std::string const& suffix, std::string const& value, std::vector<Entry>& entries, std::string& error)
    {
        entries.clear();

        KeyFields key;
        if (!ParseKeySuffix(suffix, key, error))
            return false;

        std::vector<uint32_t> spells;
        for (std::string const& raw : Split(value, ','))
        {
            std::string const token = Trim(raw);
            if (token.empty())
                continue;

            uint32_t spellId = 0;
            if (!ParseUint32(token, spellId))
            {
                error = "spell id '" + token + "' is not a number";
                return false;
            }
            if (spellId == 0)
            {
                error = "spell id 0 is not valid";
                return false;
            }

            bool duplicate = false;
            for (uint32_t known : spells)
                duplicate = duplicate || known == spellId;
            if (!duplicate)
                spells.push_back(spellId);
        }

        if (spells.empty())
        {
            error = "no spell ids";
            return false;
        }

        for (uint32_t spellId : spells)
        {
            Entry entry;
            entry.spellId = spellId;
            entry.factionId = key.factionId;
            entry.classId = key.classId;
            entry.specId = key.specId;
            entry.minLevel = key.minLevel;
            entry.maxLevel = key.maxLevel;
            entry.eventId = key.eventId;
            entries.push_back(entry);
        }
        return true;
    }

    // Every gate TortoiseBots applies, in the same order. eventActive is only
    // consulted for an entry that names an event.
    inline bool GatesPass(Entry const& entry, Bot const& bot, bool eventActive)
    {
        if (entry.factionId != 0 && entry.factionId != bot.factionId)
            return false;
        if (entry.classId != 0 && entry.classId != bot.classId)
            return false;
        if (entry.specId != 0 && entry.specId != bot.specId)
            return false;
        if (entry.minLevel != 0 && entry.minLevel > bot.level)
            return false;
        if (entry.maxLevel != 0 && entry.maxLevel < bot.level)
            return false;
        if (entry.eventId != 0 && !eventActive)
            return false;
        return true;
    }

    // The auras this bot still needs, in configuration order. eventActive(id)
    // answers whether the game event runs; hasAura(spellId) answers whether the
    // bot already carries it.
    template <class EventActive, class HasAura>
    inline std::vector<uint32_t> MissingBuffs(std::vector<Entry> const& entries, Bot const& bot,
                                              EventActive eventActive, HasAura hasAura)
    {
        std::vector<uint32_t> missing;
        for (Entry const& entry : entries)
        {
            bool const active = entry.eventId != 0 && eventActive(entry.eventId);
            if (!GatesPass(entry, bot, active))
                continue;
            if (hasAura(entry.spellId))
                continue;
            missing.push_back(entry.spellId);
        }
        return missing;
    }
}
}
