// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <string>

/// 32-bit case-insensitive string hash.
struct StringHash
{
    StringHash() :
        value(0)
    {
    }

    explicit StringHash(uint32_t value_) :
        value(value_)
    {
    }
    
    explicit StringHash(const std::string& str) :
        value(Calculate(str.c_str()))
    {
    }
    
    explicit StringHash(const char* str) :
        value(Calculate(str))
    {
    }
    
    explicit StringHash(char* str) :
        value(Calculate(str))
    {
    }
    
    StringHash& operator = (const StringHash& rhs)
    {
        value = rhs.value;
        return *this;
    }
    
    StringHash& operator = (const std::string& rhs)
    {
        value = Calculate(rhs.c_str());
        return *this;
    }
    
    StringHash& operator = (const char* rhs)
    {
        value = Calculate(rhs);
        return *this;
    }
    
    StringHash& operator = (char* rhs)
    {
        value = Calculate(rhs);
        return *this;
    }
    
    StringHash operator + (const StringHash& rhs) const
    {
        StringHash ret;
        ret.value = value + rhs.value;
        return ret;
    }
    
    StringHash& operator += (const StringHash& rhs)
    {
        value += rhs.value;
        return *this;
    }
    
    bool operator == (const StringHash& rhs) const { return value == rhs.value; }
    bool operator != (const StringHash& rhs) const { return value != rhs.value; }
    bool operator < (const StringHash& rhs) const { return value < rhs.value; }
    bool operator > (const StringHash& rhs) const { return value > rhs.value; }
    operator bool () const { return value != 0; }
    uint32_t Value() const { return value; }
    /// Return as an 8-digit hexadecimal string.
    std::string ToString() const;
    /// Return hash value for use in hash maps.
    uint32_t ToHash() const { return value; }

    /// Calculate a case-insensitive hash value (SDBM algorithm on lowercased characters).
    static uint32_t Calculate(const char* str);

    static const StringHash ZERO;

    uint32_t value;
};
