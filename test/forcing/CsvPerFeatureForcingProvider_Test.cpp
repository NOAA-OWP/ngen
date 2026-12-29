#include <algorithm>
#include <vector>
#include <fstream>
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

    /** Where a case needing a file of its own writes it; removed again in TearDown. */
    std::string own_file;

    typedef struct tm time_type;

    std::shared_ptr<time_type> start_date_time;

    std::shared_ptr<time_type> end_date_time;

};


void CsvPerFeatureForcingProviderTest::SetUp() {
    init_unit_system();
    setupForcing();
}


void CsvPerFeatureForcingProviderTest::TearDown() {
    if (!own_file.empty()) std::remove(own_file.c_str());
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


/**
 * A column's units are reported where its header states them, and reported as none where it
 * states nothing -- whether it brackets nothing at all or brackets only space.
 *
 * @ref data_access::DataProvider::units_of reserves nullopt for having nothing to report,
 * which is not the same as reporting that a value is dimensionless. A header that brackets no
 * units says nothing about what its column is in; so does one bracketing a space, which the
 * parse carries through as the units it found. Both are the file saying nothing, and a column
 * the file is silent about is reported the same way whichever shape that silence took.
 *
 * Written here rather than read from a fixture: the fixture forcing files all spell names the
 * framework knows, and a known name supplies units of its own whether or not the header does,
 * so none of them can pose the question.
 */
TEST_F(CsvPerFeatureForcingProviderTest, UnitsAreReportedOnlyWhereTheHeaderStatesThem)
{
    own_file = ::testing::TempDir() + "csv_per_feature_units_of.csv";
    {
        std::ofstream out(own_file);
        out << "time,stated [m],unstated,blank [ ]\n";
        for (int hour = 0; hour < 3; ++hour)
            out << "2015-12-01 0" << hour << ":00:00,1.0,2.0,3.0\n";
    }

    const CsvPerFeatureForcingProvider provider(forcing_params(
        own_file, "CsvPerFeature", "2015-12-01 00:00:00", "2015-12-01 02:00:00"));

    // All three are columns of this file, so each one is a variable it knows -- what differs
    // is only whether the header said what the column is in.
    const auto& varnames = provider.get_available_variable_names();
    for (const auto& name : {"stated", "unstated", "blank"})
        ASSERT_NE(std::find(varnames.begin(), varnames.end(), name), varnames.end())
            << "'" << name << "' is not a variable of this file, so it poses no question";

    const auto stated = provider.units_of("stated");
    ASSERT_TRUE(stated.has_value()) << "a header stating units reported none";
    EXPECT_EQ(*stated, "m");

    const auto unstated = provider.units_of("unstated");
    EXPECT_FALSE(unstated.has_value())
        << "a header bracketing no units reported units of '" << *unstated << "'";

    const auto blank = provider.units_of("blank");
    EXPECT_FALSE(blank.has_value())
        << "a header bracketing only space reported units of '" << *blank << "'";
}
