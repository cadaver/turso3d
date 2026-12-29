// For conditions of distribution and use, see copyright notice in License.txt

#include "IntRect.h"
#include "Vector2.h"
#include "../IO/StringUtils.h"

const IntRect IntRect::ZERO(0, 0, 0, 0);

IntRect::IntRect(const std::pair<Vector2, Vector2>& projected, const IntVector2& screenSize)
{
    left = Clamp((int)floorf((projected.first.x * 0.5f + 0.5f) * screenSize.x), 0, screenSize.x);
    top = Clamp((int)floorf((-projected.second.y * 0.5f + 0.5f) * screenSize.y), 0, screenSize.y);
    right = Clamp((int)ceilf((projected.second.x * 0.5f + 0.5f) * screenSize.x), 0, screenSize.x);
    bottom = Clamp((int)ceilf((-projected.first.y * 0.5f + 0.5f) * screenSize.y), 0, screenSize.y);
}

bool IntRect::FromString(const char* string)
{
    size_t elements = CountElements(string);
    if (elements < 4)
        return false;

    char* ptr = const_cast<char*>(string);
    left = strtol(ptr, &ptr, 10);
    top = strtol(ptr, &ptr, 10);
    right = strtol(ptr, &ptr, 10);
    bottom = strtol(ptr, &ptr, 10);
    
    return true;
}

std::string IntRect::ToString() const
{
    return FormatString("%d %d %d %d", left, top, right, bottom);
}
