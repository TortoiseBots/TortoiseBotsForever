#pragma once

#include "Define.h"

namespace ClassicSpellValue
{
struct Value
{
    int32 BasePoints = 0;
    int32 DieSides = 1;
    float PointsPerLevel = 0.0f;
    float PointsPerCombo = 0.0f;
    float BonusCoefficient = -1.0f;
};

struct Cost
{
    int32 ManaCost = 0;
    int32 ManaCostPct = 0;
};

inline bool AppliesToSpell(uint32) { return false; }
} // namespace ClassicSpellValue
