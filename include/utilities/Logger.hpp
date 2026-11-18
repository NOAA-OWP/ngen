#ifndef NGEN_LOGGER_HPP
#define NGEN_LOGGER_HPP

#include <atomic>
#include <string>

/**
 * Severity of a log message, in increasing order.
 *
 * Messages below the logger's current level are discarded. @c NONE is
 * only meaningful as a level setting, where it disables all logging.
 */
enum class LogLevel {
    DEBUG   = 1,
    INFO    = 2,
    WARNING = 3,
    SEVERE  = 4,
    FATAL   = 5,
    NONE    = 6,
};

/**
 * Process-wide logger for framework messages.
 *
 * Messages that pass the level filter are written through the functions in
 * logging_utils.h, so they share that sink's formatting, serialization and
 * @c NGEN_QUIET handling:
 *
 *  | LogLevel | logging_utils function |
 *  |----------|------------------------|
 *  | DEBUG    | logging::debug         |
 *  | INFO     | logging::info          |
 *  | WARNING  | logging::warning       |
 *  | SEVERE   | logging::error         |
 *  | FATAL    | logging::critical      |
 *
 * Use through the @c LOG macro, e.g.
 * @code
 * LOG("Reading realization config", LogLevel::INFO);
 * LOG(LogLevel::WARNING, "Catchment %s has no forcing", id.c_str());
 * @endcode
 */
class Logger {
  public:
    static void Log(const std::string& message, LogLevel messageLevel = LogLevel::INFO);
    static void Log(LogLevel messageLevel, const std::string& message);
    static void Log(LogLevel messageLevel, const char* format, ...)
#if defined(__GNUC__) || defined(__clang__)
        __attribute__((format(printf, 2, 3)))
#endif
        ;

    LogLevel GetLogLevel() const;
    void SetLogLevel(LogLevel level);
    bool IsLoggingEnabled() const;

    static Logger* GetLogger();

  private:
    Logger() = default;

    std::atomic<LogLevel> logLevel{LogLevel::INFO};
};

#define LOG Logger::Log

#endif // NGEN_LOGGER_HPP
