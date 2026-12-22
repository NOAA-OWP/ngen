#ifndef NGEN_TIMER_WHEEL_HPP
#define NGEN_TIMER_WHEEL_HPP

#include "Simulation_Time.hpp"

#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ngen
{
    using Step = Simulation_Time::Step;

    /**
     * Which steps a task is due at
     *
     * Any condition on a step will do. The usual ones are below.
     */
    using Schedule = std::function<bool(Step const&)>;

    /**
     * Every @p interval steps, starting with the first of the simulation
     *
     * An execution that resumes the simulation keeps to the same steps that an uninterrupted one would have.
     *
     * @throws std::invalid_argument If @p interval isn't positive
     */
    inline Schedule every(int interval)
    {
        if (interval < 1) {
            throw std::invalid_argument("Cannot schedule a task every " + std::to_string(interval) + " steps");
        }
        return [interval](Step const& step) { return step.index % interval == 0; };
    }

    // The first and last steps of the whole simulation, which an execution of only part of it might not reach
    inline bool simulation_start(Step const& step) { return step.starts_simulation; }
    inline bool simulation_end(Step const& step) { return step.ends_simulation; }

    // The first and last steps of this execution
    inline bool execution_start(Step const& step) { return step.starts_execution; }
    inline bool execution_end(Step const& step) { return step.ends_execution; }

    /**
     * Runs the tasks that go along with a simulation, such as writing output, as a clock steps through it
     *
     * Whatever takes the steps calls begin_step() and end_step() around the work of each, without knowing what the
     * tasks do. Whatever sets up the tasks says when each is due, without knowing how the steps are taken.
     *
     * Tasks due at the same point run in the order they were added. If one throws an exception, those after it don't run.
     *
     * Every task's schedule is checked at each step, rather than filing tasks in a ring of slots for the steps that they
     * are next due at. With so few of them, that would save nothing, and this way any condition can be a schedule.
     */
    class TimerWheel
    {
    public:
        using Task = std::function<void(Step const&)>;

        /// Run @p task before the work of each step that it's due at
        void at_step_begin(Schedule due, Task task) { at_begin_.push_back({std::move(due), std::move(task)}); }

        /// Run @p task after the work of each step that it's due at
        void at_step_end(Schedule due, Task task) { at_end_.push_back({std::move(due), std::move(task)}); }

        void begin_step(Step const& step) const { run_due(at_begin_, step); }
        void end_step(Step const& step) const { run_due(at_end_, step); }

    private:
        struct ScheduledTask
        {
            Schedule due;
            Task run;
        };

        static void run_due(std::vector<ScheduledTask> const& tasks, Step const& step)
        {
            for (auto const& task : tasks) {
                if (task.due(step)) {
                    task.run(step);
                }
            }
        }

        std::vector<ScheduledTask> at_begin_;
        std::vector<ScheduledTask> at_end_;
    };
}

#endif // NGEN_TIMER_WHEEL_HPP
