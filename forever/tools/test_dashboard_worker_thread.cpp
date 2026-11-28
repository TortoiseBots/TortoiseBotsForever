// Standalone test of the dashboard start worker's lifetime (forever/src/host/TbDashboardWorkerThread.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_dashboard_worker_thread.cpp -o /tmp/test_dashboard_worker_thread && /tmp/test_dashboard_worker_thread
//
// The launcher's worker is a namespace-scope thread. A worldserver that returns before OnShutdown never calls Stop(),
// so the thread must be joined when its guard goes away; a joinable std::thread destructor calls std::terminate.

#include "../src/host/TbDashboardWorkerThread.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <utility>

namespace {

int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); std::exit(1); } \
} while (0)

using TortoiseBots::dashboard_launch::WorkerThread;

struct Config
{
    int port = 0;
};

std::atomic<int> g_ran{0};

// Holds until the test opens the gate, so a finished thread is never mistaken for a running one.
void Runs(Config cfg, std::shared_future<void> go)
{
    go.wait();
    g_ran.store(cfg.port);
}

} // namespace

int main()
{
    {
        // Leaving the scope without Join() must not terminate, and the work must have finished afterwards.
        std::promise<void> gate;
        std::shared_future<void> go = gate.get_future().share();
        WorkerThread worker;
        worker.Start(&Runs, Config{8095}, go);
        CHECK(g_ran.load() == 0);
        gate.set_value();
    }
    CHECK(g_ran.load() == 8095);

    {
        // Join is explicit and safe to repeat.
        std::promise<void> gate;
        std::shared_future<void> go = gate.get_future().share();
        WorkerThread worker;
        worker.Start(&Runs, Config{8097}, go);
        gate.set_value();
        worker.Join();
        CHECK(g_ran.load() == 8097);
        worker.Join();
        CHECK(g_ran.load() == 8097);
    }

    {
        // A second Start joins the old thread first; assigning over a joinable std::thread would terminate.
        std::promise<void> gate;
        std::shared_future<void> go = gate.get_future().share();
        gate.set_value();
        WorkerThread worker;
        worker.Start(&Runs, Config{8098}, go);
        worker.Start(&Runs, Config{8099}, go);
        worker.Join();
        CHECK(g_ran.load() == 8099);
    }

    {
        // A guard that never started a thread is harmless.
        WorkerThread worker;
        worker.Join();
    }

    std::printf("test_dashboard_worker_thread: %d checks passed\n", checks);
    return 0;
}
