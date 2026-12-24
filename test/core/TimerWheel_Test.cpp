#include <gtest/gtest.h>

#include "core/TimerWheel.hpp"

#include <chrono>
#include <stdexcept>
#include <string>

using namespace ngen;
using namespace std::chrono_literals;

namespace {
    /// The clock of an execution of steps @p first to @p last of a simulation with steps 0 to 9
    Simulation_Time execute(int first, int last)
    {
        constexpr std::chrono::sys_days start = 2015y/12/1;
        Simulation_Time time(start, start + 9h, 1h);
        time.limit_execution(first, last);
        return time;
    }

    void turn(TimerWheel const& wheel, Simulation_Time time)
    {
        for (; !time.is_finished(); time.advance_timestep()) {
            wheel.begin_step(time.get_current_step());
            wheel.end_step(time.get_current_step());
        }
    }

    /// The steps that a schedule comes due at over the course of an execution
    std::string steps_due(Schedule const& schedule, Simulation_Time const& time)
    {
        std::string steps;
        TimerWheel wheel;
        wheel.at_step_end(schedule, [&](Step const& step) { steps += std::to_string(step.index); });
        turn(wheel, time);
        return steps;
    }
}

TEST(TimerWheel_Test, Schedules)
{
    struct {
        const char* name;
        Schedule schedule;
        const char* whole;    // Steps that it's due at when executing the whole simulation at once,
        const char* started;  // or steps 0 to 4,
        const char* resumed;  // and then 5 to 9
    } const cases[] = {
        //  name                schedule          whole         started  resumed
          { "every step",       every(1),         "0123456789", "01234", "56789" }
        , { "every 3 steps",    every(3),         "0369",       "03",    "69"    }
        , { "every 20 steps",   every(20),        "0",          "0",     ""      }
        , { "simulation start", simulation_start, "0",          "0",     ""      }
        , { "simulation end",   simulation_end,   "9",          "",      "9"     }
        , { "execution start",  execution_start,  "0",          "0",     "5"     }
        , { "execution end",    execution_end,    "9",          "4",     "9"     }
    };

    for (auto const& c : cases) {
        SCOPED_TRACE(c.name);
        EXPECT_EQ(c.whole, steps_due(c.schedule, execute(0, 9)));
        EXPECT_EQ(c.started, steps_due(c.schedule, execute(0, 4)));
        EXPECT_EQ(c.resumed, steps_due(c.schedule, execute(5, 9)));
    }
}

/// Any condition on a step can be a schedule
TEST(TimerWheel_Test, CustomSchedule)
{
    auto at_two = [](Step const& step) { return step.timestamp == "2015-12-01 02:00:00"; };

    EXPECT_EQ("2", steps_due(at_two, execute(0, 9)));
}

TEST(TimerWheel_Test, IntervalMustBePositive)
{
    EXPECT_THROW(every(0), std::invalid_argument);
    EXPECT_THROW(every(-1), std::invalid_argument);
}

/// Tasks run on their side of the step's work, in the order that they were added
TEST(TimerWheel_Test, Order)
{
    std::string order;
    auto note = [&order](std::string const& event) { return [&order, event](Step const&) { order += event + " "; }; };

    TimerWheel wheel;
    wheel.at_step_end(execution_end, note("close"));
    wheel.at_step_end(every(1), note("write"));
    wheel.at_step_begin(every(1), note("report"));
    wheel.at_step_begin(execution_start, note("open"));

    Simulation_Time time = execute(0, 1);
    for (; !time.is_finished(); time.advance_timestep()) {
        wheel.begin_step(time.get_current_step());
        order += "work ";
        wheel.end_step(time.get_current_step());
    }

    EXPECT_EQ("report open work write report work close write ", order);
}

/// A task that fails keeps those after it from running, and is reported to whatever is taking the steps
TEST(TimerWheel_Test, FailingTask)
{
    int runs = 0;
    TimerWheel wheel;
    wheel.at_step_end(every(1), [&](Step const&) { ++runs; });
    wheel.at_step_end(every(2), [](Step const& step) { if (step.index == 2) throw std::runtime_error("failed"); });
    wheel.at_step_end(every(1), [&](Step const&) { ++runs; });

    EXPECT_THROW(turn(wheel, execute(0, 9)), std::runtime_error);
    EXPECT_EQ(2 + 2 + 1, runs);
}
