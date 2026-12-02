// For conditions of distribution and use, see copyright notice in License.txt

#include "JSONValue.h"
#include "Stream.h"
#include "StringHash.h"
#include "../Math/Math.h"
#include "../Resource/ResourceRef.h"
#include "../Scene/Serializable.h"

Stream::Stream() :
    position(0),
    size(0)
{
}

Stream::Stream(size_t numBytes) :
    position(0),
    size(numBytes)
{
}

Stream::~Stream()
{
}

void Stream::SetName(const std::string& newName)
{
    name = newName;
}

void Stream::SetName(const char* newName)
{
    name = newName;
}

uint32_t Stream::ReadVLE()
{
    uint32_t ret;
    uint8_t byte;
    
    byte = Read<uint8_t>();
    ret = byte & 0x7f;
    if (byte < 0x80)
        return ret;
    
    byte = Read<uint8_t>();
    ret |= ((uint32_t)(byte & 0x7f)) << 7;
    if (byte < 0x80)
        return ret;
    
    byte = Read<uint8_t>();
    ret |= ((uint32_t)(byte & 0x7f)) << 14;
    if (byte < 0x80)
        return ret;
    
    byte = Read<uint8_t>();
    ret |= ((uint32_t)byte) << 21;
    return ret;
}

std::string Stream::ReadLine()
{
    std::string ret;
    
    while (!IsEof())
    {
        char c = Read<char>();
        if (c == 10)
            break;
        if (c == 13)
        {
            // Peek next char to see if it's 10, and skip it too
            if (!IsEof())
            {
                char next = Read<char>();
                if (next != 10)
                    Seek(position - 1);
            }
            break;
        }
        
        ret += c;
    }
    
    return ret;
}

std::string Stream::ReadFileID()
{
    std::string ret;
    ret.resize(4);
    Read(ret.data(), 4);
    return ret;
}

std::string Stream::ReadStringLegacy()
{
    std::string ret;

    while (!IsEof())
    {
        char c = Read<char>();
        if (!c)
            break;
        else
            ret += c;
    }

    return ret;
}

std::vector<uint8_t> Stream::ReadBuffer()
{
    std::vector<uint8_t> ret(ReadVLE());
    if (ret.size())
        Read(ret.data(), ret.size());
    return ret;
}

template<> bool Stream::Read<bool>()
{
    return Read<uint8_t>() != 0;
}

template<> std::string Stream::Read<std::string>()
{
    std::string ret;
    ret.resize(ReadVLE());
    if (ret.length())
        Read(ret.data(), ret.size());
    
    return ret;
}

template<> StringHash Stream::Read<StringHash>()
{
    return StringHash(Read<unsigned>());
}

template<> ResourceRef Stream::Read<ResourceRef>()
{
    ResourceRef ret;
    ret.FromBinary(*this);
    return ret;
}

template<> ResourceRefList Stream::Read<ResourceRefList>()
{
    ResourceRefList ret;
    ret.FromBinary(*this);
    return ret;
}

template<> ObjectRef Stream::Read<ObjectRef>()
{
    ObjectRef ret;
    ret.id = Read<unsigned>();
    return ret;
}

template<> JSONValue Stream::Read<JSONValue>()
{
    JSONValue ret;
    ret.FromBinary(*this);
    return ret;
}

void Stream::WriteBuffer(const std::vector<uint8_t>& value)
{
    size_t numBytes = value.size();
    
    WriteVLE((uint32_t)numBytes);
    if (numBytes)
        Write(&value[0], numBytes);
}

void Stream::WriteVLE(uint32_t value)
{
    uint8_t data[4];
    
    if (value < 0x80)
        Write((uint8_t)value);
    else if (value < 0x4000)
    {
        data[0] = (uint8_t)value | 0x80;
        data[1] = (uint8_t)(value >> 7);
        Write(data, 2);
    }
    else if (value < 0x200000)
    {
        data[0] = (uint8_t)value | 0x80;
        data[1] = (uint8_t)((value >> 7) | 0x80);
        data[2] = (uint8_t)(value >> 14);
        Write(data, 3);
    }
    else
    {
        data[0] = (uint8_t)value | 0x80;
        data[1] = (uint8_t)((value >> 7) | 0x80);
        data[2] = (uint8_t)((value >> 14) | 0x80);
        data[3] = (uint8_t)(value >> 21);
        Write(data, 4);
    }
}

void Stream::WriteLine(const std::string& value)
{
    Write(value.c_str(), value.length());
    Write('\r');
    Write('\n');
}

void Stream::WriteFileID(const std::string& value)
{
    Write(value.c_str(), Min(value.length(), (size_t)4));
    for (size_t i = value.length(); i < 4; ++i)
        Write(' ');
}

template<> void Stream::Write<bool>(const bool& value)
{
    Write<uint8_t>(value ? 1 : 0);
}

template<> void Stream::Write<std::string>(const std::string& value)
{
    uint32_t length = (uint32_t)value.length();
    WriteVLE(length);
    if (length)
        Write(value.data(), length);
}

template<> void Stream::Write<StringHash>(const StringHash& value)
{
    Write(value.Value());
}

template<> void Stream::Write<ResourceRef>(const ResourceRef& value)
{
    value.ToBinary(*this);
}

template<> void Stream::Write<ResourceRefList>(const ResourceRefList& value)
{
    value.ToBinary(*this);
}

template<> void Stream::Write<ObjectRef>(const ObjectRef& value)
{
    Write(value.id);
}

template<> void Stream::Write<JSONValue>(const JSONValue& value)
{
    value.ToBinary(*this);
}
