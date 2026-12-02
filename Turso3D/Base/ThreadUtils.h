// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>

#ifdef _MSC_VER
#include <intrin.h>
#endif

/// Return whether the calling thread is the thread that started the program.
bool IsMainThread();
/// Return number of logical CPU cores.
uint32_t CPUCount();
/// Yield the remainder of the calling thread's timeslice.
void YieldThread();
void SleepMSec(uint32_t mSec);

/// Atomic bitwise OR with relaxed memory ordering.
inline void AtomicOr(uint64_t* ptr, uint64_t value)
{
#ifdef _MSC_VER
    #ifdef _M_X64
        _InterlockedOr64((volatile int64_t*)ptr, (int64_t)value);
    #else
        int64_t oldVal;
        int64_t newVal;
        do {
            oldVal = *ptr;
            newVal = oldVal | value;
        } while (_InterlockedCompareExchange64((volatile int64_t*)ptr, newVal, oldVal) != oldVal);
    #endif
#else
    __atomic_fetch_or(ptr, value, __ATOMIC_RELAXED);
#endif
}

/// Atomic load with relaxed memory ordering.
inline uint64_t AtomicLoad(const uint64_t* ptr)
{
#ifdef _MSC_VER
    #ifdef _M_X64
        return *(const volatile uint64_t*)ptr;
    #else
        // A plain 64-bit read could tear on 32-bit x86
        return (uint64_t)_InterlockedCompareExchange64((volatile int64_t*)ptr, 0, 0);
    #endif
#else
    return __atomic_load_n(ptr, __ATOMIC_RELAXED);
#endif
}
inline void AtomicOr(uint32_t* ptr, uint32_t value)
{
#ifdef _MSC_VER
    _InterlockedOr((volatile long*)ptr, (long)value);
#else
    __atomic_fetch_or(ptr, value, __ATOMIC_RELAXED);
#endif
}

inline uint32_t AtomicLoad(const uint32_t* ptr)
{
#ifdef _MSC_VER
    return *(const volatile uint32_t*)ptr;
#else
    return __atomic_load_n(ptr, __ATOMIC_RELAXED);
#endif
}

