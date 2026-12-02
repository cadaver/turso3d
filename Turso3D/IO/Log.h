// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "StringUtils.h"

#define USE_LOG

class File;

enum LogLevel
{
    LOG_RAW = -1,
    LOG_DEBUG = 0,
    LOG_INFO,
    LOG_WARNING,
    LOG_ERROR,
    LOG_NONE
};

/// Logging subsystem.
namespace Log
{

/// Open a log file. Without an opened log messages are only printed to the console.
void Open(const std::string& fileName);
void Close();
/// Set minimum level of messages to output, and whether to prefix messages with a timestamp.
void SetLevel(LogLevel newLevel, bool useTimeStamp);
/// Output messages that were logged from worker threads. Called from Gfx::Present().
void EndFrame();
LogLevel Level();
bool UseTimeStamp();
const std::string& LastMessage();
/// Write a message with a level prefix. Messages from worker threads are stored until EndFrame().
void Write(LogLevel msgLevel, const std::string& message);
/// Write a message without level prefix or level filtering. If error is true, writes to stderr instead of stdout.
void WriteRaw(const std::string& message, bool error = false);

}

#ifdef USE_LOG

#ifdef _DEBUG
#define LOGDEBUG(message) Log::Write(LOG_DEBUG, message)
#define LOGDEBUGF(format, ...) Log::Write(LOG_DEBUG, FormatString(format, ##__VA_ARGS__))
#else
#define LOGDEBUG(message)
#define LOGDEBUGF(format, ...)
#endif

#define LOGINFO(message) Log::Write(LOG_INFO, message)
#define LOGWARNING(message) Log::Write(LOG_WARNING, message)
#define LOGERROR(message) Log::Write(LOG_ERROR, message)
#define LOGRAW(message) Log::WriteRaw(message)
#define LOGINFOF(format, ...) Log::Write(LOG_INFO, FormatString(format, ##__VA_ARGS__))
#define LOGWARNINGF(format, ...) Log::Write(LOG_WARNING, FormatString(format, ##__VA_ARGS__))
#define LOGERRORF(format, ...) Log::Write(LOG_ERROR, FormatString(format, ##__VA_ARGS__))
#define LOGRAWF(format, ...) Log::WriteRaw(FormatString(format, ##__VA_ARGS__))

#else

#define LOGDEBUG(message)
#define LOGINFO(message)
#define LOGWARNING(message)
#define LOGERROR(message)
#define LOGRAW(message)
#define LOGDEBUGF(format, ...)
#define LOGINFOF(format, ...)
#define LOGWARNINGF(format, ...)
#define LOGERRORF(format, ...)
#define LOGRAWF(format, ...)

#endif
