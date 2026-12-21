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
 * @brief Simulation Time class providing time-series variables and methods to the model.
 */
class Simulation_Time
{
    public:
    /**
     * @brief Constructor building a Simulation Time object
     * @param start Start of the simulation period, which is also the initial current time
     * @param end End of the simulation period
     * @param output_interval Time between outputs
     */
    Simulation_Time(std::chrono::sys_seconds start, std::chrono::sys_seconds end, std::chrono::seconds output_interval)
        : output_interval_seconds(output_interval.count())
        , start_date_time_epoch(std::chrono::system_clock::to_time_t(start))
        , end_date_time_epoch(std::chrono::system_clock::to_time_t(end))
        , current_date_time_epoch(start_date_time_epoch)
    {
        simulation_total_time_seconds = end_date_time_epoch - start_date_time_epoch;

        /**
         * @brief Calculate total output_timess. Adding 1 to account for the first time output_time.
         */
        total_output_times = simulation_total_time_seconds / output_interval_seconds + 1;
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

    Simulation_Time(const Simulation_Time& t, int interval) : Simulation_Time(t)
    {
        output_interval_seconds = interval;
        total_output_times = simulation_total_time_seconds / output_interval_seconds + 1;
    }

    /**
     * @brief Accessor to the total number of time steps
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
     * @return current_date_time_epoch
    */

    time_t get_current_epoch_time() const
    {
        return current_date_time_epoch;
    }   

    /**
     * @brief Accessor to the current timestamp string
     * @return current_timestamp
     */ 
    std::string get_timestamp(int current_output_time_index) const
    {
        if (start_date_time_epoch + current_output_time_index * output_interval_seconds != current_date_time_epoch) {
            throw std::runtime_error("Simulation_Time misuse");
        }
            
        struct tm temp_gmtime_struct;

        gmtime_r(&current_date_time_epoch, &temp_gmtime_struct);

        char current_timestamp[20];
        const char* time_format = "%Y-%m-%d %T";

        if (strftime(current_timestamp, sizeof(current_timestamp), time_format, &temp_gmtime_struct) == 0) {
            throw std::runtime_error("ERROR: strftime returned 0");
        }

        return current_timestamp;
    }

    inline int next_timestep_index(int epoch_time_seconds) const
    {
        return int(epoch_time_seconds - start_date_time_epoch) / output_interval_seconds;
    }

    inline int next_timestep_index() const
    {
        return next_timestep_index(current_date_time_epoch);
    }

    inline time_t next_timestep_epoch_time(int epoch_time_seconds) const
    {
        return start_date_time_epoch + ( next_timestep_index(epoch_time_seconds) * output_interval_seconds );
    }

    inline time_t next_timestep_epoch_time() const
    {
        return next_timestep_epoch_time(current_date_time_epoch);
    }

    inline int diff(const Simulation_Time& other) const
    {
        return start_date_time_epoch - other.start_date_time_epoch;
    }

    /**
     * @brief move this simulation time object to represent the next time step as the current time
    */

    inline void advance_timestep(){
        current_date_time_epoch += output_interval_seconds;

        if (current_date_time_epoch > end_date_time_epoch)
        {
            throw std::runtime_error("Simulation time objects current time exceeded the end_date_time_epoch value for that object");
        }
    }


    private:

    int total_output_times;
    int simulation_total_time_seconds;
    int output_interval_seconds;

    time_t start_date_time_epoch;
    time_t end_date_time_epoch;
    time_t current_date_time_epoch;
};


#endif // SIMULATION_TIME_H
