// For conditions of distribution and use, see copyright notice in License.txt

#include "Timer.h"
#include "../IO/StringUtils.h"

#include <ctime>

#ifdef _WIN32
#include <Windows.h>
#include <MMSystem.h>
#elif __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#else
#include <sys/time.h>
#include <unistd.h>
#endif

/// Static timer initialization on startup, including the performance counter frequency.
struct TimerInitializer
{
    TimerInitializer()
    {
#ifdef _WIN32
        LARGE_INTEGER frequency_;
        if (QueryPerformanceFrequency(&frequency_))
        {
            HiresTimer::frequency = frequency_.QuadPart;
            HiresTimer::supported = true;
        }
        timeBeginPeriod(1);
#else
        HiresTimer::frequency = 1000000;
        HiresTimer::supported = true;
#endif
    }

    ~TimerInitializer()
    {
#ifdef _WIN32
        timeEndPeriod(1);
#endif
    }
};

static TimerInitializer initializer;

bool HiresTimer::supported = false;
int64_t HiresTimer::frequency = 1000;

Timer::Timer()
{
    Reset();
}

uint32_t Timer::ElapsedMSec(bool reset)
{
#ifdef _WIN32
    uint32_t currentTime = (uint32_t)timeGetTime();
#elif __EMSCRIPTEN__
    uint32_t currentTime = (uint32_t)emscripten_get_now();
#else
    struct timeval time {};
    gettimeofday(&time, nullptr);
    uint32_t currentTime = (uint32_t)(time.tv_sec * 1000 + time.tv_usec / 1000);
#endif
    
    uint32_t elapsedTime = currentTime - startTime;

    if (reset)
        startTime = currentTime;

    return elapsedTime;
}

void Timer::Reset()
{
#ifdef _WIN32
    startTime = (uint32_t)timeGetTime();
#elif __EMSCRIPTEN__
    startTime = (uint32_t)emscripten_get_now();
#else
    struct timeval time;
    gettimeofday(&time, 0);
    startTime = (uint32_t)(time.tv_sec * 1000 + time.tv_usec / 1000);
#endif
}

HiresTimer::HiresTimer()
{
    Reset();
}

int64_t HiresTimer::ElapsedUSec(bool reset)
{
    int64_t currentTime;
    
#ifdef _WIN32
    if (supported)
    {
        LARGE_INTEGER counter;
        QueryPerformanceCounter(&counter);
        currentTime = counter.QuadPart;
    }
    else
        currentTime = timeGetTime();
#elif __EMSCRIPTEN__
    currentTime = (int64_t)(emscripten_get_now() * 1000.0);
#else
    struct timeval time;
    gettimeofday(&time, 0);
    currentTime = time.tv_sec * 1000000LL + time.tv_usec;
#endif
    
    int64_t elapsedTime = currentTime - startTime;
    
    // Correct for possible weirdness with changing internal frequency
    if (elapsedTime < 0)
        elapsedTime = 0;
    
    if (reset)
        startTime = currentTime;

    return (elapsedTime * 1000000LL) / frequency;
}

void HiresTimer::Reset()
{
#ifdef _WIN32
    if (supported)
    {
        LARGE_INTEGER counter;
        QueryPerformanceCounter(&counter);
        startTime = counter.QuadPart;
    }
    else
        startTime = timeGetTime();
#elif __EMSCRIPTEN__
    startTime = (int64_t)(emscripten_get_now() * 1000.0);
#else
    struct timeval time;
    gettimeofday(&time, 0);
    startTime = time.tv_sec * 1000000LL + time.tv_usec;
#endif
}

std::string TimeStamp()
{
    time_t sysTime;
    time(&sysTime);

    std::string ret(ctime(&sysTime));
    return Replace(ret, "\n", "");
}

uint32_t CurrentTimeSeconds()
{
    return (uint32_t)time(NULL);
}
