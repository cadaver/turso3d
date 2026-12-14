// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "AutoPtr.h"

#include <atomic>
#include <cstdint>
#include <vector>

/// Base class for tasks executed in the worker thread subsystem.
struct Task
{
    Task() :
        numDependencies(0)
    {
    }

    virtual ~Task() {}

    /// Execute the task. Thread index is 0 for the main thread and 1 onward for the worker threads.
    virtual void Run(uint32_t threadIndex) = 0;

    /// Tasks that depend on this task and will be queued when their dependency count reaches zero.
    std::vector<Task*> dependentTasks;
    /// Number of unfinished tasks this task depends on.
    std::atomic<size_t> numDependencies;
};

/// Return task at index from a reusable task vector, allocating new tasks as necessary.
template <class T> T* GetFreeTask(std::vector<AutoPtr<T> >& tasks, size_t taskIdx)
{
    while (tasks.size() <= taskIdx)
        tasks.push_back(new T());

    return tasks[taskIdx].Get();
}

/// Worker thread subsystem.
namespace Tasks
{

/// Initialize worker threads. Will be capped to max. hardware concurrency.
void Init(uint32_t numThreads);
/// Stop worker threads.
void Uninit();

/// Queue a task for execution. Should not be called for tasks that have unfinished dependencies. Without worker threads, executes immediately.
void Queue(Task* task);
/// Queue several tasks for execution with one lock of the queue.
void Queue(size_t count, Task** tasks);
/// Add a dependency to a task. Always add dependency tasks before queuing them, and don't queue the dependent task, it will be auto-queued.
void AddDependency(Task* task, Task* dependency);
/// Complete all current remaining work. Will block endlessly if task dependencies can not be satisfied. Should only be called on the main thread.
void Complete();
/// Take one task from the queue and execute it in the calling thread. Return false if the queue was empty or there are no worker threads.
bool CompleteOne();

/// Return thread count including the main thread.
uint32_t NumThreads();
/// Return current thread's index w.r.t the worker thread subsystem. 0 = main thread, 1 -> workers.
uint32_t ThreadIndex();

};


