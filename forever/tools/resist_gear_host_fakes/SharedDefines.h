#pragma once

#include "Define.h"

enum LocaleConstant
{
    LOCALE_enUS = 0
};

enum Powers : int8
{
    POWER_MANA = 0
};

enum SpellEffIndex
{
    EFFECT_0 = 0
};

enum SpellEffects
{
    SPELL_EFFECT_INTERRUPT_CAST = 26
};

enum Mechanics
{
    MECHANIC_INTERRUPT = 10
};

constexpr uint32 MAX_EFFECT_MASK = 0xFFFFFFFF;
