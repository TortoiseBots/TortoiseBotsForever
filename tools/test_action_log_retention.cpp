// Regression tests for symlink-safe, directory-anchored, asynchronous
// BotActionLog retention, open/delete coordination, and the shutdown close
// path that must never touch the log volume.
//
// Build and run:
//   g++ -std=c++17 -O1 -Wall -Wextra -pthread tools/test_action_log_retention.cpp -o /tmp/test_action_log_retention
//   /tmp/test_action_log_retention

#include "../ai/playerbot/ActionLogRetention.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>
#include <utime.h>

using namespace ai::botdiag;
namespace fs = std::filesystem;

static int g_failed = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++g_failed; } } while (0)

namespace
{

struct TempDir
{
    fs::path path;
    explicit TempDir(char const* prefix)
    {
        std::string tmpl = "/tmp/" + std::string(prefix) + "-XXXXXX";
        std::vector<char> buf(tmpl.begin(), tmpl.end());
        buf.push_back('\0');
        char* made = ::mkdtemp(buf.data());
        if (!made)
        {
            std::perror("mkdtemp");
            std::exit(2);
        }
        path = made;
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void WriteOldLogFile(fs::path const& file, size_t bytes, time_t mtime)
{
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    std::string payload(bytes, 'x');
    out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    out.close();
    struct utimbuf tb{};
    tb.actime = mtime;
    tb.modtime = mtime;
    ::utime(file.c_str(), &tb);
}

// Threads in this process; Linux keeps one entry per thread under /proc/self.
size_t ThreadCount()
{
    std::error_code ec;
    size_t n = 0;
    for (fs::directory_iterator it("/proc/self/task", ec), end; !ec && it != end; it.increment(ec))
        ++n;
    return n;
}

}  // namespace

int main()
{
    time_t const now = std::time(nullptr);
    time_t const oldTime = now - 10 * 86400;

    // 1. Symlink at LogsDir/bots itself must be rejected; files in the target
    //    directory must never be touched even when their names match.
    {
        TempDir tmp("action-log-symdir");
        fs::path logsDir = tmp.path / "logs";
        fs::path victimDir = tmp.path / "victim";
        fs::create_directories(logsDir);
        fs::create_directories(victimDir);

        fs::path victimFile = victimDir / "Thrall_acc1_20261017-031500.log";
        WriteOldLogFile(victimFile, 4096, oldTime);

        fs::create_directory_symlink(victimDir, logsDir / "bots");

        ActionLogActiveRegistry registry;
        ActionLogSweepConfig cfg;
        cfg.configuredDir = (logsDir / "bots").string();
        cfg.maxAgeDays = 3;
        cfg.maxTotalMB = 1;
        cfg.nowSec = now;

        std::atomic<bool> cancel{false};
        ActionLogSweepResult res = SweepBotLogDir(cfg, registry, cancel);
        CHECK(!res.opened);
        CHECK(res.rejectedSymlink);
        CHECK(res.removed == 0);
        CHECK(fs::exists(victimFile));
    }

    // 2. Symlink entry inside a real bots directory must not be deleted or
    //    cause its target outside the folder to be deleted.
    {
        TempDir tmp("action-log-symentry");
        fs::path botsDir = tmp.path / "logs" / "bots";
        fs::path victimDir = tmp.path / "victim";
        fs::create_directories(botsDir);
        fs::create_directories(victimDir);

        fs::path targetFile = victimDir / "Target_acc2_20261017-031500.log";
        fs::path linkEntry = botsDir / "Link_acc2_20261017-031500.log";
        fs::path realOld = botsDir / "Real_acc2_20261017-031500.log";
        WriteOldLogFile(targetFile, 2048, oldTime);
        WriteOldLogFile(realOld, 2048, oldTime);
        fs::create_symlink(targetFile, linkEntry);

        ActionLogActiveRegistry registry;
        ActionLogSweepConfig cfg;
        cfg.configuredDir = botsDir.string();
        cfg.maxAgeDays = 3;
        cfg.maxTotalMB = 2048;
        cfg.nowSec = now;

        std::atomic<bool> cancel{false};
        ActionLogSweepResult res = SweepBotLogDir(cfg, registry, cancel);
        CHECK(res.opened);
        CHECK(res.removed == 1);
        CHECK(!fs::exists(realOld));
        CHECK(fs::exists(linkEntry));
        CHECK(fs::exists(targetFile));
    }

    // 3. Replacing LogsDir/bots with a symlink mid-sweep (after enumeration,
    //    before deletion) must not redirect unlinkat into the symlink target.
    {
        TempDir tmp("action-log-toctou");
        fs::path logsDir = tmp.path / "logs";
        fs::path botsDir = logsDir / "bots";
        fs::path movedBotsDir = logsDir / "bots_moved";
        fs::path victimDir = tmp.path / "victim";
        fs::create_directories(botsDir);
        fs::create_directories(victimDir);

        std::string const sameName = "Jaina_acc3_20261017-031500.log";
        fs::path realFile = botsDir / sameName;
        fs::path victimFile = victimDir / sameName;
        WriteOldLogFile(realFile, 2048, oldTime);
        WriteOldLogFile(victimFile, 2048, oldTime);

        ActionLogActiveRegistry registry;
        ActionLogSweepConfig cfg;
        cfg.configuredDir = botsDir.string();
        cfg.maxAgeDays = 3;
        cfg.maxTotalMB = 2048;
        cfg.nowSec = now;

        bool swapped = false;
        ActionLogSweepHooks hooks;
        hooks.beforeUnlink = [&](std::string const&) {
            if (swapped)
                return;
            swapped = true;
            fs::rename(botsDir, movedBotsDir);
            fs::create_directory_symlink(victimDir, botsDir);
        };

        std::atomic<bool> cancel{false};
        ActionLogSweepResult res = SweepBotLogDir(cfg, registry, cancel, &hooks);
        CHECK(swapped);
        CHECK(res.opened);
        CHECK(res.removed == 1);
        CHECK(!fs::exists(movedBotsDir / sameName));
        CHECK(fs::exists(victimFile));
    }

    // 4. Legacy fallback roots (when configuredDir is empty) must also reject
    //    a symlinked bots directory.
    {
        TempDir tmp("action-log-legacy");
        fs::path logsDir = tmp.path / "logs";
        fs::path victimDir = tmp.path / "victim";
        fs::create_directories(logsDir);
        fs::create_directories(victimDir);

        fs::path victimFile = victimDir / "Uther_acc4_20261017-031500.log";
        WriteOldLogFile(victimFile, 2048, oldTime);
        fs::create_directory_symlink(victimDir, logsDir / "bots");

        ActionLogActiveRegistry registry;
        ActionLogSweepConfig cfg;
        cfg.configuredDir = "";
        cfg.legacyCandidates = { (tmp.path / "missing" / "bots").string(), (logsDir / "bots").string() };
        cfg.maxAgeDays = 3;
        cfg.maxTotalMB = 1;
        cfg.nowSec = now;

        std::atomic<bool> cancel{false};
        ActionLogSweepResult res = SweepBotLogDir(cfg, registry, cancel);
        CHECK(!res.opened);
        CHECK(res.rejectedSymlink);
        CHECK(res.removed == 0);
        CHECK(fs::exists(victimFile));
    }

    // 5. Background worker runs off the caller thread, never blocks the caller,
    //    allows at most one sweep in flight, and shuts down cleanly.
    {
        ActionLogRetentionWorker worker;
        std::thread::id const callerId = std::this_thread::get_id();
        std::thread::id workerId;

        std::mutex m;
        std::condition_variable cv;
        bool entered = false;
        bool release = false;
        std::atomic<int> active{0};
        std::atomic<int> maxActive{0};
        std::atomic<int> runs{0};

        auto start = std::chrono::steady_clock::now();
        bool scheduled1 = worker.TrySchedule([&](std::atomic<bool> const&) {
            int cur = ++active;
            int prev = maxActive.load();
            while (cur > prev && !maxActive.compare_exchange_weak(prev, cur)) {}
            workerId = std::this_thread::get_id();
            {
                std::lock_guard<std::mutex> g(m);
                entered = true;
            }
            cv.notify_all();
            {
                std::unique_lock<std::mutex> g(m);
                cv.wait(g, [&]() { return release; });
            }
            ++runs;
            --active;
        });
        auto dispatchMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();

        CHECK(scheduled1);
        CHECK(dispatchMs < 50);

        {
            std::unique_lock<std::mutex> g(m);
            CHECK(cv.wait_for(g, std::chrono::seconds(2), [&]() { return entered; }));
        }

        CHECK(worker.IsInFlight());
        bool scheduledWhileBusy = worker.TrySchedule([&](std::atomic<bool> const&) {
            ++runs;
        });
        CHECK(!scheduledWhileBusy);

        {
            std::lock_guard<std::mutex> g(m);
            release = true;
        }
        cv.notify_all();
        CHECK(worker.WaitIdleForTests(std::chrono::seconds(2)));
        CHECK(!worker.IsInFlight());
        CHECK(runs.load() == 1);
        CHECK(maxActive.load() == 1);
        CHECK(workerId != callerId);

        // Once idle, a second sweep can be scheduled.
        bool scheduled2 = worker.TrySchedule([&](std::atomic<bool> const&) {
            ++runs;
        });
        CHECK(scheduled2);
        CHECK(worker.WaitIdleForTests(std::chrono::seconds(2)));
        CHECK(runs.load() == 2);

        CHECK(worker.Shutdown());
        CHECK(!worker.TrySchedule([&](std::atomic<bool> const&) { ++runs; }));
        CHECK(runs.load() == 2);
    }

    // 6. Coordination with log opens: a file that becomes active during the
    //    scan (after enumeration, before unlink) must NOT be unlinked.
    {
        TempDir tmp("action-log-open-coord");
        fs::path botsDir = tmp.path / "logs" / "bots";
        fs::create_directories(botsDir);

        fs::path becameActive = botsDir / "Arthas_acc5_20261017-031500.log";
        fs::path stayedDead = botsDir / "Kelthuzad_acc6_20261017-031500.log";
        WriteOldLogFile(becameActive, 2048, oldTime);
        WriteOldLogFile(stayedDead, 2048, oldTime);

        ActionLogActiveRegistry registry;
        ActionLogSweepConfig cfg;
        cfg.configuredDir = botsDir.string();
        cfg.maxAgeDays = 3;
        cfg.maxTotalMB = 2048;
        cfg.nowSec = now;

        bool acquiredMidSweep = false;
        ActionLogSweepHooks hooks;
        hooks.beforeUnlink = [&](std::string const& name) {
            if (!acquiredMidSweep && name == becameActive.filename().string())
            {
                acquiredMidSweep = true;
                CHECK(registry.TryAcquire(becameActive.string()));
            }
        };

        std::atomic<bool> cancel{false};
        ActionLogSweepResult res = SweepBotLogDir(cfg, registry, cancel, &hooks);
        CHECK(acquiredMidSweep);
        CHECK(res.opened);
        CHECK(res.removed == 1);
        CHECK(fs::exists(becameActive));
        CHECK(!fs::exists(stayedDead));

        // After the bot closes the file, the next sweep removes it.
        registry.Release(becameActive.string());
        ActionLogSweepResult res2 = SweepBotLogDir(cfg, registry, cancel);
        CHECK(res2.removed == 1);
        CHECK(!fs::exists(becameActive));
    }

    // 7. Concurrent open/close/sweep stress: an acquired file is never unlinked
    //    while held active, and TryAcquire skips files reserved for deletion.
    {
        TempDir tmp("action-log-race");
        fs::path botsDir = tmp.path / "logs" / "bots";
        fs::create_directories(botsDir);

        ActionLogActiveRegistry registry;
        std::atomic<bool> stop{false};
        std::atomic<int> disappearedWhileActive{0};

        std::thread opener([&]() {
            for (int i = 0; i < 60 && !stop.load(); ++i)
            {
                std::string fname = "Bot" + std::to_string(i % 8) + "_acc1_20261017-031500.log";
                fs::path p = botsDir / fname;
                if (!registry.TryAcquire(p.string()))
                    continue;
                WriteOldLogFile(p, 512, oldTime);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                if (!fs::exists(p))
                    ++disappearedWhileActive;
                registry.Release(p.string());
            }
        });

        std::thread sweeper([&]() {
            std::atomic<bool> cancel{false};
            for (int i = 0; i < 30 && !stop.load(); ++i)
            {
                ActionLogSweepConfig cfg;
                cfg.configuredDir = botsDir.string();
                cfg.maxAgeDays = 3;
                cfg.maxTotalMB = 2048;
                cfg.nowSec = now;
                SweepBotLogDir(cfg, registry, cancel);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });

        opener.join();
        stop.store(true);
        sweeper.join();
        CHECK(disappearedWhileActive.load() == 0);
    }

    // 8. A stalled deletion must not hold the active-log mutex: foreground
    //    operations on other filenames complete without waiting, and opens on
    //    the reserved filename skip without waiting.
    {
        ActionLogActiveRegistry registry;
        CHECK(registry.TryAcquire("fg_active.log"));

        std::mutex m;
        std::condition_variable cv;
        bool inDelete = false;
        bool releaseDelete = false;

        std::thread worker([&]() {
            CHECK(registry.RunIfInactive("stalled.log", [&]() {
                {
                    std::lock_guard<std::mutex> g(m);
                    inDelete = true;
                }
                cv.notify_all();
                std::unique_lock<std::mutex> g(m);
                cv.wait_for(g, std::chrono::seconds(2), [&]() { return releaseDelete; });
                return true;
            }));
        });

        {
            std::unique_lock<std::mutex> g(m);
            CHECK(cv.wait_for(g, std::chrono::seconds(2), [&]() { return inDelete; }));
        }

        std::atomic<bool> fgDone{false};
        std::atomic<bool> otherAcquired{false};
        std::atomic<bool> reservedSkipped{false};
        std::thread fg([&]() {
            otherAcquired.store(registry.TryAcquire("other.log"), std::memory_order_release);
            registry.Release("other.log");
            registry.Release("fg_active.log");
            (void)registry.Snapshot();
            reservedSkipped.store(!registry.TryAcquire("stalled.log"), std::memory_order_release);
            fgDone.store(true, std::memory_order_release);
        });

        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
        while (!fgDone.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));

        CHECK(fgDone.load(std::memory_order_acquire));
        CHECK(otherAcquired.load(std::memory_order_acquire));
        CHECK(reservedSkipped.load(std::memory_order_acquire));

        {
            std::lock_guard<std::mutex> g(m);
            releaseDelete = true;
        }
        cv.notify_all();
        fg.join();
        worker.join();

        CHECK(registry.TryAcquire("stalled.log"));
        registry.Release("stalled.log");
    }

    // 9. End-to-end SweepBotLogDir stalled mid-unlink via ActionLogRetentionWorker
    //    does not block foreground registry ops on other files and skips the
    //    file being unlinked without waiting.
    {
        TempDir tmp("action-log-stalled-sweep");
        fs::path botsDir = tmp.path / "logs" / "bots";
        fs::create_directories(botsDir);

        fs::path victim = botsDir / "Stall_acc7_20261017-031500.log";
        WriteOldLogFile(victim, 2048, oldTime);

        ActionLogActiveRegistry registry;
        ActionLogRetentionWorker worker;
        ActionLogSweepConfig cfg;
        cfg.configuredDir = botsDir.string();
        cfg.maxAgeDays = 3;
        cfg.maxTotalMB = 2048;
        cfg.nowSec = now;

        std::mutex m;
        std::condition_variable cv;
        bool enteredUnlink = false;
        bool allowUnlink = false;
        ActionLogSweepHooks hooks;
        hooks.duringUnlink = [&](std::string const&) {
            {
                std::lock_guard<std::mutex> g(m);
                enteredUnlink = true;
            }
            cv.notify_all();
            std::unique_lock<std::mutex> g(m);
            cv.wait_for(g, std::chrono::seconds(2), [&]() { return allowUnlink; });
        };

        ActionLogSweepResult res;
        CHECK(worker.TrySchedule([&](std::atomic<bool> const& cancel) {
            res = SweepBotLogDir(cfg, registry, cancel, &hooks);
        }));

        {
            std::unique_lock<std::mutex> g(m);
            CHECK(cv.wait_for(g, std::chrono::seconds(2), [&]() { return enteredUnlink; }));
        }

        auto start = std::chrono::steady_clock::now();
        CHECK(registry.TryAcquire("Other_acc8_20261017-031500.log"));
        registry.Release("Other_acc8_20261017-031500.log");
        CHECK(!registry.TryAcquire(victim.string()));
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        CHECK(elapsedMs < 50);

        {
            std::lock_guard<std::mutex> g(m);
            allowUnlink = true;
        }
        cv.notify_all();
        CHECK(worker.WaitIdleForTests(std::chrono::seconds(2)));
        CHECK(res.removed == 1);
        CHECK(!fs::exists(victim));
        worker.Shutdown();
    }

    // 10. Shutdown while a retention delete is stalled must return within its
    //     deadline without waiting for the stalled unlink, and the detached
    //     worker must finish cleanly even after worker and registry are gone.
    {
        TempDir tmp("action-log-shutdown-stall");
        fs::path botsDir = tmp.path / "logs" / "bots";
        fs::create_directories(botsDir);

        fs::path victim = botsDir / "Stuck_acc9_20261017-031500.log";
        WriteOldLogFile(victim, 2048, oldTime);

        struct SharedStall
        {
            std::mutex m;
            std::condition_variable cv;
            bool enteredUnlink = false;
            bool allowUnlink = false;
            bool taskExited = false;
            ActionLogSweepResult res;
        };
        auto stall = std::make_shared<SharedStall>();

        ActionLogSweepConfig cfg;
        cfg.configuredDir = botsDir.string();
        cfg.maxAgeDays = 3;
        cfg.maxTotalMB = 2048;
        cfg.nowSec = now;

        auto shutdownDone = std::make_shared<std::atomic<bool>>(false);
        auto shutdownJoined = std::make_shared<std::atomic<bool>>(true);
        std::thread shutdownThread;
        {
            ActionLogActiveRegistry registry;
            ActionLogRetentionWorker worker;
            auto hooks = std::make_shared<ActionLogSweepHooks>();
            hooks->duringUnlink = [stall](std::string const&) {
                {
                    std::lock_guard<std::mutex> g(stall->m);
                    stall->enteredUnlink = true;
                }
                stall->cv.notify_all();
                std::unique_lock<std::mutex> g(stall->m);
                stall->cv.wait_for(g, std::chrono::seconds(5), [&]() { return stall->allowUnlink; });
            };

            CHECK(worker.TrySchedule([cfg, &registry, stall, hooks](std::atomic<bool> const& cancel) {
                stall->res = SweepBotLogDir(cfg, registry, cancel, hooks.get());
                {
                    std::lock_guard<std::mutex> g(stall->m);
                    stall->taskExited = true;
                }
                stall->cv.notify_all();
            }));

            {
                std::unique_lock<std::mutex> g(stall->m);
                CHECK(stall->cv.wait_for(g, std::chrono::seconds(2), [&]() { return stall->enteredUnlink; }));
            }

            auto started = std::chrono::steady_clock::now();
            shutdownThread = std::thread([&worker, shutdownDone, shutdownJoined]() {
                shutdownJoined->store(worker.Shutdown(), std::memory_order_release);
                shutdownDone->store(true, std::memory_order_release);
            });

            auto deadline = started + std::chrono::milliseconds(2000);
            while (!shutdownDone->load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));

            CHECK(shutdownDone->load(std::memory_order_acquire));
            if (!shutdownDone->load(std::memory_order_acquire))
            {
                {
                    std::lock_guard<std::mutex> g(stall->m);
                    stall->allowUnlink = true;
                }
                stall->cv.notify_all();
                shutdownThread.join();
            }
            else
            {
                shutdownThread.join();
                CHECK(!shutdownJoined->load(std::memory_order_acquire));
            }
        }

        {
            std::lock_guard<std::mutex> g(stall->m);
            stall->allowUnlink = true;
        }
        stall->cv.notify_all();

        {
            std::unique_lock<std::mutex> g(stall->m);
            CHECK(stall->cv.wait_for(g, std::chrono::seconds(2), [&]() { return stall->taskExited; }));
        }
        CHECK(stall->res.removed == 1);
        CHECK(stall->res.cancelled);
    }

    // 11. At server shutdown the close path must not touch the file at all: no
    //     footer write, no flush, no close, no release back to retention, and
    //     no thread left behind. A full pipe with a non-blocking write end
    //     stands in for a stalled log volume, so any write attempt fails
    //     visibly instead of returning quietly.
    {
        int fds[2];
        CHECK(::pipe(fds) == 0);
        int const flags = ::fcntl(fds[1], F_GETFL, 0);
        CHECK(::fcntl(fds[1], F_SETFL, flags | O_NONBLOCK) == 0);

        std::string const filler(4096, 'x');
        while (::write(fds[1], filler.data(), filler.size()) > 0) {}

        std::FILE* stalled = ::fdopen(fds[1], "w");
        CHECK(stalled != nullptr);

        ActionLogActiveRegistry registry;
        std::string const name = "Thrall_acc1_20261017-031500.log";
        CHECK(registry.TryAcquire(name));

        size_t const threadsBefore = ThreadCount();
        auto const start = std::chrono::steady_clock::now();
        CloseBotActionLogFile(stalled, "# end-of-log\n", registry, name, /*shuttingDown=*/true);
        auto const elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();

        CHECK(elapsedMs < 50);
        CHECK(!std::ferror(stalled));
        CHECK(std::fflush(stalled) == 0);   // nothing sat in the stdio buffer
        CHECK(!std::ferror(stalled));
        CHECK(::fcntl(fds[1], F_GETFD) != -1);        // still open for the OS to reclaim
        CHECK(registry.Snapshot().count(name) == 1);  // name still held for retention
        // A worker this call started would still be alive; a thread left over
        // by an earlier section may finish meanwhile, so only growth fails.
        CHECK(ThreadCount() <= threadsBefore);

        std::fclose(stalled);
        ::close(fds[0]);
    }

    // 12. During normal operation the same path writes the footer, flushes,
    //     closes the file and hands its name back to retention.
    {
        TempDir tmp("action-log-normal-close");
        fs::path botFile = tmp.path / "Jaina_acc1_20261017-031500.log";
        std::FILE* f = std::fopen(botFile.string().c_str(), "w");
        CHECK(f != nullptr);
        if (f)
        {
            std::fputs("# body\n", f);

            ActionLogActiveRegistry registry;
            std::string const name = botFile.filename().string();
            CHECK(registry.TryAcquire(name));

            CloseBotActionLogFile(f, "# end-of-log\n", registry, name, /*shuttingDown=*/false);

            CHECK(registry.Snapshot().empty());
            std::ifstream in(botFile);
            std::string const content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            CHECK(content.find("# body") != std::string::npos);
            CHECK(content.find("# end-of-log") != std::string::npos);
        }
    }

    if (g_failed)
    {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("test_action_log_retention: all checks passed\n");
    return 0;
}
