#pragma once

// Symlink-safe, directory-anchored, off-thread retention for BotActionLog.
// Core-free so standalone tests can exercise the exact filesystem and
// worker-coordination paths without a server binary.

#include "ActionLogPolicy.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ai { namespace botdiag {

inline std::string ActionLogLeafName(std::string const& pathOrName)
{
    size_t const pos = pathOrName.find_last_of("/\\");
    return (pos == std::string::npos) ? pathOrName : pathOrName.substr(pos + 1);
}

inline bool SplitActionLogDirParent(std::string const& dirPath, std::string& parent, std::string& leaf)
{
    if (dirPath.empty())
        return false;

    size_t end = dirPath.size();
    while (end > 1 && (dirPath[end - 1] == '/' || dirPath[end - 1] == '\\'))
    {
#ifdef _WIN32
        if (end == 3 && dirPath[1] == ':')
            break;
#endif
        --end;
    }

    std::string const trimmed = dirPath.substr(0, end);
    size_t const pos = trimmed.find_last_of("/\\");
    if (pos == std::string::npos)
    {
        parent = ".";
        leaf = trimmed;
    }
    else if (pos == 0)
    {
        parent = trimmed.substr(0, 1);
        leaf = trimmed.substr(1);
    }
    else
    {
#ifdef _WIN32
        parent = (pos == 2 && trimmed[1] == ':') ? trimmed.substr(0, 3) : trimmed.substr(0, pos);
#else
        parent = trimmed.substr(0, pos);
#endif
        leaf = trimmed.substr(pos + 1);
    }

    return !leaf.empty() && leaf != "." && leaf != "..";
}

// Tracks log filenames currently open or being opened by BotActionLog::Open so
// the background sweep cannot unlink a file that became active mid-scan.
class ActionLogActiveRegistry
{
public:
    void Acquire(std::string const& pathOrName)
    {
        std::string const leaf = ActionLogLeafName(pathOrName);
        if (leaf.empty())
            return;
        std::lock_guard<std::mutex> g(mu_);
        ++counts_[leaf];
    }

    void Release(std::string const& pathOrName)
    {
        std::string const leaf = ActionLogLeafName(pathOrName);
        if (leaf.empty())
            return;
        std::lock_guard<std::mutex> g(mu_);
        auto it = counts_.find(leaf);
        if (it == counts_.end())
            return;
        if (it->second <= 1)
            counts_.erase(it);
        else
            --it->second;
    }

    std::unordered_set<std::string> Snapshot() const
    {
        std::lock_guard<std::mutex> g(mu_);
        std::unordered_set<std::string> out;
        out.reserve(counts_.size());
        for (auto const& kv : counts_)
            out.insert(kv.first);
        return out;
    }

    template <typename Fn>
    bool RunIfInactive(std::string const& leaf, Fn&& fn)
    {
        std::lock_guard<std::mutex> g(mu_);
        if (counts_.find(leaf) != counts_.end())
            return false;
        return fn();
    }

private:
    mutable std::mutex mu_;
    std::unordered_map<std::string, uint32_t> counts_;
};

class ActionLogActiveGuard
{
public:
    explicit ActionLogActiveGuard(ActionLogActiveRegistry& reg)
        : reg_(reg) {}

    ~ActionLogActiveGuard()
    {
        Release();
    }

    ActionLogActiveGuard(ActionLogActiveGuard const&) = delete;
    ActionLogActiveGuard& operator=(ActionLogActiveGuard const&) = delete;

    void Reset(std::string const& pathOrName)
    {
        Release();
        leaf_ = ActionLogLeafName(pathOrName);
        if (!leaf_.empty())
        {
            reg_.Acquire(leaf_);
            armed_ = true;
        }
    }

    void Release()
    {
        if (armed_)
        {
            reg_.Release(leaf_);
            armed_ = false;
            leaf_.clear();
        }
    }

    void Disarm()
    {
        armed_ = false;
        leaf_.clear();
    }

private:
    ActionLogActiveRegistry& reg_;
    std::string leaf_;
    bool armed_ = false;
};

struct ActionLogSweepConfig
{
    std::string configuredDir;
    std::vector<std::string> legacyCandidates = { "../logs/bots", "logs/bots" };
    uint32_t maxAgeDays = 0;
    uint32_t maxTotalMB = 0;
    int64_t nowSec = 0;
};

struct ActionLogSweepHooks
{
    std::function<void(std::string const&)> beforeUnlink;
};

struct ActionLogSweepResult
{
    bool opened = false;
    bool rejectedSymlink = false;
    bool cancelled = false;
    uint32_t removed = 0;
    size_t totalFiles = 0;
    uint64_t freedBytes = 0;
    uint64_t keptBytes = 0;
    uint32_t liveFiles = 0;
};

#ifndef _WIN32

inline DIR* OpenBotLogDirHandle(ActionLogSweepConfig const& cfg, bool& rejectedSymlink)
{
    std::vector<std::string> candidates;
    if (!cfg.configuredDir.empty())
        candidates.push_back(cfg.configuredDir);
    else
        candidates = cfg.legacyCandidates;

    for (std::string const& candidate : candidates)
    {
        std::string parent;
        std::string leaf;
        if (!SplitActionLogDirParent(candidate, parent, leaf))
            continue;

        int const parentFd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (parentFd < 0)
            continue;

        // O_NOFOLLOW rejects a symlink at the bots folder itself; the returned
        // fd anchors both enumeration and unlinkat to that same directory inode.
        int const dirFd = ::openat(parentFd, leaf.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        int const openErr = errno;
        bool isSymlink = (dirFd < 0 && openErr == ELOOP);
        if (dirFd < 0 && openErr == ENOTDIR)
        {
            struct stat lst{};
            if (::fstatat(parentFd, leaf.c_str(), &lst, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(lst.st_mode))
                isSymlink = true;
        }
        ::close(parentFd);

        if (dirFd >= 0)
        {
            DIR* d = ::fdopendir(dirFd);
            if (d)
                return d;
            ::close(dirFd);
            return nullptr;
        }
        if (isSymlink)
        {
            rejectedSymlink = true;
            return nullptr;
        }
    }
    return nullptr;
}

inline ActionLogSweepResult SweepBotLogDir(
    ActionLogSweepConfig const& cfg,
    ActionLogActiveRegistry& active,
    std::atomic<bool> const& cancel,
    ActionLogSweepHooks const* hooks = nullptr)
{
    ActionLogSweepResult result;
    DIR* d = OpenBotLogDirHandle(cfg, result.rejectedSymlink);
    if (!d)
        return result;

    result.opened = true;
    int const dfd = ::dirfd(d);
    int64_t const nowSec = cfg.nowSec ? cfg.nowSec : static_cast<int64_t>(std::time(nullptr));

    std::vector<ActionLogFile> files;
    while (struct dirent* ent = ::readdir(d))
    {
        if (cancel.load(std::memory_order_acquire))
        {
            result.cancelled = true;
            break;
        }
        char const* dname = ent->d_name;
        if (dname[0] == '.' && (dname[1] == '\0' || (dname[1] == '.' && dname[2] == '\0')))
            continue;

        std::string name(dname);
        if (!IsActionLogFileName(name))
            continue;

        struct stat st{};
        if (::fstatat(dfd, dname, &st, AT_SYMLINK_NOFOLLOW) != 0)
            continue;
        if (!ActionLogEntryDeletable(name, S_ISREG(st.st_mode), S_ISLNK(st.st_mode)))
            continue;

        ActionLogFile f;
        f.name = std::move(name);
        f.bytes = st.st_size >= 0 ? static_cast<uint64_t>(st.st_size) : 0;
        f.mtime = static_cast<int64_t>(st.st_mtime);
        files.push_back(std::move(f));
    }

    if (!result.cancelled)
    {
        std::unordered_set<std::string> const liveNames = active.Snapshot();
        for (ActionLogFile& f : files)
            f.live = liveNames.count(f.name) != 0;

        std::vector<size_t> const picked = PickActionLogDeletions(
            files, nowSec, cfg.maxAgeDays, cfg.maxTotalMB);

        for (size_t i : picked)
        {
            if (cancel.load(std::memory_order_acquire))
            {
                result.cancelled = true;
                break;
            }
            if (hooks && hooks->beforeUnlink)
                hooks->beforeUnlink(files[i].name);

            bool const deleted = active.RunIfInactive(files[i].name, [&]() {
                return ::unlinkat(dfd, files[i].name.c_str(), 0) == 0;
            });
            if (deleted)
            {
                result.freedBytes += files[i].bytes;
                ++result.removed;
            }
        }
    }

    ::closedir(d);

    result.totalFiles = files.size();
    uint64_t totalBytes = 0;
    for (ActionLogFile const& f : files)
    {
        totalBytes += f.bytes;
        if (f.live)
            ++result.liveFiles;
    }
    result.keptBytes = totalBytes - std::min(totalBytes, result.freedBytes);
    return result;
}

#else  // _WIN32

namespace fs = std::filesystem;

inline bool IsWindowsDirSafe(fs::path const& dir, bool& rejectedSymlink)
{
    std::error_code ec;
    fs::file_status const st = fs::symlink_status(dir, ec);
    if (ec)
        return false;
    if (fs::is_symlink(st))
    {
        rejectedSymlink = true;
        return false;
    }
    DWORD const attrs = ::GetFileAttributesW(dir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return false;
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
    {
        rejectedSymlink = true;
        return false;
    }
    return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

inline ActionLogSweepResult SweepBotLogDir(
    ActionLogSweepConfig const& cfg,
    ActionLogActiveRegistry& active,
    std::atomic<bool> const& cancel,
    ActionLogSweepHooks const* hooks = nullptr)
{
    ActionLogSweepResult result;
    std::vector<std::string> candidates;
    if (!cfg.configuredDir.empty())
        candidates.push_back(cfg.configuredDir);
    else
        candidates = cfg.legacyCandidates;

    fs::path dir;
    for (std::string const& candidate : candidates)
    {
        if (IsWindowsDirSafe(candidate, result.rejectedSymlink))
        {
            dir = candidate;
            break;
        }
        if (result.rejectedSymlink)
            return result;
    }
    if (dir.empty())
        return result;

    result.opened = true;
    int64_t const nowSec = cfg.nowSec ? cfg.nowSec : static_cast<int64_t>(std::time(nullptr));
    auto const fsNow = fs::file_time_type::clock::now();

    std::vector<ActionLogFile> files;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    {
        if (cancel.load(std::memory_order_acquire))
        {
            result.cancelled = true;
            break;
        }
        std::error_code fileEc;
        fs::file_status const status = it->symlink_status(fileEc);
        std::string name = it->path().filename().string();
        if (fileEc || !ActionLogEntryDeletable(name, fs::is_regular_file(status), fs::is_symlink(status)))
            continue;
        uintmax_t const size = it->file_size(fileEc);
        if (fileEc)
            continue;
        auto const written = it->last_write_time(fileEc);
        if (fileEc)
            continue;

        ActionLogFile f;
        f.name = std::move(name);
        f.bytes = size;
        f.mtime = nowSec - std::chrono::duration_cast<std::chrono::seconds>(fsNow - written).count();
        files.push_back(std::move(f));
    }

    if (!result.cancelled)
    {
        std::unordered_set<std::string> const liveNames = active.Snapshot();
        for (ActionLogFile& f : files)
            f.live = liveNames.count(f.name) != 0;

        std::vector<size_t> const picked = PickActionLogDeletions(
            files, nowSec, cfg.maxAgeDays, cfg.maxTotalMB);

        for (size_t i : picked)
        {
            if (cancel.load(std::memory_order_acquire))
            {
                result.cancelled = true;
                break;
            }
            if (hooks && hooks->beforeUnlink)
                hooks->beforeUnlink(files[i].name);

            bool const deleted = active.RunIfInactive(files[i].name, [&]() {
                bool dummy = false;
                if (!IsWindowsDirSafe(dir, dummy))
                    return false;
                std::error_code rmEc;
                return fs::remove(dir / files[i].name, rmEc) && !rmEc;
            });
            if (deleted)
            {
                result.freedBytes += files[i].bytes;
                ++result.removed;
            }
        }
    }

    result.totalFiles = files.size();
    uint64_t totalBytes = 0;
    for (ActionLogFile const& f : files)
    {
        totalBytes += f.bytes;
        if (f.live)
            ++result.liveFiles;
    }
    result.keptBytes = totalBytes - std::min(totalBytes, result.freedBytes);
    return result;
}

#endif  // _WIN32

// Runs at most one retention sweep at a time on a dedicated background thread.
class ActionLogRetentionWorker
{
public:
    using Task = std::function<void(std::atomic<bool> const& cancel)>;

    ActionLogRetentionWorker() = default;
    ~ActionLogRetentionWorker()
    {
        Shutdown();
    }

    ActionLogRetentionWorker(ActionLogRetentionWorker const&) = delete;
    ActionLogRetentionWorker& operator=(ActionLogRetentionWorker const&) = delete;

    bool IsInFlight() const
    {
        return inFlight_.load(std::memory_order_acquire);
    }

    bool TrySchedule(Task task)
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (stopping_ || inFlight_.load(std::memory_order_relaxed))
            return false;
        if (!worker_.joinable())
            worker_ = std::thread(&ActionLogRetentionWorker::Run, this);
        pendingTask_ = std::move(task);
        hasWork_ = true;
        inFlight_.store(true, std::memory_order_release);
        cv_.notify_one();
        return true;
    }

    void Shutdown()
    {
        std::thread toJoin;
        {
            std::lock_guard<std::mutex> lock(mu_);
            stopping_ = true;
            cancel_.store(true, std::memory_order_release);
            hasWork_ = false;
            pendingTask_ = nullptr;
            cv_.notify_all();
            if (worker_.joinable())
                toJoin = std::move(worker_);
        }
        if (toJoin.joinable())
            toJoin.join();
        inFlight_.store(false, std::memory_order_release);
    }

    template <typename Rep, typename Period>
    bool WaitIdleForTests(std::chrono::duration<Rep, Period> timeout)
    {
        std::unique_lock<std::mutex> lock(mu_);
        return doneCv_.wait_for(lock, timeout, [this]() {
            return !inFlight_.load(std::memory_order_acquire) && !hasWork_;
        });
    }

private:
    void Run()
    {
        while (true)
        {
            Task task;
            {
                std::unique_lock<std::mutex> lock(mu_);
                cv_.wait(lock, [this]() { return stopping_ || hasWork_; });
                if (stopping_)
                {
                    hasWork_ = false;
                    inFlight_.store(false, std::memory_order_release);
                    doneCv_.notify_all();
                    break;
                }
                task = std::move(pendingTask_);
                hasWork_ = false;
            }
            if (task)
                task(cancel_);
            {
                std::lock_guard<std::mutex> lock(mu_);
                inFlight_.store(false, std::memory_order_release);
            }
            doneCv_.notify_all();
        }
    }

    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::condition_variable doneCv_;
    std::thread worker_;
    Task pendingTask_;
    bool hasWork_ = false;
    bool stopping_ = false;
    std::atomic<bool> inFlight_{false};
    std::atomic<bool> cancel_{false};
};

}}  // namespace ai::botdiag
