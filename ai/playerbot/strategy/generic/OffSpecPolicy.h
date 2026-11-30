#pragma once
#include <cstdint>
#include <string>

// Pure rules for the off-spec switches (`offheal` on a damage-spec hybrid,
// `offdps` on a healer). No core includes, so tools/test_off_spec_policy.cpp
// can run it.

namespace ai
{
// The classes that register the offheal/offdps strategies (CLASS_* ids).
enum ClassId : std::uint8_t
{
    ClassPaladin = 2,
    ClassPriest = 5,
    ClassShaman = 7,
    ClassDruid = 11,
};

inline bool ClassHasOffSpec(std::uint8_t classId)
{
    return classId == ClassPaladin || classId == ClassPriest || classId == ClassShaman || classId == ClassDruid;
}

// The off-spec strategy the default combat kit adds beside the spec kit, or
// nullptr when the spec gets none: a healer spec nukes when the group is
// stable (`offdps`), a damage spec throws an emergency heal (`offheal`).
// specTab is the tab the kit was built from: paladin 0 holy / 1 protection /
// 2 retribution, priest 0 discipline / 1 holy / 2 shadow, shaman 0 elemental /
// 1 enhancement / 2 restoration, druid 0 balance / 1 feral / 2 restoration.
// A feral druid is bear (no off-spec) on a tank role, cat (`offheal`) otherwise.
// offSpecEnabled is AiPlayerbot.EnableOffSpecStrategies: off means no class
// gets an off-spec kit.
inline char const* DefaultOffSpecStrategy(std::uint8_t classId, int specTab, bool tankRole, bool offSpecEnabled)
{
    if (!offSpecEnabled)
        return nullptr;
    switch (classId)
    {
        case ClassPriest:
            return specTab == 2 ? "offheal" : "offdps";
        case ClassShaman:
            return specTab == 2 ? "offdps" : "offheal";
        case ClassPaladin:
            return specTab == 0 ? "offdps" : (specTab == 2 ? "offheal" : nullptr);
        case ClassDruid:
            if (specTab == 2)
                return "offdps";
            if (specTab == 0)
                return "offheal";
            return tankRole ? nullptr : "offheal";
        default:
            return nullptr;
    }
}

// The off-spec part a `.bot role <spec>` adds after the spec kit, so a spec
// change lands on the same off-spec default AiFactory gives that spec.
// role uses the BOT_ROLE_* bits: 1 tank, 2 healer, 4 dps. Empty for classes
// without off-spec strategies.
inline std::string OffSpecChangeForRole(std::uint8_t classId, std::uint8_t role, bool offSpecEnabled)
{
    if (!ClassHasOffSpec(classId))
        return std::string();
    if (offSpecEnabled && role == 2)
        return "+offdps,-offheal";
    if (offSpecEnabled && role == 4)
        return "+offheal,-offdps";
    return "-offheal,-offdps";
}
}
