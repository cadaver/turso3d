// For conditions of distribution and use, see copyright notice in License.txt

#include "StringHash.h"
#include "StringUtils.h"

#include <cctype>

const StringHash StringHash::ZERO;

std::string StringHash::ToString() const
{
    return FormatString("%08X", value);
}

uint32_t StringHash::Calculate(const char* str)
{
    uint32_t hash = 0;
    while (*str)
    {
        hash = (tolower((unsigned char)*str)) + (hash << 6) + (hash << 16) - hash;
        ++str;
    }

    return hash;
}
