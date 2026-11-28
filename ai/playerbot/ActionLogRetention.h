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
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifndef _WIN32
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
// Filenames reserved for deletion stay out of the mutex during unlink I/O so
// slow volumes cannot block foreground opens or closes on other files.
class ActionLogActiveRegistry
{
public:
    [[nodiscard]] bool TryAcquire(std::string const& pathOrName)
    {
        std::string const leaf = ActionLogLeafName(pathOrName);
        if (leaf.empty())
            return false;
        std::lock_guard<std::mutex> g(mu_);
        if (deleting_.count(leaf) != 0)
            return false;
        ++counts_[leaf];
        return true;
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
    bool RunIfInactive(std::string const& pathOrName, Fn&& fn)
    {
        std::string const leaf = ActionLogLeafName(pathOrName);
        if (leaf.empty())
            return false;
        {
            std::lock_guard<std::mutex> g(mu_);
            if (counts_.find(leaf) != counts_.end() || deleting_.count(leaf) != 0)
                return false;
            deleting_.insert(leaf);
        }

        struct ReservationGuard
        {
            ActionLogActiveRegistry& reg;
            std::string const& leaf;
            ~ReservationGuard()
            {
                std::lock_guard<std::mutex> g(reg.mu_);
                reg.deleting_.erase(leaf);
            }
        } guard{*this, leaf};

        return fn();
    }

private:
    mutable std::mutex mu_;
    std::unordered_map<std::string, uint32_t> counts_;
    std::unordered_set<std::string> deleting_;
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

    [[nodiscard]] bool TryReset(std::string const& pathOrName)
    {
        Release();
        std::string const leaf = ActionLogLeafName(pathOrName);
        if (leaf.empty() || !reg_.TryAcquire(leaf))
            return false;
        leaf_ = std::move(leaf);
        armed_ = true;
        return true;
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
    std::function<void(std::string const&)> duringUnlink;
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
                if (hooks && hooks->duringUnlink)
                    hooks->duringUnlink(files[i].name);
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

// Windows deletion is disabled until enumeration and deletion can be anchored
// to an opened directory handle that preserves directory identity across the
// sweep (GetFileAttributesW/fs::remove re-resolves by path).
inline ActionLogSweepResult SweepBotLogDir(
    ActionLogSweepConfig const& /*cfg*/,
    ActionLogActiveRegistry& /*active*/,
    std::atomic<bool> const& /*cancel*/,
    ActionLogSweepHooks const* /*hooks*/ = nullptr)
{
    return ActionLogSweepResult{};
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
