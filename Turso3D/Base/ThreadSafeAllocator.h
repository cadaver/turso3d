// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Allocator.h"

#include <mutex>

/// Threadsafe version of allocator, where allocations and frees are protected by mutex.
template <class T> class ThreadSafeAllocator : public AllocatorBase
{
public:
    ThreadSafeAllocator(size_t capacity = DEFAULT_ALLOCATOR_INITIAL_CAPACITY) :
        AllocatorBase()
    {
        if (capacity)
            Reserve(capacity);
    }

    void Reserve(size_t capacity) override
    {
        std::lock_guard<std::mutex> lock(allocatorMutex);
        if (!allocator)
            allocator = AllocatorInitialize(sizeof(T), capacity);
    }

    void* AllocateUntyped() override
    {
        T* newObject;

        {
            std::lock_guard<std::mutex> lock(allocatorMutex);
            if (!allocator)
                allocator = AllocatorInitialize(sizeof(T));

            newObject = static_cast<T*>(AllocatorGet(allocator));
        }

        new(newObject) T();
        return newObject;
    }

    void FreeUntyped(void* object) override
    {
        static_cast<T*>(object)->~T();

        {
            std::lock_guard<std::mutex> lock(allocatorMutex);
            AllocatorFree(allocator, object);
        }
    }

    T* Allocate() { return static_cast<T*>(AllocateUntyped()); }
    void Free(T* object) { return FreeUntyped(object); }

private:
    std::mutex allocatorMutex;
};
