// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Math.h"

#include <string>

/// Three-dimensional integer vector.
class IntVector3
{
public:
    int x;
    int y;
    int z;

    /// Construct intentionally undefined for performance.
    IntVector3()
    {
    }
    
    IntVector3(int x_, int y_, int z_) :
        x(x_),
        y(y_),
        z(z_)
    {
    }
    
    IntVector3(const int* data) :
        x(data[0]),
        y(data[1]),
        z(data[2])
    {
    }
    
    IntVector3(const std::string& str)
    {
        FromString(str);
    }
    
    IntVector3(const char* str)
    {
        FromString(str);
    }
    
    IntVector3& operator += (const IntVector3& rhs)
    {
        x += rhs.x;
        y += rhs.y;
        z += rhs.z;
        return *this;
    }
    
    IntVector3& operator -= (const IntVector3& rhs)
    {
        x -= rhs.x;
        y -= rhs.y;
        z -= rhs.z;
        return *this;
    }
    
    IntVector3& operator *= (int rhs)
    {
        x *= rhs;
        y *= rhs;
        z *= rhs;
        return *this;
    }
    
    IntVector3& operator /= (int rhs)
    {
        x /= rhs;
        y /= rhs;
        z /= rhs;
        return *this;
    }
    
    bool operator == (const IntVector3& rhs) const { return x == rhs.x && y == rhs.y && z == rhs.z; }
    bool operator != (const IntVector3& rhs) const { return !(*this == rhs); }
    IntVector3 operator + (const IntVector3& rhs) const { return IntVector3(x + rhs.x, y + rhs.y, z + rhs.z); }
    IntVector3 operator - () const { return IntVector3(-x, -y, -z); }
    IntVector3 operator - (const IntVector3& rhs) const { return IntVector3(x - rhs.x, y - rhs.y, z - rhs.z); }
    IntVector3 operator * (int rhs) const { return IntVector3(x * rhs, y * rhs, z * rhs); }
    IntVector3 operator / (int rhs) const { return IntVector3(x / rhs, y / rhs, z / rhs); }

    bool FromString(const std::string& string);
    bool FromString(const char* str);
    
    const int* Data() const { return &x; }
    std::string ToString() const;
    
    static const IntVector3 ZERO;
};

inline IntVector3 operator * (int lhs, const IntVector3& rhs) { return rhs * lhs; }
