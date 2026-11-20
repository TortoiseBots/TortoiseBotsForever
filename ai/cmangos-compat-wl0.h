// Turtle side of the both-core helpers of the world slice W0 (the pool: registry and creation). Same names and signatures as
// forever/src/compat/TbCompat_WL0.h; the one legacy expression it moves is the name check, with the Turtle call left as it was,
// so the Turtle behaviour is untouched. Found through ai/playerbot/TbCompatWL0.h (`__has_include`).
//
// The pool itself (forever/src/host/pool) is ForeverCore's: decision D1 of FOREVER-W0-W4-SPEC.md keeps the module's legacy pool
// (runtime/RandomBotService.cpp) on Turtle. So the two pool-table helpers have no Turtle caller; they answer a null result, the
// "no rows" a missing table gives, in case one is ever reached from this build.
#pragma once

#include <memory>
#include <string>

// The original expression of runtime/BotNameService.cpp: `ObjectMgr::CheckPlayerName(name, true) == CHAR_NAME_SUCCESS`
// (T ObjectMgr.h:1306; ForeverCore adds the locale).
inline bool CheckPlayerNameCompat(std::string const& name)
{
    return ObjectMgr::CheckPlayerName(name, true) == CHAR_NAME_SUCCESS;
}

inline std::unique_ptr<QueryResult> PoolCharacterQueryCompat(char const* /*sql*/, bool* schemaMissing = nullptr)
{
    if (schemaMissing)
        *schemaMissing = true;
    return std::unique_ptr<QueryResult>();
}

inline void PoolCharacterExecuteCompat(std::string const& /*sql*/) {}
