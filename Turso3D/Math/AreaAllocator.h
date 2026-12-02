// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "IntRect.h"

#include <vector>

/// Rectangular area allocator with optional growth when runs out of space. Fast mode splits only the free area the allocation was made from, while slow mode splits all overlapping free areas for tighter packing.
class AreaAllocator
{
public:
    AreaAllocator();
    /// Construct with fixed size.
    AreaAllocator(int width, int height, bool fastMode = true);
    /// Construct with initial size, allowed to grow up to the max size by alternately doubling width and height.
    AreaAllocator(int width, int height, int maxWidth, int maxHeight, bool fastMode = true);

    /// Reset to the initial size with all area free. Max size smaller than the initial size disables growth.
    void Reset(int width, int height, int maxWidth = 0, int maxHeight = 0, bool fastMode = true);
    /// Allocate an area and return its top-left position. Return false if there is no room, even after growing.
    bool Allocate(int width, int height, int& x, int& y);
    /// Reserve a specific area. Return false if it is not entirely within a free area.
    bool AllocateSpecific(const IntRect& reserved);

    const IntVector2& Size() const { return size; }
    int Width() const { return size.x; }
    int Height() const { return size.y; }
    const IntVector2& MaxSize() const { return maxSize; }
    int MaxWidth() const { return maxSize.x; }
    int MaxHeight() const { return maxSize.y; }
    bool IsFastMode() const { return fastMode; }

private:
    bool SplitRect(IntRect original, const IntRect& reserve);
    void Cleanup();

    std::vector<IntRect> freeAreas;
    IntVector2 size;
    IntVector2 maxSize;
    bool doubleWidth;
    bool fastMode;
};
