// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Stream.h"

/// Resizing memory stream for reading and writing.
class VectorBuffer : public Stream
{
public:
    VectorBuffer();
    VectorBuffer(const std::vector<uint8_t>& data);
    VectorBuffer(const void* data, size_t numBytes);
    /// Construct by reading bytes from another stream.
    VectorBuffer(Stream& src, size_t numBytes);

    size_t Read(void* dest, size_t size) override;
    size_t Seek(size_t newPosition) override;
    size_t Write(const void* data, size_t size) override;
    bool IsReadable() const override;
    bool IsWritable() const override;

    void SetData(const std::vector<uint8_t>& data);
    void SetData(const void* data, size_t numBytes);
    /// Replace contents by reading bytes from another stream, and rewind.
    void SetData(Stream& src, size_t numBytes);
    void Clear();
    void Resize(size_t newSize);

    const uint8_t* Data() const { return buffer.data(); }
    uint8_t* ModifiableData() { return buffer.data(); }
    const std::vector<uint8_t>& Buffer() const { return buffer; }

    using Stream::Read;
    using Stream::Write;
    
private:
    std::vector<uint8_t> buffer;
};
