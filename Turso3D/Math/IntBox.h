// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "IntVector3.h"

/// Three-dimensional integer box.
class IntBox
{
public:
    int left;
    int top;
    int front;
    int right;
    int bottom;
    int back;

    /// Construct intentionally undefined for performance.
    IntBox()
    {
    }

    IntBox(int left_, int top_, int front_, int right_, int bottom_, int back_) :
        left(left_),
        top(top_),
        front(front_),
        right(right_),
        bottom(bottom_),
        back(back_)
    {
    }

    IntBox(const int* data) :
        left(data[0]),
        top(data[1]),
        front(data[2]),
        right(data[3]),
        bottom(data[4]),
        back(data[5])
    {
    }

    IntBox(const std::string& str)
    {
        FromString(str.c_str());
    }

    IntBox(const char* str)
    {
        FromString(str);
    }
    
    bool operator == (const IntBox& rhs) const { return left == rhs.left && top == rhs.top && right == rhs.right && bottom == rhs.bottom && front == rhs.front && back == rhs.back; }
    bool operator != (const IntBox& rhs) const { return !(*this == rhs); }

    bool FromString(const std::string& str) { return FromString(str.c_str()); }
    bool FromString(const char* string);

    IntVector3 Size() const { return IntVector3(Width(), Height(), Depth()); }
    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
    int Depth() const { return back - front; }

    Intersection IsInside(const IntVector3& point) const
    {
        if (point.x < left || point.y < top || point.z < front || point.x >= right || point.y >= bottom || point.z >= back)
            return OUTSIDE;
        else
            return INSIDE;
    }

    Intersection IsInside(const IntBox& box) const
    {
        if (box.right <= left || box.left >= right || box.bottom <= top || box.top >= bottom || box.back <= front || box.front >= back)
            return OUTSIDE;
        else if (box.left >= left && box.right <= right && box.top >= top && box.bottom <= bottom && box.front >= front && box.back <= back)
            return INSIDE;
        else
            return INTERSECTS;
    }
    
    const int* Data() const { return &left; }
    std::string ToString() const;

    static const IntBox ZERO;
};
