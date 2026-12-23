#include "Bmi_Module_Formulation.hpp"
#include "utilities/logging_utils.h"
#include <UnitsHelper.hpp>

#include <atomic>
#include <mutex>
#include <set>
#include <cmath>
#include <optional>
#include <type_traits>

namespace realization {

        using models::bmi::get_value_as_type;
        using models::bmi::get_values_as_type;

namespace detail {

    /**
     * Check if the @p model already holds @p values for @p name.
     *
     * If the @p name cannot be read, then this function does nothing.
     */
    template <typename T>
    void warn_on_replace(models::bmi::Bmi_Adapter &model, const std::string &model_type,
                            const std::string &name, models::bmi::primitive_type type,
                            const std::vector<T> &values) {
        try {
            models::bmi::with_primitive_type(type, [&]<typename M>() {
                const std::vector<M> model_values = models::bmi::GetValue<M>(model, name);
                if (model_values.size() != values.size()) return;
                if (std::equal(model_values.begin(), model_values.end(), values.begin(),
                               [](M from_model, T to_model) {
                                   return from_model == static_cast<M>(to_model);
                               }))
                    return;
                // values differ, apply the warning
                const auto listed = [](auto first, auto last) {
                    std::string msg;
                    for (; first != last; ++first)
                        msg += (msg.empty() ? "" : ", ") + std::to_string(static_cast<M>(*first));
                    return msg;
                };
                logging::warning(("'" + model_type + "' already held "
                                  + listed(model_values.begin(), model_values.end())
                                  + " for '" + name
                                  + "' and the configuration sets it to "
                                  + listed(values.begin(), values.end()) + ".\n").c_str());
            });
        } catch (const std::exception &) {}
    }

    /**
     * Say, or refuse, that @p name could not be set -- whichever @p strict asks for.
     *
     * @p why is what could not be done, said in the message either way.
     *
     * Whether carrying on without the value leaves a run that means anything is the caller's
     * to answer, not this function's, so @p strict arrives already decided.
     *
     * @throws realization::ConfigurationException Where @p strict refuses.
     */
    inline void warn_or_refuse(bool strict, const std::string &model_type,
                               const std::string &name, const std::string &why) {
        const std::string msg = "Failed to set '" + name + "' on '" + model_type + "': " + why;
        if (strict) throw realization::ConfigurationException(msg);
        logging::warning((msg + "\n").c_str());
    }

}  // namespace detail

        std::set<Bmi_Var_Details> Bmi_Module_Formulation::known_bmi_input_vars;

        void Bmi_Module_Formulation::create_formulation(boost::property_tree::ptree &config, geojson::PropertyMap *global) {
            geojson::PropertyMap options = this->interpret_parameters(config, global);
            inner_create_formulation(options, false);
        }

        void Bmi_Module_Formulation::create_formulation(geojson::PropertyMap properties) {
            inner_create_formulation(properties, true);
        }

        std::span<const std::string> Bmi_Module_Formulation::get_available_variable_names() const {
            return available_forcings;
        }

        std::optional<std::string> Bmi_Module_Formulation::units_of(const std::string &variable) const {
            // The same resolution @ref get_value does, so the two agree on which names are
            // answered and on what the answer is in.
            std::string bmi_var_name;
            get_bmi_output_var_name(variable, bmi_var_name);
            if (bmi_var_name.empty()) return std::nullopt;
            try {
                return data_access::reported_units(get_bmi_model()->GetVarUnits(bmi_var_name));
            } catch (...) {
                return std::nullopt;
            }
        }

        std::vector<double> Bmi_Module_Formulation::get_output_values_for_timestep(int timestep) {
            // TODO: something must be added to store values if more than the current time step is wanted
            // TODO: if such a thing is added, it should probably be configurable to turn it off
            if (timestep != (next_time_step_index - 1)) {
                throw std::invalid_argument("Only current time step valid when getting output for BMI C++ formulation");
            }
            static std::atomic_flag no_conversion_message_logged;
            if (!no_conversion_message_logged.test_and_set()) {
                logging::warning("Output variables do not have unit conversion. Capability not yet implemented in ngen.");
            }

            auto const & names = get_output_variable_names();
            std::vector<double> values;
            values.reserve(names.size());
            // Fetch values through the unit-checked/converting get_value path; output_units is empty,
            // so values are returned unconverted, positionally aligned with the names.
            for (const std::string& name : names) {
                std::string output_units = "";
                values.push_back(get_value(CatchmentAggrDataSelector(this->get_feature_id(), name, 0, 0, output_units), MEAN));
            }
            return values;
        }

        void Bmi_Module_Formulation::update(time_step_t t_index, time_step_t t_delta) {
            if (get_bmi_model() == nullptr) {
                throw std::runtime_error("Trying to process response of improperly created BMI formulation of type '" + get_formulation_type() + "'.");
            }
            if (t_index < 0) {
                throw std::invalid_argument("Getting response of negative time step in BMI formulation of type '" + get_formulation_type() + "' is not allowed.");
            }
            // Use (next_time_step_index - 1) so that second call with current time step index still works
            if (t_index < (next_time_step_index - 1)) {
                // TODO: consider whether we should (optionally) store and return historic values
                throw std::invalid_argument("Getting response of previous time step in BMI formulation of type '" + get_formulation_type() + "' is not allowed.");
            }

            // The time step delta size, expressed in the units internally used by the model
            double t_delta_model_units;
            if (next_time_step_index <= t_index) {
                t_delta_model_units = get_bmi_model()->convert_seconds_to_model_time((double)t_delta);
                double model_time = get_bmi_model()->GetCurrentTime();
                // Also, before running, make sure this doesn't cause a problem with model end_time
                if (!get_allow_model_exceed_end_time()) {
                    int total_time_steps_to_process = abs((int)t_index - next_time_step_index) + 1;
                    if (get_bmi_model()->GetEndTime() < (model_time + (t_delta_model_units * total_time_steps_to_process))) {
                        throw std::invalid_argument("Cannot process BMI formulation of type '" + get_formulation_type() + "' to get response of future time step "
                                                    "that exceeds model end time.");
                    }
                }
            }

            while (next_time_step_index <= t_index) {
                double model_initial_time = get_bmi_model()->GetCurrentTime();
                set_model_inputs_prior_to_update(model_initial_time, t_delta);
                const double asked_to_reach = model_initial_time + t_delta_model_units;
                if (t_delta_model_units == get_bmi_model()->GetTimeStep())
                    get_bmi_model()->Update();
                else
                    get_bmi_model()->UpdateUntil(asked_to_reach);

                // Where the model says it now stands, against where it was asked to be.
                //
                // BMI leaves it to a model what `UpdateUntil` does with a time that is not
                // its own step: it may take sub-steps to reach it, advance a whole step of
                // its own past it, or do nothing. Nothing here could tell those apart, and
                // the framework reads this clock to work out the period its outputs cover
                // -- so a model landing elsewhere means results reported against a period
                // nothing computed, which is this framework asserting something false
                // rather than a model behaving oddly.
                //
                // Stopped rather than carried on, for the same reason a converted value
                // that cannot land is refused: what follows would be wrong and would not
                // say so. The tolerance is a millionth of the step, which lets the rounding
                // of a model keeping time in floating point pass and catches a step missed,
                // doubled, or silently ignored.
                const double landed_at = get_bmi_model()->GetCurrentTime();
                const double adrift = std::fabs(landed_at - asked_to_reach);
                if (adrift > std::fabs(t_delta_model_units) * 1e-6) {
                    throw std::runtime_error(
                            "'" + get_model_type_name() + "' was asked to reach model time "
                            + std::to_string(asked_to_reach) + " and stands at "
                            + std::to_string(landed_at) + " instead, a step of "
                            + std::to_string(t_delta_model_units)
                            + " in its own units. The framework reads this clock to say what "
                              "period its outputs cover, so it cannot report this step.");
                }
                // TODO: again, consider whether we should store any historic response, ts_delta, or other var values
                next_time_step_index++;
            }
        }

        Responses Bmi_Module_Formulation::get_response(time_step_t t_index, time_step_t t_delta) {
            update(t_index, t_delta);
            // A module is a single model, so its main output is the whole response.
            const std::string &variable = get_bmi_main_output_var();
            double var_value;
            try {
                var_value = get_value(
                        CatchmentAggrDataSelector(get_feature_id(), variable, 0, 0, "m"),
                        data_access::MEAN);
            }
            catch (UnitsHelper::unit_conversion_exception &uce) {
                // One value is wanted, so the first of what the policy allowed through.
                const std::vector<double> unconverted = unconverted_or_refuse(
                        uce, get_formulation_type() + "::get_response", variable,
                        uce.unconverted_values);
                var_value = unconverted.front();
            }
            // create the response vector with a single response, in meters (depth)
            return {registered_id(), {ngen::Quantity::depth, var_value}};
        }

        time_t Bmi_Module_Formulation::get_variable_time_begin(const std::string &variable_name) {
            // TODO: come back and implement if actually necessary for this type; for now don't use
            throw std::runtime_error("Bmi_Modular_Formulation does not yet implement get_variable_time_begin");
        }

        long Bmi_Module_Formulation::get_data_start_time() const
        {
            return this->get_bmi_model()->GetStartTime();
        }

        long Bmi_Module_Formulation::get_data_stop_time() const {
            // TODO: come back and implement if actually necessary for this type; for now don't use
            throw std::runtime_error("Bmi_Module_Formulation does not yet implement get_data_stop_time");
        }

        long Bmi_Module_Formulation::record_duration() const {
            throw std::runtime_error("Bmi_Module_Formulation does not yet implement record_duration");
        }

        const double Bmi_Module_Formulation::get_model_current_time() const {
            return get_bmi_model()->GetCurrentTime();
        }

        const double Bmi_Module_Formulation::get_model_end_time() const {
            return get_bmi_model()->GetEndTime();
        }

        const std::vector<std::string>& Bmi_Module_Formulation::get_required_parameters() const {
            return REQUIRED_PARAMETERS;
        }

        const std::string& Bmi_Module_Formulation::get_config_mapped_variable_name(const std::string &model_var_name) const {
            // TODO: need to introduce validation elsewhere that all mapped names are valid AORC field constants.
            if (bmi_var_names_map.find(model_var_name) != bmi_var_names_map.end())
                return bmi_var_names_map.at(model_var_name);
            else
                return model_var_name;
        }

        size_t Bmi_Module_Formulation::get_ts_index_for_time(const time_t &epoch_time) const {
            // TODO: come back and implement if actually necessary for this type; for now don't use
            throw std::runtime_error("Bmi_Singular_Formulation does not yet implement get_ts_index_for_time");
        }

        std::vector<double> Bmi_Module_Formulation::get_values(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod m)
        {
            std::string output_name = selector.get_variable_name();
            std::string output_units = selector.get_output_units();

            // First make sure this is an available output
            auto forcing_outputs = get_available_variable_names();
            if (std::find(forcing_outputs.begin(), forcing_outputs.end(), output_name) == forcing_outputs.end()) {
                throw std::runtime_error(get_formulation_type() + " received invalid output forcing name " + output_name);
            }
            // TODO: do this, or something better, later; right now, just assume anything using this as a provider is
            //  consistent with times
            /*
            if (last_model_response_delta == 0 && last_model_response_start_time == 0) {
                throw runtime_error(get_formulation_type() + " does not properly set output time validity ranges "
                                                             "needed to provide outputs as forcings");
            }
            */

            // check if output is available from BMI
            std::string bmi_var_name;
            get_bmi_output_var_name(output_name, bmi_var_name);

            if( !bmi_var_name.empty() )
            {
                auto model = get_bmi_model().get();
                //Get vector of double values for variable
                //The return type of the vector here dependent on what
                //needs to use it.  For other BMI moudles, that is runtime dependent
                //on the type of the requesting module
                auto values = models::bmi::GetValue<double>(*model, bmi_var_name);

                // Convert units
                std::string native_units = get_bmi_model()->GetVarUnits(bmi_var_name);
                try {
                    UnitsHelper::convert_values(native_units, values.data(), output_units, values.data(), values.size());
                    return values;
                }
                catch (UnitsHelper::unit_conversion_exception& uce) {
                    uce.provider_model_name = get_bmi_model()->get_model_name();
                    uce.provider_var_name = bmi_var_name;
                    uce.unconverted_values = std::move(values);
                    throw;
                }
            }
            //This is unlikely (impossible?) to throw since a pre-check on available names is done above. Assert instead?
            throw std::runtime_error(get_formulation_type() + " received invalid output forcing name " + output_name);
        }

        double Bmi_Module_Formulation::get_value(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod m)
        {
            std::string output_name = selector.get_variable_name();
            std::string output_units = selector.get_output_units();

            // First make sure this is an available output
            auto forcing_outputs = get_available_variable_names();
            if (std::find(forcing_outputs.begin(), forcing_outputs.end(), output_name) == forcing_outputs.end()) {
                throw std::runtime_error(get_formulation_type() + " received invalid output forcing name " + output_name);
            }
            // TODO: do this, or something better, later; right now, just assume anything using this as a provider is
            //  consistent with times
            /*
            if (last_model_response_delta == 0 && last_model_response_start_time == 0) {
                throw runtime_error(get_formulation_type() + " does not properly set output time validity ranges "
                                                             "needed to provide outputs as forcings");
            }
            */

            // check if output is available from BMI
            std::string bmi_var_name;
            get_bmi_output_var_name(output_name, bmi_var_name);

            if( !bmi_var_name.empty() )
            {
                //Get forcing value from BMI variable
                // TODO: consider different way of handling (and how to document) cases like long double or unsigned
                //  long long that don't fit or might convert inappropriately
                double value = models::bmi::GetValue<double>(*get_bmi_model(), bmi_var_name, 0);

                // Convert units
                std::string native_units = get_bmi_model()->GetVarUnits(bmi_var_name);
                try {
                    return UnitsHelper::get_converted_value(native_units, value, output_units);
                }
                catch (UnitsHelper::unit_conversion_exception& uce){
                    uce.provider_model_name = get_bmi_model()->get_model_name();
                    uce.provider_var_name = bmi_var_name;
                    uce.unconverted_values = {value};
                    throw; // let caller's handle refusal policy
                }
            }

            //This is unlikely (impossible?) to throw since a pre-check on available names is done above. Assert instead?
            throw std::runtime_error(get_formulation_type() + " received invalid output forcing name " + output_name);
        }


        static bool is_var_name_in_collection(const std::vector<std::string> &all_names, const std::string &var_name) {
            return std::count(all_names.begin(), all_names.end(), var_name) > 0;
        }

        bool Bmi_Module_Formulation::is_bmi_input_variable(const std::string &var_name) const {
           return is_var_name_in_collection(get_bmi_input_variables(), var_name);
        }

        bool Bmi_Module_Formulation::is_bmi_output_variable(const std::string &var_name) const {
            return is_var_name_in_collection(get_bmi_output_variables(), var_name);
        }

        bool Bmi_Module_Formulation::is_property_sum_over_time_step(const std::string& name) const {
            // TODO: verify with some kind of proof that "always true" is appropriate
            return true;
        }

        const std::vector<std::string> Bmi_Module_Formulation::get_bmi_input_variables() const {
            return get_bmi_model()->GetInputVarNames();
        }

        const std::vector<std::string> Bmi_Module_Formulation::get_bmi_output_variables() const {
            return get_bmi_model()->GetOutputVarNames();
        }

        void Bmi_Module_Formulation::get_bmi_output_var_name(const std::string &name, std::string &bmi_var_name) const
        {
            //check standard output names first
            std::vector<std::string> output_names = get_bmi_model()->GetOutputVarNames();
            if (std::find(output_names.begin(), output_names.end(), name) != output_names.end()) {
                bmi_var_name = name;
            }
            else
            {
                //check mapped names
                std::string mapped_name;
                for (auto const& iter : bmi_var_names_map) {
                    if (iter.second == name) {
                        mapped_name = iter.first;
                        break;
                    }
                }
                //ensure mapped name maps to an output variable, see GH #393 =)
                if (std::find(output_names.begin(), output_names.end(), mapped_name) != output_names.end()){
                    bmi_var_name = mapped_name;
                }
                //else not an output variable
            }
        }

        void Bmi_Module_Formulation::determine_model_time_offset() {
            set_bmi_model_start_time_forcing_offset_s(
                    // TODO: Look at making this epoch start configurable instead of from forcing
                    forcing->get_data_start_time() - convert_model_time(get_bmi_model()->GetStartTime()));
        }

        const bool& Bmi_Module_Formulation::get_allow_model_exceed_end_time() const {
            return allow_model_exceed_end_time;
        }

        const std::string& Bmi_Module_Formulation::get_bmi_init_config() const {
            return bmi_init_config;
        }

        std::shared_ptr<models::bmi::Bmi_Adapter> Bmi_Module_Formulation::get_bmi_model() const {
            return bmi_model;
        }

        const time_t& Bmi_Module_Formulation::get_bmi_model_start_time_forcing_offset_s() const {
            return bmi_model_start_time_forcing_offset_s;
        }

        void Bmi_Module_Formulation::inner_create_formulation(const geojson::PropertyMap &properties, bool needs_param_validation) {
            // get this formulation's policy configurations
            parameter_policy_ = realization::config::parameter_policy_in(properties)
                                        .value_or(realization::config::ParameterPolicy{});
            unit_conversions_ = realization::config::unit_conversion_in(properties);
            if (needs_param_validation) {
                validate_parameters(properties);
            }
            // Required parameters first
            set_bmi_init_config(properties.at(BMI_REALIZATION_CFG_PARAM_REQ__INIT_CONFIG).as_string());
            set_bmi_main_output_var(properties.at(BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR).as_string());
            set_model_type_name(properties.at(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE).as_string());

            // Then optional ...

            auto uses_forcings_it = properties.find(BMI_REALIZATION_CFG_PARAM_OPT__USES_FORCINGS);
            if (uses_forcings_it != properties.end() && uses_forcings_it->second.as_boolean()) {
                throw std::runtime_error("The '" BMI_REALIZATION_CFG_PARAM_OPT__USES_FORCINGS "' parameter was removed and cannot be set");
            }

            auto forcing_file_it = properties.find(BMI_REALIZATION_CFG_PARAM_OPT__FORCING_FILE);
            if (forcing_file_it != properties.end() && forcing_file_it->second.as_string() != "") {
                throw std::runtime_error("The '" BMI_REALIZATION_CFG_PARAM_OPT__FORCING_FILE "' parameter was removed and cannot be set " + forcing_file_it->second.as_string());
            }

            if (properties.find(BMI_REALIZATION_CFG_PARAM_OPT__ALLOW_EXCEED_END) != properties.end()) {
                set_allow_model_exceed_end_time(
                        properties.at(BMI_REALIZATION_CFG_PARAM_OPT__ALLOW_EXCEED_END).as_boolean());
            }
            if (properties.find(BMI_REALIZATION_CFG_PARAM_OPT__FIXED_TIME_STEP) != properties.end()) {
                set_bmi_model_time_step_fixed(
                        properties.at(BMI_REALIZATION_CFG_PARAM_OPT__FIXED_TIME_STEP).as_boolean());
            }

            if (properties.find(BMI_REALIZATION_CFG_PARAM_OPT__CACHE_INPUT_VAR_METADATA) != properties.end()) {
                set_cache_input_var_metadata(
                        properties.at(BMI_REALIZATION_CFG_PARAM_OPT__CACHE_INPUT_VAR_METADATA).as_boolean());
            }

            auto std_names_it = properties.find(BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES);
            if (std_names_it != properties.end()) {
                geojson::PropertyMap names_map = std_names_it->second.get_values();
                for (auto& names_it : names_map) {
                    bmi_var_names_map.insert(
                            std::pair<std::string, std::string>(names_it.first, names_it.second.as_string()));
                }
            }

            // Do this next, since after checking whether other input variables are present in the properties, we can
            // now construct the adapter and init the model
            set_bmi_model(construct_model(properties));
            // set parameters, don't worry about replacement, we want them replaced here...
            set_initial_bmi_parameters(properties, /*warn_on_replace*/ false);

            // Make sure that this is able to interpret model time and convert to real time, since BMI model time is
            // usually starting at 0 and just counting up
            determine_model_time_offset();

            // Output variable subset and order, if present
            auto out_var_it = properties.find(BMI_REALIZATION_CFG_PARAM_OPT__OUT_VARS);
            if (out_var_it != properties.end()) {
                std::vector<geojson::JSONProperty> out_vars_json_list = out_var_it->second.as_list();
                std::vector<std::string> out_vars(out_vars_json_list.size());
                for (int i = 0; i < out_vars_json_list.size(); ++i) {
                    out_vars[i] = out_vars_json_list[i].as_string();
                }
                set_output_variable_names(out_vars);
            }
                // Otherwise, just take what literally is provided by the model
            else {
                set_output_variable_names(get_bmi_model()->GetOutputVarNames());
            }

            // Output header fields, if present. These label the output columns and must be 1:1 with
            // the output variables (header i names variable i); on a count mismatch, warn and fall
            // back to the variable names so the two stay positionally aligned.
            auto out_headers_it = properties.find(BMI_REALIZATION_CFG_PARAM_OPT__OUT_HEADER_FIELDS);
            if (out_headers_it != properties.end()) {
                std::vector<geojson::JSONProperty> out_headers_json_list = out_headers_it->second.as_list();
                std::vector<std::string> out_headers(out_headers_json_list.size());
                for (int i = 0; i < out_headers_json_list.size(); ++i) {
                    out_headers[i] = out_headers_json_list[i].as_string();
                }
                if (get_output_variable_names().size() == out_headers.size()) {
                    set_output_header_fields(out_headers);
                }
                else {
                    std::cerr << "WARN: configured output headers have " << out_headers.size()
                              << " fields, but there are " << get_output_variable_names().size()
                              << " output variables" << std::endl;
                    set_output_header_fields(get_output_variable_names());
                }
            }
            else {
                set_output_header_fields(get_output_variable_names());
            }

            // Finally, make sure this is set
            model_initialized = get_bmi_model()->is_model_initialized();

            // Get output variable names
            bool restored = false;
            if (model_initialized) {
                for (const std::string &output_var_name : get_bmi_model()->GetOutputVarNames()) {
                    available_forcings.push_back(output_var_name);
                    if (bmi_var_names_map.find(output_var_name) != bmi_var_names_map.end())
                        available_forcings.push_back(bmi_var_names_map[output_var_name]);
                }
                //Initialize all NgenBmiProtocols with the valid adapter pointer and any properties
                //provided in the read configuration.
                // Inject (and override, if present) the id separators a formulation knows about.
                geojson::PropertyMap with_separators = properties;
                with_separators.insert_or_assign(
                    models::bmi::protocols::ID_SEPARATORS_KEY,
                    geojson::JSONProperty(models::bmi::protocols::ID_SEPARATORS_KEY,
                                          std::string(compound_id_separators)));
                bmi_protocols = models::bmi::protocols::NgenBmiProtocols(get_bmi_model(),
                                                                         with_separators);

                // Engine-driven restore: if a `serialization.restore` block is
                // configured AND the model supports the protocol, the container
                // will locate the matching record in the shared file and write
                // its bytes back via SetValue(ngen::serialization_state, ...).
                // When restore is unconfigured, disabled, or unsupported by the
                // model, run() short-circuits and no mutation occurs. The Context
                // carries `compound_id()` so the lookup keys by the same identity
                // the save hook (checkpoint_state) will later use.
                models::bmi::protocols::Context restore_ctx{
                    /*current_time_step*/ 0,
                    /*total_steps*/       0,
                    /*timestamp*/         "create_model",
                    /*id*/                compound_id()
                };
                const auto status = bmi_protocols.run(
                        models::bmi::protocols::Protocol::DESERIALIZATION, restore_ctx);
                restored = status.has_value()
                        && *status == models::bmi::protocols::RunStatus::finished;

                // Deserialization *may* restore the internal model clock to its saved state.
                // Re-compute the forcing offset so the restored model time
                // is consistent with this run's start time;
                // otherwise forcing reads would shift by the time
                // elapsed in the saving run.
                if (get_bmi_model()->GetCurrentTime() != get_bmi_model()->GetStartTime()) {
                    set_bmi_model_start_time_forcing_offset_s(
                        forcing->get_data_start_time() - convert_model_time(get_bmi_model()->GetCurrentTime()));
                }
            }
            // A config restoring a run may have changed the configured parameters as well...
            // so we set them again, this time warning if they diverged, since that may or may
            // not be what the modeler actually intended...
            if (restored) {
                // on a 4 module test with SLoTH, making this second call can cost up to ~5% of
                // the initializization time, particularly with warn_on_replace, so its guarded
                // only when a restore is known to have run, and the parameters need re-applied.
                set_initial_bmi_parameters(properties, /*warn_on_replace*/ true);
            }
            // Nothing reads a model's variable metadata until the first fill, so a parameter
            // written above that re-sized a slot is reflected rather than cached stale.
            // with all modules loaded and types availble, we can warn about potential lossy conversions
            warn_on_type_conversions();
        }
        void Bmi_Module_Formulation::set_initial_bmi_parameters(const geojson::PropertyMap &properties,
                                                                bool warn_on_replace) {
            auto model = get_bmi_model();
            if( model == nullptr ) return;
            //Now that the model is ready, we can set some intial parameters passed in the config
            auto model_params = properties.find("model_params");
            if (model_params == properties.end()) return;

            for (auto& param : model_params->second.get_values()) {
                set_bmi_parameter(param.first, param.second, warn_on_replace);
            }
        }

        void Bmi_Module_Formulation::set_bmi_parameter(const std::string &name,
                                                   const detail::Bmi_Values &values) {
            const bool strict = parameter_policy_.refuses;
            std::optional<Bmi_Var_Details> var_info;
            try {
                var_info.emplace(Bmi_Var_Details::from_model(*get_bmi_model(), name, name));
            } catch (const std::exception &e) {
                detail::warn_or_refuse(strict, get_model_type_name(), name,
                                       std::string("the model does not report usable details"
                                                   " for it (") + e.what() + ")");
                return;
            }
            
            models::bmi::with_primitive_type(values.type, [&]<typename T>() {
                set_bmi_variable(*var_info, values.as<T>(), values.units.value_or(""),
                                 /*warn_on_replace*/ true, strict);
            });
        }

        void Bmi_Module_Formulation::set_bmi_parameter(const std::string &name,
                                                   const geojson::JSONProperty &value) {
            set_bmi_parameter(name, value, /*warn_on_replace*/ false);
        }

        void Bmi_Module_Formulation::set_bmi_parameter(const std::string &name,
                                                   const geojson::JSONProperty &value,
                                                   bool warn_on_replace) {
            const bool strict = parameter_policy_.refuses;

            std::optional<Bmi_Var_Details> var_info;
            try {
                var_info.emplace(Bmi_Var_Details::from_model(*get_bmi_model(), name, name));
            } catch (const std::exception &e) {
                detail::warn_or_refuse(strict, get_model_type_name(), name,
                                       std::string("the model does not report usable details"
                                                   " for it (") + e.what() + ")");
                return;
            }

            std::vector<long> long_vec;
            std::vector<double> double_vec;
            switch (value.get_type()) {
                case geojson::PropertyType::Natural:
                    value.as_vector(long_vec);
                    set_bmi_variable(*var_info, std::move(long_vec), std::string{},
                                     warn_on_replace, strict);
                    return;
                case geojson::PropertyType::Real:
                    value.as_vector(double_vec);
                    set_bmi_variable(*var_info, std::move(double_vec), std::string{},
                                     warn_on_replace, strict);
                    return;
                case geojson::PropertyType::List:
                    // if the elements can't convert to double, the vector will be empty
                    value.as_vector(double_vec);
                    if (double_vec.empty()) {
                        detail::warn_or_refuse(strict, get_model_type_name(), name,
                                "a non-numeric list cannot be passed as a BMI parameter");
                        return;
                    }
                    set_bmi_variable(*var_info, std::move(double_vec), std::string{},
                                     warn_on_replace, strict);
                    return;
                /* Not currently supporting string parameter values, nor native bool
                   (true/false) parameter values -- use int 0/1 for the latter. */
                default:
                    detail::warn_or_refuse(strict, get_model_type_name(), name,
                                           "a parameter of type "
                                           + geojson::get_propertytype_name(value.get_type())
                                           + " cannot be passed as a BMI parameter");
                    return;
            }
        }

        bool Bmi_Module_Formulation::is_bmi_model_time_step_fixed() const {
            return bmi_model_time_step_fixed;
        }

        bool Bmi_Module_Formulation::is_model_initialized() const {
            return model_initialized;
        }

        bool Bmi_Module_Formulation::is_input_variable_metadata_cached() const {
            return cache_input_variable_metadata;
        }

        void Bmi_Module_Formulation::set_allow_model_exceed_end_time(bool allow_exceed_end) {
            allow_model_exceed_end_time = allow_exceed_end;
        }

        void Bmi_Module_Formulation::set_bmi_init_config(const std::string &init_config) {
            bmi_init_config = init_config;
        }
        void Bmi_Module_Formulation::set_bmi_model(std::shared_ptr<models::bmi::Bmi_Adapter> model) {
            bmi_model = model;
        }

        void Bmi_Module_Formulation::set_bmi_model_start_time_forcing_offset_s(const time_t &offset_s) {
            bmi_model_start_time_forcing_offset_s = offset_s;
        }

        void Bmi_Module_Formulation::set_bmi_model_time_step_fixed(bool is_fix_time_step) {
            bmi_model_time_step_fixed = is_fix_time_step;
        }

        void Bmi_Module_Formulation::set_model_initialized(bool is_initialized) {
            model_initialized = is_initialized;
        }

        void Bmi_Module_Formulation::set_model_inputs_prior_to_update(const double &model_time, time_step_t t_delta) {
            time_t forcing_start = convert_model_time(model_time) + get_bmi_model_start_time_forcing_offset_s();
            if (cache_input_variable_metadata) {
                do_bmi_sets_from_stored_metadata(forcing_start, t_delta);
            }
            else {
                do_bmi_sets_with_full_refetch(forcing_start, t_delta);
            }
        }

        void Bmi_Module_Formulation::set_cache_input_var_metadata(bool cache_input_var_metadata) {
            cache_input_variable_metadata = cache_input_var_metadata;
        }

        void Bmi_Module_Formulation::do_bmi_sets_from_stored_metadata(const time_t &src_data_start, const time_step_t &t_delta) {
            if (bmi_input_var_details == nullptr) {
                initialize_bmi_input_var_metadata();
            }

            for (size_t i = 0; i < bmi_input_var_details->size(); i++) {
                perform_set(src_data_start, t_delta, bmi_input_providers->at(i), bmi_input_var_details->at(i));
            }
        }

        void Bmi_Module_Formulation::do_bmi_sets_with_full_refetch(const time_t& src_data_start, const time_step_t& t_delta) {
            for (std::string & var_name : get_bmi_model()->GetInputVarNames()) {
                std::string mapped_alias = get_config_mapped_variable_name(var_name);
                Bmi_Var_Details var_details =
                        Bmi_Var_Details::from_model(*get_bmi_model(), var_name, mapped_alias);

                perform_set(src_data_start, t_delta, get_provider_for_input_var(var_name, mapped_alias), &var_details);
            }
        }

        std::shared_ptr<data_access::GenericDataProvider>& Bmi_Module_Formulation::get_provider_for_input_var(const std::string& var_name, const std::string& mapped_alias) {
            // there is a subtlty that makes looking up the model name first more correct.
            // especially under a nesting/resolution scenario.
            auto name_iter = input_forcing_providers.find(var_name);
            if (name_iter != input_forcing_providers.end())
                return name_iter->second;

            if (mapped_alias == var_name)
                return forcing;

            auto alias_iter = input_forcing_providers.find(mapped_alias);
            if (alias_iter != input_forcing_providers.end())
                return alias_iter->second;

            return forcing;
        }

        void Bmi_Module_Formulation::initialize_bmi_input_var_metadata() {
            if (bmi_input_var_details != nullptr) {
                throw std::runtime_error("Cannot re-initialize module formulation bmi_input_var_details member");
            }
            bmi_input_var_details = std::make_unique<std::vector<Bmi_Var_Details*>>();
            bmi_input_providers = std::make_unique<std::vector<std::shared_ptr<data_access::GenericDataProvider>>>();
            for (std::string & var_name : get_bmi_model()->GetInputVarNames()) {
                std::string mapped_alias = get_config_mapped_variable_name(var_name);

                // First in pair will be iterator either to inserted item or to existing that prevents insert duplicate
                std::pair<std::set<Bmi_Var_Details>::iterator, bool> iter_and_result =
                    known_bmi_input_vars.insert(
                        Bmi_Var_Details::from_model(*get_bmi_model(), var_name, mapped_alias));

                bmi_input_var_details->push_back(const_cast<Bmi_Var_Details*>(&(*(iter_and_result.first))));
                bmi_input_providers->push_back(get_provider_for_input_var(var_name, mapped_alias));
            }
        }

        void Bmi_Module_Formulation::warn_on_type_conversions() const {
#ifndef NGEN_QUIET
            // What a slot holds is a property of the MODEL, not of the feature this
            // formulation runs for, so saying it once covers every catchment using that model.
            // Keyed by both, since a model has several slots and a run has several models.
            static std::mutex lock;
            // only need to check each model+slot pair once
            static std::set<std::string> checked;

            for (std::string &var_name : get_bmi_model()->GetInputVarNames()) {
                std::unique_lock<std::mutex> hold(lock);
                if (!checked.insert(get_model_type_name() + ":" + var_name).second) continue;
                hold.unlock();

                // Asked of the TYPE, because there are no values here to validate. A value
                // this run actually loses is refused where the conversion happens; this only
                // says the slot is one where that can happen. @see set_bmi_variable
                const models::bmi::primitive_type held_as =
                        Bmi_Var_Details::from_model(*get_bmi_model(), var_name,
                                                    get_config_mapped_variable_name(var_name))
                                .get_type();
                const bool whole_only = models::bmi::is_integral(held_as);
                const bool narrower = models::bmi::size_of(held_as) < sizeof(double);
                if (whole_only || narrower) {
                    logging::warning(
                            ("'" + get_model_type_name() + "' holds '" + var_name + "' as '"
                             + std::string(models::bmi::to_string(held_as))
                             + "', and it is filled from a provider, from a double. "
                             + (whole_only
                                        ? "A value that is not whole will truncate, losing "
                                          "the fraction."
                                        : "A value carrying more digits than that type keeps "
                                          "will lose them.")
                             + "\n").c_str());
                }
            }
#endif // NGEN_QUIET
        }

        void Bmi_Module_Formulation::perform_set(const time_t& src_data_start,
                                                 const time_step_t& t_delta,
                                                 const std::shared_ptr<data_access::GenericDataProvider>& provider,
                                                 const Bmi_Var_Details* var_details) const {
            // ask the provider for the name it knows the variable by,
            // and convert to the units the model expects.
            const std::string& alias = var_details->get_mapped_alias();
            const CatchmentAggrDataSelector asking(get_feature_id(), alias, src_data_start,
                                                   t_delta, var_details->get_units());

            std::vector<double> values;
            try {
                // get a single value or an array of values
                if (var_details->get_num_items() == 1) {
                    values.push_back(provider->get_value(asking));
                } else {
                    values = provider->get_values(asking);
                }
            } catch (UnitsHelper::unit_conversion_exception &uce) {
                // handle unit conversion per the configured policy
                values = unconverted_or_refuse(uce, "Bmi_Module_Formulation::perform_set",
                                               alias, uce.unconverted_values);
            }
            // Set the BMI variable, don't pass units here since they were either already converted
            // or are unconvertable anyways...
            set_bmi_variable(*var_details, std::move(values));
        }

        // All callers are in this translation unit at the moment, so this can live here.  It may need
        // to move to the header if its ever needed outside this TU to keep the linker happy.
        template <typename T>
        bool Bmi_Module_Formulation::set_bmi_variable(const Bmi_Var_Details &var_info,
                                                      std::vector<T> values,
                                                      const std::string &from_units,
                                                      bool warn_on_replace, bool strict) const
        {
            const std::string &name = var_info.get_name();

            // is it even settable???
            const std::size_t items = static_cast<std::size_t>(var_info.get_num_items());
            if (items == 0) {
                detail::warn_or_refuse(strict, get_model_type_name(), name,
                                       "the model reports no storage for it");
                return false;
            }

            // Broadcast a single scalar into an array, log the action.
            if (values.size() == 1 && items > 1) {
                logging::info(("broadcasting '" + name
                                  + "' from scalar to expected array\n").c_str());
                const T one = values.front();
                values.assign(items, one);
            }
            // any other mis-matched shape is not settable
            if (values.size() != items)
            {
                detail::warn_or_refuse(strict, get_model_type_name(), name, "it holds " + std::to_string(items) + " value(s) and "
                                       + std::to_string(values.size()) + " were given");
                return false;
            }

            // The converted values are kept in a buffer of their own rather than written back
            // over @p values, because a vector<T> holds only what T holds and converting is
            // what makes that lossy: 5 millimetres stored as an int is 0.005 metres once
            // converted, and 0 once that is put back in a vector<int>. The value would be
            // gone before the cast to this model's type, even where it wanted a double.
            const auto type = var_info.get_type();
            const std::string var_units = var_info.get_units();
            std::optional<std::vector<double>> in_model_units;
            if (!from_units.empty() && !var_units.empty()) {
                std::vector<double> as_read(values.begin(), values.end());
                std::vector<double> converted(as_read.size());
                try {
                    const UnitsHelper::normalized_units units(from_units, var_units);
                    UnitsHelper::convert_values(units, as_read.data(), converted.data(),
                                                as_read.size());
                } catch (UnitsHelper::unit_conversion_exception &uce) {
                    // enrich the error, pass along to unconverted_or_refuse
                    uce.provider_units = from_units;
                    uce.to_units = var_units;
                    converted = unconverted_or_refuse(
                            uce, get_formulation_type() + "::set_bmi_variable", name,
                            std::move(as_read));
                }
                // Need to check if we inadvetently changed a result by doing unit conversion via
                // a double buffer, e.g. "5001 mm" -> "m" has a value of "5.001" after conversion,
                // and giving that to the model may be incorrect.  This may need a configurable policy
                // at some point, for now it just always refuses to continue the run.
                const auto refuse = [&](const std::string &said) {
                    detail::warn_or_refuse(
                            /*strict, always*/ true, get_model_type_name(), name,
                            "converting '" + from_units + "' to '" + var_units + "' " + said
                                    + ". The model takes this variable as '"
                                    + std::string(models::bmi::to_string(type)) + "'");
                    return false;
                };
                switch (models::bmi::conversion_loss(type, converted.begin(),
                                                     converted.end())) {
                    case models::bmi::loss_type::none:
                        break;
                    case models::bmi::loss_type::out_of_range:
                        return refuse("would fall outside what that type holds");
                    case models::bmi::loss_type::not_whole:
                        return refuse("would truncate the resulting value(s)");
                    case models::bmi::loss_type::precision:
                        return refuse("would drop precision that type does not keep");
                }

                in_model_units = std::move(converted);
            }

            // converted values are always in <double>, unonverted are in model native type
            // write whichever buffer holds the values to send to the model.
            const auto write = [&](auto &use) {
                using V = typename std::decay_t<decltype(use)>::value_type;
                if (warn_on_replace) {
                    detail::warn_on_replace(*get_bmi_model(), get_model_type_name(), name, type,
                                            use);
                }
                try {
                    if (type == models::bmi::primitive_type_of<V>()) {
                        // no type casting needed
                        get_bmi_model()->SetValue(name, use.data());
                    } else {
                        const std::shared_ptr<void> casted =
                                models::bmi::get_values_as_type(type, use.begin(), use.end());
                        get_bmi_model()->SetValue(name, casted.get());
                    }
                } catch (const std::exception &e) {
                    detail::warn_or_refuse(strict, get_model_type_name(), name,
                                           std::string("failed to SetValue (") + e.what()
                                           + ")");
                    return false;
                } catch (...) {
                    detail::warn_or_refuse(strict, get_model_type_name(), name,
                                           "failed to SetValue");
                    return false;
                }
                return true;
            };

            return in_model_units ? write(*in_model_units) : write(values);
        }
}
