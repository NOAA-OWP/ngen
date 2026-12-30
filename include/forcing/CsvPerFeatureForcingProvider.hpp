#ifndef NGEN_CSVPERFEATUREFORCING_H
#define NGEN_CSVPERFEATUREFORCING_H

#include <vector>
#include <set>
#include <cmath>
#include <algorithm>
#include <string>
#include <fstream>
#include <iostream>
#include <unordered_map>
#include <boost/algorithm/string.hpp>
#include <boost/lexical_cast.hpp>
#include "CSV_Reader.h"
#include <ctime>
#include <time.h>
#include <memory>
#include "AorcForcing.hpp"
#include "ForcingTime.hpp"
#include "GenericDataProvider.hpp"
#include "DataProviderSelectors.hpp"
#include <exception>
#include <stdexcept>
#include <mediator/UnitsHelper.hpp>

/**
 * @brief Forcing class providing time-series precipiation forcing data to the model.
 */
class CsvPerFeatureForcingProvider : public data_access::GenericDataProvider
{
    public:

    typedef struct tm time_type;


    CsvPerFeatureForcingProvider(forcing_params forcing_config):start_date_time_epoch(forcing_config.simulation_start_t),
                                           end_date_time_epoch(forcing_config.simulation_end_t),
                                           current_date_time_epoch(forcing_config.simulation_start_t),
                                           forcing_vector_index(-1)
    {
        forcing_file_name = forcing_config.path;
        read_csv(forcing_config.path, forcing_config.max_request_duration);
    }

    // BEGIN DataProvider interface methods

    /**
     * @brief the inclusive beginning of the period of time over which this instance can provide data for this forcing.
     *
     * @return The inclusive beginning of the period of time over which this instance can provide this data.
     */
    long get_data_start_time() const override {
        //FIXME: Trace this back and you will find that it is the simulation start time, not having anything to do with the forcing at all.
        // Apparently this "worked", but at a minimum the description above is false.
        return start_date_time_epoch;
    }

    /**
     * @brief the exclusive ending of the period of time over which this instance can provide data for this forcing.
     *
     * @return The exclusive ending of the period of time over which this instance can provide this data.
     */
    long get_data_stop_time() const override {
        return end_date_time_epoch;
    }

    /**
     * @brief the duration of one record of this forcing source
     *
     * @return The duration of one record of this forcing source
     */
    long record_duration() const override {
        return time_step;
    }

    /**
     * Get the index of the forcing time step that contains the given point in time.
     *
     * An @ref std::out_of_range exception should be thrown if the time is not in any time step.
     *
     * @param epoch_time The point in time, as a seconds-based epoch time.
     * @return The index of the forcing time step that contains the given point in time.
     * @throws std::out_of_range If the given point is not in any time step.
     */
    size_t get_ts_index_for_time(const time_t &epoch_time) const override {
        if (epoch_time < start_date_time_epoch) {
            throw std::out_of_range("Forcing had bad pre-start time for index query: " + std::to_string(epoch_time));
        }
        // Preserve the last-record fallback beyond a fully covered simulation.
        const time_t time = std::min(epoch_time, end_date_time_epoch);
        const size_t i = (time - time_epoch_vector.front()) / time_step;
        if (i >= time_epoch_vector.size()) {
            throw std::out_of_range("No CSV forcing at time " + utc(epoch_time) + " in " + forcing_file_name);
        }
        return i;
    }

    /**
     * Get the value of a forcing property for an arbitrary time period, converting units if needed.
     *
     * An @ref std::out_of_range exception should be thrown if the data for the time period is not available.
     *
     * @param selector Object storing information about the data to be queried
     * @param m methode to resample data if needed
     * @return The value of the forcing property for the described time period, with units converted if needed.
     * @throws std::out_of_range If data for the time period is not available.
     */
    double get_value(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod m) override
    {
        long time_remaining = selector.get_duration_secs();
        auto init_time = selector.get_init_time();
        auto output_name = selector.get_variable_name();
        auto output_units = selector.get_output_units();
        if (time_remaining <= 0) {
            throw std::invalid_argument("CSV forcing requests must have positive duration");
        }

        size_t index = get_ts_index_for_time(init_time);
        long offset = init_time - time_epoch_vector[index];
        double value = 0;
        if (offset >= time_step) {
            value = get_value_for_param_name(output_name, index);
        }
        else {
            // Prorate sums by the covered fraction of each record and
            // weight averages by the covered fraction of the request.
            const double divisor = is_param_sum_over_time_step(output_name) ? time_step : time_remaining;
            while (time_remaining > 0) {
                if (index >= time_epoch_vector.size()) {
                    throw std::out_of_range("No CSV forcing at time " + utc(time_epoch_vector.back() + time_step)
                                            + " in " + forcing_file_name);
                }
                const long overlap = std::min(time_remaining, time_step - offset);
                value += get_value_for_param_name(output_name, index) * (overlap / divisor);
                time_remaining -= overlap;
                ++index;
                offset = 0;
            }
        }

        // Convert units
        try {
            return UnitsHelper::get_converted_value(available_forcings_units[output_name], value, output_units);
        }
        catch (UnitsHelper::unit_conversion_exception& uce) {
            uce.provider_model_name = "CsvPerFeatureProvider";
            uce.provider_var_name = output_name;
            throw;
        }
    }

    virtual std::vector<double> get_values(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod m) override
    {
        return std::vector<double>(1, get_value(selector, m));
    }


    /**
     * Get whether a param's value is an aggregate sum over the entire time step.
     *
     * Certain params, like rain fall, are aggregated sums over an entire time step.  Others, such as pressure, are not
     * such sums and instead something else like an instantaneous reading or an average value over the time step.
     *
     * It may be the case that forcing data is needed for some discretization different than the forcing time step.
     * These values can be calculated (or at least approximated), but doing so requires knowing which values are summed
     * versus not.
     *
     * @param name The name of the forcing param for which the current value is desired.
     * @return Whether the param's value is an aggregate sum.
     */
    inline bool is_param_sum_over_time_step(const std::string& name) const {
        if (name == CSDMS_STD_NAME_RAIN_VOLUME_FLUX) {
            return true;
        }
        if (name == CSDMS_STD_NAME_SOLAR_SHORTWAVE) {
            return true;
        }
        if (name == CSDMS_STD_NAME_SOLAR_LONGWAVE) {
            return true;
        }
        if (name == CSDMS_STD_NAME_LIQUID_EQ_PRECIP_RATE) {
            return true;
        }
        return false;
    }

    /**
     * Get whether a property's per-time-step values are each an aggregate sum over the entire time step.
     *
     * Certain properties, like rain fall, are aggregated sums over an entire time step.  Others, such as pressure,
     * are not such sums and instead something else like an instantaneous reading or an average value.
     *
     * It may be the case that forcing data is needed for some discretization different than the forcing time step.
     * This aspect must be known in such cases to perform the appropriate value interpolation.
     *
     * @param name The name of the forcing property for which the current value is desired.
     * @return Whether the property's value is an aggregate sum.
     */
    inline bool is_property_sum_over_time_step(const std::string& name) const override {
        return is_param_sum_over_time_step(name);
    }

    std::span<const std::string> get_available_variable_names() const override {
        return available_forcings;
    }

    private:

    /** Format a forcing epoch in seconds as a UTC timestamp for diagnostics. */
    static std::string utc(time_t time) {
        struct tm tm;
        char buf[32];
        if (gmtime_r(&time, &tm) && strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S UTC", &tm)) {
            return buf;
        }
        return std::to_string(time);
    }

    /**
     * @brief Checks forcing vector index bounds and adjusts index if out of vector bounds
     * /// \todo: Bounds checking is based on precipitation vector. Consider potential for vectors of different sizes and indices.
     */
    inline void check_forcing_vector_index_bounds()
    {
        //Check if forcing index is less than zero and if so, set to zero.
        if (forcing_vector_index < 0)
        {
            forcing_vector_index = 0;
            /// \todo: Return appropriate warning
            std::cout << "WARNING: Forcing vector index is less than zero. Therefore, setting index to zero." << std::endl;
        }

        //Check if forcing index is greater than or equal to the size of the size of the time vector and if so, set to zero.
        else if (forcing_vector_index >= time_epoch_vector.size())
        {
            forcing_vector_index = time_epoch_vector.size() - 1;
            /// \todo: Return appropriate warning
            std::cout << "WARNING: Reached beyond the size of the forcing vector. Therefore, setting index to last value of the vector." << std::endl;
        }

        return;
    }

    /**
     * Get the current value of a forcing param identified by its name.
     *
     * @param name The name of the forcing param for which the current value is desired.
     * @param index The index of the desired forcing time step from which to obtain the value.
     * @return The particular param's value at the given forcing time step.
     */
    inline double get_value_for_param_name(const std::string& name, size_t index) {
        if (index >= time_epoch_vector.size() ) {
            throw std::out_of_range("Forcing had bad index " + std::to_string(index) + " for value lookup of " + name);
        }

        std::string can_name = name;
        if(data_access::WellKnownFields.count(can_name) > 0){
            auto t = data_access::WellKnownFields.find(can_name)->second;
            can_name = std::get<0>(t);
        }

        if (forcing_vectors.count(can_name) > 0) {
            const auto& values = forcing_vectors.at(can_name);
            if (index >= values.size()) {
                throw std::runtime_error("Invalid " + name + " at " + utc(time_epoch_vector.at(index))
                                         + " in " + forcing_file_name);
            }
            return values.at(index);
        }
        else {
            throw std::runtime_error("Cannot get forcing value for unrecognized parameter name '" + name + "'.");
        }
    }

    /**
     * @brief Read Forcing Data from CSV
     * Retain records that overlap the model window, including the final request.
     * @param file_name Forcing file name
     * @param max_duration Maximum length in seconds of a request starting at the model end
     */
    void read_csv(std::string file_name, long max_duration)
    {
        int time_col_index = 0;
        //std::map<std::string, int> col_indices;
        std::vector<std::vector<double>*> local_valvec_index = {};

        //Call CSVReader constuctor
        CSVReader reader(file_name);

        //Get the data from CSV File
        std::vector<std::vector<std::string> > data_list = reader.getData();

        // CSVReader::getData throws for a file it cannot read, but a readable
        // empty file comes back as an empty list and there is no header row to
        // process. Name the file rather than segfaulting on data_list[0].
        if (data_list.empty()) {
            throw std::runtime_error("Forcing file '" + file_name + "' is empty; expected a header row.");
        }

        // Process the header (first) row..
        int col_num = 0;
        for (const auto& col_head : data_list[0]){
            //std::cerr << s << std::endl;
            if(col_head == "Time" || col_head == "time"){
                time_col_index = col_num;
                local_valvec_index.push_back(nullptr); // make sure the column indices line up!
            } else {
                std::string var_name = col_head;
                std::string units = "";

                boost::trim(var_name); // remove leading/trailing ws
                // A trailing comma in the header row yields an empty final
                // field, and std::string::back() on an empty string reads one
                // byte before the buffer.
                if (var_name.empty()) {
                    throw std::runtime_error("Forcing file '" + file_name + "' has an empty column name in its header row.");
                }
                const auto var_name_close = var_name.back();
                if (var_name_close == ']' || var_name_close == ')') {
                    // found closing bracket/parenth

                    const bool is_bracket = var_name_close == ']';
                    const size_t var_name_open = is_bracket ? var_name.rfind('[') : var_name.rfind('(');
                    if (var_name_open != std::string::npos) {
                        // found matching opening bracket/parenth

                        units = var_name.substr(var_name_open + 1);
                        units.pop_back(); // remove closing bracket

                        var_name = var_name.substr(0, var_name_open);
                        boost::trim(var_name); // trim again in case of ws between name and units
                    }
                }

                auto wkf = data_access::WellKnownFields.find(var_name);
                if(wkf != data_access::WellKnownFields.end()){
                    units = units.empty() ? std::get<1>(wkf->second) : units;
                    auto wkf_name = std::get<0>(wkf->second);
                    available_forcings.push_back(var_name); // Allow lookup by non-canonical name
                    available_forcings_units[var_name] = units; // Allow lookup of units by non-canonical name
                    var_name = wkf_name; // Use the CSDMS name from here on
                }

                forcing_vectors[var_name] = {};
                local_valvec_index.push_back(&(forcing_vectors[var_name]));
                available_forcings.push_back(var_name);
                available_forcings_units[var_name] = units;
            }
            col_num++;
        }

        time_t current_row_date_time_epoch;
        std::vector<double> times;
        times.reserve(data_list.size() - 1);
        //Iterate through CSV starting on the second row
        for (size_t i = 1; i < data_list.size(); i++)
        {
            //Row vector
            std::vector<std::string>& vec = data_list[i];

            if (vec.size() <= static_cast<std::size_t>(time_col_index)) {
                throw std::runtime_error("Forcing file '" + file_name + "' row " + std::to_string(i)
                    + " is missing its time field.");
            }
            const auto& time_str = vec[time_col_index];
            try {
                current_row_date_time_epoch = data_access::parse_epoch(time_str);
            } catch (const std::runtime_error& e) {
                throw std::runtime_error("Forcing file '" + file_name + "' row " + std::to_string(i)
                    + ": " + e.what());
            }

            //TODO: I am not sure this is a concern of this object. If forcing is retrieved that doesn't cover the
            //needed time period, isn't that the requester's concern? (Methods exist to check this...)
            //Ensure that forcing data covers the entire model period. Otherwise, throw an error.
            if (i == 1 && start_date_time_epoch < current_row_date_time_epoch)
            {
                struct tm start_date_tm;
                gmtime_r(&start_date_time_epoch, &start_date_tm);
                
                char tm_buff[128];
                strftime(tm_buff, 128, "%Y-%m-%d %H:%M:%S", &start_date_tm);
                throw std::runtime_error("Error: Forcing data " + file_name + " begins after the model start time:" + std::string(tm_buff) + " < " + time_str);
            }
            times.push_back(current_row_date_time_epoch);
        }
        time_step = static_cast<long>(data_access::forcing_time_step(times, file_name));
        const auto first = std::upper_bound(times.begin(), times.end(), start_date_time_epoch) - 1;
        for (auto it = first; it != times.end(); ++it) {
            if (*it > end_date_time_epoch && *it - end_date_time_epoch >= max_duration) {
                break;
            }
            const size_t i = it - times.begin() + 1;
            auto& vec = data_list[i];
            time_epoch_vector.push_back(*it);

            if (*it <= end_date_time_epoch) {
                // local_valvec_index was sized from the header row, so a data
                // row with more fields than the header would index past its end.
                if (vec.size() != local_valvec_index.size()) {
                    throw std::runtime_error("Forcing file '" + file_name + "' row " + std::to_string(i)
                        + " has " + std::to_string(vec.size()) + " fields but the header has "
                        + std::to_string(local_valvec_index.size()) + ".");
                }

                int c = -1;
                for (auto& s : vec){
                    c++;
                    if(c == time_col_index)
                        continue;
                    boost::algorithm::trim(s);
                    local_valvec_index[c]->push_back(boost::lexical_cast<double>(s)); // This is supposed to update the vector in the map...
                }

            }
            else {
                // A request reaching beyond the configured end must use every
                // intervening record. Keep each column up to its first bad value.
                if (vec.size() != local_valvec_index.size()) {
                    break;
                }
                for (size_t c = 0; c < vec.size(); ++c) {
                    auto* values = local_valvec_index[c];
                    if (c == static_cast<size_t>(time_col_index) || !values || values->size() != time_epoch_vector.size() - 1) {
                        continue;
                    }
                    double value;
                    boost::trim(vec[c]);
                    if (boost::conversion::try_lexical_convert(vec[c], value)) {
                        values->push_back(value);
                    }
                }
            }
        }
        if (time_epoch_vector.empty()) {
            throw std::runtime_error("Empty forcing window in " + file_name);
        }
        if (time_epoch_vector.back() + time_step <= end_date_time_epoch)
        {
            /// \todo TODO: Return appropriate error
            std::cout << "WARNING: Forcing data ends before the model end time." << std::endl;
            //throw std::runtime_error("Error: Forcing data ends before the model end time.");
        }
    }

    std::vector<std::string> available_forcings;
    std::unordered_map<std::string, std::string> available_forcings_units;

    /// \todo: Look into aggregation of data, relevant libraries, and storing frequency information
    std::unordered_map<std::string, std::vector<double>> forcing_vectors;
    long time_step;

    /// \todo: Consider making epoch time the iterator
    std::vector<time_t> time_epoch_vector;     
    int forcing_vector_index;

    /// \todo: Are these used?
    double precipitation_rate_meters_per_second;
    double air_temperature_fahrenheit;

    double latitude; //latitude (degrees_north)
    double longitude; //longitude (degrees_east)
    int catchment_id;
    int day_of_year;
    std::string forcing_file_name;

    time_t start_date_time_epoch;
    time_t end_date_time_epoch;
    time_t current_date_time_epoch;
};

/// \todo Consider aggregating precipiation data
/// \todo Make CSV forcing a subclass
/// \todo Consider passing grid to class
/// \todo Consider following GDAL API functionality

#endif // NGEN_CSVPERFEATUREFORCING_H
