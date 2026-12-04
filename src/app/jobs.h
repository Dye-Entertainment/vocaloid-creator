#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace myvoice
{
// Runs heavy audio work (processing, rendering, export) off the UI thread. A job is a function
// executed in the background that returns a completion callback, which Poll() runs on the UI
// thread so only the UI thread ever touches application state.
//
// The browser build has no threads (GitHub Pages cannot send the COOP/COEP headers that
// SharedArrayBuffer requires), so there jobs run one per frame inside Poll(); the UI shows the
// busy state for at least one frame before the work starts.
class JobQueue final
{
  public:
    using Completion = std::function<void()>;
    using Work = std::function<Completion()>;

    JobQueue();
    ~JobQueue();
    JobQueue(const JobQueue &) = delete;
    JobQueue &operator=(const JobQueue &) = delete;

    void Submit(const std::string &label, Work work);
    void Poll();
    [[nodiscard]] bool Busy() const;
    [[nodiscard]] std::string CurrentLabel() const;

  private:
    struct Job
    {
        std::string label;
        Work work;
    };
    mutable std::mutex mutex;
    std::deque<Job> pending;
    std::deque<Completion> completed;
    std::string running;
    bool stopping = false;
#ifndef __EMSCRIPTEN__
    std::condition_variable wake;
    std::thread worker;
    void WorkerLoop();
#else
    int framesWaited = 0;
#endif
};
} // namespace myvoice
