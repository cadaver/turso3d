// For conditions of distribution and use, see copyright notice in License.txt

#include "MemoryBuffer.h"

#include <cstring>

MemoryBuffer::MemoryBuffer(void* data, size_t numBytes) :
    Stream(data ? numBytes : 0),
    buffer((uint8_t*)data),
    readOnly(false)
{
}

MemoryBuffer::MemoryBuffer(const void* data, size_t numBytes) :
    Stream(data ? numBytes : 0),
    buffer((uint8_t*)data),
    readOnly(true)
{
}

MemoryBuffer::MemoryBuffer(std::vector<uint8_t>& data) :
    Stream(data.size()),
    buffer(data.data()),
    readOnly(false)
{
}

MemoryBuffer::MemoryBuffer(const std::vector<uint8_t>& data) :
    Stream(data.size()),
    buffer(const_cast<uint8_t*>(data.data())),
    readOnly(true)
{
}

size_t MemoryBuffer::Read(void* dest, size_t numBytes)
{
    if (numBytes + position > size)
        numBytes = size - position;
    if (!numBytes)
        return 0;
    
    memcpy(dest, &buffer[position], numBytes);
    position += numBytes;
    return numBytes;
}

size_t MemoryBuffer::Seek(size_t newPosition)
{
    if (newPosition > size)
        newPosition = size;
    
    position = newPosition;
    return position;
}

size_t MemoryBuffer::Write(const void* data, size_t numBytes)
{
    if (numBytes + position > size)
        numBytes = size - position;
    if (!numBytes || readOnly)
        return 0;
    
    memcpy(&buffer[position], data, numBytes);
    position += numBytes;
    return numBytes;
}

bool MemoryBuffer::IsReadable() const
{
    return buffer != nullptr;
}

bool MemoryBuffer::IsWritable() const
{
    return buffer && !readOnly;
}

