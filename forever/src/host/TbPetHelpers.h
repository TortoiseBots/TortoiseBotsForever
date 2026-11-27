// Pet answers the engine's pet commands need on ForeverCore: the typed action/abandon packets, autocast toggling, a
// dismiss through the abandon command, the stable's stored pets, and the guardians of a bot.
//
// Threading: world thread only (the engine tick and the command handlers).
#pragma once

#include <vector>

#include "Creature.h"
#include "DB2Stores.h"
#include "ObjectMgr.h"
#include "Pet.h"
#include "PetDefines.h"
#include "PetPackets.h"
#include "Player.h"
#include "SpellMgr.h"
#include "WorldSession.h"

namespace tbhost
{
namespace pet
{

inline void HandlePetAction(WorldSession* session, ObjectGuid const& petGuid, uint32 action, ObjectGuid const& targetGuid)
{
    WorldPackets::Pet::PetAction packet{ WorldPacket(CMSG_PET_ACTION) };
    packet.PetGUID = petGuid;
    packet.Action = action;
    packet.TargetGUID = targetGuid;
    session->HandlePetAction(packet);
}

inline void AbandonPet(WorldSession* session, ObjectGuid const& petGuid)
{
    WorldPackets::Pet::PetAbandon packet{ WorldPacket(CMSG_PET_ABANDON) };
    packet.Pet = petGuid;
    session->HandlePetAbandon(packet);
}

inline void LearnSpell(Pet* pet, uint32 spellId)
{
    pet->learnSpell(spellId);
}

// Toggle a pet spell's autocast: only a spell the pet knows and that is autocastable is toggled.
inline void ToggleAutocast(Pet* pet, uint32 spellId, bool on)
{
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!info || !pet->HasSpell(spellId) || !info->IsAutocastable())
        return;
    pet->ToggleAutocast(info, on);
    if (CharmInfo* charm = pet->GetCharmInfo())
        charm->SetSpellAutocast(info, on);
}

// A non-hunter pet is dismissed through the abandon command; true when the pet is gone afterwards.
inline bool DismissCommand(Player* bot, Pet* pet)
{
    if (!pet || pet->getPetType() == HUNTER_PET)
        return false;
    uint32 const command = (uint32(ACT_COMMAND) << 24) | uint32(COMMAND_ABANDON);
    HandlePetAction(bot->GetSession(), pet->GetGUID(), command, ObjectGuid::Empty);
    return bot->GetPet() == nullptr;
}

// Is a pet sitting in one of the stable's active slots?
inline bool HasStoredPet(Player const* bot)
{
    PetStable const* stable = bot->GetPetStable();
    if (!stable)
        return false;
    for (Optional<PetStable::PetInfo> const& info : stable->ActivePets)
        if (info && ObjectMgr::instance()->GetCreatureTemplate(info->CreatureId))
            return true;
    return false;
}

// The spells a pet knows that are not removed, as a snapshot.
inline std::vector<uint32> SpellIds(Pet const* pet)
{
    std::vector<uint32> ids;
    for (auto const& entry : pet->m_spells)
        if (entry.second.state != PETSPELL_REMOVED)
            ids.push_back(entry.first);
    return ids;
}

// Calls the visitor for every guardian the bot controls (not a pet and not a totem), over a snapshot.
template <class Visitor>
inline void ForAllGuardians(Player* bot, Visitor&& visitor)
{
    std::vector<Unit*> const snapshot(bot->m_Controlled.begin(), bot->m_Controlled.end());
    for (Unit* unit : snapshot)
        if (unit && unit->HasUnitTypeMask(UNIT_MASK_GUARDIAN) && !unit->IsPet() && !unit->IsTotem())
            visitor(unit);
}

// Does a hunter have a pet, live or in one of the stable's active slots?
inline bool HasAnyHunterPet(Player const* bot)
{
    if (!bot)
        return false;
    if (bot->GetPet() || !bot->GetPetGUID().IsEmpty())
        return true;
    if (PetStable const* stable = bot->GetPetStable())
        for (Optional<PetStable::PetInfo> const& info : stable->ActivePets)
            if (info)
                return true;
    return false;
}

// The tame name's timestamp (a renamed pet's name is kept after a re-tame).
inline void SetNameTimestamp(Pet* pet, uint32 timestamp)
{
    if (pet)
        pet->SetPetNameTimestamp(timestamp);
}

// A bot's pet removed for good: the hunter pet is saved as deleted, and its stable rows are removed.
inline void RemovePet(Player* bot)
{
    if (!bot)
        return;
    if (Pet* pet = bot->GetPet())
        bot->RemovePet(pet, pet->getPetType() == HUNTER_PET ? PET_SAVE_AS_DELETED : PET_SAVE_NOT_IN_SLOT);
    if (PetStable const* stable = bot->GetPetStable())
    {
        std::vector<uint32> petNumbers;
        for (Optional<PetStable::PetInfo> const& info : stable->ActivePets)
            if (info && info->Type == HUNTER_PET)
                petNumbers.push_back(info->PetNumber);
        for (uint32 petNumber : petNumbers)
            bot->DeletePetFromDB(petNumber);
    }
}

inline bool IsTameable(Player const* player, Creature const* creature)
{
    CreatureTemplate const* info = creature->GetCreatureTemplate();
    CreatureDifficulty const* difficulty = creature->GetCreatureDifficulty();
    return info && difficulty && info->IsTameable(player->CanTameExoticPets(), difficulty);
}

inline std::string CreatureFamilyName(CreatureTemplate const* info)
{
    CreatureFamilyEntry const* family = info ? sCreatureFamilyStore.LookupEntry(info->family) : nullptr;
    return (family && family->Name[LOCALE_enUS]) ? std::string(family->Name[LOCALE_enUS]) : std::string();
}

}
}
