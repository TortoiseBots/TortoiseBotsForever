#pragma once

#include "Define.h"

#include <functional>
#include <set>
#include <string>
#include <vector>

namespace TortoiseBots::spells
{
struct SpellChainNode
{
    uint32 rank = 0;
    uint32 first = 0;
    uint32 prev = 0;
    uint32 next = 0;
    uint32 last = 0;
};

namespace SpellChainSource
{
constexpr uint8 Core = 1;
constexpr uint8 SkillLine = 2;
constexpr uint8 Trainer = 4;
}

struct SpellChainList
{
    std::vector<uint32> ids;
    uint8 sources = 0;
};

struct SpellChainLink
{
    uint32 lower;
    uint32 higher;
    uint8 source;
};

struct SpellChainResult
{
    std::vector<SpellChainList> chains;
    std::vector<std::vector<uint32>> quarantined;
};

void MarkStoreReady();
void Init();

SpellChainResult MaterializeSpellChains(std::vector<SpellChainLink> const& links);
std::vector<std::string> SelfTest();
std::string Summary();
std::set<uint32> ClassLineSpells(uint32 classId);

SpellChainNode const* NodeOf(uint32 spellId);
uint32 RankOf(uint32 spellId);
uint32 FirstRank(uint32 spellId);
uint32 NextRank(uint32 spellId);
uint32 PrevRank(uint32 spellId);
uint32 LastRank(uint32 spellId);
bool ShareChain(uint32 a, uint32 b);
bool IsHigherRank(uint32 spellId, uint32 otherId);

void ForEachChain(std::function<void(SpellChainList const&)> const& fn);
void ForEachRejectedTrainerLink(std::function<void(uint32 required, uint32 taught, char const* why)> const& fn);
void ForEachQuarantinedComponent(std::function<void(std::vector<uint32> const&)> const& fn);
void ForEachLostChain(std::function<void(std::vector<uint32> const&)> const& fn);
uint32 ChainCount();
} // namespace TortoiseBots::spells
