#include <vector>
#include "gtest/gtest.h"
#include <chrono>
#include "Simulation_Time.hpp"
#include "CsvPerFeatureForcingProvider.hpp"
#include "FileChecker.h"
#include <memory>
#include <vector>
#include <string>
#include <unistd.h>
#include <stdio.h>
#include <limits.h>
#include <ctime>
#include <time.h>

using namespace std::chrono_literals;

class CsvPerFeatureForcingProviderTest : public ::testing::Test {

    protected:

    void SetUp() override;

    void TearDown() override;

    void setupForcing();

    std::shared_ptr<CsvPerFeatureForcingProvider> Forcing_Object;
    std::shared_ptr<CsvPerFeatureForcingProvider> Forcing_Object_2;
    std::shared_ptr<CsvPerFeatureForcingProvider> Forcing_Object_3; // explicit units

    typedef struct tm time_type;

    std::shared_ptr<time_type> start_date_time;

    std::shared_ptr<time_type> end_date_time;

};


void CsvPerFeatureForcingProviderTest::SetUp() {
    init_unit_system();
    setupForcing();
}


void CsvPerFeatureForcingProviderTest::TearDown() {
}


//Construct a forcing object
void CsvPerFeatureForcingProviderTest::setupForcing()
{
    using std::chrono::sys_days;

    std::vector<std::string> forcing_file_names = { 
        "test/data/forcing/cat-10_2015-12-01 00_00_00_2015-12-30 23_00_00.csv",
        "../test/data/forcing/cat-10_2015-12-01 00_00_00_2015-12-30 23_00_00.csv",
        "../../test/data/forcing/cat-10_2015-12-01 00_00_00_2015-12-30 23_00_00.csv"
        };
    std::string forcing_file_name = utils::FileChecker::find_first_readable(forcing_file_names);

    const Simulation_Time period(sys_days{2015y/12/14} + 21h, sys_days{2015y/12/30} + 23h, 1h);
    forcing_params forcing_p(forcing_file_name, "CsvPerFeature", period.get_start_epoch_time(), period.get_end_epoch_time());

    Forcing_Object = std::make_shared<CsvPerFeatureForcingProvider>(forcing_p);

    forcing_file_names = { 
        "test/data/forcing/cat-27115-nwm-aorc-variant-derived-format.csv",
        "../test/data/forcing/cat-27115-nwm-aorc-variant-derived-format.csv",
        "../../test/data/forcing/cat-27115-nwm-aorc-variant-derived-format.csv"
        };
    forcing_file_name = utils::FileChecker::find_first_readable(forcing_file_names);

    const Simulation_Time variant_period(sys_days{2015y/12/1}, sys_days{2015y/12/5} + 2h, 1h);
    forcing_params forcing_p_2(forcing_file_name, "CsvPerFeature", variant_period.get_start_epoch_time(), variant_period.get_end_epoch_time());

    Forcing_Object_2 = std::make_shared<CsvPerFeatureForcingProvider>(forcing_p_2);

    forcing_file_names = { 
        "test/data/forcing/cat-27115-nwm-aorc-variant-derived-format-units.csv",
        "../test/data/forcing/cat-27115-nwm-aorc-variant-derived-format-units.csv",
        "../../test/data/forcing/cat-27115-nwm-aorc-variant-derived-format-units.csv"
    };
    forcing_file_name = utils::FileChecker::find_first_readable(forcing_file_names);

    forcing_params forcing_p_3(forcing_file_name, "CsvPerFeature", variant_period.get_start_epoch_time(), variant_period.get_end_epoch_time());

    Forcing_Object_3 = std::make_shared<CsvPerFeatureForcingProvider>(forcing_p_3);
}

///Test AORC Forcing Object
TEST_F(CsvPerFeatureForcingProviderTest, TestForcingDataRead)
{
    double current_precipitation;

    time_t begin = Forcing_Object->get_data_start_time();

    int current_day_of_year;
    int i = 65;
    time_t t = begin+(i*3600);
    std::cerr << std::ctime(&t) << std::endl;

    current_precipitation = Forcing_Object->get_value(CatchmentAggrDataSelector("", CSDMS_STD_NAME_LIQUID_EQ_PRECIP_RATE, begin+(i*3600), 3600, "mm/s"), data_access::SUM);

    EXPECT_NEAR(current_precipitation, 7.9999999999999996e-07, 0.00000005);

    double temp_k = Forcing_Object->get_value(CatchmentAggrDataSelector("", CSDMS_STD_NAME_SURFACE_TEMP, begin+(i*3600), 3600, "K"), data_access::MEAN);

    EXPECT_NEAR(temp_k, 286.9, 0.00001);

    int current_epoch;

    i = 387;
    current_precipitation = Forcing_Object->get_value(CatchmentAggrDataSelector("", CSDMS_STD_NAME_LIQUID_EQ_PRECIP_RATE, begin+(i*3600), 3600, "mm/s"), data_access::SUM);

    EXPECT_NEAR(current_precipitation, 6.9999999999999996e-07, 0.00000005);

    //Check exceeding the forcing range to retrieve the last forcing precipation rate
    i = 388;
    current_precipitation = Forcing_Object->get_value(CatchmentAggrDataSelector("", CSDMS_STD_NAME_LIQUID_EQ_PRECIP_RATE, begin+(i*3600), 3600, "mm/s"), data_access::SUM);

    EXPECT_NEAR(current_precipitation, 6.9999999999999996e-07, 0.00000005);
}

TEST_F(CsvPerFeatureForcingProviderTest, TestForcingDataReadAltFormat)
{
    double current_precipitation;

    time_t begin = Forcing_Object_2->get_data_start_time();

    int current_day_of_year;
    int i = 8;
    time_t t = begin+(i*3600);
    std::cerr << std::ctime(&t) << std::endl;

    current_precipitation = Forcing_Object_2->get_value(CatchmentAggrDataSelector("", CSDMS_STD_NAME_LIQUID_EQ_PRECIP_RATE, begin+(i*3600), 3600, "mm/s"), data_access::SUM);

    EXPECT_NEAR(current_precipitation, 0.00032685, 0.00000001);

    double temp_k = Forcing_Object_2->get_value(CatchmentAggrDataSelector("", CSDMS_STD_NAME_SURFACE_TEMP, begin+(i*3600), 3600, "K"), data_access::MEAN);

    EXPECT_NEAR(temp_k, 265.77, 0.00001);

    int current_epoch;

    i = 34;
    current_precipitation = Forcing_Object_2->get_value(CatchmentAggrDataSelector("", CSDMS_STD_NAME_LIQUID_EQ_PRECIP_RATE, begin+(i*3600), 3600, "mm/s"), data_access::SUM);

    EXPECT_NEAR(current_precipitation, 0.00013539, 0.00000001);

}


TEST_F(CsvPerFeatureForcingProviderTest, TestForcingDataUnitConversion)
{
    double current_precipitation;

    time_t begin = Forcing_Object->get_data_start_time();

    int current_day_of_year;
    int i = 65;
    time_t t = begin+(i*3600);
    std::cerr << std::ctime(&t) << std::endl;

    current_precipitation = Forcing_Object->get_value(CatchmentAggrDataSelector("", CSDMS_STD_NAME_LIQUID_EQ_PRECIP_RATE, begin+(i*3600), 3600, "mm/s"), data_access::SUM);

    EXPECT_NEAR(current_precipitation, 7.9999999999999996e-07, 0.00000005);

    double temp_f = Forcing_Object->get_value(CatchmentAggrDataSelector("", CSDMS_STD_NAME_SURFACE_TEMP, begin+(i*3600), 3600, "degF"), data_access::MEAN);

    EXPECT_NEAR(temp_f, 56.749989014, 0.00001);

}

///Test AORC Forcing Object
TEST_F(CsvPerFeatureForcingProviderTest, TestGetAvailableForcingOutputs)
{
    auto afos = Forcing_Object->get_available_variable_names();
    EXPECT_EQ(afos.size(), 18);
    EXPECT_TRUE(std::find(afos.begin(), afos.end(), "DLWRF_surface") != afos.end());
    EXPECT_TRUE(std::find(afos.begin(), afos.end(), CSDMS_STD_NAME_SOLAR_LONGWAVE) != afos.end());

}

///Test CSV Units Parsing
TEST_F(CsvPerFeatureForcingProviderTest, TestForcingUnitHeaderParsing)
{
    const time_t t = Forcing_Object_3->get_data_start_time() + (8 * 3600);
    const auto& varnames = this->Forcing_Object_3->get_available_variable_names();
    const std::vector<std::tuple<std::string, std::string, std::string>>& expected = {
        {"RAINRATE", "mm s^-1", "cm min^-1"},
        {"T2D", "K", "degC"},
        {"Q2D", "kg kg-1", "g kg-1"},
        {"U2D", "m s-1", "cm s-1"},
        {"V2D", "m/s", "cm s-1"},
        {"TEST", "kg", "g"},
    };

    for (auto ite = expected.begin(); ite != expected.end(); ite++) {
        const auto expected_name = std::get<0>(*ite);
        const auto expected_in_units = std::get<1>(*ite);
        const auto expected_out_units = std::get<2>(*ite);

        const double in_value = this->Forcing_Object_3->get_value(
            CatchmentAggrDataSelector("", expected_name, t, 3600, expected_in_units),
            data_access::SUM
        );
    
        const double out_value = this->Forcing_Object_3->get_value(
            CatchmentAggrDataSelector("", expected_name, t, 3600, expected_out_units),
            data_access::SUM
        );

        // make sure each expected column name is within varnames
        EXPECT_NE(std::find(varnames.begin(), varnames.end(), expected_name), varnames.end());

        // make sure units are correctly mapped
        EXPECT_NE(in_value, out_value);
    }
}

TEST_F(CsvPerFeatureForcingProviderTest, TestForcingUnitHeaderNonParsing)
{
    const time_t t = Forcing_Object_3->get_data_start_time() + (8 * 3600);
    const auto& varnames = this->Forcing_Object_3->get_available_variable_names();
    const std::vector<std::tuple<std::string, std::string, std::string>>& expected = {
        {"PSFC[Pa)", "Pa", "bar"},
        {"SWDOWN(W m-2]", "W m-2", "langley"},
        {"LWDOWN [alt]", "W m-2", "langley"}
    };

    for (auto ite = expected.begin(); ite != expected.end(); ite++) {
        const auto expected_name = std::get<0>(*ite);
        const auto expected_in_units = std::get<1>(*ite);
        const auto expected_out_units = std::get<2>(*ite);

        double in_value;
        double out_value;

        try {
            in_value = this->Forcing_Object_3->get_value(
                                                          CatchmentAggrDataSelector("", expected_name, t, 3600, expected_in_units),
                                                          data_access::SUM
                                                          );
        } catch (UnitsHelper::unit_conversion_exception const& uce) {
            in_value = uce.unconverted_values[0];
        }

        try {
            out_value = this->Forcing_Object_3->get_value(
                                                           CatchmentAggrDataSelector("", expected_name, t, 3600, expected_out_units),
                                                           data_access::SUM
                                                           );
        } catch (UnitsHelper::unit_conversion_exception const& uce) {
            out_value = uce.unconverted_values[0];
        }

        // make sure each expected column name is within varnames
        EXPECT_NE(std::find(varnames.begin(), varnames.end(), expected_name), varnames.end());
        
        // conversion is not expected, since there is no mapping
        EXPECT_EQ(in_value, out_value);
    }
}

class CsvForcingTimestampTest : public ::testing::Test {
protected:
    char path[64] = "/tmp/ngen-forcing-XXXXXX";

    void SetUp() override {
        int fd = mkstemp(path);
        ASSERT_NE(fd, -1);
        close(fd);
    }

    void TearDown() override { std::remove(path); }
};

TEST_F(CsvForcingTimestampTest, AppliesUtcOffsetBeforeSelectingRows)
{
    std::ofstream(path) << "Time,rain\n"
                        << "1970-01-01 00:00:00,1\n"
                        << "1970-01-01T03:00:00+02:00,2\n"
                        << "1970-01-01 02:00:00,3\n";
    CsvPerFeatureForcingProvider provider(forcing_params(path, "CsvPerFeature", 0, 7200));
    EXPECT_EQ(provider.record_duration(), 3600);
}

TEST_F(CsvForcingTimestampTest, RejectsImpossibleDatesWithLocation)
{
    std::ofstream(path) << "Time,rain\n1970-01-01 00:00:00,1\n1970-02-30 00:00:00,2\n";
    try {
        CsvPerFeatureForcingProvider provider(forcing_params(path, "CsvPerFeature", 0, 3600));
        FAIL() << "Expected invalid date to be rejected";
    } catch (const std::runtime_error& e) {
        std::string message = e.what();
        EXPECT_NE(message.find(path), std::string::npos);
        EXPECT_NE(message.find("row 2"), std::string::npos);
        EXPECT_NE(message.find("1970-02-30"), std::string::npos);
    }
}

TEST_F(CsvForcingTimestampTest, RejectsMissingTimeColumnBeforeReadingIt)
{
    std::ofstream(path) << "rain,Time\n1,1970-01-01 00:00:00\n2\n";
    EXPECT_THROW(CsvPerFeatureForcingProvider(forcing_params(path, "CsvPerFeature", 0, 3600)),
                 std::runtime_error);
}

TEST_F(CsvForcingTimestampTest, RejectsIrregularTimes)
{
    for (const auto& [rows, record] : std::vector<std::pair<std::string, int>>{
            {"1970-01-01 02:00:00,2\n1970-01-01 01:00:00,1\n", 3},
            {"1970-01-01T01:00:00+01:00,0\n", 2},
            {"1970-01-01 02:00:00,2\n1970-01-01 03:00:00,3\n", 3}}) {
        SCOPED_TRACE(rows);
        std::ofstream(path) << "Time,rain\n1970-01-01 00:00:00,0\n" << rows;
        try {
            CsvPerFeatureForcingProvider provider(forcing_params(path, "CsvPerFeature", 0, 10800));
            FAIL() << "Expected the reader to reject the time sequence";
        } catch (const std::runtime_error& e) {
            const std::string message = e.what();
            EXPECT_NE(message.find(path), std::string::npos);
            EXPECT_NE(message.find("record " + std::to_string(record)), std::string::npos);
        }
    }
}

TEST_F(CsvForcingTimestampTest, SelectsHalfHourlyRecordsByTime)
{
    std::ofstream(path) << "Time,precip_rate\n1970-01-01 00:00:00,0\n"
                        << "1970-01-01T01:30:00+01:00,0\n1970-01-01 01:00:00,10\n";
    CsvPerFeatureForcingProvider csv(forcing_params(path, "CsvPerFeature", 0, 3600));
    EXPECT_EQ(csv.record_duration(), 1800);
    EXPECT_EQ(csv.get_ts_index_for_time(3600), 2);
    EXPECT_DOUBLE_EQ(csv.get_value({"", CSDMS_STD_NAME_LIQUID_EQ_PRECIP_RATE, 3600, 1800, "mm s^-1"},
                                   data_access::SUM), 10);
}

TEST_F(CsvForcingTimestampTest, StartsInsideATwoHourRecord)
{
    std::ofstream(path) << "Time,T2D\n1970-01-01 00:00:00,260\n1970-01-01 02:00:00,290\n";
    CsvPerFeatureForcingProvider csv(forcing_params(path, "CsvPerFeature", 5400, 7200));
    EXPECT_EQ(csv.record_duration(), 7200);
    // From 01:30 to 02:15, use 30 minutes of the first record and 15 of the second.
    EXPECT_DOUBLE_EQ(csv.get_value({"", "T2D", 5400, 2700, "K"}, data_access::MEAN), 270);
}

TEST_F(CsvForcingTimestampTest, ShortFileProvidesOnlyCoveredSteps)
{
    std::ofstream(path) << "Time,T2D\n1970-01-01 00:00:00,260\n";
    CsvPerFeatureForcingProvider csv(forcing_params(path, "CsvPerFeature", 0, 3600));
    EXPECT_EQ(csv.record_duration(), 3600);
    EXPECT_DOUBLE_EQ(csv.get_value({"", "T2D", 0, 3600, "K"}, data_access::MEAN), 260);
    EXPECT_THROW(csv.get_value({"", "T2D", 1800, 3600, "K"}, data_access::MEAN), std::out_of_range);
    EXPECT_THROW(csv.get_value({"", "T2D", 3600, 3600, "K"}, data_access::MEAN), std::out_of_range);
}
