// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Math.h"

#include <string>

/// Two-dimensional vector.
struct Vector2
{
    float x;
    float y;

    /// Construct intentionally undefined for performance.
    Vector2()
    {
    }
    
    Vector2(float x_, float y_) :
        x(x_),
        y(y_)
    {
    }
    
    Vector2(const float* data) :
        x(data[0]),
        y(data[1])
    {
    }
    
    Vector2(const std::string& str)
    {
        FromString(str.c_str());
    }
    
    Vector2(const char* str)
    {
        FromString(str);
    }

    Vector2& operator += (const Vector2& rhs)
    {
        x += rhs.x;
        y += rhs.y;
        return *this;
    }
    
    Vector2& operator -= (const Vector2& rhs)
    {
        x -= rhs.x;
        y -= rhs.y;
        return *this;
    }
    
    Vector2& operator *= (float rhs)
    {
        x *= rhs;
        y *= rhs;
        return *this;
    }
    
    Vector2& operator *= (const Vector2& rhs)
    {
        x *= rhs.x;
        y *= rhs.y;
        return *this;
    }
    
    Vector2& operator /= (float rhs)
    {
        float invRhs = 1.0f / rhs;
        x *= invRhs;
        y *= invRhs;
        return *this;
    }
    
    Vector2& operator /= (const Vector2& rhs)
    {
        x /= rhs.x;
        y /= rhs.y;
        return *this;
    }
    
    void Normalize()
    {
        float lenSquared = LengthSquared();
        if (!::Equals(lenSquared, 1.0f) && lenSquared > 0.0f)
        {
            float invLen = 1.0f / sqrtf(lenSquared);
            x *= invLen;
            y *= invLen;
        }
    }
    
    bool FromString(const std::string& str) { return FromString(str.c_str()); }
    bool FromString(const char* string);

    bool operator == (const Vector2& rhs) const { return x == rhs.x && y == rhs.y; }
    bool operator != (const Vector2& rhs) const { return !(*this == rhs); }
    Vector2 operator + (const Vector2& rhs) const { return Vector2(x + rhs.x, y + rhs.y); }
    Vector2 operator - () const { return Vector2(-x, -y); }
    Vector2 operator - (const Vector2& rhs) const { return Vector2(x - rhs.x, y - rhs.y); }
    Vector2 operator * (float rhs) const { return Vector2(x * rhs, y * rhs); }
    Vector2 operator * (const Vector2& rhs) const { return Vector2(x * rhs.x, y * rhs.y); }
    Vector2 operator / (float rhs) const { return Vector2(x / rhs, y / rhs); }
    Vector2 operator / (const Vector2& rhs) const { return Vector2(x / rhs.x, y / rhs.y); }

    float Length() const { return sqrtf(x * x + y * y); }
    float LengthSquared() const { return x * x + y * y; }
    float DotProduct(const Vector2& rhs) const { return x * rhs.x + y * rhs.y; }
    float AbsDotProduct(const Vector2& rhs) const { return ::Abs(x * rhs.x) + ::Abs(y * rhs.y); }
    Vector2 Abs() const { return Vector2(::Abs(x), ::Abs(y)); }
    Vector2 Lerp(const Vector2& rhs, float t) const { return *this * (1.0f - t) + rhs * t; }
    bool Equals(const Vector2& rhs, float epsilon = M_EPSILON) const { return ::Equals(x, rhs.x, epsilon) && ::Equals(y, rhs.y, epsilon); }
    bool IsNaN() const { return ::IsNaN(x) || ::IsNaN(y); }

    Vector2 Normalized() const
    {
        float lenSquared = LengthSquared();
        if (!::Equals(lenSquared, 1.0f) && lenSquared > 0.0f)
        {
            float invLen = 1.0f / sqrtf(lenSquared);
            return *this * invLen;
        }
        else
            return *this;
    }
    
    const float* Data() const { return &x; }
    std::string ToString() const;

    static const Vector2 ZERO;
    static const Vector2 LEFT;
    static const Vector2 RIGHT;
    static const Vector2 UP;
    static const Vector2 DOWN;
    static const Vector2 ONE;
};

inline Vector2 operator * (float lhs, const Vector2& rhs) { return rhs * lhs; }
