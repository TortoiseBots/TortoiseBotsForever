#pragma once

#include <cstdint>

// The bank word includes World.h for the singleton; the fake world has no members it reads.
class World
{
public:
    uint32_t dummy = 0;
};
