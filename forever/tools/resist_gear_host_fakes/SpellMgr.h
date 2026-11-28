#pragma once

#include "ClassicSpellValue.h"
#include "Define.h"
#include "SpellInfo.h"

#include <map>

enum Difficulty
{
    DIFFICULTY_NONE = 0
};

class SpellMgr
{
public:
    static SpellMgr* instance()
    {
        static SpellMgr s;
        return &s;
    }

    std::map<uint32, SpellInfo>& Table() { return _table; }

    SpellInfo const* GetSpellInfo(uint32 id, Difficulty = DIFFICULTY_NONE) const
    {
        auto const it = _table.find(id);
        return it == _table.end() ? nullptr : &it->second;
    }

    ClassicSpellValue::Value const* GetClassicSpellValue(uint32, uint32) const { return nullptr; }
    ClassicSpellValue::Cost const* GetClassicSpellCost(uint32) const { return nullptr; }

private:
    std::map<uint32, SpellInfo> _table;
};

#define sSpellMgr SpellMgr::instance()
