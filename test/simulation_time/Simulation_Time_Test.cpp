#include "gtest/gtest.h"
#include "Simulation_Time.hpp"
#include "realizations/config/time.hpp"
#include <chrono>
#include <memory>
#include <stdexcept>
#include <vector>
#include <string>
#include <unistd.h>
#include <stdio.h>
#include <limits.h>
#include <ctime>
#include <time.h>

using namespace std::chrono_literals;
using std::chrono::sys_days;
using std::chrono::system_clock;

class SimulationTimeTest : public ::testing::Test {

    protected:

    void SetUp() override;

    void TearDown() override;

    void setupSimulationTime();

    std::shared_ptr<Simulation_Time> Simulation_Time_Object1; //smart pointer to a Simulation_Time object

    typedef struct tm time_type;

    std::shared_ptr<time_type> start_date_time; //smart pointer to time struct

    std::shared_ptr<time_type> end_date_time; //smart pointer to time struct

};


void SimulationTimeTest::SetUp() {

    setupSimulationTime();
}

void SimulationTimeTest::TearDown() {
}


//Construct a simulation time object
void SimulationTimeTest::setupSimulationTime()
{

    simulation_time_params simulation_time_p("2015-12-14 21:00:00", "2015-12-30 23:00:00", 3600);

    Simulation_Time_Object1 = std::make_shared<Simulation_Time>(simulation_time_p);

}

///Test simulation time Object
TEST_F(SimulationTimeTest, TestSimulationTime)
{
    int total_output_times;

    total_output_times = Simulation_Time_Object1->get_total_output_times();

    EXPECT_EQ(387, total_output_times);

    for (int i = 0; i < 5; ++i) {
        Simulation_Time_Object1->advance_timestep();
    }

    std::string current_timestamp;
    current_timestamp = Simulation_Time_Object1->get_timestamp(5);

    std::string compare_timestamp = "2015-12-15 02:00:00";

    //EXPECT_TRUE(compare_timestamp == current_timestamp); 

    EXPECT_EQ(current_timestamp, compare_timestamp); 

}

/// Dates and times are read as UTC, whatever the system's timezone
TEST_F(SimulationTimeTest, TestParseSimulationTime)
{
    EXPECT_EQ(0, parse_simulation_time("1970-01-01 00:00:00"));
    EXPECT_EQ(system_clock::to_time_t(sys_days{2015y/12/14} + 21h + 5min + 9s), parse_simulation_time("2015-12-14 21:05:09"));
    EXPECT_EQ(system_clock::to_time_t(sys_days{2016y/2/29}), parse_simulation_time("2016-02-29 0:00:00"));
}

TEST(SimulationConfig, DefaultsMissingTimeFieldsToZero)
{
    const auto leap_day = sys_days{2024y/2/29};
    EXPECT_EQ(system_clock::to_time_t(leap_day + 9h + 15min), parse_simulation_time("2024-02-29 09:15"));
    EXPECT_EQ(system_clock::to_time_t(leap_day), parse_simulation_time("2024-02-29"));
    EXPECT_EQ(system_clock::to_time_t(leap_day + 9h + 15min), parse_simulation_time("02/29/2024 9:15"));
    EXPECT_EQ(system_clock::to_time_t(leap_day + 23h), parse_simulation_time("03/01/24 04:30+05:30"));
}

/// Something that is not a date and time is refused, rather than read as an arbitrary time
TEST_F(SimulationTimeTest, TestParseSimulationTimeRefusesMalformed)
{
    EXPECT_THROW(parse_simulation_time(""), std::invalid_argument);
    EXPECT_THROW(parse_simulation_time("2015-12-14 21:"), std::invalid_argument);
    EXPECT_THROW(simulation_time_params("2015-12-14 21:00:00", "not a time", 3600), std::invalid_argument);
}

TEST(SimulationConfig, AppliesTimeZoneOffsets)
{
    boost::property_tree::ptree tree;
    tree.put("start_time", "2024-03-01T04:30:00+05:30");
    tree.put("end_time", "2024-02-29 19:00:00-05:00");
    tree.put("output_interval", 3600);

    Simulation_Time simulation(realization::config::Time(tree).make_params());
    EXPECT_EQ(system_clock::to_time_t(sys_days{2024y/2/29} + 23h), simulation.get_start_epoch_time());
    EXPECT_EQ(2, simulation.get_total_output_times());
    EXPECT_EQ(system_clock::to_time_t(sys_days{2024y/3/1}), simulation.get_end_epoch_time());

    for (const auto* invalid : {"2023-02-29 23:00:00", "2024-02-29 23:00:00junk",
                                "02/30/2024 23:00", "2024-02-29 23:00:00+24:00"}) {
        tree.put("start_time", invalid);
        EXPECT_THROW(realization::config::Time(tree).make_params(), std::invalid_argument) << invalid;
    }
}

/// Time points describe the same period as the equivalent configuration
TEST_F(SimulationTimeTest, TestConstructFromTimePoints)
{
    Simulation_Time from_time_points(sys_days{2015y/12/14} + 21h, sys_days{2015y/12/30} + 23h, 1h);

    EXPECT_EQ(Simulation_Time_Object1->get_start_epoch_time(), from_time_points.get_start_epoch_time());
    EXPECT_EQ(Simulation_Time_Object1->get_end_epoch_time(), from_time_points.get_end_epoch_time());
    EXPECT_EQ(Simulation_Time_Object1->get_current_epoch_time(), from_time_points.get_current_epoch_time());
    EXPECT_EQ(Simulation_Time_Object1->get_output_interval_seconds(), from_time_points.get_output_interval_seconds());
    EXPECT_EQ(Simulation_Time_Object1->get_total_output_times(), from_time_points.get_total_output_times());
}

/// The simulation period's bounds stay put as the current time advances
TEST_F(SimulationTimeTest, TestSimTimeStartAndEnd)
{
    simulation_time_params params("2015-12-14 21:00:00", "2015-12-30 23:00:00", 3600);

    Simulation_Time_Object1->advance_timestep();

    EXPECT_EQ(params.start_t, Simulation_Time_Object1->get_start_epoch_time());
    EXPECT_EQ(params.end_t, Simulation_Time_Object1->get_end_epoch_time());
}

TEST_F(SimulationTimeTest, TestSimTimeNextIndex)
{
    simulation_time_params other_stp("2015-12-14 21:00:00", "2015-12-30 23:00:00", 3600);

    int next_index;

    // for 2.5h in the future
    next_index = Simulation_Time_Object1->next_timestep_index(other_stp.start_t + (3600 * 2.5));

    EXPECT_EQ(2, next_index);

    // for 2.0h in the future
    next_index = Simulation_Time_Object1->next_timestep_index(other_stp.start_t + (3600 * 2.00));

    EXPECT_EQ(2, next_index);

}

TEST_F(SimulationTimeTest, TestSimTimeNextEpochTime)
{
    simulation_time_params other_stp("2015-12-14 21:00:00", "2015-12-30 23:00:00", 3600);

    int next_time;

    // for 2.5h in the future
    next_time = Simulation_Time_Object1->next_timestep_epoch_time(other_stp.start_t + (3600 * 2.5));

    EXPECT_EQ(other_stp.start_t + (3600 * 2.0), next_time);

    // for 2.0h in the future
    next_time = Simulation_Time_Object1->next_timestep_epoch_time(other_stp.start_t + (3600 * 2.00));

    EXPECT_EQ(other_stp.start_t + (3600 * 2.0), next_time);

}

TEST_F(SimulationTimeTest, TestSimTimeDiff)
{
    simulation_time_params other_stp("2015-12-14 23:00:00", "2015-12-30 23:00:00", 3600);
    Simulation_Time other_st(other_stp);
    int diff;

    diff = other_st.diff(*Simulation_Time_Object1);

    EXPECT_EQ(7200, diff);

    diff = Simulation_Time_Object1->diff(other_st);

    EXPECT_EQ(-7200, diff);

}

