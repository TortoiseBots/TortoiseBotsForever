// The one BotMgr call the pool makes: `CreateCharacter`, which in the fake adds a guid and a cache entry (or fails, or leaves the
// cache behind - the crash-after-creation cases) and records the call in `fakePoolEvents`, between the pool's claim write and its
// `ready` write.
#pragma once

#include "CharacterCache.h"
#include "DatabaseEnv.h"
#include "Define.h"
#include "ObjectGuid.h"

#include <string>

struct FakeBotMgrState
{
    int createCalls = 0;
    bool failCreate = false;
    std::string failReason = "the core refused to create it";
    bool addToCache = true;
};

inline FakeBotMgrState fakeBotMgrState;
inline uint64 fakeNextCharacterGuid = 1;

class BotMgr
{
public:
    static BotMgr& Instance()
    {
        static BotMgr manager;
        return manager;
    }

    std::string CreateCharacter(uint32 accountId, std::string const& name, uint8 race, uint8 playerClass, uint8 gender)
    {
        ++fakeBotMgrState.createCalls;
        fakePoolEvents.push_back("CreateCharacter " + name);
        if (fakeBotMgrState.failCreate)
            return fakeBotMgrState.failReason;
        if (!sCharacterCache->GetCharacterGuidByName(name).IsEmpty())
            return "that name is taken";
        uint64 const guid = fakeNextCharacterGuid++;
        if (fakeBotMgrState.addToCache)
            sCharacterCache->AddCharacterCacheEntry(ObjectGuid(guid), accountId, name, gender, race, playerClass, 1, false);
        return {};
    }
};
