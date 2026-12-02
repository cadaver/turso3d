// For conditions of distribution and use, see copyright notice in License.txt

#include "Tasks.h"
#include "ThreadUtils.h"
#include "../IO/Log.h"
#include "../Math/Math.h"

#include <cassert>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

/// Static uninitializer for the worker thread subsystem to ensure threads are stopped at application exit.
struct TasksUninitializer
{
    ~TasksUninitializer()
    {
        // Make sure worker threads are shut down at application exit
        Tasks::Uninit();
    }
};

static thread_local uint32_t threadIndex = 0;
static std::deque<Task*> tasks;
static std::vector<std::thread> threads;
static std::atomic<uint32_t> numPendingTasks;
static std::atomic<bool> shouldExit;
static std::mutex queueMutex;
static std::condition_variable queueSignal;
static TasksUninitializer uninitializer;

namespace Tasks
{

static void RunTask(Task* task, uint32_t threadIndex_);
static void WorkerLoop(uint32_t threadIndex_);

void Init(uint32_t numThreads)
{
    if (threads.size())
        Uninit();

    numPendingTasks.store(0);
    shouldExit.store(false);

    // Leave at least 1 core free for the graphics driver
    uint32_t maxThreads = Max(CPUCount() - 1, 1U);
    numThreads = Clamp(numThreads, 1U, maxThreads);

    for (uint32_t i = 0; i < numThreads - 1; ++i)
        threads.push_back(std::thread(&WorkerLoop, i + 1));
}

void Queue(Task* task)
{
    assert(task);
    assert(task->numDependencies.load() == 0);

    if (threads.size())
    {
        numPendingTasks.fetch_add(1);

        {
            std::lock_guard<std::mutex> lock(queueMutex);
            tasks.push_back(task);
        }

        queueSignal.notify_one();
    }
    else
    {
        // If no threads, execute directly
        RunTask(task, 0);
    }
}

void Queue(size_t count, Task** tasks_)
{
    if (threads.size())
    {
        numPendingTasks.fetch_add((uint32_t)count);

        {
            std::lock_guard<std::mutex> lock(queueMutex);
            for (size_t i = 0; i < count; ++i)
            {
                assert(tasks_[i]);
                assert(tasks_[i]->numDependencies.load() == 0);
                tasks.push_back(tasks_[i]);
            }
        }

        if (count >= threads.size())
            queueSignal.notify_all();
        else
        {
            for (size_t i = 0; i < count; ++i)
                queueSignal.notify_one();
        }
    }
    else
    {
        // If no threads, execute directly
        for (size_t i = 0; i < count; ++i)
        {
            assert(tasks_[i]);
            assert(tasks_[i]->numDependencies.load() == 0);
            RunTask(tasks_[i], 0);
        }
    }
}

void AddDependency(Task* task, Task* dependency)
{
    assert(task);
    assert(dependency);

    // If this is the first dependency added, increment the global pending task counter so we know to wait for the dependent task in Complete().
    if (task->numDependencies.fetch_add(1) == 0)
        numPendingTasks.fetch_add(1);

    dependency->dependentTasks.push_back(task);
}

void Complete()
{
    if (!threads.size())
        return;

    if (!IsMainThread())
    {
        LOGERROR("Tasks::Complete() should only be called from the main thread");
        return;
    }

    // Execute queued tasks to speed up
    while (CompleteOne())
    {
    }

    // Finally wait for all work to finish
    while (numPendingTasks.load())
        YieldThread();
}

bool CompleteOne()
{
    if (!threads.size())
        return false;

    Task* task;

    {
        std::lock_guard<std::mutex> lock(queueMutex);
        if (!tasks.size())
            return false;

        task = tasks.front();
        tasks.pop_front();
    }

    RunTask(task, threadIndex);

    return true;
}

void Uninit()
{
    {
        std::lock_guard<std::mutex> lock(queueMutex);
        shouldExit.store(true);
    }

    // Signal exit and wait for threads to finish
    queueSignal.notify_all();
    for (auto it = threads.begin(); it != threads.end(); ++it)
        it->join();

    threads.clear();
}

uint32_t NumThreads()
{
    return (uint32_t)threads.size() + 1;
}

uint32_t ThreadIndex()
{
    return threadIndex;
}

void WorkerLoop(uint32_t threadIndex_)
{
    threadIndex = threadIndex_;

    for (;;)
    {
        Task* task;

        {
            std::unique_lock<std::mutex> lock(queueMutex);
            queueSignal.wait(lock, [] { return !tasks.empty() || shouldExit.load(); });

            if (shouldExit.load())
                break;

            task = tasks.front();
            tasks.pop_front();
        }

        RunTask(task, threadIndex_);
    }
}

void RunTask(Task* task, uint32_t threadIndex_)
{
    task->Run(threadIndex_);

    if (task->dependentTasks.size())
    {
        // Queue dependent tasks now if no more dependencies left
        for (auto it = task->dependentTasks.begin(); it != task->dependentTasks.end(); ++it)
        {
            Task* dependentTask = *it;

            if (dependentTask->numDependencies.fetch_sub(1) == 1)
            {
                if (threads.size())
                {
                    {
                        std::lock_guard<std::mutex> lock(queueMutex);
                        tasks.push_back(dependentTask);
                    }

                    queueSignal.notify_one();
                }
                else
                {
                    // If no threads, execute directly
                    RunTask(dependentTask, 0);
                }
            }
        }

        task->dependentTasks.clear();
    }

    // Decrement pending task counter last, so that WorkQueue::Complete() will also wait for the potentially added dependent tasks
    numPendingTasks.fetch_sub(1);
}

}
