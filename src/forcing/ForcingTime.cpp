#include "ForcingTime.hpp"

#include <chrono>
#include <cmath>
#include <map>
#include <regex>
#include <stdexcept>
#include <utility>

namespace data_access
{
    double forcing_time_step(std::span<const double> times, const std::string& file_path)
    {
        if (times.empty()) {
            throw std::runtime_error("No Time values in forcing file '" + file_path + "'");
        }
        if (times.size() == 1) {
            return 3600;
        }
        const double step = times[1] - times[0];
        for (size_t i = 1; i < times.size(); ++i) {
            const double interval = times[i] - times[i-1];
            if (!std::isfinite(interval) || (i == 1 && step <= 0) || std::abs(interval - step) > 1e-6) {
                const std::string location = " in forcing file '" + file_path + "' at record "
                    + std::to_string(i + 1) + " (epoch seconds " + std::to_string(times[i]) + ")";
                if (!std::isfinite(interval) || interval <= 0) {
                    throw std::runtime_error("Time values must increase by a finite interval" + location);
                }
                throw std::runtime_error("Time intervals are not constant" + location + ". Expected "
                    + std::to_string(step) + " seconds, got " + std::to_string(interval));
            }
        }
        return step;
    }

    std::optional<TimeInfo> interpret_time_units(const std::string& units_str)
    {
        TimeInfo info;
        info.epoch_start_time = std::nullopt;

        // set time unit and scale factor; the UDUNITS names and symbols of
        // each unit, except that "m" means minutes
        static const std::map<std::string, std::pair<TimeUnit, double>> units = {
            {"d",            {TimeUnit::Days,         86400}},
            {"day",          {TimeUnit::Days,         86400}},
            {"days",         {TimeUnit::Days,         86400}},

            {"h",            {TimeUnit::Hours,        3600}},
            {"hr",           {TimeUnit::Hours,        3600}},
            {"hour",         {TimeUnit::Hours,        3600}},
            {"hours",        {TimeUnit::Hours,        3600}},

            {"m",            {TimeUnit::Minutes,      60}},
            {"min",          {TimeUnit::Minutes,      60}},
            {"minute",       {TimeUnit::Minutes,      60}},
            {"minutes",      {TimeUnit::Minutes,      60}},

            {"s",            {TimeUnit::Seconds,      1}},
            {"sec",          {TimeUnit::Seconds,      1}},
            {"second",       {TimeUnit::Seconds,      1}},
            {"seconds",      {TimeUnit::Seconds,      1}},

            {"ms",           {TimeUnit::Milliseconds, 1.0e-3}},
            {"millisecond",  {TimeUnit::Milliseconds, 1.0e-3}},
            {"milliseconds", {TimeUnit::Milliseconds, 1.0e-3}},

            {"us",           {TimeUnit::Microseconds, 1.0e-6}},
            {"microsecond",  {TimeUnit::Microseconds, 1.0e-6}},
            {"microseconds", {TimeUnit::Microseconds, 1.0e-6}},

            {"ns",           {TimeUnit::Nanoseconds,  1.0e-9}},
            {"nanosecond",   {TimeUnit::Nanoseconds,  1.0e-9}},
            {"nanoseconds",  {TimeUnit::Nanoseconds,  1.0e-9}},
        };
        auto found = units.find(units_str);
        if (found == units.end())
        {
            return std::nullopt;
        }
        info.unit = found->second.first;
        info.scale_factor = found->second.second;

        return info;
    }

    std::time_t parse_epoch(const std::string& date_str)
    {
        // epoch_start attributes write dates as MM/DD/YYYY or MM/DD/YY;
        // rewrite those as YYYY-MM-DD, reading two-digit years as strptime does
        static const std::regex slashed_date(R"(^\s*(\d{1,2})/(\d{1,2})/(\d{4}|\d{2})(.*)$)");
        std::string text = date_str;
        std::smatch slashed;
        if (std::regex_match(date_str, slashed, slashed_date)) {
            std::string year = slashed[3].str();
            if (year.size() == 2) {
                const int two_digit_year = std::stoi(year);
                year = std::to_string(two_digit_year + (two_digit_year < 69 ? 2000 : 1900));
            }
            text = year + "-" + slashed[1].str() + "-" + slashed[2].str() + slashed[4].str();
        }

        static const std::regex pattern(
            R"(^\s*(\d{4})-(\d{1,2})-(\d{1,2}))"                      // date
            R"((?:(?:T|\s+)(\d{1,2}):(\d{2})(?::(\d{2})(?:\.(\d+))?)?)?)" // time of day
            R"(\s*(Z|UTC|([+-])(\d{2})(?::?(\d{2}))?)?\s*$)");            // UTC or an offset from it
        std::smatch m;
        if (!std::regex_match(text, m, pattern)) {
            throw std::runtime_error("Could not parse reference date '" + date_str + "'");
        }
        auto field = [&](std::size_t i) { return m[i].matched ? std::stoi(m[i].str()) : 0; };

        using namespace std::chrono;
        const year_month_day date = year{field(1)} / field(2) / field(3);
        const hours hour{field(4)};
        const minutes minute{field(5)};
        const seconds second{field(6)};
        // ok() rejects dates that don't exist, such as February 30
        if (!date.ok() || hour.count() > 23 || minute.count() > 59 || second.count() > 60) {
            throw std::runtime_error("Reference date '" + date_str + "' has a field out of range");
        }
        auto& fraction_digits = m[7];
        if (fraction_digits.matched && fraction_digits.str().find_first_not_of('0') != std::string::npos) {
            throw std::runtime_error("Reference date '" + date_str + "' has fractional seconds");
        }
        const seconds time_of_day = hour + minute + second;
        sys_seconds t = sys_days{date} + time_of_day;
        auto& offset_sign = m[9];
        if (offset_sign.matched) {
            const hours offset_hours{field(10)};
            const minutes offset_minutes{field(11)};
            if (offset_hours.count() > 23 || offset_minutes.count() > 59) {
                throw std::runtime_error("Reference date '" + date_str + "' has an offset from UTC out of range");
            }
            const minutes utc_offset = offset_hours + offset_minutes;
            t -= offset_sign.str() == "-" ? -utc_offset : utc_offset;
        }
        return t.time_since_epoch().count();
    }
}
