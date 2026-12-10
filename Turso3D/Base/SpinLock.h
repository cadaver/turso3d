// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <atomic>

/// Lightweight lock for protecting very short critical sections, to avoid the compile time cost of including <mutex> in headers.
class SpinLock
{
public:
    void Lock()
    {
        while (locked.exchange(true, std::memory_order_acquire))
        {
            while (locked.load(std::memory_order_relaxed))
                ;
        }
    }

    void Unlock()
    {
        locked.store(false, std::memory_order_release);
    }

private:
    std::atomic<bool> locked{false};
};

/// Scoped lock guard for SpinLock.
class SpinLockGuard
{
public:
    explicit SpinLockGuard(SpinLock& lock_) :
        lock(lock_)
    {
        lock.Lock();
    }

    ~SpinLockGuard()
    {
        lock.Unlock();
    }

    SpinLockGuard(const SpinLockGuard&) = delete;
    SpinLockGuard& operator = (const SpinLockGuard&) = delete;

private:
    SpinLock& lock;
};
