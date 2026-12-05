#include "Logger.hpp"
#include "logging_utils.h"

#include <cstdarg>
#include <cstdio>
#include <vector>

void Logger::Log(const std::string& message, LogLevel messageLevel)
{
    if (messageLevel == LogLevel::NONE || messageLevel < GetLogger()->GetLogLevel()) {
        return;
    }

    // The logging_utils sink writes messages verbatim; terminate each entry
    // so that consecutive messages don't run together.
    const std::string* entry = &message;
    std::string terminated;
    if (message.empty() || message.back() != '\n') {
        terminated = message + '\n';
        entry = &terminated;
    }

    switch (messageLevel) {
        case LogLevel::DEBUG:   logging::debug(entry->c_str());    break;
        case LogLevel::INFO:    logging::info(entry->c_str());     break;
        case LogLevel::WARNING: logging::warning(entry->c_str());  break;
        case LogLevel::SEVERE:  logging::error(entry->c_str());    break;
        case LogLevel::FATAL:   logging::critical(entry->c_str()); break;
        case LogLevel::NONE:    break;
    }
}

void Logger::Log(LogLevel messageLevel, const std::string& message)
{
    Log(message, messageLevel);
}

void Logger::Log(LogLevel messageLevel, const char* format, ...)
{
    if (messageLevel == LogLevel::NONE || messageLevel < GetLogger()->GetLogLevel()) {
        return;
    }

    va_list args;
    va_start(args, format);
    va_list args_copy;
    va_copy(args_copy, args);
    const int length = std::vsnprintf(nullptr, 0, format, args_copy);
    va_end(args_copy);

    if (length < 0) {
        va_end(args);
        Log(std::string("Failed to format log message: ") + format, messageLevel);
        return;
    }

    std::vector<char> buffer(static_cast<std::size_t>(length) + 1);
    std::vsnprintf(buffer.data(), buffer.size(), format, args);
    va_end(args);

    Log(std::string(buffer.data(), static_cast<std::size_t>(length)), messageLevel);
}

LogLevel Logger::GetLogLevel() const
{
    return logLevel.load(std::memory_order_relaxed);
}

void Logger::SetLogLevel(LogLevel level)
{
    logLevel.store(level, std::memory_order_relaxed);
}

bool Logger::IsLoggingEnabled() const
{
    return GetLogLevel() != LogLevel::NONE;
}

Logger* Logger::GetLogger()
{
    // Constructed on first use and never destroyed, so that LOG is usable
    // during static initialization and destruction of other objects.
    static Logger* const logger = new Logger();
    return logger;
}
