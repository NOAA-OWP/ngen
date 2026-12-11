#ifndef NGEN_BMI_MODULE_FORMULATION_H
#define NGEN_BMI_MODULE_FORMULATION_H

#include "ConfigurationException.hpp"
#include "utilities/logging_utils.h"
#include <utility>
#include <memory>
#include <optional>
#include "Bmi_Formulation.hpp"
#include "UnitsHelper.hpp"
#include "Bmi_Adapter.hpp"
#include <DataProvider.hpp>
#include "bmi_utilities.hpp"
#include "bmi/protocols.hpp"

#include <set>

using data_access::MEAN;
using data_access::SUM;

// Forward declaration to provide access to protected items in testing
class Bmi_Formulation_Test;
class Bmi_Multi_Formulation_Test;
class Bmi_Nested_Multi_Formulation_Test;
class Bmi_C_Formulation_Test;
class Bmi_Cpp_Formulation_Test;
class Bmi_C_Pet_IT;
class Bmi_Cpp_Multi_Array_Test;

namespace realization {

    /** Type to hold some certain details about a BMI module variable that the framework will need to use repeatedly. */
    class Bmi_Var_Details {

    public:

        //Bmi_Var_Details() : Bmi_Var_Details("", "", nullptr, -1, -1, "", "") { }

        Bmi_Var_Details(std::string name, std::string alias, const int item_size, const int num_items, models::bmi::primitive_type type, std::string units)
            : name(std::move(name)), mapped_alias(std::move(alias)), type(type), units(std::move(units)), item_size(item_size), num_items(num_items)
        {
            // The buffers built from these details are sized by item_size and addressed as type, so
            // the two disagreeing is caught once here rather than on every set.
            if (models::bmi::size_of(this->type) != static_cast<size_t>(item_size)) {
                throw std::runtime_error("Cannot use variable '" + this->name + "': its type " +
                                         models::bmi::to_string(this->type) + " is " +
                                         std::to_string(models::bmi::size_of(this->type)) +
                                         " bytes, but its items are " + std::to_string(item_size) + " bytes.");
            }
        }

        /**
         * Everything @p model reports about @p name, handed to the constructor.
         *
         * Units may be empty if the model does not report them.
         *
         * @throws std::exception whatever @p model raises for a name it does not have.
         */
        static Bmi_Var_Details from_model(models::bmi::Bmi_Adapter& model, const std::string& name,
                                          const std::string& alias) {
            const int item_size = model.GetVarItemsize(name);
            std::string units;
            try {
                units = model.GetVarUnits(name);
            } catch (const std::exception&) {
                units.clear();
            }
            return Bmi_Var_Details(name, alias, item_size,
                                   item_size > 0 ? model.GetVarNbytes(name) / item_size : 0,
                                   models::bmi::resolve_var_type(model, name), std::move(units));
        }

        Bmi_Var_Details(const Bmi_Var_Details& source) = default;

        friend bool operator<(const Bmi_Var_Details& lhs, const Bmi_Var_Details& rhs) {
            return std::tie(lhs.name, lhs.mapped_alias, lhs.type, lhs.units, lhs.item_size, lhs.num_items)
                   <
                   std::tie(rhs.name, rhs.mapped_alias, rhs.type, rhs.units, rhs.item_size, rhs.num_items);
        }

        const std::string& get_name() const {
            return name;
        }

        const std::string& get_mapped_alias() const {
            return mapped_alias;
        }

        models::bmi::primitive_type get_type() const {
            return type;
        }

        const std::string& get_units() const {
            return units;
        }

        int get_item_size() const {
            return item_size;
        }

        int get_num_items() const {
            return num_items;
        }

    private:
        /** The module's publicized name for this variable. */
        const std::string name;
        /** The framework's configured alias for the variable. */
        const std::string mapped_alias;
        /** The type of this variable's items. */
        const models::bmi::primitive_type type;
        /** String for variable's units. */
        const std::string units;
        /** The size of individual items for this variable. */
        int item_size;
        /** The number of items for this variable. */
        int num_items;
    };

    /**
     * Abstraction of a formulation with a single backing model object that implements the BMI.
     */
    class Bmi_Module_Formulation : public Bmi_Formulation {

    public:

        /**
         * Minimal constructor for objects initialize using the Formulation_Manager and subsequent calls to
         * ``create_formulation``.
         *
         * @param id
         * @param forcing_provider
         */
        Bmi_Module_Formulation(std::string id, std::shared_ptr<data_access::GenericDataProvider> forcing_provider)
                : Bmi_Formulation(std::move(id), forcing_provider) { }

        ~Bmi_Module_Formulation() override = default;

        void create_formulation(boost::property_tree::ptree &config, geojson::PropertyMap *global = nullptr) override;
        void create_formulation(geojson::PropertyMap properties) override;

        /**
         * Get the collection of forcing output property names this instance can provide.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * For this type, this is the collection of BMI output variables, plus any aliases included in the formulation
         * config's output variable mapping.
         *
         * @return The collection of forcing output property names this instance can provide.
         * @see ForcingProvider
         */
        std::span<const std::string> get_available_variable_names() const override;

        /**
         * @copydoc data_access::DataProvider::units_of
         *
         * Resolved to the model's own name as @ref get_value resolves it, then queried with
         * @c GetVarUnits. Nullopt where the name does not resolve, where the model answers
         * blank, or where @c GetVarUnits fails.
         */
        std::optional<std::string> units_of(const std::string &variable) const override;

        /**
         * Get the output variable values for the given time step, one per output column and positionally aligned
         * with @ref get_output_fields.
         *
         * The values are the model's calculated outputs for the time step; the time step index itself is not
         * included.
         *
         * Only the last processed time step is accessible, because formulations do not save results from previous
         * time steps; there is thus no valid time step before at least one call to @ref update has been made.
         * Throws `std::invalid_argument` if @p timestep is not the current (last processed) time step.
         *
         * @param timestep The time step for which data is desired.
         * @return The output values for the given time step, one per output column.
         */
        std::vector<double> get_output_values_for_timestep(int timestep) override;

        /**
         * Get this formulation's output fields (header name + units) in output order. Units come
         * straight from the backing BMI model (@c GetVarUnits) per output variable; std::nullopt when
         * the model reports none (GetVarUnits fails / BMI_FAILURE) rather than failing the run.
         */
        std::vector<utils::OutputField> get_output_fields() const override {
            // The output variables and their header (output) names are 1:1 and positionally aligned
            // (enforced at construction) -- variable i is written under header i. Build one field per
            // variable: units come from the model for that variable; the output name is its header
            // (which defaults to the variable name, or is a configured alias).
            const std::vector<std::string> &variables = get_output_variable_names();
            std::span<const std::string> headers = get_output_header_field_names();
            std::vector<utils::OutputField> fields;
            fields.reserve(variables.size());
            for (std::size_t i = 0; i < variables.size(); ++i) {
                // collec the OutputField using the variable's native units
                fields.emplace_back(variables[i], headers[i], units_of(variables[i]));
            }
            return fields;
        }

        /**
         * Get the model response for a time step.
         *
         * Get the model response for the provided time step, executing the backing model formulation one or more times
         * as needed.
         *
         * Function assumes the backing model has been fully initialized an that any additional input values have been
         * applied.
         *
         * The function throws an error if the index of a previously processed time step is supplied, except if it is
         * the last processed time step.  In that case, the appropriate value is returned as described below, but
         * without executing any model update.
         *
         * Assuming updating to the implied time is valid for the model, the function executes one or more model updates
         * to process future time steps for the necessary indexes.  Multiple time steps updates occur when the given
         * future time step index is not the next time step index to be processed.  Regardless, all processed time steps
         * have the size supplied in `t_delta`.
         *
         * However, it is possible to provide `t_index` and `t_delta` values that would result in the aggregate updates
         * taking the model's time beyond its `end_time` value.  In such cases, if the formulation config indicates this
         * model is not allow to exceed its set `end_time`, the function does not update the model and throws an error.
         *
         * The function will return the value of the primary output variable (see `get_bmi_main_output_var()`) for the
         * given time step after the model has been updated to that point. The type returned will always be a `double`,
         * with other numeric types being cast if necessary.
         *
         * The BMI spec requires for variable values to be passed to/from models via as arrays.  This function
         * essentially  treats the variable array reference as if it were just a raw pointer and returns the `0`-th
         * array value.
         *
         * @param t_index The index of the time step for which to run model calculations.
         * @param t_delta The duration, in seconds, of the time step for which to run model calculations.
         * @return The model's discharge for the step. A module runs one model, so this is
         *         always one contribution, under this formulation's @ref registered_id
         */
        Responses get_response(time_step_t t_index, time_step_t t_delta) override;

        void update(time_step_t t_index, time_step_t t_delta) override;

        /**
         * Get the inclusive beginning of the period of time over which this instance can provide data for this forcing.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * @return The inclusive beginning of the period of time over which this instance can provide this data.
         */
        time_t get_variable_time_begin(const std::string &variable_name);

        /**
         * Get the inclusive beginning of the period of time over which this instance can provide data for this forcing.
         *
         * This is part of the @ref DataProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * @return The inclusive beginning of the period of time over which this instance can provide this data.
         */
        long get_data_start_time() const override;

        long get_data_stop_time() const override;

        long record_duration() const override;

        /**
         * Get the current time for the backing BMI model in its native format and units.
         *
         * @return The current time for the backing BMI model in its native format and units.
         */
        const double get_model_current_time() const override;

        /**
         * Get the end time for the backing BMI model in its native format and units.
         *
         * @return The end time for the backing BMI model in its native format and units.
         */
        const double get_model_end_time() const override;

        const std::vector<std::string> &get_required_parameters() const override;

        /**
         * When possible, translate a variable name for a BMI model to an internally recognized name.
         *
         * Translate some BMI variable name to something recognized in some internal context for use within NGen.  Do
         * this according to the map of variable names supplied in the external formulation config.  If no mapping for
         * the given variable name was configured, return the variable name itself.
         *
         * For example, perhaps a BMI model has the input variable "RAIN_RATE."  Configuring this variable name to map
         * to "precip_rate" will allow the formulation to understand that this particular forcing field should be used
         * to set the model's "RAIN_RATE" variable.
         *
         * @param model_var_name The BMI variable name to translate so its purpose is recognized internally.
         * @return Either the internal equivalent variable name, or the provided name if there is not a mapping entry.
         */
        const std::string &get_config_mapped_variable_name(const std::string &model_var_name) const override;

        /** @copydoc Bmi_Formulation::set_identifier */
        void set_identifier(const std::string &model_var_name,
                            const std::string &identifier) override {
            bmi_var_names_map[model_var_name] = identifier;
        }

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
        size_t get_ts_index_for_time(const time_t &epoch_time) const override;

        /**
         * @brief Get the 1D values of a forcing property for an arbitrary time period, converting units if needed.
         * 
         * @param output_name The name of the forcing property of interest.
         * @param init_time The epoch time (in seconds) of the start of the time period.
         * @param duration_s The length of the time period, in seconds.
         * @param output_units The expected units of the desired output value.
         * @return std::vector<double> The 1D values of the forcing property for the described time period, with units converted if needed.
         * @throws std::out_of_range If data for the time period is not available.
         * @throws std::runtime_error output_name is not one of the available outputs of this provider instance.
         */
        std::vector<double> get_values(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod m=SUM) override;

        /**
         * Get the value of a forcing property for an arbitrary time period, converting units if needed.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * An @ref std::out_of_range exception should be thrown if the data for the time period is not available.
         *
         * @param output_name The name of the forcing property of interest.
         * @param init_time_epoch The epoch time (in seconds) of the start of the time period.
         * @param duration_seconds The length of the time period, in seconds.
         * @param output_units The expected units of the desired output value.
         * @return The value of the forcing property for the described time period, with units converted if needed.
         * @throws std::out_of_range If data for the time period is not available.
         * @see ForcingProvider::get_value
         */
        double get_value(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod m) override;


        bool is_bmi_input_variable(const std::string &var_name) const override;
        bool is_bmi_output_variable(const std::string &var_name) const override;

        /**
         * Test whether @ref set_model_inputs_prior_to_update caches and reuses input variable metadata.
         *
         * See @ref cache_input_variable_metadata and @ref set_cache_input_var_metadata for details.
         *
         * @return Whether input variable metadata is cached and reused across time steps, rather than re-fetched.
         */
        bool is_input_variable_metadata_cached() const;

        /**
         * Get whether a property's per-time-step values are each an aggregate sum over the entire time step.
         *
         * This is part of the @ref ForcingProvider interface.  This interface must be implemented for items of this
         * type to be usable as "forcing" providers for situations when some other object needs to receive as an input
         * (i.e., one of its forcings) a data property output from this object.
         *
         * Certain properties, like rain fall, are aggregated sums over an entire time step.  Others, such as pressure,
         * are not such sums and instead something else like an instantaneous reading or an average value.
         *
         * It may be the case that forcing data is needed for some discretization different than the forcing time step.
         * This aspect must be known in such cases to perform the appropriate value interpolation.
         *
         * For instances of this type, all output forcings fall under this category.
         *
         * @param name The name of the forcing property for which the current value is desired.
         * @return Whether the property's value is an aggregate sum, which is always ``true`` for this type.
         */
        bool is_property_sum_over_time_step(const std::string& name) const override;

        const std::vector<std::string> get_bmi_input_variables() const override;
        const std::vector<std::string> get_bmi_output_variables() const override;

        /** @copydoc Bmi_Formulation::get_bmi_parameter */
        detail::Bmi_Values get_bmi_parameter(const std::string &name) const override {
            // Read in the type the model declares
            const models::bmi::primitive_type type =
                    models::bmi::resolve_var_type(*get_bmi_model(), name);
            return models::bmi::with_primitive_type(type, [&]<typename T>() -> detail::Bmi_Values {
                const auto held = std::make_shared<std::vector<T>>(
                        models::bmi::GetValue<T>(*get_bmi_model(), name));
                if (held->empty())
                    throw std::runtime_error(get_model_type_name() + " holds no value for '"
                                             + name + "'" + SOURCE_LOC);
                // Aliasing: the void pointer keeps the vector alive, and frees it with the
                // last copy of this value.
                return {type, std::shared_ptr<void>(held, held->data()), held->size(),
                        data_access::reported_units(get_bmi_model()->GetVarUnits(name))};
            });
        }

        /** @copydoc Bmi_Formulation::is_bmi_parameter */
        bool is_bmi_parameter(const std::string &name) const override {
            const auto takes = get_bmi_input_variables();
            if (std::find(takes.begin(), takes.end(), name) != takes.end()) return false;
            try {
                // use GetVarUnits, because GerVarItemsize, GetVarNbytes and
                // GetVarType, may "create" variables on demand (Thanks, SLoTH...)
                // Convention requires a parameter reports *some* unit
                (void) get_bmi_model()->GetVarUnits(name);
                return true;
            } catch (...) {
                return false;
            }
        }

        /**
         * @copydoc Bmi_Formulation::set_bmi_parameter
         *
         * Set a bmi parameter using the provided values and units.
         * @see set_bmi_variable
         */
        void set_bmi_parameter(const std::string &name,
                           const detail::Bmi_Values &values) override;

        /**
         * @copydoc Bmi_Formulation::set_bmi_parameter(const std::string&,const geojson::JSONProperty&)
         *
         * One written value, read into values the model can be given, and set. Replaces
         * whatever the model held without reporting it; @see the overload taking
         * @p warn_on_replace for the case where that is worth knowing.
         */
        void set_bmi_parameter(const std::string &name,
                           const geojson::JSONProperty &value) override;

        /**
         * @copydoc set_bmi_parameter(const std::string&,const geojson::JSONProperty&)
         *
         * @param warn_on_replace Whether to report a value the model already held.
         */
        void set_bmi_parameter(const std::string &name, const geojson::JSONProperty &value,
                           bool warn_on_replace);

        /**
         * Keep @p provider as the source for this module's @p var_name, replacing whatever
         * was registered under that name before.
         */
        void set_input_provider(const std::string &var_name,
                                std::shared_ptr<data_access::GenericDataProvider> provider) override
        {
            input_forcing_providers[var_name] = std::move(provider);
        }

        virtual void check_mass_balance(const int& iteration, const int& total_steps, const std::string& timestamp) const override {
            // By identity, not locator: a report names the module rather than where it
            // happened to sit this run. Context keeps the reference, which compound_id
            // settles once and holds. @see Bmi_Formulation::compound_id
            //Create the protocol context, each member is const, and cannot change during the check
            models::bmi::protocols::Context ctx{iteration, total_steps, timestamp, compound_id()};
            (void) bmi_protocols.run(models::bmi::protocols::Protocol::MASS_BALANCE, ctx);
        }

        /** @brief Per-timestep save hook — see Formulation::checkpoint_state.
         *
         * Uses `compound_id()` (not raw `id`) for the Context so records land
         * in the shared checkpoint file keyed by the full engine-level
         * identity — single-BMI formulations tag with
         * `<catchment>:<model_type_name>`, multi submodules with the
         * three-part compound injected during submodule construction.
         */
        void checkpoint_state(const int& iteration, const int& total_steps, const std::string& timestamp) const override {
            models::bmi::protocols::Context ctx{iteration, total_steps, timestamp, compound_id()};
            (void) bmi_protocols.run(models::bmi::protocols::Protocol::SERIALIZATION, ctx);
        }

    protected:

        /**
         * @brief Get correct BMI variable name, which may be the output or something mapped to this output.
         *
         * @param name
         * @param bmi_var_name
         */
        void get_bmi_output_var_name(const std::string &name, std::string &bmi_var_name) const;

        /**
         * Construct model and its shared pointer, potentially supplying input variable values from config.
         *
         * Construct a model (and a shared pointer to it), checking whether additional input variable values are present
         * in the configuration properties and need to be used during model construction.
         *
         * @param properties Configuration properties for the formulation, potentially containing values for input
         *                   variables
         * @return A shared pointer to a newly constructed model object
         */
        virtual std::shared_ptr<models::bmi::Bmi_Adapter> construct_model(const geojson::PropertyMap& properties) = 0;

        /**
         * Determine and set the offset time of the model in seconds, compared to forcing data.
         *
         * BMI models frequently have their model start time be set to 0.  As such, to know what the forcing time is
         * compared to the model time, an offset value is needed.  This becomes important in situations when the size of
         * the time steps for forcing data versus model execution are not equal.  This method will determine and set
         * this value.
         */
        void determine_model_time_offset();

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

        const std::string &get_bmi_init_config() const;

        /**
         * Get the backing model object implementing the BMI.
         *
         * @return Shared pointer to the backing model object that implements the BMI.
         */
        std::shared_ptr<models::bmi::Bmi_Adapter> get_bmi_model() const;

        const time_t &get_bmi_model_start_time_forcing_offset_s() const override;

        /**
         * Universal logic applied when creating a BMI-backed formulation from NGen config.
         *
         * This performs all the necessary steps to initialize this formulation from provided configuration
         * properties. It is written in such a way that it can be used in appropriately crafted nested calls from both
         * public `create_formulation` implementations, thus allowing the primary formulation initialization logic to
         * be centralized and not duplicated.
         *
         * @param properties
         * @param needs_param_validation
         */
        void inner_create_formulation(const geojson::PropertyMap &properties, bool needs_param_validation);

        /**
         * Set the variable @p var_info describes in the held BMI model to @p values.
         *
         * The one entry point to SetValue on a bmi model.
         *
         * @p values are cast into the primitive type @p var_info reports. Must have a single value,
         * or a count of values equal to the model's item count.
         *
         * A single value provided for a model variable that takes multiple is broadcast to all items,
         * and a log entry is emitted for that broadcast.
         *
         * @param var_info What the held model reports about the variable to set. Must be a
         *        variable of THIS model: its name, type and item count are what the model is
         *        asked with, cast to, and sized against.
         * @param from_units What @p values are in; empty where they are already in the units
         *        @p var_info reports, which is the only case nothing is converted.
         * @param warn_on_replace Whether to report a value the model already held.
         * @param strict Whether a value that cannot be set terminates.  True by default.
         * @return Whether the SetValue operation was attempted and successful.
         * @throws realization::ConfigurationException under @ref strict.
         */
        template <typename T>
        bool set_bmi_variable(const Bmi_Var_Details &var_info, std::vector<T> values,
                              const std::string &from_units = "",
                              bool warn_on_replace = false, bool strict = true) const;

        /**
         * Checks for `model_params` in the parsed properties, and hands each
         * entry to @ref set_bmi_parameter.
         *
         * Does nothing where no backing model has been set.
         */
        void set_initial_bmi_parameters(const geojson::PropertyMap &properties,
                                        bool warn_on_replace = false);

        /**
         * Check the input/output connection types for possible conversion loss.
         *
         * Said at construction, after every parameter has been written, so it describes the
         * model the run will see. Silent under NGEN_QUIET, and fires once per model type and
         * slot rather than once per feature -- the slot is a property of the model, so a run
         * over a hydrofabric would otherwise repeat it for every catchment.
         *
         * @see set_bmi_variable for the refusal, and models::bmi::conversion_loss
         */
        void warn_on_type_conversions() const;

        /**
         * Test whether backing model has fixed time step size.
         *
         * @return Whether backing model has fixed time step size.
         */
        bool is_bmi_model_time_step_fixed() const override;

        /**
         * Test whether the backing model object has been initialize using the BMI standard ``Initialize`` function.
         *
         * @return Whether backing model object has been initialize using the BMI standard ``Initialize`` function.
         */
        bool is_model_initialized() const override;

        void set_allow_model_exceed_end_time(bool allow_exceed_end);

        void set_bmi_init_config(const std::string &init_config);

        /**
         * Set the backing model object implementing the BMI.
         *
         * @param model Shared pointer to the BMI model.
         */
        void set_bmi_model(std::shared_ptr<models::bmi::Bmi_Adapter> model);

        void set_bmi_model_start_time_forcing_offset_s(const time_t &offset_s);

        void set_bmi_model_time_step_fixed(bool is_fix_time_step);

        /**
         * Set whether the backing model object has been initialize using the BMI standard ``Initialize`` function.
         *
         * @param is_initialized Whether model object has been initialize using the BMI standard ``Initialize``.
         */
        virtual void set_model_initialized(bool is_initialized);

        /**
         * Set BMI input variable values for the model appropriately prior to calling its `BMI `update()``.
         *
         * Depending on the value of @ref cache_input_variable_metadata (`false` by default, but which can be controlled
         * using @ref set_cache_input_var_metadata), this will defer most of its execution to a call either to
         * @ref do_bmi_sets_from_stored_metadata or @ref do_bmi_sets_with_full_refetch.
         *
         * @param model_time The model's time prior to the update, in its internal units and representation.
         * @param t_delta The size of the time step over which the formulation is going to update the model, which might
         *                be different than the model's internal time step.
         */
        void set_model_inputs_prior_to_update(const double &model_time, time_step_t t_delta);

        /**
         * Set member variable indicating whether @ref set_model_inputs_prior_to_update should store and reuse metadata.
         *
         * Set the @ref cache_input_variable_metadata member variable, which indicates whether
         * @ref set_model_inputs_prior_to_update should store and reuse metadata, as opposed to refreshing such data
         * each time @ref set_model_inputs_prior_to_update is called.
         *
         * @param cache_input_var_metadata Whether @ref set_model_inputs_prior_to_update should store and reuse metadata
         */
        void set_cache_input_var_metadata(bool cache_input_var_metadata);

        /** The delta of the last model update execution (typically, this is time step size). */
        time_step_t last_model_response_delta = 0;
        /** The epoch time of the model at the beginning of its last update. */
        time_t last_model_response_start_time = 0;
        std::map<std::string, std::shared_ptr<data_access::GenericDataProvider>> input_forcing_providers;

        // Unit test access
        friend class ::Bmi_Formulation_Test;
        friend class ::Bmi_C_Formulation_Test;
        friend class ::Bmi_Multi_Formulation_Test;
        friend class ::Bmi_Nested_Multi_Formulation_Test;
        friend class ::Bmi_Cpp_Formulation_Test;
        friend class ::Bmi_Cpp_Multi_Array_Test;

        /**
         * Index value (0-based) of the time step that will be processed by the next update of the model.
         *
         * A formulation time step for BMI types can be thought of as the execution of a call to any of the functions of
         * the underlying BMI model that advance the model (either `update` or `update_until`). This member stores the
         * ordinal index of the next time step to be executed.  Except in the initial formulation state, this will be
         * one greater than the index of the last executed time step.
         *
         * E.g., on initialization, before any calls to @ref get_response, this value will be ``0``.  After a call to
         * @ref get_response (assuming ``0`` as the passed ``t_index`` argument), time step ``0`` will be processed, and
         * this member would be incremented by 1, thus making it ``1``.
         *
         * The member serves as an implicit marker of how many time steps have been processed so far.  Knowing this is
         * required to maintain valid behavior in certain things, such as @ref get_response (we may want to process
         * multiple time steps forward to a particular index other than the next, but it would not be valid to receive
         * a ``t_index`` earlier than the last processed time step) and @ref get_output_values_for_timestep (because
         * formulations do not save results from previous time steps, only the results from the last processed time step
         * can be used to generate output).
         */
        int next_time_step_index = 0;

    private:
        /**
         * BMI input variables details for all instances, cached to improve compute performance when setting values
         * prior to updates.
         */
        static std::set<Bmi_Var_Details> known_bmi_input_vars;

        /**
         * BMI input variables details for this instance, cached to improve compute performance when setting values
         * prior to updates.
         *
         * This will hold cached details on input variables needed by this instance during
         * @ref do_bmi_sets_from_stored_metadata at each time step.  It will be populated lazily on the first time step,
         * via a nested call to @ref initialize_bmi_input_var_metadata.
         *
         * These should be pointers to @ref Bmi_Var_Details instances in @ref known_bmi_input_vars.
         */
        std::unique_ptr<std::vector<Bmi_Var_Details*>> bmi_input_var_details;

        /**
         * Vector of data providers for BMI input vars, with the provider at an index corresponding to the var in
         * @ref bmi_input_var_details at the same index.
         *
         * As with @ref bmi_input_var_details, these should be populated during the first call to
         * @ref do_bmi_sets_from_stored_metadata via a nested call to @ref initialize_bmi_input_var_metadata.
         */
        std::unique_ptr<std::vector<std::shared_ptr<data_access::GenericDataProvider>>> bmi_input_providers;

        models::bmi::protocols::NgenBmiProtocols bmi_protocols;
        /**
         * Whether model ``Update`` calls are allowed and handled in some way by the backing model for time steps after
         * the model's ``end_time``.
         */
        bool allow_model_exceed_end_time = false;
        /** The set of available "forcings" (output variables, plus their mapped aliases) that the model can provide. */
        std::vector<std::string> available_forcings;
        std::string bmi_init_config;
        std::shared_ptr<models::bmi::Bmi_Adapter> bmi_model;
        /** Whether backing model has fixed time step size. */
        bool bmi_model_time_step_fixed = true;
        /**
         * The offset, converted to seconds, from the model's start time to the start time of the initial forcing time
         * step.
         */
        time_t bmi_model_start_time_forcing_offset_s;
        /** A configured mapping of BMI model variable names to standard names for use inside the framework. */
        std::map<std::string, std::string> bmi_var_names_map;
        bool model_initialized = false;

        std::vector<std::string> OPTIONAL_PARAMETERS = {
                BMI_REALIZATION_CFG_PARAM_OPT__USES_FORCINGS,
                BMI_REALIZATION_CFG_PARAM_OPT__FORCING_FILE,
                BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES,
                BMI_REALIZATION_CFG_PARAM_OPT__OUT_VARS,
                BMI_REALIZATION_CFG_PARAM_OPT__OUT_HEADER_FIELDS,
                BMI_REALIZATION_CFG_PARAM_OPT__ALLOW_EXCEED_END,
                BMI_REALIZATION_CFG_PARAM_OPT__FIXED_TIME_STEP,
                BMI_REALIZATION_CFG_PARAM_OPT__LIB_FILE
        };
        std::vector<std::string> REQUIRED_PARAMETERS = {
                BMI_REALIZATION_CFG_PARAM_REQ__INIT_CONFIG,
                BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR,
                BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
        };

        /** Whether @ref set_model_inputs_prior_to_update should store and reuse metadata. */
        bool cache_input_variable_metadata = false;

        /**
         * Set BMI input variables before `BMI update, using saved metadata rather than re-fetching or re-calculating.
         *
         * This is one of two available execution paths used by @ref set_model_inputs_prior_to_update for the bulk of
         * its behavior.  Certain metadata details about a BMI input variable must be available in order for the
         * framework to execute a `set_value` call: e.g., the data provider that is the correct source of input values,
         * the analogous C++ type, the number of items, etc.  In this execution option, that data is obtained once and
         * stored for subsequent reuse, optimizing compute at each time step a bit at the expense of memory.
         *
         * References to objects containing these details are stored within the @ref bmi_input_var_details vector,
         * populated on the first call to this function.  These are actually pointers to objects contained within the
         * @ref known_bmi_input_vars static member variable.
         *
         * An important consideration is that this function is not strictly safe relying only on guarantees provided by
         * BMI. Nothing within the BMI spec guarantees that, for example, a variable will not change the number of items
         * it contains. It is therefore possible, in general, for stored data to become stale for a properly implemented
         * BMI module.  In practice, however, any selected module's implementation details and behavior will be known
         * by the user, so users can elect to only use this execution path for @ref set_model_inputs_prior_to_update
         * when the BMI module itself guarantees such data cannot become stale.
         *
         * @param src_data_start The start time (in seconds) to use when retrieving data from the appropriate provider to
         *                      use for setting the model's variables.
         * @param t_delta The size of the time step over which the formulation is going to update the model, which might
         *                be different than the model's internal time step.
         */
        void do_bmi_sets_from_stored_metadata(const time_t &src_data_start, const time_step_t &t_delta);

        /**
         * Set BMI input variables before `BMI update, re-fetching and re-calculating required metadata each time.
         *
         * This is one of two available execution paths used by @ref set_model_inputs_prior_to_update for the bulk of
         * its behavior.  Certain metadata details about a BMI input variable must be available in order for the
         * framework to execute a `set_value` call: e.g., the data provider that is the correct source of input values,
         * the analogous C++ type, the number of items, etc.  In this execution option, that data is freshly obtained
         * - either recalculated, redetermined, or refetched from the BMI module itself - on every call to this method.
         * This results in less efficient compute but also reduced memory usage.
         *
         * An important consideration is that this function provides an execution option that is strictly safe relying
         * only on guarantees provided by BMI. Nothing within the BMI spec guarantees that, for example, a variable will
         * not change the number of items it contains.  If a configured module does (or may) change input variable
         * metadata, or if it is possible for a module to change the set of input variables, then this execution path
         * for @ref set_model_inputs_prior_to_update should be selected.
         *
         * BMI module.  In practice, however, any selected module's implementation details and behavior will be known
         * by the user, so users can elect to only use this execution path for @ref set_model_inputs_prior_to_update
         * when the BMI module itself guarantees such data cannot become stale.
         * better memory and safe for no guarantees
         *
         * @param src_data_start The start time (in seconds) to use when retrieving data from the appropriate provider to
         *                      use for setting the model's variables.
         * @param t_delta The size of the time step over which the formulation is going to update the model, which might
         *                be different than the model's internal time step.
         */
        void do_bmi_sets_with_full_refetch(const time_t &src_data_start, const time_step_t &t_delta);

        /**
         * Get the appropriate data provider to set inputs for this BMI variable.
         *
         * Get the appropriate data provider for setting values for this BMI variable from @ref input_forcing_providers.
         *
         * @param var_name The BMI variable name as retrievable directly via BMI.
         * @param mapped_alias The framework's internal mapped alias for this variable.
         * @return The appropriate data provider
         */
        std::shared_ptr<data_access::GenericDataProvider>& get_provider_for_input_var(const std::string& var_name, const std::string& mapped_alias);

        /**
         * Initialize the metadata as needed for @ref do_bmi_sets_from_stored_metadata.
         *
         * This will populate the @ref bmi_input_var_details member.  As metadata is gathered into @ref Bmi_Var_Details
         * objects, these will be inserted into to the @ref known_bmi_input_vars static member.  Pointers to the values
         * in that set are then added to @ref bmi_input_var_details.
         *
         * Should not be called before construction has finished writing parameters.
         * After this function is called, any further change to the backing model's
         * metadata won't be reflected in the cached details, and the cache cannot currently
         * be refreshed.
         */
        void initialize_bmi_input_var_metadata();

        /**
         * Do the action of retrieving data and setting values for an input variable ahead of advancing the model.
         *
         * @param src_data_start The start time (in seconds) to use when retrieving data from the appropriate provider
         *                       to use for setting the model's variables.
         * @param t_delta The size of the time step over which the formulation is going to update the model, which might
         *                be different than the model's internal time step.
         * @param provider The data provider from which to source the data to use to set the variable.
         * @param var_details Variable details struct containing the remainder of information required (e.g., var name).
         */
        void perform_set(const time_t &src_data_start,
                         const time_step_t &t_delta,
                         const std::shared_ptr<data_access::GenericDataProvider>& provider,
                         const Bmi_Var_Details *var_details) const;
    };

}

#endif //NGEN_BMI_MODULE_FORMULATION_H
