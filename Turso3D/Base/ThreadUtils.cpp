// For conditions of distribution and use, see copyright notice in License.txt

#include "ThreadUtils.h"
#include "../Math/Math.h"

#include <chrono>
#include <thread>

static std::thread::id mainThreadId = std::this_thread::get_id();

bool IsMainThread()
{
    return std::this_thread::get_id() == mainThreadId;
}

uint32_t CPUCount()
{
    // Return at least 1 if none reported
    return Max(1U, std::thread::hardware_concurrency());
}

void YieldThread()
{
    std::this_thread::yield();
}

void SleepMSec(uint32_t mSec)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(mSec));
}