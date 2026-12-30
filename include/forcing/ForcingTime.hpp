#ifndef NGEN_FORCING_TIME_HPP
#define NGEN_FORCING_TIME_HPP

#include <ctime>
#include <optional>
#include <span>
#include <string>

namespace data_access
{
    /**
     * @brief Infer the interval in seconds from UTC timestamps in file order.
     * One timestamp uses the historical one-hour default. Allow a microsecond
     * of rounding error when converting NetCDF coordinates to seconds.
     * @throws std::runtime_error for an empty time axis or invalid spacing.
     */
    double forcing_time_step(std::span<const double> times, const std::string& file_path);

    enum class TimeUnit
    {
        Days,
        Hours,
        Minutes,
        Seconds,
        Milliseconds,
        Microseconds,
        Nanoseconds
    };

    /**
     * @brief Unit, scale to seconds and optional reference epoch for forcing data.
     */
    struct TimeInfo
    {
        TimeUnit unit;                  //the unit raw time values are stored in
        double scale_factor;            //multiplier converting a raw value to seconds
        std::optional<std::time_t> epoch_start_time;   //reference epoch, in seconds since the Unix epoch, if specified
    };

    /**
     * @brief Interpret the name of a time unit as a time unit and scale factor.
     *
     * Takes a bare unit, such as the part of CF "<unit> since <date>" time
     * units before " since ", and returns no reference epoch.
     *
     * @param units_str the unit's name (e.g. "ns", "hours")
     * @return the parsed @ref TimeInfo, or std::nullopt if @p units_str is unrecognized
     */
    std::optional<TimeInfo> interpret_time_units(const std::string& units_str);

    /**
     * @brief Parse a reference date: that of CF "<unit> since <date>" time
     * units, or an `epoch_start` attribute.
     *
     * Accepts "YYYY-MM-DD", or "MM/DD/YYYY" or "MM/DD/YY" (with years 69 to 99
     * in the 1900s and 00 to 68 in the 2000s), optionally followed by a space or 'T' and
     * "hh:mm", "hh:mm:ss" or "hh:mm:ss.000" (any fraction must be zero), and
     * then optionally "Z", "UTC" or an offset from UTC ("+hh:mm", "-hhmm", "+hh")
     * of less than 24 hours, which is applied. Month, day and hour may have a
     * single digit.
     *
     * @param date_str the reference date text
     * @return seconds since the Unix epoch
     * @throws std::runtime_error if @p date_str isn't such a date
     */
    std::time_t parse_epoch(const std::string& date_str);
}

#endif
