#pragma once

// Pure decisions for the travel errands of TortoiseBots issue #583: the destination purpose bits the world data adds
// (auctioneer, mailbox, boss, gathering node), the guild-meeting window parsed from the guild message of the day, and
// the named-purpose gates (city, mount vendor, trainer trips). No core or engine header, so
// tools/test_travel_errand_policy.cpp builds it standalone. The host half reads the facts from ObjectMgr and the bot
// (forever/src/host/TbHostTravelPurposes.cpp, host/travel/TbTravelCore.cpp).
//
// The purpose bits are TravelDestinationPurpose's (playerbot/strategy/values/TravelValues.h). They are repeated here so
// this header stays pure; the host static_asserts every one of them against the engine enum.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ai
{
namespace travel_errand
{
    enum PurposeBit : std::uint32_t
    {
        QuestGiver = 1u << 0,
        QuestObjective1 = 1u << 1,
        QuestObjective2 = 1u << 2,
        QuestObjective3 = 1u << 3,
        QuestObjective4 = 1u << 4,
        QuestTaker = 1u << 5,
        GenericRpg = 1u << 6,
        Trainer = 1u << 7,
        Repair = 1u << 8,
        Vendor = 1u << 9,
        AuctionHouse = 1u << 10,
        Mail = 1u << 11,
        Grind = 1u << 12,
        Boss = 1u << 13,
        GatherSkinning = 1u << 14,
        GatherMining = 1u << 15,
        GatherHerbalism = 1u << 16,
        GatherFishing = 1u << 17,
        Explore = 1u << 18,
        SpellFocus = 1u << 19
    };

    // A template's classification and spawn count decide the boss errand: a plain elite only when it spawns once (a
    // camp of elites is a grind spot, not a boss), a rare, a rare elite and a world boss always.
    inline bool BossRankWorthTrip(bool elite, bool rareElite, bool rare, bool worldBoss, std::uint32_t spawnCount)
    {
        if (rareElite || rare || worldBoss)
            return true;
        return elite && spawnCount == 1;
    }

    // What a creature template can be visited for. The caller supplies the facts it read from the template and the
    // world (quest relations, npc flags, vendor stock, gold, classification, spawn count).
    inline std::uint32_t CreaturePurposeFlags(std::uint32_t questMask, bool townService, bool trainer, bool repair,
        bool vendorStock, bool boss, bool grind)
    {
        std::uint32_t purpose = questMask;
        if (townService)
            purpose |= GenericRpg;
        if (trainer)
            purpose |= Trainer;
        if (repair)
            purpose |= Repair;
        if (vendorStock)
            purpose |= Vendor;
        if (boss)
            purpose |= Boss;
        if (grind)
            purpose |= Grind;
        return purpose;
    }

    // What a game object can be visited for. A mailbox is the mail errand; a spell focus serves the guild-order focus
    // trip; the lock's skill line tells an ore node from a herb node (a node with any other or no skill line is
    // neither).
    inline std::uint32_t GameObjectPurposeFlags(std::uint32_t questMask, bool mailbox, bool spellFocus,
        bool miningNode, bool herbalismNode)
    {
        std::uint32_t purpose = questMask;
        if (mailbox)
            purpose |= Mail;
        if (spellFocus)
            purpose |= SpellFocus;
        if (miningNode)
            purpose |= GatherMining;
        if (herbalismNode)
            purpose |= GatherHerbalism;
        return purpose;
    }

    // "should travel named::city". The capital's only business here is the auction house, which an autonomous alt never
    // uses. The sell leg is not phase-gated; the buyer leg is (BuyerTripPhaseOpen), and the whole city errand shares
    // the first 20 minutes of the hour (the Turtle rule). A city trip without auction business is a 3000 yd walk to
    // nowhere (live on the Turtle side: 1614 picks, 917 move failures, 520 drops and no buyer/seller need of its own).
    inline bool CityTripAllowed(std::uint32_t level, bool autonomousAlt, bool overworld, bool isTravelRefresh,
        bool auctionBusiness, std::uint32_t rpgPhase)
    {
        if (level <= 5 || autonomousAlt || !overworld || isTravelRefresh || !auctionBusiness)
            return false;
        return rpgPhase <= 20;
    }

    // "should travel named::mount": a vendor of the bot's own race's mounts exists in the world and the bot's mount
    // purchase need says it wants one now. Hires and an owner's autonomous alts never buy mounts.
    inline bool MountVendorTripAllowed(bool freeBot, bool realPlayerMaster, bool autonomousAlt, bool hired,
        bool canBuyMount, bool vendorInReach)
    {
        if (!freeBot || realPlayerMaster || autonomousAlt || hired)
            return false;
        return canBuyMount && vendorInReach;
    }

    // "should travel named::trainer <type>": a trainer of the type that teaches the bot a rank it can learn now and
    // pay for is active in reach, the bot is not parked by a fruitless visit and no real player commands it. Only the
    // class trip is open to an autonomous alt (its owner asked for it).
    inline bool TrainerTripAllowed(bool freeBot, bool realPlayerMaster, bool parked, bool autonomousAlt,
        bool classTrip, bool entriesInReach)
    {
        if (!freeBot || realPlayerMaster || parked || !entriesInReach)
            return false;
        return classTrip || !autonomousAlt;
    }

    // One "H:MM" or "H:MMam"/"H:MMpm" clock token as minutes of the day; false when the token is not a clock.
    inline bool ParseClockToken(std::string const& token, std::uint32_t& minutes)
    {
        std::size_t const colon = token.find(':');
        if (colon == std::string::npos || colon == 0)
            return false;

        std::string hourDigits;
        for (std::size_t i = 0; i < colon; ++i)
            if (token[i] >= '0' && token[i] <= '9')
                hourDigits += token[i];
        if (hourDigits.empty() || hourDigits.size() > 2)
            return false;

        std::string minuteDigits;
        std::string suffix;
        for (std::size_t i = colon + 1; i < token.size(); ++i)
        {
            char raw = token[i];
            char const c = static_cast<char>(raw >= 'a' && raw <= 'z' ? raw - 'a' + 'A' : raw);
            if (c >= '0' && c <= '9')
                minuteDigits += c;
            else if (c == 'A' || c == 'P' || c == 'M')
                suffix += c;
            else
                return false;
        }
        if (minuteDigits.empty() || minuteDigits.size() > 2)
            return false;

        std::uint32_t hour = 0;
        for (char c : hourDigits)
            hour = hour * 10 + std::uint32_t(c - '0');
        std::uint32_t minute = 0;
        for (char c : minuteDigits)
            minute = minute * 10 + std::uint32_t(c - '0');

        bool const pm = suffix == "PM";
        bool const am = suffix == "AM";
        if (!suffix.empty() && !pm && !am)
            return false;
        if (minute > 59 || hour > ((pm || am) ? 12u : 23u))
            return false;
        if (pm && hour != 12)
            hour += 12;
        if (am && hour == 12)
            hour = 0;
        minutes = hour * 60 + minute;
        return true;
    }

    // "Meeting: <location> <start> <end>" from the guild message of the day. The location is every word before the two
    // clocks. False when the message carries no meeting or either clock is malformed.
    inline bool ParseGuildMeetingMotd(std::string const& motd, std::string& location, std::uint32_t& startMinute,
        std::uint32_t& endMinute)
    {
        std::size_t const pos = motd.find("Meeting:");
        if (pos == std::string::npos)
            return false;

        std::vector<std::string> tokens;
        std::string token;
        for (std::size_t i = pos + 8; i < motd.size(); ++i)
        {
            char const c = motd[i];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            {
                if (!token.empty())
                {
                    tokens.push_back(token);
                    token.clear();
                }
            }
            else
                token += c;
        }
        if (!token.empty())
            tokens.push_back(token);
        if (tokens.size() < 3)
            return false;

        if (!ParseClockToken(tokens[tokens.size() - 2], startMinute) ||
            !ParseClockToken(tokens[tokens.size() - 1], endMinute))
            return false;

        location.clear();
        for (std::size_t i = 0; i + 2 < tokens.size(); ++i)
        {
            if (!location.empty())
                location += ' ';
            location += tokens[i];
        }
        return !location.empty();
    }

    // A meeting opens half an hour before its start and closes at its end; an end before the start runs past midnight.
    inline bool MeetingWindowOpen(std::uint32_t nowMinute, std::uint32_t startMinute, std::uint32_t endMinute)
    {
        std::uint32_t const opens = (startMinute + 1440 - 30) % 1440;
        if (opens <= endMinute)
            return nowMinute >= opens && nowMinute <= endMinute;
        return nowMinute >= opens || nowMinute <= endMinute;
    }
}
}
