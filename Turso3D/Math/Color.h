// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Vector4.h"

#undef TRANSPARENT

/// RGBA color.
struct Color
{
public:
    float r;
    float g;
    float b;
    float a;

    /// Construct intentionally undefined for performance.
    Color()
    {
    }

    Color(const Color& color, float a_) :
        r(color.r),
        g(color.g),
        b(color.b),
        a(a_)
    {
    }
    
    Color(float r_, float g_, float b_) :
        r(r_),
        g(g_),
        b(b_),
        a(1.0f)
    {
    }
    
    Color(float r_, float g_, float b_, float a_) :
        r(r_),
        g(g_),
        b(b_),
        a(a_)
    {
    }

    Color(const float* data) :
        r(data[0]),
        g(data[1]),
        b(data[2]),
        a(data[3])
    {
    }
    
    Color(const std::string& str)
    {
        FromString(str.c_str());
    }
    
    Color(const char* str)
    {
        FromString(str);
    }
    
    Color& operator += (const Color& rhs)
    {
        r += rhs.r;
        g += rhs.g;
        b += rhs.b;
        a += rhs.a;
        return *this;
    }
    
    bool operator == (const Color& rhs) const { return r == rhs.r && g == rhs.g && b == rhs.b && a == rhs.a; }
    bool operator != (const Color& rhs) const { return !(*this == rhs); }
    Color operator * (float rhs) const { return Color(r * rhs, g * rhs, b * rhs, a * rhs); }
    Color operator + (const Color& rhs) const { return Color(r + rhs.r, g + rhs.g, b + rhs.b, a + rhs.a); }
    Color operator - (const Color& rhs) const { return Color(r - rhs.r, g - rhs.g, b - rhs.b, a - rhs.a); }

    const float* Data() const { return &r; }

    /// Return as 8-bit per channel packed RGBA, with red in the lowest byte.
    uint32_t ToUInt() const;
    /// Parse from 3 or 4 space-separated values. Return true on success.
    bool FromString(const std::string& str) { return FromString(str.c_str()); }
    /// Parse from 3 or 4 space-separated values. Return true on success.
    bool FromString(const char* string);

    /// Construct from hue in degrees, and saturation, value and alpha in the 0-1 range.
	static Color FromHSV(float h, float s, float v, float a = 1.0f);

    /// Return hue in degrees (x), and saturation (y) and value (z) in the 0-1 range.
    Vector3 ToHSV() const;

    /// Return the result of blending a premultiplied color over this premultiplied color.
	Color BlendPremultiplied(const Color& rhs) const;

    /// Return perceptual brightness.
	float Luma() const { return 0.299f * r + 0.587f * g + 0.114f * b; }

    /// Convert from sRGB to linear color space. Alpha is unchanged.
	Color GammaToLinear() const;
    /// Convert from linear to sRGB color space. Alpha is unchanged.
	Color LinearToGamma() const;

    Color ToPremultiplied() const { return Color(r * a, g * a, b * a, a); }

    Color FromPremultiplied() const
    {
        return a > 0.0f ? Color(r / a, g / a, b / a, a) : Color(0.0f, 0.0f, 0.0f, 0.0f);
    }

    Vector3 ToVector3() const { return Vector3(r, g, b); }
    Vector4 ToVector4() const { return Vector4(r, g, b, a); }

    float SumRGB() const { return r + g + b; }
    float Average() const { return (r + g + b) / 3.0f; }

    Color Lerp(const Color& rhs, float t) const;
    Color Abs() const { return Color(::Abs(r), ::Abs(g), ::Abs(b), ::Abs(a)); }
    bool Equals(const Color& rhs, float epsilon = M_EPSILON) const { return ::Equals(r, rhs.r, epsilon) && ::Equals(g, rhs.g, epsilon) && ::Equals(b, rhs.b, epsilon) && ::Equals(a, rhs.a, epsilon); }

    std::string ToString() const;

    static const Color WHITE;
    static const Color GRAY;
    static const Color BLACK;
    static const Color RED;
    static const Color GREEN;
    static const Color BLUE;
    static const Color CYAN;
    static const Color MAGENTA;
    static const Color YELLOW;
    static const Color TRANSPARENT;
};

inline Color operator * (float lhs, const Color& rhs) { return rhs * lhs; }
