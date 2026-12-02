// For conditions of distribution and use, see copyright notice in License.txt

#include "File.h"
#include "Log.h"
#include "../Base/ThreadUtils.h"
#include "../Base/Timer.h"

#include <cassert>
#include <cstdio>
#include <list>
#include <mutex>

/// Stored log message from a worker thread.
struct StoredLogMessage
{
    StoredLogMessage(const std::string& message_, LogLevel level_, bool error_) :
        message(message_),
        level(level_),
        error(error_)
    {
    }

    std::string message;
    LogLevel level;
    bool error;
};

static std::mutex logMutex;
static std::list<StoredLogMessage> threadMessages;
static File logFile;
static std::string lastMessage;
#ifdef _DEBUG
static LogLevel level = LOG_DEBUG;
#else
static LogLevel level = LOG_INFO;
#endif
static bool timeStamp = false;

static const char* logLevelPrefixes[] =
{
    "DEBUG",
    "INFO",
    "WARNING",
    "ERROR",
    nullptr
};

namespace Log
{

void Open(const std::string& fileName)
{
    if (fileName.empty())
        return;

    if (logFile.IsOpen())
    {
        if (logFile.Name() == fileName)
            return;
        else
            logFile.Close();
    }

    if (logFile.Open(fileName, FILE_WRITE))
        LOGINFO("Opened log file " + fileName);
    else
        LOGERROR("Failed to create log file " + fileName);
}

void Close()
{
    logFile.Close();
}

void SetLevel(LogLevel newLevel, bool useTimeStamp)
{
    assert(newLevel >= LOG_DEBUG && newLevel < LOG_NONE);

    level = newLevel;
    timeStamp = useTimeStamp;
}

void EndFrame()
{
    std::lock_guard<std::mutex> lock(logMutex);

    // Process messages accumulated from other threads (if any)
    while (!threadMessages.empty())
    {
        const StoredLogMessage& stored = threadMessages.front();

        if (stored.level != LOG_RAW)
            Log::Write(stored.level, stored.message);
        else
            Log::WriteRaw(stored.message, stored.error);

        threadMessages.pop_front();
    }
}

LogLevel Level()
{
    return level;
}

bool UseTimeStamp()
{
    return timeStamp;
}

const std::string& LastMessage()
{
    return lastMessage;
}

void Write(LogLevel msgLevel, const std::string& message)
{
    assert(msgLevel >= LOG_DEBUG && msgLevel < LOG_NONE);

    // If not in the main thread, store message for later processing
    if (!IsMainThread())
    {
        std::lock_guard<std::mutex> lock(logMutex);
        threadMessages.push_back(StoredLogMessage(message, msgLevel, false));
        return;
    }

    if (level > msgLevel)
        return;

    std::string formattedMessage = logLevelPrefixes[msgLevel];
    formattedMessage += ": " + message;
    lastMessage = message;

    if (timeStamp)
        formattedMessage = "[" + TimeStamp() + "] " + formattedMessage;

    fprintf(msgLevel == LOG_ERROR ? stderr : stdout, "%s\n", formattedMessage.c_str());

    if (logFile.IsOpen())
    {
        logFile.WriteLine(formattedMessage);
        logFile.Flush();
    }
}

void WriteRaw(const std::string& message, bool error)
{
    // If not in the main thread, store message for later processing
    if (!IsMainThread())
    {
        std::lock_guard<std::mutex> lock(logMutex);
        threadMessages.push_back(StoredLogMessage(message, LOG_RAW, error));
        return;
    }

    lastMessage = message;

    fprintf(error ? stderr : stdout, "%s\n", message.c_str());

    if (logFile.IsOpen())
    {
        logFile.Write(message.c_str(), message.length());
        logFile.Flush();
    }
}

}