// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <string>

/// Millisecond-resolution timer.
struct Timer
{
    Timer();

    /// Return elapsed milliseconds and optionally reset the timer.
    uint32_t ElapsedMSec(bool reset = false);
    void Reset();

    uint32_t startTime;
};

/// Microsecond-resolution timer for e.g. frame timing.
struct HiresTimer
{
    HiresTimer();

    /// Return elapsed microseconds and optionally reset the timer.
    int64_t ElapsedUSec(bool reset = false);
    void Reset();

    /// Return whether a high-resolution performance counter is available. If not, falls back to millisecond resolution.
    static bool IsSupported() { return supported; }
    /// Return performance counter ticks per second.
    static int64_t Frequency() { return frequency; }

    int64_t startTime;

    static bool supported;
    static int64_t frequency;
};

/// Return current local date and time as a human-readable string.
std::string TimeStamp();
/// Return current time as seconds since the Unix epoch.
uint32_t CurrentTimeSeconds();
