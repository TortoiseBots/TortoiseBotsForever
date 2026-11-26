#pragma once

#include "Define.h"
#include "SharedDefines.h"

#include <vector>

template <typename T>
struct Optional
{
    bool has = false;
    T val{};
    explicit operator bool() const { return has; }
    T const* operator->() const { return &val; }
};

struct SpellPowerCost
{
    int32 Amount = 0;
};

struct LocalizedString
{
    char const* operator[](LocaleConstant) const { return nullptr; }
};

struct SpellPowerEntry
{
    int8 PowerType = 0;
    int32 ManaCost = 0;
    float PowerCostPct = 0.0f;
};

struct SpellEffectInfo
{
    uint32 Effect = 0;
    float BasePoints = 0.0f;
    float RealPointsPerLevel = 0.0f;
    float PointsPerResource = 0.0f;
    float BonusCoefficient = 0.0f;
};

class Unit;
class WorldObject;

struct SpellInfo
{
    uint32 Id = 0;
    uint32 SchoolMask = 0;
    LocalizedString const* SpellName = nullptr;
    SpellPowerEntry const* PowerCosts[1] = {nullptr};
    std::vector<SpellEffectInfo> effects;

    std::vector<SpellEffectInfo> const& GetEffects() const { return effects; }
    SpellEffectInfo const& GetEffect(SpellEffIndex i) const { return effects[i]; }
    uint32 GetSchoolMask() const { return SchoolMask; }
    bool IsPassive() const { return false; }
    bool IsAutocastable() const { return false; }
    Optional<SpellPowerCost> CalcPowerCost(Powers, bool, Unit const*, uint32) const { return {}; }
};
