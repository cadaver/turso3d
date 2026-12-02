// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Stream.h"

/// Externally owned memory area that can be read and written as a stream. Does not resize; writes past the end are truncated.
class MemoryBuffer : public Stream
{
public:
    MemoryBuffer(void* data, size_t numBytes);
    /// Construct as read-only.
    MemoryBuffer(const void* data, size_t numBytes);
    /// Construct from a vector's current contents. The vector must not be resized while in use.
    MemoryBuffer(std::vector<uint8_t>& data);
    /// Construct as read-only from a vector's current contents. The vector must not be resized while in use.
    MemoryBuffer(const std::vector<uint8_t>& data);

    size_t Read(void* dest, size_t numBytes) override;
    size_t Seek(size_t newPosition) override;
    size_t Write(const void* data, size_t numBytes) override;
    bool IsReadable() const override;
    bool IsWritable() const override;

    uint8_t* Data() { return buffer; }

    using Stream::Read;
    using Stream::Write;
    
private:
    uint8_t* buffer;
    bool readOnly;
};
