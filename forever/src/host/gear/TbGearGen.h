#pragma once

#include "Define.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

class Item;
class Player;
namespace ai { struct GearItemCandidate; }

namespace TortoiseBots
{
namespace gear
{

struct GearSlotResult
{
    uint8 slot = 0;
    uint32 itemId = 0;
    uint16 itemLevel = 0;
    uint32 score = 0;
    std::string status; // "equipped" | "kept" | "refused"
    std::string code;   // "no-item" | "two-hand" | "core-refused"
};

struct GearAuditEntry
{
    uint8 slot = 0;
    uint32 candidates = 0;
};

// Varied companion gear (issue #26): a fresh hash draw per slot from the qualifying set. `salt` 0 gives the stable
// picks a hire and `.bot autogear` rerun to; a fresh salt is `.bot regear`'s reroll. `regear` uses the replacement rule
// (a worn piece better than the set's best stays). A replaced piece is kept (bags, then mail) by the gear pass itself.
struct VarietyContext
{
    bool on = false;
    uint32 salt = 0;
    bool regear = false;
};

struct GearSetOutcome
{
    bool ok = false;
    std::string errorCode;
    std::string errorDetail;
    std::string specName;
    uint32 level = 0;
    uint8 maxQuality = 0;
    uint32 equipped = 0;
    uint32 failed = 0;
    // The mean item level x10 of the slots the varied pass committed, and of the unvaried kit over the same slots.
    uint32 avgIlvlX10 = 0;
    uint32 baseAvgIlvlX10 = 0;
    std::vector<GearSlotResult> slots;
};

void InitGearIndex();
uint32 GearIndexItemCount();
std::vector<GearAuditEntry> AuditGearIndex(uint32 level);
std::vector<ai::GearItemCandidate> const& SlotCandidates(uint8 slot);
ai::GearItemCandidate const* FindCandidate(uint32 itemId);
// One bit per equipment slot the gear passes visit (0-17): the default mask of the passes that take one.
inline constexpr uint32 kGearAllSlots = 0x3FFFFu;

GearSetOutcome SetGearForTarget(Player* target, std::string const& specArg, uint32 levelArg, int32 qualityArg,
    VarietyContext const& variety = {}, uint32 slotMask = kGearAllSlots);
// One-time spawn kit for a fresh pool bot (level >= 5): the quality mix of runtime/GearSeedMixPolicy.h, the effective
// required level, the pool item-level cap and the source gate. Replaces the core's starting outfit; refuses below 5.
GearSetOutcome SeedGearForTarget(Player* target, uint32 levelArg);
// Incremental pool-bot top-up: fills only the equipment slots in `slotMask` (one bit per slot, the policy is
// runtime/PoolGearTopUpPolicy.h), with the gear index and the pool-bot quality and item-level caps.
GearSetOutcome TopUpGearForTarget(Player* target, uint32 levelArg, uint32 slotMask);
// Applies a level- and quality-fitting permanent enchant (green+ only, bots >= minEnchantingBotLevel)
// to an unenchanted equipped item.
void ApplyBotGearEnchant(Player* target, Item* item, uint8 slot);
// Equips one item id into one equipment slot with the same core checks and the replaced-gear rule the
// gear passes use (the worn piece is kept: bags, then mail). Used by the milestone gear action.
bool EquipGearItemForSlot(Player* target, uint8 slot, uint32 itemId);
// One bit per EquipmentSlots id the permanent-enchant catalogue has a row for:
// the slots the Armory strip expects an enchant on.
std::uint32_t GearEnchantSlotMask();

} // namespace gear
} // namespace TortoiseBots
