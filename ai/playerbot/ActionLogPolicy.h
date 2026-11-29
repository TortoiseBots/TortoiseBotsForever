#pragma once

// Pure decisions for the per-bot action log (BotActionLog): which bots may
// write a file, where the files go, when a file is full, which old files the
// startup cleanup deletes, and when a blocked folder is retried. No server
// types, so tools/test_action_log_policy.cpp builds it on its own.
//
//   AiPlayerbot.ActionLogScope      all | commanded | none
//   AiPlayerbot.ActionLogMaxFileMB  one bot file rotates at this size (0 = no cap)
//   AiPlayerbot.ActionLogMaxAgeDays files older than this are deleted at start
//                                   (0 = no cleanup)

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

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

// The cleanup only ever touches what BotActionLog::BuildPath writes:
// <botname>_acc<account>_<YYYYMMDD>-<HHMMSS>[-<n>].log, directly inside the
// bots folder. Any other name, a path, a link or a folder is left alone, so a
// server that keeps its own files in that folder loses none of them. Parsed by
// hand rather than with std::regex: the pattern is fixed and this header is
// compiled into the engine.
inline bool ActionLogStemHasTimestamp(std::string const& stem)
{
    size_t const n = stem.size();
    if (n < 7)
        return false;

    // -HHMMSS
    size_t const timeStart = n - 6;
    if (stem[timeStart - 1] != '-')
        return false;
    for (size_t i = timeStart; i < n; ++i)
        if (stem[i] < '0' || stem[i] > '9')
            return false;

    // YYYYMMDD_
    size_t const dateEnd = timeStart - 1;
    if (dateEnd < 8)
        return false;
    size_t const dateStart = dateEnd - 8;
    for (size_t i = dateStart; i < dateEnd; ++i)
        if (stem[i] < '0' || stem[i] > '9')
            return false;
    if (dateStart == 0 || stem[dateStart - 1] != '_')
        return false;

    // _acc<account>_
    size_t const accountEnd = dateStart - 1;
    size_t accountStart = accountEnd;
    while (accountStart > 0 && stem[accountStart - 1] >= '0' && stem[accountStart - 1] <= '9')
        --accountStart;
    if (accountStart == accountEnd || accountStart < 4 || stem.compare(accountStart - 4, 4, "_acc") != 0)
        return false;

    // <botname>
    size_t const botLen = accountStart - 4;
    if (botLen == 0)
        return false;
    for (size_t i = 0; i < botLen; ++i)
        if (stem[i] == '/' || stem[i] == '\\')
            return false;
    return stem.find("..") == std::string::npos;
}

inline bool IsActionLogFileName(std::string const& name)
{
    constexpr size_t suffixLen = 4;   // ".log"
    size_t const n = name.size();
    if (n <= suffixLen || name.compare(n - suffixLen, suffixLen, ".log") != 0)
        return false;
    std::string const stem = name.substr(0, n - suffixLen);
    if (ActionLogStemHasTimestamp(stem))
        return true;

    // A rotation in the same second as the file it follows: <...>-<n>.
    size_t const dash = stem.find_last_of('-');
    if (dash == std::string::npos || dash + 1 == stem.size())
        return false;
    for (size_t i = dash + 1; i < stem.size(); ++i)
        if (stem[i] < '0' || stem[i] > '9')
            return false;
    return ActionLogStemHasTimestamp(stem.substr(0, dash));
}

inline bool ActionLogEntryDeletable(std::string const& name, bool isRegularFile, bool isSymlink)
{
    return isRegularFile && !isSymlink && IsActionLogFileName(name);
}

struct ActionLogFile
{
    std::string name;
    uint64_t bytes = 0;
    int64_t mtime = 0;   // last write, unix seconds
};

// One start deletes at most this many files, oldest first: a folder years
// behind drains over several starts instead of holding the boot for minutes
// on a slow volume.
constexpr uint32_t kActionLogRetentionMaxDeletes = 500;

// Indexes into `files`, in the order they are deleted: everything last written
// before now - maxAgeDays * 86400, oldest first, at most maxDeletes. A file
// exactly maxAgeDays old is kept. Called once at startup, before any bot writes
// a file, so there is no open file to protect.
inline std::vector<size_t> PickActionLogDeletions(std::vector<ActionLogFile> const& files,
                                                  int64_t nowSec, uint32_t maxAgeDays,
                                                  uint32_t maxDeletes = kActionLogRetentionMaxDeletes)
{
    std::vector<size_t> picked;
    if (maxAgeDays == 0 || maxDeletes == 0)
        return picked;

    int64_t const cutoff = nowSec - static_cast<int64_t>(maxAgeDays) * 86400;
    for (size_t i = 0; i < files.size(); ++i)
        if (files[i].mtime < cutoff)
            picked.push_back(i);

    std::sort(picked.begin(), picked.end(), [&](size_t a, size_t b) {
        if (files[a].mtime != files[b].mtime)
            return files[a].mtime < files[b].mtime;
        return files[a].name < files[b].name;
    });
    if (picked.size() > maxDeletes)
        picked.resize(maxDeletes);
    return picked;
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
