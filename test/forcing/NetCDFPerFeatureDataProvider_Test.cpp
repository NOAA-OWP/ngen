#include <NGenConfig.h>

#if NGEN_WITH_NETCDF
#include <algorithm>
#include <vector>
#include <netcdf>
#include "gtest/gtest.h"
#include <chrono>
#include "simulation_time/Simulation_Time.hpp"
#include "test_temp_paths.hpp"
#include "NetCDFPerFeatureDataProvider.hpp"
#include "FileChecker.h"
#include <memory>
#include <optional>
#include <vector>
#include <string>
#include <unistd.h>
#include <stdio.h>
#include <limits.h>
#include <ctime>
#include <time.h>


using data_access::NetCDFPerFeatureDataProvider;
using namespace std::chrono_literals;

class NetCDFPerFeatureDataProviderTest : public ::testing::Test {

    protected:

    void SetUp() override;

    void TearDown() override;

    void setupForcing();

    std::string forcing_file_name;
    std::unique_ptr<forcing_params> forcing_p;
};

void NetCDFPerFeatureDataProviderTest::SetUp() {
    setupForcing();
}


void NetCDFPerFeatureDataProviderTest::TearDown() 
{

}

//Construct a forcing object
void NetCDFPerFeatureDataProviderTest::setupForcing()
{
    std::vector<std::string> forcing_file_names = { 
        "data/forcing/cats-27_52_67-2015_12_01-2015_12_30.nc",
        "../data/forcing/cats-27_52_67-2015_12_01-2015_12_30.nc",
        "../../data/forcing/cats-27_52_67-2015_12_01-2015_12_30.nc"
        };
    forcing_file_name = utils::FileChecker::find_first_readable(forcing_file_names);

    const Simulation_Time period(std::chrono::sys_days{2015y/12/1}, std::chrono::sys_days{2015y/12/30} + 23h, 1h);
    forcing_p = std::make_unique<forcing_params>(forcing_file_name, "NetCDF", period.get_start_epoch_time(), period.get_end_epoch_time());
}

///Test AORC Forcing Object
TEST_F(NetCDFPerFeatureDataProviderTest, TestForcingDataReadUsingIds)
{
    std::vector<std::string> ids = {"cat-27", "cat-52", "cat-67"};

    NetCDFPerFeatureDataProvider nc_provider(forcing_file_name, forcing_p->simulation_start_t, forcing_p->simulation_end_t);
    for(const std::string& id: ids){
        nc_provider.hint_shared_provider_id(id);
    }

    auto start_time = nc_provider.get_data_start_time();
    auto duration = nc_provider.record_duration();

    double tol = 0.00002;
    std::array<double, 3> expected = {285.8, 285.9, 285.7};
    size_t i = 0;
    // read exactly one time step correctly aligned
    for (const double expect: expected){
        double result = nc_provider.get_value(CatchmentAggrDataSelector(ids[i], CSDMS_STD_NAME_SURFACE_TEMP, start_time, duration, "K"), data_access::MEAN);
        EXPECT_NEAR(result, expect, tol);
        i++;
    }

    ASSERT_EQ(ids, nc_provider.get_ids());
}

TEST_F(NetCDFPerFeatureDataProviderTest, TestForcingDataReadUsingIdsIsNotReverse)
{
    std::vector<std::string> ids = {"cat-27", "cat-52", "cat-67"};
    auto rev = ids;
    std::reverse(rev.begin(), rev.end());

    NetCDFPerFeatureDataProvider nc_provider(forcing_file_name, forcing_p->simulation_start_t, forcing_p->simulation_end_t);
    for(const std::string& id: ids){
        nc_provider.hint_shared_provider_id(id);
    }

    auto start_time = nc_provider.get_data_start_time();
    auto duration = nc_provider.record_duration();

    double tol = 0.00002;
    std::array<double, 3> expected = {285.8, 285.9, 285.7};
    size_t i = 0;
    // read exactly one time step correctly aligned
    for (const double expect: expected){
        double result = nc_provider.get_value(CatchmentAggrDataSelector(ids[i], CSDMS_STD_NAME_SURFACE_TEMP, start_time, duration, "K"), data_access::MEAN);
        EXPECT_NEAR(result, expect, tol);
        i++;
    }
    auto ids_out = nc_provider.get_ids();
    ASSERT_NE(rev, ids_out);
    ASSERT_EQ(ids, ids_out);
}

TEST_F(NetCDFPerFeatureDataProviderTest, TestForcingDataReadUsingIdsSingle)
{
    std::vector<std::string> ids = {"cat-52"};
    NetCDFPerFeatureDataProvider nc_provider(forcing_file_name, forcing_p->simulation_start_t, forcing_p->simulation_end_t);
    nc_provider.hint_shared_provider_id(ids[0]);

    auto start_time = nc_provider.get_data_start_time();
    auto duration = nc_provider.record_duration();

    double tol = 0.00002;
    double value = nc_provider.get_value(CatchmentAggrDataSelector(ids[0], CSDMS_STD_NAME_SURFACE_TEMP, start_time, duration, "K"), data_access::MEAN);
    EXPECT_NEAR(value, 285.9, tol);
    ASSERT_EQ(ids, nc_provider.get_ids());
}

TEST_F(NetCDFPerFeatureDataProviderTest, TestForcingDataReadSpan)
{
    std::vector<std::string> ids = {"cat-52", "cat-67"};
    NetCDFPerFeatureDataProvider nc_provider(forcing_file_name, forcing_p->simulation_start_t, forcing_p->simulation_end_t);
    for (const std::string& id: ids){
        nc_provider.hint_shared_provider_id(id);
    }

    auto start_time = nc_provider.get_data_start_time();
    auto duration = nc_provider.record_duration();

    double tol = 0.00002;
    std::array<double, 2> expected = {285.9, 285.7};
    size_t i = 0;
    // read exactly one time step correctly aligned
    for (const double expect: expected){
        double result = nc_provider.get_value(CatchmentAggrDataSelector(ids[i], CSDMS_STD_NAME_SURFACE_TEMP, start_time, duration, "K"), data_access::MEAN);
        EXPECT_NEAR(result, expect, tol);
        i++;
    }
    ASSERT_EQ(ids, nc_provider.get_ids());
}

TEST_F(NetCDFPerFeatureDataProviderTest, TestForcingDataReadMultiSpan)
{
    std::vector<std::string> ids = {"cat-27", "cat-67"};
    NetCDFPerFeatureDataProvider nc_provider(forcing_file_name, forcing_p->simulation_start_t, forcing_p->simulation_end_t);
    for (const std::string& id: ids){
        nc_provider.hint_shared_provider_id(id);
    }

    auto start_time = nc_provider.get_data_start_time();
    auto duration = nc_provider.record_duration();

    double tol = 0.00002;
    std::array<double, 2> expected = {285.8, 285.7};
    size_t i = 0;
    // read exactly one time step correctly aligned
    for (const double expect: expected){
        double result = nc_provider.get_value(CatchmentAggrDataSelector(ids[i], CSDMS_STD_NAME_SURFACE_TEMP, start_time, duration, "K"), data_access::MEAN);
        EXPECT_NEAR(result, expect, tol);
        i++;
    }
    ASSERT_EQ(ids, nc_provider.get_ids());
}

// Hints matching no id in the file fail on every read, and leave the
// provider able to apply hints that do match once they are added
TEST_F(NetCDFPerFeatureDataProviderTest, TestForcingDataReadUnmatchedHints)
{
    NetCDFPerFeatureDataProvider nc_provider(forcing_file_name, forcing_p->simulation_start_t, forcing_p->simulation_end_t);
    nc_provider.hint_shared_provider_id("cat-999");

    auto start_time = nc_provider.get_data_start_time();
    auto duration = nc_provider.record_duration();
    CatchmentAggrDataSelector selector("cat-52", CSDMS_STD_NAME_SURFACE_TEMP, start_time, duration, "K");

    EXPECT_THROW(nc_provider.get_value(selector, data_access::MEAN), std::runtime_error);
    EXPECT_THROW(nc_provider.get_value(selector, data_access::MEAN), std::runtime_error);

    nc_provider.hint_shared_provider_id("cat-52");

    double tol = 0.00002;
    EXPECT_NEAR(nc_provider.get_value(selector, data_access::MEAN), 285.9, tol);
    ASSERT_EQ(std::vector<std::string>{"cat-52"}, nc_provider.get_ids());
}

///Test AORC Forcing Object
TEST_F(NetCDFPerFeatureDataProviderTest, TestForcingDataRead)
{
    NetCDFPerFeatureDataProvider nc_provider(forcing_file_name, forcing_p->simulation_start_t, forcing_p->simulation_end_t);

    // check to see that the variable "T2D" exists
    auto var_names = nc_provider.get_available_variable_names();
    auto pos = std::find(var_names.begin(), var_names.end(), CSDMS_STD_NAME_SURFACE_TEMP);
    if ( pos != var_names.end() )
    {
        //std::cout << "Found variable "<<CSDMS_STD_NAME_SURFACE_TEMP<<"\n";
    }
    else
    {
        //std::cout << "The variable "<<CSDMS_STD_NAME_SURFACE_TEMP<<" is missing\n";
        FAIL();
    }

    auto start_time = nc_provider.get_data_start_time();
    auto ids = nc_provider.get_ids();
    auto duration = nc_provider.record_duration();

    //std::cout << "Checking values in catchment "<<ids[0]<<" at time "<<start_time<<" with duration "<<duration<<"..."<<std::endl;

    // read exactly one time step correctly aligned
    double val1 = nc_provider.get_value(CatchmentAggrDataSelector(ids[0], CSDMS_STD_NAME_SURFACE_TEMP, start_time, duration, "K"), data_access::MEAN);

    //double tol = 0.00000612;
    double tol = 0.00002;

    EXPECT_NEAR(val1, 285.8, tol);

    // read 1/2 of a time step correctly aligned
    double val2 = nc_provider.get_value(CatchmentAggrDataSelector(ids[0], CSDMS_STD_NAME_SURFACE_TEMP, start_time, duration / 2, "K"), data_access::MEAN);

    EXPECT_NEAR(val2, 285.8, tol);

    // read 4 time steps correctly aligned
    double val3 = nc_provider.get_value(CatchmentAggrDataSelector(ids[0], CSDMS_STD_NAME_SURFACE_TEMP, start_time, duration * 4, "K"), data_access::MEAN);

    EXPECT_NEAR(val3, 284.95, tol);

    // read exactly one time step correctly aligned but with a incorrect variable
    EXPECT_THROW(
        double val4 = nc_provider.get_value(CatchmentAggrDataSelector(ids[0], "T3D", start_time, duration, "K"), data_access::MEAN);,
        std::runtime_error);

}

/**
 * A variable the file gives no units for is reported as having none, while one the file or the
 * framework gives units for is reported with them.
 *
 * A variable carries a `units` attribute or it does not; where it does not, a name the
 * framework knows supplies units in its place, and a name it does not know is left with none.
 * @ref data_access::DataProvider::units_of reserves nullopt for having nothing to report,
 * which is not the same as reporting that a value is dimensionless, so a variable in the third
 * case answers nullopt rather than an empty units string.
 *
 * `ids` is such a variable here: held and listed among the available names like any other,
 * with neither a `units` attribute nor a name the framework knows.
 */
TEST_F(NetCDFPerFeatureDataProviderTest, UnitsAreReportedOnlyWhereThereAreUnits)
{
    NetCDFPerFeatureDataProvider nc_provider(forcing_file_name, forcing_p->simulation_start_t, forcing_p->simulation_end_t);

    const auto known = nc_provider.units_of(CSDMS_STD_NAME_SURFACE_TEMP);
    ASSERT_TRUE(known.has_value()) << "a variable with units reported none";
    EXPECT_EQ(*known, "K");

    const auto names = nc_provider.get_available_variable_names();
    ASSERT_NE(std::find(names.begin(), names.end(), "ids"), names.end())
        << "'ids' is not a variable of this file, so it does not pose the question";

    const auto absent = nc_provider.units_of("ids");
    EXPECT_FALSE(absent.has_value())
        << "a variable with no units reported units of '" << *absent << "'";
}

// Regression tests for the paged value cache in get_value().
// Files are generated on the fly so the time dimension size and the NetCDF
// chunking (which determines the cache line size) can be controlled exactly.
class NetCDFCacheLayoutTest : public ::testing::Test {
  protected:
    static double cellValue(std::size_t cat, std::size_t t) {
        return 100.0 * cat + t;
    }

    struct ForcingVar {
        std::string name;
        std::string units;
        double offset;
    };

    // Creates a forcing file with one variable "temp" (units K); see below
    std::string makeForcing(const std::string& name, std::size_t n_cats, std::size_t n_times, std::size_t time_chunk, double offset = 0) {
        return makeForcing(name, n_cats, n_times, time_chunk, {{"temp", "K", offset}});
    }

    // Creates a forcing file with n_cats catchments ("cat-0".."cat-N"), n_times
    // hourly timesteps starting at kStartEpoch, and each of vars holding
    // cellValue(cat, t) + its offset. time_chunk == 0 leaves the variables contiguous.
    std::string makeForcing(const std::string& name, std::size_t n_cats, std::size_t n_times, std::size_t time_chunk, const std::vector<ForcingVar>& vars) {
        std::string path = ngen::test::test_temp_path(name).string();

        netCDF::NcFile out(path, netCDF::NcFile::replace, netCDF::NcFile::nc4);
        auto cat_dim = out.addDim("catchment-id", n_cats);
        auto time_dim = out.addDim("time", n_times);
        std::vector<netCDF::NcDim> dims = {cat_dim, time_dim};

        std::vector<std::string> id_strs;
        std::vector<const char*> id_ptrs;
        for (std::size_t i = 0; i < n_cats; ++i) {
            id_strs.push_back("cat-" + std::to_string(i));
        }
        for (const auto& s : id_strs) {
            id_ptrs.push_back(s.c_str());
        }
        auto ids_var = out.addVar("ids", netCDF::ncString, cat_dim);
        ids_var.putVar(id_ptrs.data());

        auto time_var = out.addVar("Time", netCDF::ncDouble, dims);
        time_var.putAtt("units", "seconds since 1970-01-01 00:00:00");
        std::vector<double> times(n_cats * n_times);
        for (std::size_t i = 0; i < n_cats; ++i) {
            for (std::size_t t = 0; t < n_times; ++t) {
                times[i * n_times + t] = kStartEpoch + t * kStride;
            }
        }
        time_var.putVar(times.data());

        for (const auto& v : vars) {
            auto var = out.addVar(v.name, netCDF::ncDouble, dims);
            var.putAtt("units", v.units);
            if (time_chunk > 0) {
                std::vector<std::size_t> chunk_sizes = {n_cats, time_chunk};
                var.setChunking(netCDF::NcVar::nc_CHUNKED, chunk_sizes);
            }
            std::vector<double> vals(n_cats * n_times);
            for (std::size_t i = 0; i < n_cats; ++i) {
                for (std::size_t t = 0; t < n_times; ++t) {
                    vals[i * n_times + t] = cellValue(i, t) + v.offset;
                }
            }
            var.putVar(vals.data());
        }

        return path;
    }

    static double readStep(NetCDFPerFeatureDataProvider& p, std::size_t cat, std::size_t t,
                           const std::string& var = "temp", const std::string& units = "K") {
        CatchmentAggrDataSelector sel("cat-" + std::to_string(cat), var,
                                      kStartEpoch + t * kStride, kStride, units);
        return p.get_value(sel, data_access::MEAN);
    }

    static constexpr time_t kStartEpoch = 1500000000;
    static constexpr time_t kStride = 3600;
};

// A file with fewer timesteps than the default cache line size (24) produces a
// single page whose line length is the whole time dimension.
TEST_F(NetCDFCacheLayoutTest, SinglePageShorterThanCacheLine)
{
    const std::size_t n_cats = 3, n_times = 10;
    auto path = makeForcing("nc_cache_single_page.nc", n_cats, n_times, 0);
    NetCDFPerFeatureDataProvider provider(path, kStartEpoch, kStartEpoch + n_times * kStride);

    for (std::size_t cat = 0; cat < n_cats; ++cat) {
        for (std::size_t t = 0; t < n_times; ++t) {
            EXPECT_DOUBLE_EQ(readStep(provider, cat, t), cellValue(cat, t))
                << "cat=" << cat << " t=" << t;
        }
    }

    // whole-range aggregate read within the single page
    CatchmentAggrDataSelector all("cat-1", "temp", kStartEpoch, n_times * kStride, "K");
    double expected_sum = 0;
    for (std::size_t t = 0; t < n_times; ++t) {
        expected_sum += cellValue(1, t);
    }
    EXPECT_DOUBLE_EQ(provider.get_value(all, data_access::SUM), expected_sum);
}

// A time dimension not divisible by the cache line size leaves a shorter final
// page; per-catchment reads there must use the final page's row stride.
TEST_F(NetCDFCacheLayoutTest, PartialLastPageRead)
{
    const std::size_t n_cats = 3, n_times = 50, chunk = 24; // pages: 24, 24, 2
    auto path = makeForcing("nc_cache_partial_page.nc", n_cats, n_times, chunk);
    NetCDFPerFeatureDataProvider provider(path, kStartEpoch, kStartEpoch + n_times * kStride);

    for (std::size_t cat = 0; cat < n_cats; ++cat) {
        for (std::size_t t = 0; t < n_times; ++t) {
            EXPECT_DOUBLE_EQ(readStep(provider, cat, t), cellValue(cat, t))
                << "cat=" << cat << " t=" << t;
        }
    }
}

// Each read must come from the variable it names, whether by its name in
// the file or by the CSDMS name of a well-known field, with every
// variable's pages cached alongside the others'
TEST_F(NetCDFCacheLayoutTest, ReadsComeFromTheNamedVariable)
{
    const std::size_t n_cats = 3, n_times = 50, chunk = 24; // pages: 24, 24, 2
    // Not in name order, and T2D and PSFC are well-known fields
    const std::vector<ForcingVar> vars = {
        {"temp",   "K",       0},
        {"T2D",    "K",       1000},
        {"precip", "mm s^-1", 2000},
        {"PSFC",   "Pa",      3000},
    };
    auto path = makeForcing("nc_cache_variables.nc", n_cats, n_times, chunk, vars);
    NetCDFPerFeatureDataProvider provider(path, kStartEpoch, kStartEpoch + n_times * kStride);

    // The first reads of the well-known fields are by their CSDMS names
    EXPECT_DOUBLE_EQ(readStep(provider, 1, 0, CSDMS_STD_NAME_SURFACE_TEMP, "K"), cellValue(1, 0) + 1000);
    EXPECT_DOUBLE_EQ(readStep(provider, 1, 0, CSDMS_STD_NAME_SURFACE_AIR_PRESSURE, "Pa"), cellValue(1, 0) + 3000);

    for (std::size_t t = 0; t < n_times; ++t) {
        for (std::size_t cat = 0; cat < n_cats; ++cat) {
            for (const auto& v : vars) {
                EXPECT_DOUBLE_EQ(readStep(provider, cat, t, v.name, v.units), cellValue(cat, t) + v.offset)
                    << "var=" << v.name << " cat=" << cat << " t=" << t;
            }
        }
    }

    // and the CSDMS names read from pages cached by reads using the names in the file
    EXPECT_DOUBLE_EQ(readStep(provider, 2, n_times - 1, CSDMS_STD_NAME_SURFACE_TEMP, "K"), cellValue(2, n_times - 1) + 1000);
    EXPECT_DOUBLE_EQ(readStep(provider, 2, n_times - 1, CSDMS_STD_NAME_SURFACE_AIR_PRESSURE, "Pa"), cellValue(2, n_times - 1) + 3000);
}

// A provider constructed at the address of a destroyed one must read its
// own file, not pages the earlier provider's threads cached.
TEST_F(NetCDFCacheLayoutTest, ProviderAtReusedAddressReadsItsOwnData)
{
    const std::size_t n_cats = 3, n_times = 30, chunk = 24;
    auto first_path = makeForcing("nc_cache_reuse_first.nc", n_cats, n_times, chunk);
    auto second_path = makeForcing("nc_cache_reuse_second.nc", n_cats, n_times, chunk, 1000.0);

    std::optional<NetCDFPerFeatureDataProvider> provider;
    provider.emplace(first_path, kStartEpoch, kStartEpoch + n_times * kStride);
    const auto* first_address = &*provider;
    EXPECT_DOUBLE_EQ(readStep(*provider, 1, 3), cellValue(1, 3));
    provider.reset();

    provider.emplace(second_path, kStartEpoch, kStartEpoch + n_times * kStride);
    ASSERT_EQ(&*provider, first_address);
    EXPECT_DOUBLE_EQ(readStep(*provider, 1, 3), cellValue(1, 3) + 1000.0);
}

// A multi-timestep read whose range starts mid-page and crosses a page
// boundary must access every page the range spans.
TEST_F(NetCDFCacheLayoutTest, ReadStraddlesPageBoundary)
{
    const std::size_t n_cats = 3, n_times = 50, chunk = 24; // pages: 24, 24, 2
    auto path = makeForcing("nc_cache_straddle.nc", n_cats, n_times, chunk);
    NetCDFPerFeatureDataProvider provider(path, kStartEpoch, kStartEpoch + n_times * kStride);

    double tol = 1e-9;

    // timesteps 23..24 straddle the boundary between pages 0 and 1
    CatchmentAggrDataSelector two("cat-1", "temp", kStartEpoch + 23 * kStride, 2 * kStride, "K");
    EXPECT_NEAR(provider.get_value(two, data_access::MEAN),
                (cellValue(1, 23) + cellValue(1, 24)) / 2.0, tol);

    // timesteps 44..49 span page 1 and the partial final page
    CatchmentAggrDataSelector six("cat-2", "temp", kStartEpoch + 44 * kStride, 6 * kStride, "K");
    double expected_mean = 0;
    for (std::size_t t = 44; t < 50; ++t) {
        expected_mean += cellValue(2, t);
    }
    expected_mean /= 6.0;
    EXPECT_NEAR(provider.get_value(six, data_access::MEAN), expected_mean, tol);

    // the whole series spans all three pages
    CatchmentAggrDataSelector all("cat-0", "temp", kStartEpoch, n_times * kStride, "K");
    double expected_sum = 0;
    for (std::size_t t = 0; t < n_times; ++t) {
        expected_sum += cellValue(0, t);
    }
    EXPECT_NEAR(provider.get_value(all, data_access::SUM), expected_sum, tol);
}

// Each recognized time `units` token maps to the expected unit and scale factor,
// and a bare units string reports no reference epoch.
TEST(NetCDFTimeMetadata, InterpretTimeUnitsRecognized)
{
    using P = NetCDFPerFeatureDataProvider;
    struct Case { const char* str; P::TimeUnit unit; double scale; };
    const std::vector<Case> cases = {
        {"d",            P::TimeUnit::Days,         86400},
        {"day",          P::TimeUnit::Days,         86400},
        {"days",         P::TimeUnit::Days,         86400},
        {"h",            P::TimeUnit::Hours,        3600},
        {"hr",           P::TimeUnit::Hours,        3600},
        {"hour",         P::TimeUnit::Hours,        3600},
        {"hours",        P::TimeUnit::Hours,        3600},
        {"m",            P::TimeUnit::Minutes,      60},
        {"min",          P::TimeUnit::Minutes,      60},
        {"minute",       P::TimeUnit::Minutes,      60},
        {"minutes",      P::TimeUnit::Minutes,      60},
        {"s",            P::TimeUnit::Seconds,      1},
        {"sec",          P::TimeUnit::Seconds,      1},
        {"second",       P::TimeUnit::Seconds,      1},
        {"seconds",      P::TimeUnit::Seconds,      1},
        {"ms",           P::TimeUnit::Milliseconds, .001},
        {"milliseconds", P::TimeUnit::Milliseconds, .001},
        {"us",           P::TimeUnit::Microseconds, .000001},
        {"microseconds", P::TimeUnit::Microseconds, .000001},
        {"ns",           P::TimeUnit::Nanoseconds,  .000000001},
        {"nanoseconds",  P::TimeUnit::Nanoseconds,  .000000001},
    };
    for (const auto& c : cases) {
        auto info = P::interpret_time_units(c.str);
        ASSERT_TRUE(info.has_value()) << "expected to recognize unit '" << c.str << "'";
        EXPECT_EQ(info->unit, c.unit) << "unit mismatch for '" << c.str << "'";
        EXPECT_DOUBLE_EQ(info->scale_factor, c.scale) << "scale mismatch for '" << c.str << "'";
        EXPECT_FALSE(info->epoch_start_time.has_value()) << "bare units must not set an epoch for '" << c.str << "'";
    }
}

// Unrecognized or empty unit strings yield no value, so callers keep their defaults.
TEST(NetCDFTimeMetadata, InterpretTimeUnitsUnrecognized)
{
    using P = NetCDFPerFeatureDataProvider;
    EXPECT_FALSE(P::interpret_time_units("").has_value());
    EXPECT_FALSE(P::interpret_time_units("weeks").has_value());
    EXPECT_FALSE(P::interpret_time_units("fortnights").has_value());
}

// CF reference dates may omit the time of day or the seconds, use ISO 8601's
// 'T' separator, carry zero fractional seconds, and end in Z, UTC or an offset
// from UTC
TEST(NetCDFTimeMetadata, ParseEpoch)
{
    using P = NetCDFPerFeatureDataProvider;
    const std::time_t y2k = 946684800;
    for (const char* text : {
            "2000-01-01 00:00:00", "2000-01-01", "2000-01-01 00:00", "2000-01-01T00:00:00",
            "2000-01-01T00:00:00Z", "2000-01-01 00:00:00 UTC", "2000-01-01 00:00:00.0",
            "2000-01-01T00:00:00.000Z", " 2000-01-01 00:00:00 "}) {
        EXPECT_EQ(P::parse_epoch(text), y2k) << "'" << text << "'";
    }
    EXPECT_EQ(P::parse_epoch("2000-01-01 06:30"), y2k + 6 * 3600 + 30 * 60);
    EXPECT_EQ(P::parse_epoch("2000-01-01T06:30:15Z"), y2k + 6 * 3600 + 30 * 60 + 15);
    EXPECT_EQ(P::parse_epoch("2000-01-01 05:00:00+05:00"), y2k);
    EXPECT_EQ(P::parse_epoch("2000-01-01T00:00:00-0130"), y2k + 5400);
    EXPECT_EQ(P::parse_epoch("2000-01-01 00:00-23:59"), y2k + 23 * 3600 + 59 * 60);
    EXPECT_EQ(P::parse_epoch("2000-1-1 0:00"), y2k);

    // epoch_start attributes' dates, with two- or four-digit years
    EXPECT_EQ(P::parse_epoch("01/01/1970 00:00:00"), 0);
    EXPECT_EQ(P::parse_epoch("01/01/70 00:00:00"), 0);
    EXPECT_EQ(P::parse_epoch("1/1/2000"), y2k);
    EXPECT_EQ(P::parse_epoch("01/02/00 06:30"), y2k + 86400 + 6 * 3600 + 30 * 60);
    EXPECT_EQ(P::parse_epoch("10/06/2026 00:00:00"), 1791244800);

    // leap days are dates in leap years only
    EXPECT_EQ(P::parse_epoch("2000-02-29"), y2k + 59 * 86400);

    // trailing text, nonzero fractions, out-of-range fields and dates that
    // don't exist are not accepted
    for (const char* text : {"not a date", "2000-01-01 00:00:00 garbage", "2000-01-01 00:00:00.5",
                             "2000-13-01", "2000-01-01 25:00", "", "2001-02-29", "2000-02-30", "2000-04-31",
                             "2000-01-01 00:00+24:00", "2000-01-01 00:00-05:60", "02/30/2000 00:00:00",
                             "01/01/1970 garbage"}) {
        EXPECT_THROW(P::parse_epoch(text), std::runtime_error) << "'" << text << "'";
    }
}
#endif
