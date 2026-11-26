#include "host/TbBehaviourStats.h"

#include <atomic>
#include <ctime>
#include <mutex>
#include <sstream>
#include <string>

#include "Define.h"
#include "Log.h"

namespace TortoiseBots::behaviour
{
namespace
{

// The aotc data set the player side comes from; the csv's own commit date is the reference.
constexpr char const* kSource = "aotc.gg 2026-11-24";

// Events arrive from map-update threads; the rate is a few per second at most, so one relaxed mutex around the tally
// is the whole cost.
std::mutex g_mutex;
Tally g_tally{};
std::atomic<bool> g_enabled{ false };
int64_t g_since = 0;

struct Snapshot
{
    Tally tally;
    int64_t since;
};

Snapshot Take()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    Snapshot snapshot;
    snapshot.tally = g_tally;
    snapshot.since = g_since;
    return snapshot;
}

Group const kGroupsInOrder[kGroups] = { Group::Deaths, Group::Trips, Group::Items };

uint16_t BotPm(Tally const& tally, Group group, size_t kind)
{
    return Kinds(group)[kind].wired ? SharePm(tally, group, kind) : 0;
}

// The kinds the use check names: the ones the issue asks "do bots use them at all".
bool CheckedItemKind(ItemKind kind)
{
    return kind == IBandage || kind == IHealthPotion || kind == IManaPotion;
}

bool UseKindMissing(Tally const& tally, ItemKind kind, bool checked)
{
    return checked && CheckedItemKind(kind) && tally.n[static_cast<size_t>(Group::Items)][static_cast<size_t>(kind)] == 0;
}

} // namespace

void SetEnabled(bool on)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_enabled.store(on, std::memory_order_relaxed);
    if (on && g_since == 0)
        g_since = static_cast<int64_t>(std::time(nullptr));
}

bool Enabled()
{
    return g_enabled.load(std::memory_order_relaxed);
}

void NoteDeath(bool counted, bool environment, bool killerKnown, bool killerIsPlayer, bool inInstance)
{
    if (!counted || !Enabled())
        return;
    DeathKind kind = DMonster;
    if (!ClassifyDeath(environment, killerKnown, killerIsPlayer, inInstance, kind))
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        ++g_tally.unknownDeaths;
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    ++g_tally.n[static_cast<size_t>(Group::Deaths)][static_cast<size_t>(kind)];
}

void NoteTrip(bool counted, TripKind kind)
{
    if (!counted || !Enabled() || kind >= TKinds || !kTripKinds[static_cast<size_t>(kind)].wired)
        return;
    std::lock_guard<std::mutex> lock(g_mutex);
    ++g_tally.n[static_cast<size_t>(Group::Trips)][static_cast<size_t>(kind)];
}

void NoteItem(bool counted, ItemFacts const& facts)
{
    if (!counted || !Enabled())
        return;
    ItemKind kind = IDrink;
    if (!ClassifyItem(facts, kind) || !kItemKinds[static_cast<size_t>(kind)].wired)
        return;
    std::lock_guard<std::mutex> lock(g_mutex);
    ++g_tally.n[static_cast<size_t>(Group::Items)][static_cast<size_t>(kind)];
}

void NoteCheatMeal(bool counted, ItemKind kind)
{
    if (!counted || !Enabled() || kind >= IKinds)
        return;
    std::lock_guard<std::mutex> lock(g_mutex);
    ++g_tally.n[static_cast<size_t>(Group::Items)][static_cast<size_t>(kind)];
    ++g_tally.cheatMeals;
}

std::string BuildJson(uint32_t uptimeSec)
{
    if (!Enabled())
        return {};

    Snapshot const snapshot = Take();
    Tally const& tally = snapshot.tally;
    int64_t const now = static_cast<int64_t>(std::time(nullptr));
    int64_t const countedSec = snapshot.since != 0 ? now - snapshot.since : 0;
    bool const checked = UseCheckDue(snapshot.since, now);

    std::ostringstream out;
    out << "{\"enabled\":1,\"since\":" << snapshot.since << ",\"uptime_s\":" << uptimeSec
        << ",\"counted_s\":" << countedSec
        << ",\"source\":\"" << kSource << "\",\"min_sample\":" << kMinSample << ",\"groups\":[";
    for (size_t index = 0; index < kGroups; ++index)
    {
        Group const group = kGroupsInOrder[index];
        KindInfo const* kinds = Kinds(group);
        uint64_t const total = GroupTotal(tally, group);
        out << (index ? "," : "") << "{\"id\":\"" << GroupId(group) << "\",\"title\":\"" << GroupTitle(group)
            << "\",\"total\":" << total;
        if (group == Group::Deaths)
            out << ",\"ruleset\":\"normal\"";
        out << ",\"kinds\":[";
        for (size_t kind = 0; kind < CategorySize(group); ++kind)
        {
            uint16_t const botPm = BotPm(tally, group, kind);
            out << (kind ? "," : "") << "{\"id\":\"" << kinds[kind].id << "\",\"name\":\"" << kinds[kind].name
                << "\",\"bots\":" << tally.n[static_cast<size_t>(group)][kind] << ",\"bot_pm\":" << botPm
                << ",\"player_pm\":" << kinds[kind].playerPm << ",\"wired\":" << (kinds[kind].wired ? 1 : 0)
                << ",\"verdict\":\"" << VerdictWord(Judge(total, botPm, kinds[kind].playerPm, kinds[kind].wired))
                << "\",\"why\":\"" << kinds[kind].why << "\"}";
        }
        out << "]}";
    }
    out << "],\"unknown_deaths\":" << tally.unknownDeaths << ",\"cheat_meals\":" << tally.cheatMeals;

    out << ",\"far_off\":[";
    bool first = true;
    for (Group const group : kGroupsInOrder)
    {
        KindInfo const* kinds = Kinds(group);
        uint64_t const total = GroupTotal(tally, group);
        for (size_t kind = 0; kind < CategorySize(group); ++kind)
        {
            uint16_t const botPm = BotPm(tally, group, kind);
            Verdict const verdict = Judge(total, botPm, kinds[kind].playerPm, kinds[kind].wired);
            if (verdict != Verdict::FarBelow && verdict != Verdict::FarAbove)
                continue;
            out << (first ? "" : ",") << "{\"group\":\"" << GroupId(group) << "\",\"kind\":\"" << kinds[kind].id
                << "\",\"name\":\"" << kinds[kind].name << "\",\"bot_pm\":" << botPm
                << ",\"player_pm\":" << kinds[kind].playerPm << ",\"verdict\":\"" << VerdictWord(verdict) << "\"}";
            first = false;
        }
    }
    out << ']';

    out << ",\"use_check\":{"
        << "\"bandage\":" << tally.n[static_cast<size_t>(Group::Items)][IBandage]
        << ",\"health_potion\":" << tally.n[static_cast<size_t>(Group::Items)][IHealthPotion]
        << ",\"mana_potion\":" << tally.n[static_cast<size_t>(Group::Items)][IManaPotion]
        << ",\"healthstone\":" << tally.n[static_cast<size_t>(Group::Items)][IHealthstone]
        << ",\"missing\":[";
    bool firstMissing = true;
    for (size_t kind = 0; kind < kItemKinds.size(); ++kind)
    {
        if (!UseKindMissing(tally, static_cast<ItemKind>(kind), checked))
            continue;
        out << (firstMissing ? "\"" : ",\"") << kItemKinds[kind].id << '"';
        firstMissing = false;
    }
    out << "],\"checked\":" << (checked ? 1 : 0) << "}}";
    return out.str();
}

void HourlyLog()
{
    if (!Enabled())
        return;

    Snapshot const snapshot = Take();
    Tally const& tally = snapshot.tally;

    for (Group const group : kGroupsInOrder)
    {
        KindInfo const* kinds = Kinds(group);
        std::ostringstream line;
        line << "behaviour " << GroupId(group) << " n=" << GroupTotal(tally, group) << ":";
        for (size_t kind = 0; kind < CategorySize(group); ++kind)
        {
            if (!kinds[kind].wired)
                continue;
            line << " " << kinds[kind].id << " " << SharePm(tally, group, kind) << "/" << kinds[kind].playerPm;
        }
        line << " (bot/player per mille)";
        TC_LOG_INFO("tortoisebots", "{}", line.str());
    }

    std::ostringstream farOff;
    farOff << "behaviour far off:";
    bool any = false;
    for (Group const group : kGroupsInOrder)
    {
        KindInfo const* kinds = Kinds(group);
        uint64_t const total = GroupTotal(tally, group);
        for (size_t kind = 0; kind < CategorySize(group); ++kind)
        {
            uint16_t const botPm = BotPm(tally, group, kind);
            Verdict const verdict = Judge(total, botPm, kinds[kind].playerPm, kinds[kind].wired);
            if (verdict != Verdict::FarBelow && verdict != Verdict::FarAbove)
                continue;
            farOff << (any ? ";" : "") << " " << GroupId(group) << "/" << kinds[kind].id << " " << botPm << "/"
                   << kinds[kind].playerPm << " " << VerdictWord(verdict);
            any = true;
        }
    }
    if (!any)
        farOff << " none";
    TC_LOG_INFO("tortoisebots", "{}", farOff.str());

    bool const checked = UseCheckDue(snapshot.since, static_cast<int64_t>(std::time(nullptr)));
    std::ostringstream missing;
    for (size_t kind = 0; kind < kItemKinds.size(); ++kind)
    {
        if (!UseKindMissing(tally, static_cast<ItemKind>(kind), checked))
            continue;
        missing << (missing.tellp() > 0 ? ", " : "") << kItemKinds[kind].id;
    }
    if (missing.tellp() > 0)
    {
        std::ostringstream line;
        line << "behaviour use check:"
             << " bandage=" << tally.n[static_cast<size_t>(Group::Items)][IBandage]
             << " health_potion=" << tally.n[static_cast<size_t>(Group::Items)][IHealthPotion]
             << " mana_potion=" << tally.n[static_cast<size_t>(Group::Items)][IManaPotion]
             << " MISSING " << missing.str();
        TC_LOG_WARN("tortoisebots", "{}", line.str());
    }
}

} // namespace TortoiseBots::behaviour
