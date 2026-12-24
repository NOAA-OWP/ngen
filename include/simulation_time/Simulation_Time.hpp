#ifndef SIMULATION_TIME_H
#define SIMULATION_TIME_H

#include <chrono>
#include <ctime>
#include <time.h>
#include <string>
#include <stdexcept>

/**
 * @brief Convert a UTC date and time to seconds since the epoch
 * @param date_time Date and time formatted as "%Y-%m-%d %H:%M:%S"
 * @throws std::invalid_argument If @p date_time is not in that format
 */
inline time_t parse_simulation_time(const std::string& date_time)
{
    struct tm tm{};
    if (strptime(date_time.c_str(), "%Y-%m-%d %H:%M:%S", &tm) == nullptr) {
        throw std::invalid_argument("Cannot parse '" + date_time + "' as a date and time formatted as 'YYYY-MM-DD HH:MM:SS'");
    }
    // timegm interprets the time as UTC, where mktime would use the system's timezone
    return timegm(&tm);
}

/**
 * @brief Format seconds since the epoch as a UTC date and time, as "%Y-%m-%d %H:%M:%S"
 */
inline std::string format_simulation_time(time_t epoch_time)
{
    struct tm tm{};
    gmtime_r(&epoch_time, &tm);

    char timestamp[20];
    if (strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &tm) == 0) {
        throw std::runtime_error("ERROR: strftime returned 0");
    }
    return timestamp;
}

/**
 * @brief simulation_time_params providing configuration information for simulation time period.
 */
struct simulation_time_params
{
  std::string start_time;
  std::string end_time;
  time_t start_t;
  time_t end_t;
  int output_interval;

  /*
   * @brief Constructor for simulation_time_params
   * @param start_time
   * @param end_time
   * @param output_interval
   * @throws std::invalid_argument If either time cannot be parsed by parse_simulation_time
  */
  simulation_time_params(std::string start_time, std::string end_time, int output_interval):
    start_time(start_time), end_time(end_time),
    start_t(parse_simulation_time(start_time)), end_t(parse_simulation_time(end_time)),
    output_interval(output_interval)
    {
    }
};


/**
 * @brief The clock that a simulation, or one of its layers, is stepped by
 *
 * An execution of a simulation normally covers all of its steps. It covers only part of them when it resumes the
 * simulation from a saved state, or when it stops early for another execution to resume. Steps are always numbered from
 * the start of the simulation, so that a step has the same index whichever execution takes it.
 */
class Simulation_Time
{
    public:

    /**
     * @brief One of a clock's steps, and where it falls in the simulation and in this execution of it
     */
    struct Step
    {
        int index;              //!< Counted from the start of the simulation
        time_t epoch_time;
        std::string timestamp;  //!< UTC date and time, formatted as "%Y-%m-%d %H:%M:%S"
        bool starts_simulation;
        bool ends_simulation;
        bool starts_execution;
        bool ends_execution;
    };

    /**
     * @brief Constructor building a Simulation Time object, for an execution that covers the whole simulation
     * @param start Start of the simulation period, which is also the initial current time
     * @param end End of the simulation period
     * @param output_interval Time between outputs
     */
    Simulation_Time(std::chrono::sys_seconds start, std::chrono::sys_seconds end, std::chrono::seconds output_interval)
        : output_interval_seconds(output_interval.count())
        , start_date_time_epoch(std::chrono::system_clock::to_time_t(start))
        , end_date_time_epoch(std::chrono::system_clock::to_time_t(end))
        // Adding 1 to account for the first output time, at the start
        , total_output_times(last_index_by(end_date_time_epoch) + 1)
        , first_index(0)
        , last_index(total_output_times - 1)
        , current_index(first_index)
    {
    }

    /**
     * @brief Constructor building a Simulation Time object from its configuration
     * @param simulation_time_config
     */
    Simulation_Time(simulation_time_params simulation_time_config)
        : Simulation_Time(std::chrono::sys_seconds(std::chrono::seconds(simulation_time_config.start_t)),
                          std::chrono::sys_seconds(std::chrono::seconds(simulation_time_config.end_t)),
                          std::chrono::seconds(simulation_time_config.output_interval))
    {
    }

    /**
     * @brief Constructor for the clock of a layer, which takes steps of its own over the course of a simulation's
     *
     * Each of the simulation's steps includes those of the layer's that come after the simulation's previous step, up to
     * and including any at the same time. This execution takes the layer steps included in those that @p t takes.
     *
     * @param t The simulation's clock
     * @param interval Time between the layer's steps, in seconds
     */
    Simulation_Time(const Simulation_Time& t, int interval)
        : output_interval_seconds(interval)
        , start_date_time_epoch(t.start_date_time_epoch)
        , end_date_time_epoch(t.end_date_time_epoch)
        , total_output_times(last_index_by(t.time_of(t.total_output_times - 1)) + 1)
        , first_index(t.first_index == 0 ? 0 : last_index_by(t.time_of(t.first_index - 1)) + 1)
        , last_index(last_index_by(t.time_of(t.last_index)))
        , current_index(first_index)
    {
    }

    /**
     * @brief Have this execution cover only some of the simulation's steps, and move to the first of them
     *
     * Layers' clocks follow the simulation's, so do this before making them from it.
     *
     * @param first_step Index of the first step to take: when resuming, the one after that whose state was saved
     * @param last_step Index of the last step to take
     * @throws std::invalid_argument If they aren't both steps of the simulation, in order
     */
    void limit_execution(int first_step, int last_step)
    {
        if (first_step < 0 || last_step < first_step || last_step >= total_output_times) {
            throw std::invalid_argument("Cannot execute steps " + std::to_string(first_step) + " to " + std::to_string(last_step)
                                        + " of a simulation with " + std::to_string(total_output_times));
        }
        first_index = first_step;
        last_index = last_step;
        current_index = first_step;
    }

    /**
     * @brief Accessor to the total number of time steps in the simulation, however many this execution takes
     * @return total_output_times
     */
    int get_total_output_times() const
    {
        return total_output_times;
    }

    /**
     * @brief Accessor to the output_interval_seconds
     * @return output_interval_seconds
     */
    int get_output_interval_seconds() const
    {
        return output_interval_seconds;
    }

    /**
     * @brief Accessor to the start of the simulation period
     * @return start_date_time_epoch
     */
    time_t get_start_epoch_time() const
    {
        return start_date_time_epoch;
    }

    /**
     * @brief Accessor to the end of the simulation period
     * @return end_date_time_epoch
     */
    time_t get_end_epoch_time() const
    {
        return end_date_time_epoch;
    }

    /**
     * @brief Accessor to the the current simulation time
     *
     * Once this execution has finished, that's the time of the step it would have taken next
     */
    time_t get_current_epoch_time() const
    {
        return time_of(current_index);
    }

    /**
     * @brief The step at the current time
     */
    Step get_current_step() const
    {
        return {
            .index             = current_index,
            .epoch_time        = get_current_epoch_time(),
            .timestamp         = format_simulation_time(get_current_epoch_time()),
            .starts_simulation = current_index == 0,
            .ends_simulation   = current_index == total_output_times - 1,
            .starts_execution  = current_index == first_index,
            .ends_execution    = current_index == last_index
        };
    }

    /**
     * @brief Whether every step of this execution has been taken
     */
    bool is_finished() const
    {
        return current_index > last_index;
    }

    inline int diff(const Simulation_Time& other) const
    {
        return start_date_time_epoch - other.start_date_time_epoch;
    }

    /**
     * @brief move this simulation time object to represent the next time step as the current time
     *
     * Advancing from the last step finishes this execution
    */

    inline void advance_timestep(){
        if (is_finished())
        {
            throw std::runtime_error("Simulation time cannot advance after its last step");
        }

        ++current_index;
    }


    private:

    time_t time_of(int index) const
    {
        return start_date_time_epoch + time_t(index) * output_interval_seconds;
    }

    //! Index of the last step at or before @p epoch_time
    int last_index_by(time_t epoch_time) const
    {
        return (epoch_time - start_date_time_epoch) / output_interval_seconds;
    }

    int output_interval_seconds;

    time_t start_date_time_epoch;
    time_t end_date_time_epoch;

    int total_output_times;

    // Steps of this execution, among those of the simulation
    int first_index;
    int last_index;
    int current_index;
};


#endif // SIMULATION_TIME_H
