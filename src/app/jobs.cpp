#include "app/jobs.h"

namespace myvoice
{
JobQueue::JobQueue()
{
#ifndef __EMSCRIPTEN__
    worker = std::thread([this] { WorkerLoop(); });
#endif
}

JobQueue::~JobQueue()
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
        pending.clear();
    }
#ifndef __EMSCRIPTEN__
    wake.notify_all();
    if (worker.joinable())
    {
        worker.join();
    }
#endif
}

void JobQueue::Submit(const std::string &label, Work work)
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        pending.push_back({label, std::move(work)});
    }
#ifndef __EMSCRIPTEN__
    wake.notify_one();
#endif
}

#ifndef __EMSCRIPTEN__
void JobQueue::WorkerLoop()
{
    while (true)
    {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex);
            wake.wait(lock, [this] { return stopping || !pending.empty(); });
            if (stopping)
            {
                return;
            }
            job = std::move(pending.front());
            pending.pop_front();
            running = job.label;
        }
        Completion completion = job.work();
        std::lock_guard<std::mutex> lock(mutex);
        running.clear();
        if (completion)
        {
            completed.push_back(std::move(completion));
        }
    }
}
#endif

void JobQueue::Poll()
{
#ifdef __EMSCRIPTEN__
    Job job;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!pending.empty())
        {
            if (framesWaited < 1)
            {
                running = pending.front().label;
                ++framesWaited;
                return;
            }
            framesWaited = 0;
            job = std::move(pending.front());
            pending.pop_front();
        }
    }
    if (job.work)
    {
        Completion completion = job.work();
        running.clear();
        if (completion)
        {
            completion();
        }
    }
#else
    std::deque<Completion> ready;
    {
        std::lock_guard<std::mutex> lock(mutex);
        ready.swap(completed);
    }
    for (auto &completion : ready)
    {
        completion();
    }
#endif
}

bool JobQueue::Busy() const
{
    std::lock_guard<std::mutex> lock(mutex);
    return !pending.empty() || !running.empty() || !completed.empty();
}

std::string JobQueue::CurrentLabel() const
{
    std::lock_guard<std::mutex> lock(mutex);
    if (!running.empty())
    {
        return running;
    }
    return pending.empty() ? std::string() : pending.front().label;
}
} // namespace myvoice
