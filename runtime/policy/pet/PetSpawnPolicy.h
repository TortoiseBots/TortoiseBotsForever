#pragma once

#include <cstdint>

// A bot's pet must start next to its owner.
//
// The core picks a summoned pet's spot a few yards from the owner and then
// snaps it to the ground. Under an overhang that ground lookup can land on the
// roof: at an instance portal a pet has appeared hundreds of yards above its
// owner. A pet that far away is either removed by its own update or left
// standing where the bot cannot use it, and Call Pet brings it back to the
// same spot.
//
// The bot side checks each new pet once, right after it appears, and pulls it
// onto the owner when the spot is clearly wrong. A pet is checked once per
// guid key: every summon, Call Pet or post-teleport resummon makes a new pet
// object with a new guid, and a pet that has been out a while is left alone
// wherever it walks.
//
// Pure decision logic, unit-tested on its own (tools/test_pet_spawn_policy.cpp).

namespace TortoiseBots
{

// More than this many yards above or below the owner is a wrong floor.
inline constexpr float PET_SPAWN_MAX_HEIGHT_DIFF = 5.0f;
// More than this many yards away (3D) is not "next to the owner".
inline constexpr float PET_SPAWN_MAX_DISTANCE = 30.0f;

struct PetSpawnCheckInputs
{
    float dx = 0.0f; // pet minus owner, yards
    float dy = 0.0f;
    float dz = 0.0f;
    bool ownerSeesPet = true; // owner -> pet line of sight
};

// True when the new pet should be moved onto its owner.
inline bool ShouldPullNewPetToOwner(PetSpawnCheckInputs const& inputs)
{
    if (!inputs.ownerSeesPet)
        return true;
    float const dz = inputs.dz < 0.0f ? -inputs.dz : inputs.dz;
    if (dz > PET_SPAWN_MAX_HEIGHT_DIFF)
        return true;
    float const distSq = inputs.dx * inputs.dx + inputs.dy * inputs.dy + inputs.dz * inputs.dz;
    return distSq > PET_SPAWN_MAX_DISTANCE * PET_SPAWN_MAX_DISTANCE;
}

// True when the owner's current pet has not been checked yet. 0 means no pet.
inline bool IsUncheckedPet(uint64_t currentPetKey, uint64_t lastCheckedPetKey)
{
    return currentPetKey != 0 && currentPetKey != lastCheckedPetKey;
}

} // namespace TortoiseBots
