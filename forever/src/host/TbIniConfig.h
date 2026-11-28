// The per-file ini reader of the bot engine: a plain reader with the interface and rules of the core's classic `Config`.
//
// Why a class of our own. `PlayerbotAIConfig` keeps a private reader and points it at aiplayerbot.conf with
// `SetSource(path)`, reads it with Get{String,Int,Float,Bool}Default, walks it with GetRootSections / GetKeys /
// GetValueHelper and reloads it with Reload. ForeverCore's ConfigMgr is a singleton for worldserver.conf with no
// SetSource, no per-file object and a private destructor, so it cannot be a member. This class parses that ini dialect
// itself; the rules (taken from ACE 7.1.2's importer, which the classic core used) are in TbIniConfig.cpp.
//
// `sConfigMgr` is NOT this class: it is the core's main server config (worldserver.conf plus the module config).
#pragma once

#include "Define.h"
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class TbIniConfig
{
public:
    TbIniConfig();
    ~TbIniConfig();
    TbIniConfig(TbIniConfig const&) = delete;
    TbIniConfig& operator=(TbIniConfig const&) = delete;

    // Remembers the file name, then reads it (Reload). false when the file cannot be opened or holds a line the ini
    // dialect rejects; the previous contents are dropped either way, as the Turtle class does.
    bool SetSource(char const* file);
    bool Reload();

    std::string GetStringDefault(char const* name, char const* def);
    bool GetBoolDefault(char const* name, bool def = false);
    int32 GetIntDefault(char const* name, int32 def);
    float GetFloatDefault(char const* name, float def);

    std::string GetFilename() const { return mFilename; }

    // First section that holds `name`; false when there is none or nothing is loaded.
    bool GetValueHelper(char const* name, std::string& result);

    // For a profile config.
    std::string GetStringDefaultInSection(char const* name, char const* section, char const* def);
    float GetFloatDefault(char const* name, char const* section, float def);
    void GetRootSections(std::vector<std::string>& OutSectionList);
    void GetSections(char const* SectionName, std::vector<std::string>& OutSectionList);
    void GetKeys(char const* SectionName, std::vector<std::string>& OutKeysList);

private:
    struct Section;
    int Import(char const* file, std::unique_ptr<Section>& out) const;
    static Section* FindSection(Section* root, char const* path, bool create);

    std::string mFilename;
    std::unique_ptr<Section> mConf;
    std::mutex m_configLock;
};

