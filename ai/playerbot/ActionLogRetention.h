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
#include <deque>
#include <functional>
#include <memory>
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
// State is shared via shared_ptr so a detached sweep worker outliving the
// registry cannot touch destroyed mutexes or maps.
class ActionLogActiveRegistry
{
public:
    struct State
    {
        mutable std::mutex mu;
        std::unordered_map<std::string, uint32_t> counts;
        std::unordered_set<std::string> deleting;
    };

    ActionLogActiveRegistry()
        : state_(std::make_shared<State>())
    {}

    std::shared_ptr<State> ShareState() const
    {
        return state_;
    }

    [[nodiscard]] bool TryAcquire(std::string const& pathOrName)
    {
        return TryAcquire(*state_, pathOrName);
    }

    void Release(std::string const& pathOrName)
    {
        Release(*state_, pathOrName);
    }

    std::unordered_set<std::string> Snapshot() const
    {
        return Snapshot(*state_);
    }

    template <typename Fn>
    bool RunIfInactive(std::string const& pathOrName, Fn&& fn)
    {
        return RunIfInactive(state_, pathOrName, std::forward<Fn>(fn));
    }

    [[nodiscard]] static bool TryAcquire(State& state, std::string const& pathOrName)
    {
        std::string const leaf = ActionLogLeafName(pathOrName);
        if (leaf.empty())
            return false;
        std::lock_guard<std::mutex> g(state.mu);
        if (state.deleting.count(leaf) != 0)
            return false;
        ++state.counts[leaf];
        return true;
    }

    static void Release(State& state, std::string const& pathOrName)
    {
        std::string const leaf = ActionLogLeafName(pathOrName);
        if (leaf.empty())
            return;
        std::lock_guard<std::mutex> g(state.mu);
        auto it = state.counts.find(leaf);
        if (it == state.counts.end())
            return;
        if (it->second <= 1)
            state.counts.erase(it);
        else
            --it->second;
    }

    static std::unordered_set<std::string> Snapshot(State const& state)
    {
        std::lock_guard<std::mutex> g(state.mu);
        std::unordered_set<std::string> out;
        out.reserve(state.counts.size());
        for (auto const& kv : state.counts)
            out.insert(kv.first);
        return out;
    }

    template <typename Fn>
    static bool RunIfInactive(std::shared_ptr<State> state, std::string const& pathOrName, Fn&& fn)
    {
        if (!state)
            return false;
        std::string const leaf = ActionLogLeafName(pathOrName);
        if (leaf.empty())
            return false;
        {
            std::lock_guard<std::mutex> g(state->mu);
            if (state->counts.find(leaf) != state->counts.end() || state->deleting.count(leaf) != 0)
                return false;
            state->deleting.insert(leaf);
        }

        struct ReservationGuard
        {
            std::shared_ptr<State> state;
            std::string const& leaf;
            ~ReservationGuard()
            {
                std::lock_guard<std::mutex> g(state->mu);
                state->deleting.erase(leaf);
            }
        } guard{std::move(state), leaf};

        return fn();
    }

private:
    std::shared_ptr<State> state_;
};

class ActionLogActiveGuard
{
public:
    explicit ActionLogActiveGuard(ActionLogActiveRegistry& reg)
        : state_(reg.ShareState()) {}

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
        if (leaf.empty() || !ActionLogActiveRegistry::TryAcquire(*state_, leaf))
            return false;
        leaf_ = std::move(leaf);
        armed_ = true;
        return true;
    }

    void Release()
    {
        if (armed_)
        {
            ActionLogActiveRegistry::Release(*state_, leaf_);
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
    std::shared_ptr<ActionLogActiveRegistry::State> state_;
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
    std::shared_ptr<ActionLogActiveRegistry::State> const& activeState,
    std::atomic<bool> const& cancel,
    ActionLogSweepHooks const* hooks = nullptr)
{
    ActionLogSweepResult result;
    if (!activeState)
        return result;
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
        std::unordered_set<std::string> const liveNames = ActionLogActiveRegistry::Snapshot(*activeState);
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

            bool const deleted = ActionLogActiveRegistry::RunIfInactive(activeState, files[i].name, [&]() {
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
        if (cancel.load(std::memory_order_acquire))
            result.cancelled = true;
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
    std::shared_ptr<ActionLogActiveRegistry::State> const& /*activeState*/,
    std::atomic<bool> const& /*cancel*/,
    ActionLogSweepHooks const* /*hooks*/ = nullptr)
{
    return ActionLogSweepResult{};
}

#endif  // _WIN32

inline ActionLogSweepResult SweepBotLogDir(
    ActionLogSweepConfig const& cfg,
    ActionLogActiveRegistry& active,
    std::atomic<bool> const& cancel,
    ActionLogSweepHooks const* hooks = nullptr)
{
    return SweepBotLogDir(cfg, active.ShareState(), cancel, hooks);
}

// Runs at most one retention sweep at a time on a dedicated background thread.
// Shared state lives in a heap allocation held by both the worker handle and
// the thread, so a bounded shutdown can detach a stalled sweep safely.
class ActionLogRetentionWorker
{
public:
    using Task = std::function<void(std::atomic<bool> const& cancel)>;
    static constexpr std::chrono::milliseconds kDefaultShutdownTimeout{1000};

    struct State
    {
        mutable std::mutex mu;
        std::condition_variable cv;
        std::condition_variable doneCv;
        Task pendingTask;
        bool hasWork = false;
        bool stopping = false;
        bool exited = false;
        std::atomic<bool> inFlight{false};
        std::atomic<bool> cancel{false};
    };

    ActionLogRetentionWorker()
        : state_(std::make_shared<State>())
    {}

    ~ActionLogRetentionWorker()
    {
        Shutdown();
    }

    ActionLogRetentionWorker(ActionLogRetentionWorker const&) = delete;
    ActionLogRetentionWorker& operator=(ActionLogRetentionWorker const&) = delete;

    bool IsInFlight() const
    {
        return state_->inFlight.load(std::memory_order_acquire);
    }

    bool TrySchedule(Task task)
    {
        std::lock_guard<std::mutex> lock(state_->mu);
        if (state_->stopping || state_->inFlight.load(std::memory_order_relaxed))
            return false;
        if (!worker_.joinable())
        {
            state_->exited = false;
            worker_ = std::thread(&ActionLogRetentionWorker::Run, state_);
        }
        state_->pendingTask = std::move(task);
        state_->hasWork = true;
        state_->inFlight.store(true, std::memory_order_release);
        state_->cv.notify_one();
        return true;
    }

    bool Shutdown(std::chrono::milliseconds timeout = kDefaultShutdownTimeout)
    {
        std::thread toJoin;
        std::thread toDetach;
        bool alreadyDetached = false;
        {
            std::unique_lock<std::mutex> lock(state_->mu);
            state_->stopping = true;
            state_->cancel.store(true, std::memory_order_release);
            state_->hasWork = false;
            state_->pendingTask = nullptr;
            state_->cv.notify_all();
            if (worker_.joinable())
            {
                if (state_->doneCv.wait_for(lock, timeout, [this]() { return state_->exited; }))
                    toJoin = std::move(worker_);
                else
                {
                    toDetach = std::move(worker_);
                    detached_ = true;
                }
            }
            alreadyDetached = detached_;
        }
        if (toJoin.joinable())
        {
            toJoin.join();
            state_->inFlight.store(false, std::memory_order_release);
            return true;
        }
        if (toDetach.joinable())
        {
            toDetach.detach();
            return false;
        }
        return !alreadyDetached;
    }

    template <typename Rep, typename Period>
    bool WaitIdleForTests(std::chrono::duration<Rep, Period> timeout)
    {
        std::unique_lock<std::mutex> lock(state_->mu);
        return state_->doneCv.wait_for(lock, timeout, [this]() {
            return !state_->inFlight.load(std::memory_order_acquire) && !state_->hasWork;
        });
    }

private:
    static void Run(std::shared_ptr<State> state)
    {
        while (true)
        {
            Task task;
            {
                std::unique_lock<std::mutex> lock(state->mu);
                state->cv.wait(lock, [&state]() { return state->stopping || state->hasWork; });
                if (state->stopping)
                {
                    state->hasWork = false;
                    state->inFlight.store(false, std::memory_order_release);
                    state->exited = true;
                    state->doneCv.notify_all();
                    break;
                }
                task = std::move(state->pendingTask);
                state->hasWork = false;
            }
            if (task)
                task(state->cancel);
            {
                std::lock_guard<std::mutex> lock(state->mu);
                state->inFlight.store(false, std::memory_order_release);
            }
            state->doneCv.notify_all();
        }
    }

    std::shared_ptr<State> state_;
    std::thread worker_;
    bool detached_ = false;
};

// Runs queued log closes (footer write, fflush, fclose) off the thread that is
// saving bots. A close on a stalled log volume would otherwise stop a logout
// pass before later bots reach their save, so Enqueue() never touches the
// file and Drain() waits for the queue with a hard deadline: work still
// running then is abandoned and the caller reports it once. State is shared
// with the thread, so a detached worker finishes safely after this object.
class ActionLogCloseWorker
{
public:
    using Task = std::function<void()>;
    static constexpr std::chrono::milliseconds kDefaultDrainTimeout{1000};

    struct State
    {
        mutable std::mutex mu;
        std::condition_variable cv;
        std::condition_variable doneCv;
        std::deque<Task> pending;
        bool stopping = false;
        bool exited = false;
    };

    ActionLogCloseWorker()
        : state_(std::make_shared<State>())
    {}

    ~ActionLogCloseWorker()
    {
        Drain();
    }

    ActionLogCloseWorker(ActionLogCloseWorker const&) = delete;
    ActionLogCloseWorker& operator=(ActionLogCloseWorker const&) = delete;

    // Hands a close to the worker and returns at once. False once the queue is
    // stopping: that work would never run, so the caller must not wait for it.
    bool Enqueue(Task task)
    {
        if (!task)
            return false;
        std::lock_guard<std::mutex> lock(state_->mu);
        if (state_->stopping || state_->exited)
            return false;
        if (!worker_.joinable())
        {
            state_->exited = false;
            worker_ = std::thread(&ActionLogCloseWorker::Run, state_);
        }
        state_->pending.push_back(std::move(task));
        state_->cv.notify_one();
        return true;
    }

    // Stops accepting work, runs what is queued, and waits up to `timeout` for
    // the worker to exit. Returns false when it had to abandon a stalled task.
    bool Drain(std::chrono::milliseconds timeout = kDefaultDrainTimeout)
    {
        std::thread toJoin;
        std::thread toDetach;
        bool alreadyDetached = false;
        {
            std::unique_lock<std::mutex> lock(state_->mu);
            state_->stopping = true;
            state_->cv.notify_all();
            if (worker_.joinable())
            {
                if (state_->doneCv.wait_for(lock, timeout, [this]() { return state_->exited; }))
                    toJoin = std::move(worker_);
                else
                {
                    toDetach = std::move(worker_);
                    detached_ = true;
                }
            }
            alreadyDetached = detached_;
        }
        if (toJoin.joinable())
        {
            toJoin.join();
            return true;
        }
        if (toDetach.joinable())
        {
            toDetach.detach();
            return false;
        }
        return !alreadyDetached;
    }

private:
    static void Run(std::shared_ptr<State> state)
    {
        std::deque<Task> tasks;
        {
            std::unique_lock<std::mutex> lock(state->mu);
            while (true)
            {
                state->cv.wait(lock, [&state]() { return state->stopping || !state->pending.empty(); });
                if (state->pending.empty())
                    break;  // stopping and drained
                tasks.swap(state->pending);
                lock.unlock();
                for (Task& task : tasks)
                    task();
                tasks.clear();
                lock.lock();
            }
            state->exited = true;
        }
        state->doneCv.notify_all();
    }

    std::shared_ptr<State> state_;
    std::thread worker_;
    bool detached_ = false;
};

}}  // namespace ai::botdiag
