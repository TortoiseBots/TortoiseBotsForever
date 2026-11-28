#pragma once

// Pure decisions for the per-bot action log (BotActionLog): which bots may
// write a file, where the files go, when a file is full, and when a blocked
// folder is retried. No server types, so tools/test_action_log_policy.cpp
// builds it on its own.
//
//   AiPlayerbot.ActionLogScope      all | commanded | none
//   AiPlayerbot.ActionLogMaxFileMB  one bot file rotates at this size (0 = no cap)

#include <cctype>
#include <cstdint>
#include <string>

namespace ai { namespace botdiag {

enum class ActionLogScope : uint8_t
{
    All,        // every bot, as before the scope existed
    Commanded,  // commander-bound or hired bots (and bots marked with BotActionLog::SetTraced)
    None,       // no per-bot files
};

// Case-insensitive; blanks around the word are ignored. Anything else falls
// back to Commanded (the shipped default) and sets *recognised to false.
inline ActionLogScope ParseActionLogScope(std::string value, bool* recognised = nullptr)
{
    size_t b = 0, e = value.size();
    while (b < e && std::isspace(static_cast<unsigned char>(value[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(value[e - 1]))) --e;
    value = value.substr(b, e - b);
    for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (recognised) *recognised = true;
    if (value == "all") return ActionLogScope::All;
    if (value == "commanded") return ActionLogScope::Commanded;
    if (value == "none") return ActionLogScope::None;
    if (recognised) *recognised = false;
    return ActionLogScope::Commanded;
}

inline char const* ActionLogScopeName(ActionLogScope scope)
{
    switch (scope)
    {
        case ActionLogScope::All: return "all";
        case ActionLogScope::Commanded: return "commanded";
        case ActionLogScope::None: return "none";
    }
    return "commanded";
}

// Does this bot get a file? commanded: the bot is in a group a commander
// bound, or is a hire, or was marked traced (BotActionLog::SetTraced; nothing on
// dev calls it yet).
inline bool ActionLogScopeAllows(ActionLogScope scope, bool inCommandedGroup, bool isHire, bool inTracedGroup)
{
    switch (scope)
    {
        case ActionLogScope::All: return true;
        case ActionLogScope::Commanded: return inCommandedGroup || isHire || inTracedGroup;
        case ActionLogScope::None: return false;
    }
    return false;
}

// How long a bot's scope answer is trusted before it is looked up again (ms).
// A bot that is bound, hired or traced starts logging within this time; one
// that left stops within it.
constexpr int64_t kActionLogScopeRecheckMs = 15000;

constexpr uint64_t kActionLogMB = 1024ull * 1024ull;

// The folder the per-bot files live in: "<LogsDir>/bots" when the server sets
// LogsDir, "" when it does not (the caller then keeps the legacy layout
// relative to the working directory). A LogsDir already ending in a separator,
// "/" or "\", gets no second one, and the result never ends in one.
inline std::string ActionLogDir(std::string const& logsDir)
{
    if (logsDir.empty())
        return std::string();
    bool const endsWithSeparator = logsDir.back() == '/' || logsDir.back() == '\\';
    return logsDir + (endsWithSeparator ? "" : "/") + "bots";
}

// True when appending addBytes to a file of `bytes` would pass the cap.
inline bool ActionLogFileFull(uint64_t bytes, uint64_t addBytes, uint32_t maxFileMB)
{
    return maxFileMB != 0 && bytes + addBytes > static_cast<uint64_t>(maxFileMB) * kActionLogMB;
}

// A destination that cannot be opened (a file where the folder should be, a
// full disk, a permission error) is tried again only after this pause, and the
// first failure is reported once. Every eligible log event reaches the open
// path, so without the pause a persistent misconfiguration costs a mkdir+fopen
// and an error line on the bot's update.
constexpr int64_t kActionLogOpenRetryMs = 300000;

inline bool ActionLogOpenRetryDue(int64_t nowMs, int64_t retryAtMs)
{
    return nowMs >= retryAtMs;
}

}}  // namespace ai::botdiag
