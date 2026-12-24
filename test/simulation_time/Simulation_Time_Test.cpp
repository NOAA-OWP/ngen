#include "gtest/gtest.h"
#include "Simulation_Time.hpp"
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

    EXPECT_EQ(5, Simulation_Time_Object1->get_current_step().index);
    EXPECT_EQ("2015-12-15 02:00:00", Simulation_Time_Object1->get_current_step().timestamp);
}

/// Dates and times are read as UTC, whatever the system's timezone
TEST_F(SimulationTimeTest, TestParseSimulationTime)
{
    EXPECT_EQ(0, parse_simulation_time("1970-01-01 00:00:00"));
    EXPECT_EQ(system_clock::to_time_t(sys_days{2015y/12/14} + 21h + 5min + 9s), parse_simulation_time("2015-12-14 21:05:09"));
    EXPECT_EQ(system_clock::to_time_t(sys_days{2016y/2/29}), parse_simulation_time("2016-02-29 0:00:00"));
}

/// Something that is not a date and time is refused, rather than read as an arbitrary time
TEST_F(SimulationTimeTest, TestParseSimulationTimeRefusesMalformed)
{
    EXPECT_THROW(parse_simulation_time(""), std::invalid_argument);
    EXPECT_THROW(parse_simulation_time("2015-12-14"), std::invalid_argument);
    EXPECT_THROW(simulation_time_params("2015-12-14 21:00:00", "not a time", 3600), std::invalid_argument);
}

/// Formatting a time undoes parsing it
TEST_F(SimulationTimeTest, TestFormatSimulationTime)
{
    EXPECT_EQ("1970-01-01 00:00:00", format_simulation_time(0));
    EXPECT_EQ("2015-12-14 21:05:09", format_simulation_time(parse_simulation_time("2015-12-14 21:05:09")));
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

namespace {
    /// The steps that a clock takes, noting which start and end the simulation (S, E) and the execution (s, e)
    std::string steps_taken(Simulation_Time time)
    {
        std::string steps;
        for (; !time.is_finished(); time.advance_timestep()) {
            const Simulation_Time::Step step = time.get_current_step();
            EXPECT_EQ(time.get_start_epoch_time() + step.index * time.get_output_interval_seconds(), step.epoch_time);
            steps += (steps.empty() ? "" : " ") + std::to_string(step.index);
            steps += std::string(step.starts_simulation ? "S" : "") + (step.starts_execution ? "s" : "");
            steps += std::string(step.ends_simulation ? "E" : "") + (step.ends_execution ? "e" : "");
        }
        return steps;
    }
}

/// A simulation's steps, and those of its layers, when an execution covers all of it, or only part
TEST_F(SimulationTimeTest, TestSteps)
{
    struct {
        int first, last;             // Steps of the simulation to execute
        const char* simulation;      // Expected steps of the simulation, which are an hour apart,
        const char* half_hour_layer; // and of layers at other intervals
        const char* two_hour_layer;
    } const cases[] = {
        //  first  last  simulation          half_hour_layer                two_hour_layer
          { 0,     5,    "0Ss 1 2 3 4 5Ee",  "0Ss 1 2 3 4 5 6 7 8 9 10Ee",  "0Ss 1 2Ee"    }
        , { 0,     3,    "0Ss 1 2 3e",       "0Ss 1 2 3 4 5 6e",            "0Ss 1e"       }
        , { 3,     5,    "3s 4 5Ee",         "5s 6 7 8 9 10Ee",             "2sEe"         }
        , { 1,     4,    "1s 2 3 4e",        "1s 2 3 4 5 6 7 8e",           "1s 2Ee"       }
        , { 2,     2,    "2se",              "3s 4e",                       "1se"          }
        , { 0,     0,    "0Sse",             "0Sse",                        "0Sse"         }
        , { 5,     5,    "5sEe",             "9s 10Ee",                     ""             }
    };

    for (auto const& c : cases) {
        SCOPED_TRACE("Executing steps " + std::to_string(c.first) + " to " + std::to_string(c.last));
        Simulation_Time time(sys_days{2015y/12/14}, sys_days{2015y/12/14} + 5h, 1h);
        time.limit_execution(c.first, c.last);

        EXPECT_EQ(c.simulation, steps_taken(time));
        EXPECT_EQ(c.half_hour_layer, steps_taken(Simulation_Time(time, 1800)));
        EXPECT_EQ(c.two_hour_layer, steps_taken(Simulation_Time(time, 7200)));
    }
}

/// An execution covers the whole simulation unless it's limited
TEST_F(SimulationTimeTest, TestWholeSimulationByDefault)
{
    Simulation_Time time(sys_days{2015y/12/14}, sys_days{2015y/12/14} + 2h, 1h);

    EXPECT_EQ("0Ss 1 2Ee", steps_taken(time));
}

/// The last step is the last one that's no later than the end of the simulation, for its layers as well
TEST_F(SimulationTimeTest, TestEndBetweenSteps)
{
    Simulation_Time time(sys_days{2015y/12/14}, sys_days{2015y/12/14} + 150min, 1h);

    EXPECT_EQ("0Ss 1 2Ee", steps_taken(time));
    EXPECT_EQ("0Ss 1 2 3 4Ee", steps_taken(Simulation_Time(time, 1800)));
}

TEST_F(SimulationTimeTest, TestAdvancingWhenFinished)
{
    Simulation_Time time(sys_days{2015y/12/14}, sys_days{2015y/12/14} + 1h, 1h);
    time.advance_timestep();
    EXPECT_FALSE(time.is_finished());

    time.advance_timestep();
    EXPECT_TRUE(time.is_finished());
    EXPECT_THROW(time.advance_timestep(), std::runtime_error);
}

TEST_F(SimulationTimeTest, TestLimitExecutionToMissingSteps)
{
    Simulation_Time time(sys_days{2015y/12/14}, sys_days{2015y/12/14} + 2h, 1h);

    EXPECT_THROW(time.limit_execution(-1, 1), std::invalid_argument);
    EXPECT_THROW(time.limit_execution(0, 3), std::invalid_argument);
    EXPECT_THROW(time.limit_execution(2, 1), std::invalid_argument);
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

