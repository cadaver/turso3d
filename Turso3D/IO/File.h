// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Stream.h"

enum FileMode
{
    FILE_READ = 0,
    /// Create or truncate the file for writing.
    FILE_WRITE,
    /// Open an existing file for reading and writing, or create it if it does not exist.
    FILE_READWRITE
};

/// Filesystem file for reading and writing.
class File : public Stream
{
public:
    File();
    File(const std::string& fileName, FileMode fileMode = FILE_READ);
    ~File() override;

    size_t Read(void* dest, size_t numBytes) override;
    size_t Seek(size_t newPosition) override;
    size_t Write(const void* data, size_t numBytes) override;
    bool IsReadable() const override;
    bool IsWritable() const override;

    bool Open(const std::string& fileName, FileMode fileMode = FILE_READ);
    void Close();
    void Flush();

    FileMode Mode() const { return mode; }
    bool IsOpen() const;
    /// Return the underlying C stdio FILE pointer.
    void* Handle() const { return handle; }

    using Stream::Read;
    using Stream::Write;
    
private:
    FileMode mode;
    void* handle;
    bool readSyncNeeded;
    bool writeSyncNeeded;
};
