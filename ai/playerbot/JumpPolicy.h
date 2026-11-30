#pragma once

namespace ai
{
    // Bots do not jump inside dungeons or raids (audit fix 125, owner decision
    // 2026-10-12). Instances have no navmesh link back down from raised
    // platforms (e.g. Uldaman Hall of the Keepers), so a jump that lands on
    // one strands the bot. `isDungeonOrRaid` is Map::IsDungeon(), which in
    // this core covers MAP_INSTANCE and MAP_RAID. Battlegrounds are not
    // included: the WSG roof/floor jumps there are scripted routes, and the
    // open world and BGs have no cut-off-island problem.
    //
    // Only automatic jumps are blocked: an explicit player `jump` command
    // (explicitOrder) still works ("explicit orders beat automation").
    //
    // Pure decision rule, no core includes. Used by JumpAction::Execute and
    // by the follow path's "maybe jump is faster" shortcut check.
    inline bool JumpAllowedOnMap(bool isDungeonOrRaid, bool explicitOrder)
    {
        return explicitOrder || !isDungeonOrRaid;
    }

    // The kit gate for automatic hops (TortoiseBots AiFactory.cpp:978-993,
    // :1501-1512): a real player's bot needs JumpWithPlayer, a bot in a
    // battleground needs JumpInBg, and a bot in the open world with no real
    // player master always passes. `jumpFollow`/`jumpChase` are their own
    // switches and are read by the kit builder, not here.
    inline bool JumpKitAllowed(bool hasRealPlayerMaster, bool inBattleground,
                               bool jumpWithPlayer, bool jumpInBg)
    {
        return (hasRealPlayerMaster && jumpWithPlayer) ||
               (inBattleground && jumpInBg) ||
               (!inBattleground && !hasRealPlayerMaster);
    }

    // The build-time roll (frand(0.0f, 1.0f) < chance in TB). Strict `<`, so a
    // chance of 0 never passes even when the roll lands on 0.
    inline bool JumpChancePasses(float chance, float roll)
    {
        return roll < chance;
    }
}
