// For conditions of distribution and use, see copyright notice in License.txt

#include "JSONFile.h"
#include "../Base/AutoPtr.h"
#include "../Base/ThreadSafeAllocator.h"
#include "../IO/Log.h"
#include "../IO/Stream.h"

void JSONFile::Register()
{
    RegisterType(TypeIdStatic(), TypeNameStatic(), new ThreadSafeAllocator<JSONFile>());
}

bool JSONFile::Load(Stream& src)
{
    size_t dataSize = src.Size();
    // Null-terminate the data, as number parsing uses strtod() which can not be limited to the end pointer
    AutoArrayPtr<char> buffer(new char[dataSize + 1]);
    if (src.Read(buffer, dataSize) != dataSize)
        return false;
    buffer[dataSize] = 0;

    const char* pos = buffer;
    const char* end = pos + dataSize;
    
    // Remove any previous content
    root.SetNull();
    // TODO: If fails, log the line number on which the error occurred
    bool success = root.Parse(pos, end);
    if (!success)
        LOGERROR("Parsing JSON from " + src.Name() + " failed; data may be partial");

    return success;
}

bool JSONFile::Save(Stream& dest)
{
    std::string buffer;
    root.ToString(buffer);
    if (buffer.length())
        return dest.Write(buffer.data(), buffer.length()) == buffer.length();
    else
        return true;
}
