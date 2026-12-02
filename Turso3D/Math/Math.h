// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <cstdlib>
#include <cmath>

#ifdef _MSC_VER
#include <intrin.h>
#endif

#undef M_PI
static const float M_PI = 3.14159265358979323846264338327950288f;
static const float M_HALF_PI = M_PI * 0.5f;
static const int M_MIN_INT = -0x7fffffff - 1;
static const int M_MAX_INT = 0x7fffffff;
static const uint32_t M_MIN_UINT = 0x00000000;
static const uint32_t M_MAX_UINT = 0xffffffff;

static const float M_EPSILON = 0.000001f;
static const float M_MAX_FLOAT = 3.402823466e+38f;
static const float M_DEGTORAD = (float)M_PI / 180.0f;
static const float M_DEGTORAD_2 = (float)M_PI / 360.0f; // M_DEGTORAD / 2.f
static const float M_RADTODEG = 1.0f / M_DEGTORAD;

/// Result of a containment test, for example whether an object is inside a frustum.
enum Intersection
{
    OUTSIDE = 0,
    INTERSECTS,
    INSIDE
};

/// Return whether two floats are equal within an epsilon.
inline bool Equals(float lhs, float rhs, float epsilon = M_EPSILON) { return lhs + epsilon >= rhs && lhs - epsilon <= rhs; }
inline bool IsNaN(float value) { return value != value; }
inline float Lerp(float lhs, float rhs, float t) { return lhs * (1.0f - t) + rhs * t; }
inline float Abs(float value) { return value >= 0.0f ? value : -value; }
inline float Sign(float value) { return value > 0.0f ? 1.0f : (value < 0.0f ? -1.0f : 0.0f); }

inline float Clamp(float value, float min, float max)
{
    if (value < min)
        return min;
    else if (value > max)
        return max;
    else
        return value;
}

// Trigonometric functions operate in degrees.
inline float Sin(float angle) { return sinf(angle * M_DEGTORAD); }
inline float Cos(float angle) { return cosf(angle * M_DEGTORAD); }
inline float Tan(float angle) { return tanf(angle * M_DEGTORAD); }
inline float Asin(float x) { return M_RADTODEG * asinf(Clamp(x, -1.0f, 1.0f)); }
inline float Acos(float x) { return M_RADTODEG * acosf(Clamp(x, -1.0f, 1.0f)); }
inline float Atan(float x) { return M_RADTODEG * atanf(x); }
inline float Atan2(float y, float x) { return M_RADTODEG * atan2f(y, x); }

template <class T> T Min(T lhs, T rhs) { return lhs < rhs ? lhs : rhs; }
template <class T> T Max(T lhs, T rhs) { return lhs > rhs ? lhs : rhs; }

template <class T> T Clamp(T value, T min, T max)
{
    if (value < min)
        return min;
    else if (value > max)
        return max;
    else
        return value;
}

inline int Abs(int value) { return value >= 0 ? value : -value; }

/// Return whether value is a power of two. Zero is considered a power of two.
inline bool IsPowerOfTwo(uint32_t value)
{
    if (!value)
        return true;
    while (!(value & 1))
        value >>= 1;
    return value == 1;
}

/// Return the smallest power of two that is greater or equal to value.
inline uint32_t NextPowerOfTwo(uint32_t value)
{
    uint32_t ret = 1;
    while (ret < value && ret < 0x80000000)
        ret <<= 1;
    return ret;
}

/// Return index of the lowest set bit. Result is undefined for zero.
inline uint32_t CountTrailingZeroes(uint64_t value)
{
#ifdef _MSC_VER
    unsigned long idx;
#ifdef _M_X64
    _BitScanForward64(&idx, value);
    return idx;
#else
    unsigned long low = (unsigned long)(value & 0xFFFFFFFF);
    if (low != 0)
    {
        _BitScanForward(&idx, low);
        return idx;
    }
    unsigned long high = (unsigned long)(value >> 32);
    if (high != 0)
    {
        _BitScanForward(&idx, high);
        return idx + 32;
    }
    return 0;
#endif
#else
    return __builtin_ctzll(value);
#endif
}