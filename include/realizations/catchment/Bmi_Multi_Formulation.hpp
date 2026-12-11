#ifndef NGEN_BMI_MULTI_FORMULATION_HPP
#define NGEN_BMI_MULTI_FORMULATION_HPP

#include <map>
#include <set>
#include <type_traits>
#include <vector>
#include "Bmi_Formulation.hpp"
#include "Bmi_Module_Formulation.hpp"
#include "realizations/config/properties.hpp"
#include "bmi.hpp"
#include "GenericDataProvider.hpp"
#include "WrappedDataProvider.hpp"
#include "LookbackProvider.hpp"
#include "ConfigurationException.hpp"
#include "ExternalIntegrationException.hpp"
#include "utilities/logging_utils.h"
#include <mediator/UnitsHelper.hpp>


class Bmi_Multi_Formulation_Test;
class Bmi_Nested_Multi_Formulation_Test;
class Bmi_Cpp_Multi_Array_Test;

namespace realization {

// Declared rather than included: only a signature below names it, and module_tree.hpp is a
// large header for a file this widely included. @see realizations/config/module_tree.hpp
namespace config { namespace multi {
    struct ModuleMetaData; struct MultiModule; class ModuleTree; struct Oracle; struct Bound;
} }


    /**
     * Abstraction of a formulation with multiple backing model object that implements the BMI.
     */
    class Bmi_Multi_Formulation : public Bmi_Formulation {

    public:

        typedef Bmi_Formulation nested_module_type;
        typedef std::shared_ptr<nested_module_type> nested_module_ptr;

        /**
         * Minimal constructor for objects initialize using the Formulation_Manager and subsequent calls to
         * ``create_formulation``.
         *
         * @param id
         * @param forcing_config
         */
        Bmi_Multi_Formulation(std::string id, std::shared_ptr<data_access::GenericDataProvider> forcing_provider)
                : Bmi_Formulation(std::move(id), forcing_provider) { };

        virtual ~Bmi_Multi_Formulation() {};

        virtual void check_mass_balance(const int& iteration, const int& total_steps, const std::string& timestamp) const final {
            for( const auto &module : modules ) {
                // TODO may need to check on outputs form each module indepdently???
                // Right now, the assumption is that if each component is mass balanced
                // then the entire formulation is mass balanced
                module->check_mass_balance(iteration, total_steps, timestamp);
            }
        };

        /** @brief Per-timestep save hook — dispatches to each submodule.
         *
         * The enclosing multi has no state of its own to checkpoint; each
         * submodule's `checkpoint_state` writes a record tagged with its
         * compound id (already populated with the three-part key by
         * `init_nested_module`).
         */
        void checkpoint_state(const int& iteration, const int& total_steps, const std::string& timestamp) const override final {
            for (const auto& module : modules) {
                module->checkpoint_state(iteration, total_steps, timestamp);
            }
        }

        /**
         * Convert a time value from the model to an epoch time in seconds.
         *
         * Model time values are typically (though not always) 0-based totals count upward as time progresses.  The
         * units are not necessarily seconds.  This performs the necessary lookup and conversion for such units, and
         * then shifts the value appropriately for epoch time representation.
         *
         * For this type, this function will behave in the same manner as the analogous function of the current
         * "primary" nested formulation, which is found in the instance's ordered collection of nested module
         * formulations at the index returned by @ref get_index_for_primary_module.
         *
         * @param model_time The time value in a model's representation that is to be converted.
         * @return The equivalent epoch time.
         */
        time_t convert_model_time(const double &model_time) const override {
            return convert_model_time(model_time, get_index_for_primary_module());
        }

        /**
         * Convert a time value from the model to an epoch time in seconds.
         *
         * Model time values are typically (though not always) 0-based totals count upward as time progresses.  The
         * units are not necessarily seconds.  This performs the necessary lookup and conversion for such units, and
         * then shifts the value appropriately for epoch time representation.
         *
         * For this type, this function will behave in the same manner as the analogous function of nested formulation
         * found at the provided index within the instance's ordered collection of nested module formulations.
         *
         * @param model_time The time value in a model's representation that is to be converted.
         * @return The equivalent epoch time.
         */
        inline time_t convert_model_time(const double &model_time, int module_index) const {
            return modules[module_index]->convert_model_time(model_time);
        }

        void create_formulation(boost::property_tree::ptree &config, geojson::PropertyMap *global = nullptr) override {
            geojson::PropertyMap options = this->interpret_parameters(config, global);
            create_multi_formulation(options, false);
        }

        void create_formulation(geojson::PropertyMap properties) override {
            create_multi_formulation(properties, true);
        }

        /**
         * Get whether a model may perform updates beyond its ``end_time``.
         *
         * Get whether model ``Update`` calls are allowed and handled in some way by the backing model for time steps
         * after the model's ``end_time``.   Implementations of this type should use this function to safeguard against
         * entering either an invalid or otherwise undesired state as a result of attempting to process a model beyond
         * its available data.
         *
         * As mentioned, even for models that are capable of validly handling processing beyond end time, it may be
         * desired that they do not for some reason (e.g., the way they account for the lack of input data leads to
         * valid but incorrect results for a specific application).  Because of this, whether models are allowed to
         * process beyond their end time is configuration-based.
         *
         * @return Whether a model may perform updates beyond its ``end_time``.
         */
        const bool &get_allow_model_exceed_end_time() const override;

        /**
         * Get the collection of forcing output property names this instance can provide.
         *
         * For this type, this is the collection of the names/aliases of the BMI output variables for nested modules;
         * i.e., the config-mapped alias for the variable when set in the realization config, or just the name when no
         * alias was included in the configuration.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * @return The collection of forcing output property names this instance can provide.
         * @see ForcingProvider
         */
        std::span <const std::string> get_available_variable_names() const override;

        /**
        * Get the input variables of 
        * the first nested BMI model.
        *
        * @return The input variables of the first nested BMI model.
        */
        const std::vector<std::string> get_bmi_input_variables() const override {
            return modules[0]->get_bmi_input_variables();
        }

        /**
         * Add @p provider to the pool the formulations nested here draw on, under @p var_name,
         * replacing whatever was registered under that name before.
         *
         * A multi has no BMI variable of its own to attach a provider to.
         */
        void set_input_provider(const std::string &var_name,
                                std::shared_ptr<data_access::GenericDataProvider> provider) override
        {
            availableData[var_name] = std::move(provider);
        }

        /**
         * A composition has no model of its own, so there is nothing to set.
         *
         * Unreachable through a configuration, since the transfer phase refuses a parameter
         * named on a composition. Present because every formulation answers this interface.
         */
        void set_bmi_parameter(const std::string &name, const detail::Bmi_Values &) override {
            throw realization::ConfigurationException(
                    get_formulation_type() + " cannot be given a '" + name
                    + "' parameter: it composes other modules rather than running a model.");
        }

        /**
         * @copydoc set_bmi_parameter(const std::string&,const detail::Bmi_Values&)
         *
         * A fan-out stated on a composition is spread to the modules beneath it before it
         * reaches anything, so what arrives here is never the composition itself.
         */
        void set_bmi_parameter(const std::string &name, const geojson::JSONProperty &) override {
            throw realization::ConfigurationException(
                    get_formulation_type() + " cannot be given a '" + name
                    + "' parameter: it composes other modules rather than running a model.");
        }

        const time_t &get_bmi_model_start_time_forcing_offset_s() const override;

        /**
         * Get the output variables of the last nested BMI model.
         *
         * @return The output variables of the last nested BMI model.
         */
        const std::vector<std::string> get_bmi_output_variables() const override {
            return modules.back()->get_bmi_output_variables();
        }

        /**
         * When possible, translate a variable name for a BMI model to an internally recognized name.
         *
         * Because of the implementation of this type, this function can only translate variable names for input or
         * output variables of either the first or last nested BMI module.  In cases when this is not possible, it will
         * return the original parameter.
         *
         * The function will only check input variable names for the first module and output variable names for the
         * last module.  Further, it will always check the first module first, returning if it finds a translation.
         * Only then will it check the last module.  This can be controlled by using the overloaded function
         * @ref get_config_mapped_variable_name(string, bool, bool).
         *
         * To perform a similar translation between modules, see the overloaded function
         * @ref get_config_mapped_variable_name(string, shared_ptr, shared_ptr).
         *
         * @param model_var_name The BMI variable name to translate so its purpose is recognized internally.
         * @return Either the translated equivalent variable name, or the provided name if there is not a mapping entry.
         * @see get_config_mapped_variable_name(string, bool, bool)
         * @see get_config_mapped_variable_name(string, shared_ptr, shared_ptr)
         */
        const std::string &get_config_mapped_variable_name(const std::string &model_var_name) const override;

        /**
         * When possible, translate a variable name for the first or last BMI model to an internally recognized name.
         *
         * Because of the implementation of this type, this function can only translate variable names for input or
         * output variables of either the first or last nested BMI module.  In cases when this is not possible, it will
         * return the original parameter.
         *
         * The function can only check input variable names for the first module and output variable names for the
         * last module.  Parameters control whether each is actually checked.  When both are ``true``, it will always
         * check the first module first, returning if it finds a translation without checking the last.
         *
         * @param model_var_name The BMI variable name to translate so its purpose is recognized internally.
         * @param check_first Whether an input variable mapping for the first module should sought.
         * @param check_last Whether an output variable mapping for the last module should sought.
         * @return Either the translated equivalent variable name, or the provided name if there is not a mapping entry.
         */
        const std::string &get_config_mapped_variable_name(const std::string &model_var_name, bool check_first, bool check_last) const;

        /**
         * When possible, translate the name of an output variable for one BMI model to an input variable for another.
         *
         * This function behaves similarly to @ref get_config_mapped_variable_name(string), except that is performs the
         * translation between modules (rather than between a module and the framework).  As such, it is designed for
         * translation between two sequential models, although this is not a requirement for valid execution.
         *
         * The function will first request the mapping for the parameter name from the outputting module, which will either
         * return a mapped name or the original param.  It will check if the returned value is one of the advertised BMI input
         * variable names of the inputting module; if so, it returns that name.  Otherwise, it proceeds.
         *
         * The function then iterates through all the BMI input variable names for the inputting module.  If it finds any that
         * maps to either the original parameter or the mapped name from the outputting module, it returns it.
         *
         * If neither of those find a mapping, then the original parameter is returned.
         *
         * Note that if this is not an output variable name of the outputting module, the function treats this as a no-mapping
         * condition and returns the parameter.
         *
         * @param output_var_name The output variable to be translated.
         * @param out_module The module having the output variable.
         * @param in_module The module needing a translation of ``output_var_name`` to one of its input variable names.
         * @return Either the translated equivalent variable name, or the provided name if there is not a mapping entry.
         */
        const std::string &get_config_mapped_variable_name(const std::string &output_var_name,
                                                           const std::shared_ptr<Bmi_Formulation>& out_module,
                                                           const std::shared_ptr<Bmi_Formulation>& in_module) const;

        /**
         * Get the inclusive beginning of the period of time over which this instance can provide data for this forcing.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * @return The inclusive beginning of the period of time over which this instance can provide this data.
         */


        long get_data_start_time() const override
        {
            return get_variable_time_begin("");
        }

        /**
         * Get the inclusive beginning of the period of time over which this instance can provide data for this forcing.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * @return The inclusive beginning of the period of time over which this instance can provide this data.
         */

        time_t get_variable_time_begin(const std::string &variable_name) const {
            // when unspecified, assume all data is available for the same range.
            // If no variable_name, use forcing ...
            if (variable_name == "*" || variable_name.empty()) {
                return forcing->get_data_start_time();
            }
            // If not found ...
            const auto held = availableData.find(variable_name);
            if (held == availableData.end()) {
                throw std::runtime_error(get_formulation_type() + " cannot get output time for unknown \"" + variable_name + "\"");
            }
            return held->second->get_data_start_time();
        }

        /**
         * Get the exclusive ending of the period of time over which this instance can provide data for this forcing.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * @return The exclusive ending of the period of time over which this instance can provide this data.
         */

        long get_data_stop_time() const override
        {
            return get_variable_time_end("");
        }

        /**
         * Get the exclusive ending of the period of time over which this instance can provide data for this forcing.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * @return The exclusive ending of the period of time over which this instance can provide this data.
         */
        //time_t get_forcing_output_time_end(const std::string &forcing_name) {
        time_t get_variable_time_end(const std::string &variable_name) const {
            // when unspecified, assume all data is available for the same range.
            // If no variable_name, use forcing ...
            if (variable_name == "*" || variable_name.empty()) {
                return forcing->get_data_stop_time();
            }
            // If not found ...
            const auto held = availableData.find(variable_name);
            if (held == availableData.end()) {
                throw std::runtime_error(get_formulation_type() + " cannot get output time for unknown \"" + variable_name + "\"");
            }
            return held->second->get_data_stop_time();
        }

        long record_duration() const override
        {
            std::string var_name;
            for (const auto &provider : availableData)
            {
                var_name = provider.first;
                //TODO: Find a probably more performant way than trial and exception here.
                try {
                    return provider.second->record_duration();
                }
                catch (...){
                    continue;
                }
            }

            // If not found ...
            const auto held = availableData.find(var_name);
            if (held == availableData.end()) {
                throw std::runtime_error(get_formulation_type() + " cannot get output record duration for unknown \"" + var_name + "\"");
            }
            return held->second->record_duration();
        }

        std::string get_formulation_type() const override {
            return "bmi_multi";
        }

        /**
         * Get the current time for the primary nested BMI model in its native format and units.
         *
         * @return The current time for the primary nested BMI model in its native format and units.
         */
        const double get_model_current_time() const override {
            return modules[get_index_for_primary_module()]->get_model_current_time();
        }

        /**
         * Get the end time for the primary nested BMI model in its native format and units.
         *
         * @return The end time for the primary nested BMI model in its native format and units.
         */
        const double get_model_end_time() const override {
            return modules[get_index_for_primary_module()]->get_model_end_time();
        }

        /**
         * Get the end time for the primary nested BMI model in its native format and units.
         *
         * @return The end time for the primary nested BMI model in its native format and units.
         */
        const double get_model_start_time() {
            return modules[get_index_for_primary_module()]->get_data_start_time();
        }

        std::vector<double> get_output_values_for_timestep(int timestep) override;

        /**
         * Get this formulation's output fields (header name + units) in output order. The units come
         * from the submodule that produces each variable -- the same source its value comes from --
         * by reusing the submodules' own output fields.
         */
        std::vector<utils::OutputField> get_output_fields() const override;

        /** What keys a BMI Multi realization config block requires. */
        const std::vector<std::string> &get_required_parameters() const override {
            return REQUIRED_PARAMETERS;
        }

        /**
         * Find the module providing the main output for this composition.
         * 
         * Descends the last configured module until a a non-multi is reached.
         *
         * @see Bmi_Formulation::main_output_source
         */
        std::pair<std::shared_ptr<Bmi_Formulation>, std::string> main_output_source(
                const std::shared_ptr<Bmi_Formulation> &) const override {
            if (modules.empty()) return {nullptr, {}};
            const nested_module_ptr &last = modules.back();
            return last->main_output_source(last);
        }  
    
        /**
         * Identifiers for everything in @ref routable_runoff, which is everything this
         * answers with. A composition routing nothing by name has one entry carrying this
         * formulation's own identity.
         */
        std::vector<ngen::FormulationNameRegistry::Id> response_ids() const override {
            std::vector<ngen::FormulationNameRegistry::Id> names;
            names.reserve(routable_runoff.size());
            for (const RoutableRunoff &routable : routable_runoff)
                names.push_back(routable.id());
            return names;
        }

        Responses get_response(time_step_t t_index, time_step_t t_delta) override;

        /**
         * Get the index of the forcing time step that contains the given point in time.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * An @ref std::out_of_range exception should be thrown if the time is not in any time step.
         *
         * @param epoch_time The point in time, as a seconds-based epoch time.
         * @return The index of the forcing time step that contains the given point in time.
         * @throws std::out_of_range If the given point is not in any time step.
         */
        size_t get_ts_index_for_time(const time_t &epoch_time) const override {
            // TODO: come back and implement if actually necessary for this type; for now don't use
            throw std::runtime_error("Bmi_Multi_Formulation does not yet implement get_ts_index_for_time");
        }

        /**
         * Get the value of a forcing property for an arbitrary time period, converting units if needed.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * For this type, the @ref availableData map contains available properties and either the external forcing
         * provider or the internal nested module that provides that output property.  That member is set during
         * creation, within the @ref create_multi_formulation function. This function implementation simply defers to
         * the function of the same name in the appropriate nested forcing provider.
         *
         * An @ref std::out_of_range exception should be thrown if the data for the time period is not available.
         *
         * @param output_name The name of the forcing property of interest.
         * @param init_time_epoch The epoch time (in seconds) of the start of the time period.
         * @param duration_seconds The length of the time period, in seconds.
         * @param output_units The expected units of the desired output value.
         * @return The value of the forcing property for the described time period, with units converted if needed.
         * @throws std::out_of_range If data for the time period is not available.
         */
        double get_value(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod m) override
        {
            // If not found ...
            const auto held = availableData.find(selector.get_variable_name());
            if (held == availableData.end()) {
                throw std::runtime_error(get_formulation_type() + " cannot get output value for unknown " + selector.get_variable_name() + SOURCE_LOC);
            }
            return held->second->get_value(unqualified_selector(selector), m);
        }

        std::vector<double> get_values(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod m) override
        {
            const auto held = availableData.find(selector.get_variable_name());
            if (held == availableData.end()) {
                throw std::runtime_error(get_formulation_type() + " cannot get output values for unknown " + selector.get_variable_name() + SOURCE_LOC);
            }
            return held->second->get_values(unqualified_selector(selector), m);
        }

        /**
         * @copydoc data_access::DataProvider::units_of
         *
         * The units reported by whoever produces @p variable; a composition has none of its
         * own. Found by the registered name, then asked of the producer by the unqualified
         * one. Nullopt where nothing here answers to the name, or the producer reports none.
         */
        std::optional<std::string> units_of(const std::string &variable) const override {
            const auto held = availableData.find(variable);
            if (held == availableData.end()) return std::nullopt;
            return held->second->units_of(Bmi_Formulation::unqualified(variable));
        }

        /**
         * @p selector with its variable name unqualified. @see Bmi_Formulation::unqualified
         */
        CatchmentAggrDataSelector unqualified_selector(
                const CatchmentAggrDataSelector &selector) const {
            return CatchmentAggrDataSelector(selector.get_id(),
                                             unqualified(selector.get_variable_name()),
                                             selector.get_init_time(),
                                             selector.get_duration_secs(),
                                             selector.get_output_units());
        }

        bool is_bmi_input_variable(const std::string &var_name) const override;

        /**
         * Test whether all backing models have fixed time step size.
         *
         * @return Whether all backing models has fixed time step size.
         */
        bool is_bmi_model_time_step_fixed() const override;

        bool is_bmi_output_variable(const std::string &var_name) const override;

        /**
         * Test whether all backing models have been initialize using the BMI standard ``Initialize`` function.
         *
         * @return Whether all backing models have been initialize using the BMI standard ``Initialize`` function.
         */
        bool is_model_initialized() const override;

        /**
         * Get whether a property's per-time-step values are each an aggregate sum over the entire time step.
         *
         * Certain properties, like rain fall, are aggregated sums over an entire time step.  Others, such as pressure,
         * are not such sums and instead something else like an instantaneous reading or an average value.
         *
         * It may be the case that forcing data is needed for some discretization different than the forcing time step.
         * This aspect must be known in such cases to perform the appropriate value interpolation.
         *
         * For instances of this type, all output forcings fall under this category.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * @param name The name of the forcing property for which the current value is desired.
         * @return Whether the property's value is an aggregate sum.
         */
        bool is_property_sum_over_time_step(const std::string &name) const override {
            const auto held = availableData.find(name);
            if (held == availableData.end()) {
                throw std::runtime_error(
                        get_formulation_type() + " cannot get whether unknown property " + name + " is summation");
            }
            return held->second->is_property_sum_over_time_step(name);
        }

        /**
         * Get whether this time step goes beyond this formulations (i.e., any of it's modules') end time.
         *
         * @param t_index The time step index in question.
         * @return Whether this time step goes beyond this formulations (i.e., any of it's modules') end time.
         */
        bool is_time_step_beyond_end_time(time_step_t t_index);

        /**
         * Get the index of the primary module.
         *
         * @return The index of the primary module.
         */
        inline int get_index_for_primary_module() const {
            return primary_module_index;
        }

        /**
         * Set the index of the primary module.
         *
         * Note that this function does not alter the state of the class, or produce an error, if the index is out of
         * range.
         *
         * @param index The index for the module.
         */
        inline void set_index_for_primary_module(int index) {
            if (index < modules.size()) {
                primary_module_index = index;
            }
        }

        void update(time_step_t t_index, time_step_t t_delta) override;

    protected:

        /**
         * Creating a multi-BMI-module formulation from NGen config.
         *
         * @param properties
         * @param needs_param_validation
         * @throw ConfigurationException if the configuration is refused, carrying every fault
         *        the parse found rather than only the first. @see realization::config::refuse
         */
        void create_multi_formulation(const geojson::PropertyMap &properties, bool needs_param_validation);

        /**
         * Initialize a nested formulation from the given properties and update multi formulation metadata.
         *
         * This function creates a new formulation, processes the mapping of BMI variables, and adds outputs to the outer
         * module's provideable data items.
         *
         * Note that it is VERY IMPORTANT that ``properties`` argument`` is provided by value, as this copy is
         * potentially updated to perform per-feature pattern substitution for certain property element values.
         *
         * @tparam T The particular type for the nested formulation object.
         * @param identity What this level calls the new formulation and the model type at
         *        it, which together are what it is known by across runs. Given rather than
         *        read back, since @ref place is what puts it on the formulation.
         * @param locator Where this module sits for the length of the run, which is the
         *        level above's own locator with this one's position on the end. Positional
         *        and so not an identity. @see Formulation::get_id
         * @param properties A COPY of the nested module config properties for the nested formulation of interest.
         * @return
         */
        template<class T>
        std::shared_ptr<T> init_nested_module(const Bmi_Formulation::NamedFormulation &identity,
                                              std::string locator,
                                              geojson::PropertyMap properties) {
            std::shared_ptr<data_access::GenericDataProvider> wfp = std::make_shared<data_access::WrappedDataProvider>(this);
            std::shared_ptr<T> mod = std::make_shared<T>(locator, wfp);

            // A module's locator names where it sits, not what it models, so give it the
            // subject this formulation models. Set before create_formulation, like the compound
            // id below, so the module is never configured against the wrong one.
            mod->set_feature_id(get_feature_id());

            // Need to know if mod is a composer, or composee
            if constexpr (std::is_base_of_v<Bmi_Multi_Formulation, T>)
                mod->is_nested = true;

            // Since this is a nested formulation, support usage of the '{{id}}' syntax for init
            // config file paths. The subject, not this formulation's locator: a config writes
            // {{id}} meaning the catchment, and the two differ once this is itself nested.
            realization::config::pattern_substitution(properties, BMI_REALIZATION_CFG_PARAM_REQ__INIT_CONFIG,
                                                               "{{id}}", get_feature_id());

            // Place the module BEFORE create_formulation runs, so it is configured already
            // knowing where it sits: its name, its identity and its path are set together,
            // from the place this formulation settled for it when the configuration was read.
            place(*mod, identity.name, identity.model_type);

            // Call create_formulation to perform the rest of the typical initialization steps for the formulation.
            mod->create_formulation(properties);

            return mod;
        }

        /**
         * A mapping of data properties to their providers.
         *
         * Keys for the data properties are unique, name-like identifiers.  These could be a BMI output variable name
         * for a module, or a configuration-mapped alias of such a variable.  The intent is for any module needing any
         * input data to also have either an input variable name or input variable name mapping identical to one of
         * these keys (and though ordering is important at a higher level, it is not handled directly by this member).
         */
        std::map<std::string, std::shared_ptr<data_access::GenericDataProvider>> availableData;

    private:

        /** Refuse keys not valid for a bmi multi. */
        void refuse_keys(const geojson::PropertyMap &properties) const;

        /**
         * @p from's @p variable for the step it is on, as the depth a runoff is.
         *
         * A composition reads a runoff in two places -- whichever module answers for its main
         * output, and each module producing something it routes -- and they differ only in
         * which module and which name. Private because it is this class's two call sites that
         * justify it: a module reads its own main output inline, and nothing is served by a
         * shared read that every formulation must then be told the quantity for.
         *
         * Metres are asked for and a depth is what comes back, said together. Where the
         * producing model declares units that cannot be converted from, @ref
         * unconverted_or_refuse decides whether the run stops or carries on with the model's
         * own value.
         */
        ngen::Response read_runoff(data_access::GenericDataProvider &from,
                                                      const std::string &variable) const;

        /** One entry of `runoff_depth_variables`, settled to what produces it. */
        struct RoutableRunoff {
            /**
             * What this runoff reaches the nexus as, registered.
             *
             * The producing module's path within this feature with the variable on the end,
             * because a formulation routing two of its own variables contributes each
             * separately and the path alone would name both the same.
             */
            std::string routed_as;

            /** The module producing the depth; never null once construction has finished. */
            nested_module_ptr from;

            /** The variable, as that module publishes it, which is how it is addressed. */
            std::string variable;

            /**
             * @ref routed_as as the registry numbers it, resolved once on first use.
             *
             * Not resolved when this is built: @ref ngen::FormulationNameRegistry::sync
             * renumbers every id until the registry is sealed, which happens after the
             * formulations are. Every read of this comes after that.
             */
            ngen::FormulationNameRegistry::Id id() const {
                if (!resolved) resolved = ngen::FormulationNameRegistry::id_of(routed_as);
                return *resolved;
            }

            /** Empty until @ref id is first asked for. */
            mutable std::optional<ngen::FormulationNameRegistry::Id> resolved;
        };

        /**
         * The runoff this composition contributes, one entry per value, in configured order.
         *
         * NEVER empty. A composition routing nothing by name still contributes one runoff --
         * its main output variable, under this formulation's own identity.
         * Populated once at construction (see @ref handle_routing)
         */
        std::vector<RoutableRunoff> routable_runoff;

        /**
         * The windows to fill at a step boundary, each for a read answered with the
         * start-of-step value.
         *
         * Where the producer runs later, what it holds has not been recomputed yet and already
         * IS the start-of-step value; where it runs first, that value is gone unless something
         * kept it. So the keeping is done at the BOUNDARY, before any module of the step has
         * run, which is the one point every module is in the same known state whatever order
         * the middle of the step takes.
         *
         * Held by the root alone. A nested composition's own update begins after its earlier
         * siblings have run, which is not the boundary, so the root takes these for the whole
         * tree before anything in it runs.
         */
        std::vector<std::shared_ptr<data_access::LookbackProvider>> lookback_providers;

        /**
         * The period the step last computed covers, on the forcing's clock.
         *
         * A module's variable answers with whatever its model last computed, whatever period
         * is asked for; a forcing is a series, and the period is what picks a record out of
         * it. So a field reading a forcing has to be read over the step it is reported for,
         * and that is the step @ref update has just finished rather than the one the models
         * now stand at the start of.
         *
         * Recorded by @ref update, which is the only thing that sees the models before they
         * move and is told how far they are to move.
         */
        struct StepPeriod {
            /**
             * Where the step starts, as @ref get_bmi_model_start_time_forcing_offset_s puts
             * model time on the clock the forcing is indexed by.
             */
            time_t start_s = 0;
            /** How long it is: the delta @ref update was given, not an assumed hour. */
            time_step_t duration_s = 0;
        };

        /**
         * @name The passes a step is made of
         *
         * A step OPENS, then RUNS its modules. The opening is a boundary: every module has
         * ended the previous step and none has begun this one, so work done there is the same
         * whatever order the running pass takes, and whether it takes an order at all.
         *
         * The running pass is the only one carrying an order, and the order it carries is a
         * real constraint: a read asking for what its producer computed this step needs that
         * producer to have gone first.
         *
         * A step has a CLOSING boundary as well -- every module having ended this step -- and
         * nothing is done at it right now. When that hook is needed, a
         * `close_the_step(const StepPeriod& step)` should be added here, given the same step
         * @ref open_the_step was given and called AFTER @ref run_the_modules returns.
         *
         * @see update, which is these and the step counter.
         * @{
         */

        /**
         * Take what every @ref lookback_providers holds over @p step, which is what a read
         * declared a step behind answers with for the whole of it.
         */
        void open_the_step(const StepPeriod& step);

        /**
         * Move every module across @p step, in the configured order. The one pass with an
         * order, and what completing a step is.
         */
        void run_the_modules(time_step_t step, time_step_t t_delta);

        ///@}

        /** @copydoc StepPeriod */
        StepPeriod step_last_computed;

        /** The set of available "forcings" (output variables, plus their mapped aliases) this instance can provide. */
        std::vector<std::string> available_forcings;
        /**
         * What a level resolves against, borrowed for the length of one resolve.
         *
         * The four things every phase below reads: the tree this level built, what it was
         * configured with, what the framework forcing offers, and which formulation each
         * path reaches. Held by reference -- it outlives nothing.
         */
        struct Context {
            const realization::config::multi::ModuleTree &tree;
            const realization::config::multi::MultiModule &configured;
            const realization::config::multi::Oracle &oracle;
            const std::map<std::string, nested_module_ptr> &at_path;
        };

        /** What this level writes, and the headings over it. */
        void handle_outputs(const Context &context);

        /** What this level contributes to a nexus, and the one value it answers with where
            it routes nothing by name. */
        void handle_routing(const Context &context);

        /** Values taken from one module into another, applied before anything runs. */
        void handle_parameters(const Context &context,
                               const realization::config::ParameterPolicy &policy);

        /** What answers each module's reads, and what is kept at the step boundary for a
            read declared a step behind. */
        void handle_providers(const Context &context,
                              const realization::config::multi::Bound &settled,
                              const std::shared_ptr<data_access::WrappedDataProvider>
                                      &forcing_provider);

        /**
         * What the configuration asked for, settled against what the modules turned out to
         * have.
         *
         * Every read, every selection and every transfer is decided from what the phases in
         * here return, and a configuration none of them settles is refused rather than run.
         * Only the outermost composition does this. @see is_nested
         */
        void resolve_configuration(
                const realization::config::multi::ModuleTree &tree,
                const realization::config::multi::MultiModule &configured,
                const std::map<std::string, nested_module_ptr> &formulation_at_path,
                const realization::config::ParameterPolicy &policy,
                const std::shared_ptr<data_access::WrappedDataProvider> &forcing_provider);

        /**
         * Which module answers each output @p tree holds.
         *
         * A leaf is registered under its identifier -- the alias the configuration gave it,
         * or the model's own name when it gave none -- and under the model's name, each
         * qualified by the path reaching the module. The bare identifier is registered as
         * well when one leaf alone answers to it; when more than one does, a read has to say
         * which by qualifying it.
         *
         * Every identifier is advertised as a variable this composition provides, including
         * the contested ones a bare read is not answered for.
         */
        void register_data(
                const realization::config::multi::ModuleTree &tree,
                const std::map<std::string, nested_module_ptr> &formulation_at_path);

        /**
         * @name Walking what this composition holds
         *
         * A walk that accumulates into ONE container takes it as @p into, since that is how a
         * single container survives the recursion -- returning would mean merging at every
         * level. Where a public entry wraps such a walk it returns the container instead, so a
         * caller never names the type. @ref realization::config::multi::ModuleTree splits
         * `variables` and its own `gather` the same way.
         *
         * A walk building a result per LEVEL returns it directly: nothing accumulates across
         * siblings, so there is no container to carry down.
         */
        ///@{

        /**
         * What every model beneath @p level declares, shaped as the tree reads it.
         *
         * A composition holds rather than runs, so it has no slots of its own to report; what
         * it offers upward is every output leaf beneath it, which the tree works out. Only the
         * names @p asked_about are put to a model, since a parameter is anything it answers
         * for that is neither an input nor an output, and the configuration decides which
         * names could be meant.
         */
        static std::vector<realization::config::multi::ModuleMetaData> collect_metadata(
                Bmi_Multi_Formulation &level, const std::set<std::string> &asked_about);

        /**
         * Every module beneath @p level, at the path that reaches it.
         *
         * Keyed by the path @p level builds, which is relative to IT: a module held by `l1` is
         * `producer` to `l1` and `l1/producer` to the level above. A formulation's own
         * @ref Bmi_Formulation::place is absolute within the feature instead, composed from the
         * whole chain of composers. The two coincide only at the outermost level and must not
         * be used for each other.
         */
        static std::map<std::string, nested_module_ptr> collect_modules_by_path(
                Bmi_Multi_Formulation &level);

        /**
         * @copybrief collect_modules_by_path
         *
         * @param prefix The path reaching @p level, empty at the outermost.
         * @param into Where each module found is recorded.
         */
        static void gather_by_path(const std::string &prefix, Bmi_Multi_Formulation &level,
                                   std::map<std::string, nested_module_ptr> &into);

        ///@} // Walking what this composition holds

        /** The nested BMI modules composing this multi-module formulation, in their order of execution. */
        std::vector<nested_module_ptr> modules;
        std::vector<std::string> module_types;

        /**
         * Whether a composition holds this one, in which case it does not resolve.
         *
         * @see init_nested_module, which sets it before the nested composition is configured.
         */
        bool is_nested = false;
        /**
         * The step this composition computes next, 0-based, surviving between calls.
         *
         * Where @ref update has GOT TO, against the `t_index` a caller asks it to reach:
         * a cursor and a destination, and the steps between them are what one call runs.
         * The two meet only in that loop's condition, which is why a caller naming a step
         * already computed moves nothing and a second call with the same index is harmless.
         *
         * Each module keeps a cursor of its own and they advance together, so this one
         * speaks for the composition rather than for any module in it.
         */
        int next_time_step_index = 0;
        /** The index of the "primary" nested module, used when functionality is deferred to a particular module's behavior. */
        int primary_module_index = -1;

        static const std::vector<std::string> REQUIRED_PARAMETERS;

        friend Bmi_Multi_Formulation_Test;
        friend class ::Bmi_Nested_Multi_Formulation_Test;
        friend class ::Bmi_Cpp_Multi_Array_Test;

    };
}

#endif //NGEN_BMI_MULTI_FORMULATION_HPP
