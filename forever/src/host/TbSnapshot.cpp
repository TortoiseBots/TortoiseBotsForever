// `.tb snapshot` (#323): see host/TbSnapshot.h for the command and its reply, host/TbSnapshotPure.h for the paging rules
// and the source word. This file reads the bot's trait config and its worn item instances; it writes nothing.
#include "host/TbSnapshot.h"
#include "host/TbH3.h"
#include "host/TbSnapshotPure.h"
#include "host/TbTalents.h"
#include "host/gear/TbGearOrigin.h"

#include "compat/botpch_forever.h"

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "Item.h"
#include "ItemTemplate.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "playerbot/RandomItemMgr.h"

namespace TortoiseBots
{
namespace snap
{
namespace
{
char const* ClassWord(uint8 classId)
{
    static char const* const names[] = { "none", "warrior", "paladin", "hunter", "rogue", "priest", "deathknight", "shaman",
        "mage", "warlock", "monk", "druid", "demonhunter" };
    return classId < sizeof(names) / sizeof(names[0]) ? names[classId] : "unknown";
}

// The spec name `.tb state` shows: the bot's own pick, else the class's fallback, which `spec_src=` owns up to.
struct Spec
{
    std::string name;
    char const* src;
};

Spec ReadSpec(Player* bot)
{
    uint32 specId = sRandomItemMgr.GetPlayerSpecId(bot);
    bool const ownPick = specId != 0;
    if (!ownPick)
        specId = sRandomItemMgr.GetFallbackSpecId(bot->GetClass());
    return { sRandomItemMgr.GetSpecName(specId), SpecSourceWord(ownPick) };
}
} // namespace

bool HandleSnapshot(ChatHandler* handler, Trinity::ChatCommands::Tail tail)
{
    h3::Words const args = h3::Split(tail);
    if (!h3::RequireBuilt(handler, args, "snapshot"))
        return false;
    // `party` takes the next word as the leader's name only when it is not a paging word, so `.tb snapshot party limit=3`
    // reads the caller's own bots and not a leader called `limit=3` (no character name can hold `=`).
    bool const leaderFollows = args.w.size() >= 2 && h3::Lower(args.w[0]) == "party" &&
        args.w[1].compare(0, 6, "limit=") != 0 && args.w[1].compare(0, 5, "page=") != 0;
    size_t pos = 0;
    h3::Address who = h3::ResolveAddress(args, pos, h3::SenderPlayer(handler), leaderFollows, false, true);
    if (!who.ok())
        return h3::Fail(handler, args, "snapshot", who.code, who.detail);

    Paging paging;
    std::string code, detail;
    if (!ParsePaging(args.w, pos, paging, code, detail))
        return h3::Fail(handler, args, "snapshot", code, detail);

    Page const page = Slice(who.bots.size(), paging);
    std::size_t rowsLeft = kMaxReplyRows;
    std::size_t omittedRows = 0;
    std::size_t botsShown = 0;
    h3::Reply reply(handler, args, "snapshot");
    reply.Begin();
    for (size_t index = page.begin; index < page.end; ++index)
    {
        Player* bot = who.bots[index];

        std::vector<talents::SpentTalent> const spent = talents::ReadSpentTalents(bot);
        uint32 items = 0;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                ++items;

        // The reply's own budget, not the config, decides what a bot contributes: a bot for which no record slot is
        // left adds nothing at all, a header says only the rows that follow it, and every record the budget left out is
        // counted on the end line.
        BotRows const rows = FitBot(spent.size(), items, rowsLeft);
        rowsLeft -= (rows.shown ? 1 : 0) + rows.talents + rows.items;
        omittedRows += rows.omitted;
        if (!rows.shown)
            continue;
        ++botsShown;

        h3::Rec head("bot");
        Spec const spec = ReadSpec(bot);
        head.S("name", bot->GetName()).S("class", ClassWord(bot->GetClass())).S("spec", spec.name)
            .S("spec_src", spec.src)
            .N("level", bot->GetLevel()).N("talents", rows.talents).N("items", rows.items);
        reply.Line(head);

        for (std::size_t t = 0; t < rows.talents; ++t)
        {
            talents::SpentTalent const& talent = spent[t];
            h3::Rec rec("talent");
            rec.S("bot", bot->GetName()).N("id", talent.id).S("kind", KindWord(talent.fromTalentTable))
                .N("spell", talent.spellId).N("rank", talent.rank).N("max", talent.maxRank)
                .S("tab", TabWord(talent.tab)).S("name", talent.name);
            reply.Line(rec);
        }

        std::size_t written = 0;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END && written < rows.items; ++slot)
        {
            Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!item)
                continue;
            ++written;

            // The item instance, not its template: a bonus list or a random suffix changes the level, the required level,
            // the quality and every stat the client shows, and only the instance knows them.
            std::vector<std::pair<uint32, int32>> stats;
            for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
            {
                int32 const type = item->GetItemStatType(i);
                if (type < 0)
                    continue;
                stats.emplace_back(uint32(type), int32(std::lround(item->GetItemStatValue(i, bot))));
            }

            h3::Rec rec("item");
            rec.S("bot", bot->GetName()).N("slot", slot).N("item", item->GetEntry())
                .N("ilvl", item->GetItemLevel(bot))
                .N("req", item->GetRequiredLevel())
                .N("quality", item->GetQuality())
                .N("enchant", item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT))
                .N("temp", item->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
                .N("bonus", item->GetItemRandomBonusListId())
                .LP("stats", StatPairs(stats))
                .S("source", SourceWord(gear::origin::IsKitPiece(bot->GetGUID().GetCounter(), slot, item->GetEntry(),
                    item->GetGUID().GetCounter())));
            reply.Line(rec);
        }
    }

    h3::Rec end("snapshot");
    end.N("bots", botsShown).N("matched", who.bots.size()).N("page", paging.page).N("limit", paging.limit)
        .B("more", page.more).N("omitted", omittedRows).B("trunc", omittedRows != 0)
        .P("target", h3::LabelParts(who.label));
    reply.End(end);
    return true;
}
} // namespace snap
} // namespace TortoiseBots
