// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "IntVector2.h"

struct Vector4;

/// Two-dimensional integer rectangle for e.g. viewport definitions.
struct IntRect
{
    int left;
    int top;
    int right;
    int bottom;

    /// Construct intentionally undefined for performance.
    IntRect()
    {
    }

    IntRect(int left_, int top_, int right_, int bottom_) :
        left(left_),
        top(top_),
        right(right_),
        bottom(bottom_)
    {
    }
    
    IntRect(const int* data) :
        left(data[0]),
        top(data[1]),
        right(data[2]),
        bottom(data[3])
    {
    }
    
    /// Construct a scissor rect from a bounding box projected into NDC space (min and max 2D vectors.)
    IntRect(const Vector4& projected, const IntVector2& screenSize);

    IntRect(const std::string& str)
    {
        FromString(str.c_str());
    }
    
    IntRect(const char* str)
    {
        FromString(str);
    }
    
    bool operator == (const IntRect& rhs) const { return left == rhs.left && top == rhs.top && right == rhs.right && bottom == rhs.bottom; }
    bool operator != (const IntRect& rhs) const { return !(*this == rhs); }

    bool FromString(const std::string& str) { return FromString(str.c_str()); }
    bool FromString(const char* string);

    IntVector2 Size() const { return IntVector2(Width(), Height()); }
    int Width() const { return right - left; }
    int Height() const { return bottom - top; }

    Intersection IsInside(const IntVector2& point) const
    {
        if (point.x < left || point.y < top || point.x >= right || point.y >= bottom)
            return OUTSIDE;
        else
            return INSIDE;
    }

    Intersection IsInside(const IntRect& rect) const
    {
        if (rect.right <= left || rect.left >= right || rect.bottom <= top || rect.top >= bottom)
            return OUTSIDE;
        else if (rect.left >= left && rect.right <= right && rect.top >= top && rect.bottom <= bottom)
            return INSIDE;
        else
            return INTERSECTS;
    }
    
    const int* Data() const { return &left; }
    std::string ToString() const;
    
    static const IntRect ZERO;
};
