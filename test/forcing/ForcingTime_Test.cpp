#include "ForcingTime.hpp"
#include <gtest/gtest.h>

#include <stdexcept>
#include <vector>

using namespace data_access;

// Each recognized time `units` token maps to the expected unit and scale factor,
// and a bare units string reports no reference epoch.
TEST(ForcingTime, InterpretTimeUnitsRecognized)
{
    struct Case { const char* str; TimeUnit unit; double scale; };
    const std::vector<Case> cases = {
        {"d",            TimeUnit::Days,         86400},
        {"day",          TimeUnit::Days,         86400},
        {"days",         TimeUnit::Days,         86400},
        {"h",            TimeUnit::Hours,        3600},
        {"hr",           TimeUnit::Hours,        3600},
        {"hour",         TimeUnit::Hours,        3600},
        {"hours",        TimeUnit::Hours,        3600},
        {"m",            TimeUnit::Minutes,      60},
        {"min",          TimeUnit::Minutes,      60},
        {"minute",       TimeUnit::Minutes,      60},
        {"minutes",      TimeUnit::Minutes,      60},
        {"s",            TimeUnit::Seconds,      1},
        {"sec",          TimeUnit::Seconds,      1},
        {"second",       TimeUnit::Seconds,      1},
        {"seconds",      TimeUnit::Seconds,      1},
        {"ms",           TimeUnit::Milliseconds, .001},
        {"milliseconds", TimeUnit::Milliseconds, .001},
        {"us",           TimeUnit::Microseconds, .000001},
        {"microseconds", TimeUnit::Microseconds, .000001},
        {"ns",           TimeUnit::Nanoseconds,  .000000001},
        {"nanoseconds",  TimeUnit::Nanoseconds,  .000000001},
    };
    for (const auto& c : cases) {
        auto info = interpret_time_units(c.str);
        ASSERT_TRUE(info.has_value()) << "expected to recognize unit '" << c.str << "'";
        EXPECT_EQ(info->unit, c.unit) << "unit mismatch for '" << c.str << "'";
        EXPECT_DOUBLE_EQ(info->scale_factor, c.scale) << "scale mismatch for '" << c.str << "'";
        EXPECT_FALSE(info->epoch_start_time.has_value()) << "bare units must not set an epoch for '" << c.str << "'";
    }
}

// Unrecognized or empty unit strings yield no value, so callers keep their defaults.
TEST(ForcingTime, InterpretTimeUnitsUnrecognized)
{
    EXPECT_FALSE(interpret_time_units("").has_value());
    EXPECT_FALSE(interpret_time_units("weeks").has_value());
    EXPECT_FALSE(interpret_time_units("fortnights").has_value());
}

// CF reference dates may omit the time of day or the seconds, use ISO 8601's
// 'T' separator, carry zero fractional seconds, and end in Z, UTC or an offset
// from UTC
TEST(ForcingTime, ParseEpoch)
{
    const std::time_t y2k = 946684800;
    for (const char* text : {
            "2000-01-01 00:00:00", "2000-01-01", "2000-01-01 00:00", "2000-01-01T00:00:00",
            "2000-01-01T00:00:00Z", "2000-01-01 00:00:00 UTC", "2000-01-01 00:00:00.0",
            "2000-01-01T00:00:00.000Z", " 2000-01-01 00:00:00 "}) {
        EXPECT_EQ(parse_epoch(text), y2k) << "'" << text << "'";
    }
    EXPECT_EQ(parse_epoch("2000-01-01 06:30"), y2k + 6 * 3600 + 30 * 60);
    EXPECT_EQ(parse_epoch("2000-01-01T06:30:15Z"), y2k + 6 * 3600 + 30 * 60 + 15);
    EXPECT_EQ(parse_epoch("2000-01-01 05:00:00+05:00"), y2k);
    EXPECT_EQ(parse_epoch("2000-01-01T00:00:00-0130"), y2k + 5400);
    EXPECT_EQ(parse_epoch("2000-01-01 00:00-23:59"), y2k + 23 * 3600 + 59 * 60);
    EXPECT_EQ(parse_epoch("2000-1-1 0:00"), y2k);

    // epoch_start attributes' dates, with two- or four-digit years
    EXPECT_EQ(parse_epoch("01/01/1970 00:00:00"), 0);
    EXPECT_EQ(parse_epoch("01/01/70 00:00:00"), 0);
    EXPECT_EQ(parse_epoch("1/1/2000"), y2k);
    EXPECT_EQ(parse_epoch("01/02/00 06:30"), y2k + 86400 + 6 * 3600 + 30 * 60);
    EXPECT_EQ(parse_epoch("10/06/2026 00:00:00"), 1791244800);

    // leap days are dates in leap years only
    EXPECT_EQ(parse_epoch("2000-02-29"), y2k + 59 * 86400);

    // trailing text, nonzero fractions, out-of-range fields and dates that
    // don't exist are not accepted
    for (const char* text : {"not a date", "2000-01-01 00:00:00 garbage", "2000-01-01 00:00:00.5",
                             "2000-13-01", "2000-01-01 25:00", "", "2001-02-29", "2000-02-30", "2000-04-31",
                             "2000-01-01 00:00+24:00", "2000-01-01 00:00-05:60", "02/30/2000 00:00:00",
                             "01/01/1970 garbage"}) {
        EXPECT_THROW(parse_epoch(text), std::runtime_error) << "'" << text << "'";
    }
}
