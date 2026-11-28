#pragma once

#include <thread>
#include <utility>

// The launcher's one start worker. It is a namespace-scope object, so its thread must never be left joinable: the
// destructor of a joinable std::thread calls std::terminate, and a worldserver that returns before OnShutdown (a
// failed SOAP or socket start, for example) never reaches Stop(). The worker returns as soon as the program is
// spawned, so joining here is cheap.
namespace TortoiseBots::dashboard_launch
{
class WorkerThread
{
public:
    WorkerThread() = default;
    WorkerThread(WorkerThread const&) = delete;
    WorkerThread& operator=(WorkerThread const&) = delete;

    template <typename Function, typename... Args>
    void Start(Function&& function, Args&&... args)
    {
        Join();
        _thread = std::thread(std::forward<Function>(function), std::forward<Args>(args)...);
    }

    void Join()
    {
        if (_thread.joinable())
            _thread.join();
    }

    ~WorkerThread() { Join(); }

private:
    std::thread _thread;
};
} // namespace TortoiseBots::dashboard_launch
