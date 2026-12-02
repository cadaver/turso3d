// For conditions of distribution and use, see copyright notice in License.txt

#include "VectorBuffer.h"

#include <cstring>

VectorBuffer::VectorBuffer()
{
}

VectorBuffer::VectorBuffer(const std::vector<uint8_t>& data)
{
    SetData(data);
}

VectorBuffer::VectorBuffer(const void* data, size_t numBytes)
{
    SetData(data, numBytes);
}

VectorBuffer::VectorBuffer(Stream& src, size_t numBytes)
{
    SetData(src, numBytes);
}

size_t VectorBuffer::Read(void* dest, size_t numBytes)
{
    if (numBytes + position > size)
        numBytes = size - position;
    if (!numBytes)
        return 0;
    
    memcpy(dest, &buffer[position], numBytes);
    position += numBytes;
    return numBytes;
}

size_t VectorBuffer::Seek(size_t newPosition)
{
    if (newPosition > size)
        newPosition = size;
    
    position = newPosition;
    return position;
}

size_t VectorBuffer::Write(const void* data, size_t numBytes)
{
    if (!numBytes)
        return 0;
    
    // Expand the buffer if necessary
    if (numBytes + position > size)
    {
        size = position + numBytes;
        buffer.resize(size);
    }
    
    memcpy(&buffer[position], data, numBytes);
    position += numBytes;
    return numBytes;
}

bool VectorBuffer::IsReadable() const
{
    return true;
}

bool VectorBuffer::IsWritable() const
{
    return true;
}

void VectorBuffer::SetData(const std::vector<uint8_t>& data)
{
    buffer = data;
    position = 0;
    size = data.size();
}

void VectorBuffer::SetData(const void* data, size_t numBytes)
{
    if (!data)
        numBytes = 0;
    
    buffer.resize(numBytes);
    if (numBytes)
        memcpy(&buffer[0], data, numBytes);
    
    position = 0;
    size = numBytes;
}

void VectorBuffer::SetData(Stream& src, size_t numBytes)
{
    buffer.resize(numBytes);
    size_t actualSize = numBytes ? src.Read(buffer.data(), numBytes) : 0;
    if (actualSize != numBytes)
        buffer.resize(actualSize);
    
    position = 0;
    size = actualSize;
}

void VectorBuffer::Clear()
{
    buffer.clear();
    position = 0;
    size = 0;
}

void VectorBuffer::Resize(size_t newSize)
{
    buffer.resize(newSize);
    size = newSize;
    if (position > size)
        position = size;
}
