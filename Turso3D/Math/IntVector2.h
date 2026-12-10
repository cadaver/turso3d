// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Math.h"

#include <string>

/// Two-dimensional integer vector.
struct IntVector2
{
    int x;
    int y;

    /// Construct intentionally undefined for performance.
    IntVector2()
    {
    }

    IntVector2(int x_, int y_) :
        x(x_),
        y(y_)
    {
    }
    
    IntVector2(const int* data) :
        x(data[0]),
        y(data[1])
    {
    }
    
    IntVector2(const std::string& str)
    {
        FromString(str.c_str());
    }
    
    IntVector2(const char* str)
    {
        FromString(str);
    }
    
    IntVector2& operator += (const IntVector2& rhs)
    {
        x += rhs.x;
        y += rhs.y;
        return *this;
    }
    
    IntVector2& operator -= (const IntVector2& rhs)
    {
        x -= rhs.x;
        y -= rhs.y;
        return *this;
    }
    
    IntVector2& operator *= (int rhs)
    {
        x *= rhs;
        y *= rhs;
        return *this;
    }
    
    IntVector2& operator /= (int rhs)
    {
        x /= rhs;
        y /= rhs;
        return *this;
    }
    
    bool operator == (const IntVector2& rhs) const { return x == rhs.x && y == rhs.y; }
    bool operator != (const IntVector2& rhs) const { return !(*this == rhs); }
    IntVector2 operator + (const IntVector2& rhs) const { return IntVector2(x + rhs.x, y + rhs.y); }
    IntVector2 operator - () const { return IntVector2(-x, -y); }
    IntVector2 operator - (const IntVector2& rhs) const { return IntVector2(x - rhs.x, y - rhs.y); }
    IntVector2 operator * (int rhs) const { return IntVector2(x * rhs, y * rhs); }
    IntVector2 operator / (int rhs) const { return IntVector2(x / rhs, y / rhs); }

    bool FromString(const std::string& str) { return FromString(str.c_str()); }
    bool FromString(const char* string);
    
    const int* Data() const { return &x; }
    std::string ToString() const;

    static const IntVector2 ZERO;
};

inline IntVector2 operator * (int lhs, const IntVector2& rhs) { return rhs * lhs; }
