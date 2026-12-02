// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <string>
#include <vector>

class JSONValue;
struct StringHash;
struct ObjectRef;
struct ResourceRef;
struct ResourceRefList;

/// Base class for binary streams for reading and writing.
class Stream
{
public:
    Stream();
    Stream(size_t numBytes);
    virtual ~Stream();

    /// Read bytes and return number of bytes actually read.
    virtual size_t Read(void* dest, size_t numBytes) = 0;
    /// Set position from the start of the stream and return the actual new position.
    virtual size_t Seek(size_t position) = 0;
    /// Write bytes and return number of bytes actually written.
    virtual size_t Write(const void* data, size_t size) = 0;
    virtual bool IsReadable() const = 0;
    virtual bool IsWritable() const = 0;

    /// Set name, for example a file or resource name, for identification in log messages.
    void SetName(const std::string& newName);
    /// Set name, for example a file or resource name, for identification in log messages.
    void SetName(const char* newName);
    /// Read a variable-length encoded unsigned integer (7 bits per byte, high bit set when more bytes follow).
    uint32_t ReadVLE();
    /// Read a text line, handling LF, CR and CRLF line endings.
    std::string ReadLine();
    /// Read a 4-character file identifier.
    std::string ReadFileID();
    /// Read a null-terminated string.
    std::string ReadStringLegacy();
    /// Read a byte buffer prefixed with a VLE-encoded size.
    std::vector<uint8_t> ReadBuffer();
    /// Write a byte buffer prefixed with a VLE-encoded size.
    void WriteBuffer(const std::vector<uint8_t>& buffer);
    /// Write a variable-length encoded unsigned integer (7 bits per byte, high bit set when more bytes follow).
    void WriteVLE(uint32_t value);
    /// Write a text line terminated with CRLF.
    void WriteLine(const std::string& value);
    /// Write a 4-character file identifier, truncating or padding with spaces as necessary.
    void WriteFileID(const std::string& value);

    /// Write a value as raw bytes. Specializations exist for types that need custom serialization, such as strings, which are prefixed with a VLE-encoded length.
    template <class T> void Write(const T& value) { Write(&value, sizeof value); }

    /// Read a value as raw bytes. Specializations exist for types that need custom serialization, such as strings, which are prefixed with a VLE-encoded length.
    template <class T> T Read()
    {
        T ret{};
        Read(&ret, sizeof ret);
        return ret;
    }
    
    const std::string& Name() const { return name; }
    size_t Position() const { return position; }
    size_t Size() const { return size; }
    bool IsEof() const { return position >= size; }

protected:
    size_t position;
    size_t size;
    std::string name;
};

template<> bool Stream::Read();
template<> std::string Stream::Read();
template<> StringHash Stream::Read();
template<> ResourceRef Stream::Read();
template<> ResourceRefList Stream::Read();
template<> ObjectRef Stream::Read();
template<> JSONValue Stream::Read();
template<> void Stream::Write(const bool& value);
template<> void Stream::Write(const std::string& value);
template<> void Stream::Write(const StringHash& value);
template<> void Stream::Write(const ResourceRef& value);
template<> void Stream::Write(const ResourceRefList& value);
template<> void Stream::Write(const ObjectRef& value);
template<> void Stream::Write(const JSONValue& value);
