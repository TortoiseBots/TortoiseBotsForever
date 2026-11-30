#pragma once
#include <cstdint>
#include <string>

class ItemTemplate
{
public:
    uint32_t id = 0;
    std::string name;
    uint32_t quality = 2;

    uint32_t GetId() const { return id; }
    std::string const& GetName() const { return name; }
};
