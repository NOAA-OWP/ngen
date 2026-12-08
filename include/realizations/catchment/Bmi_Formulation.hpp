#ifndef NGEN_BMI_FORMULATION_HPP
#define NGEN_BMI_FORMULATION_HPP

#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <memory>
#include <span>
#include "realizations/config/global_config.hpp"
#include <mediator/UnitsHelper.hpp>
#include "Formulation.hpp"
#include "GenericDataProvider.hpp"
#include "utilities/serialization/id_predicates.hpp"
#include "core/FormulationNameRegistry.hpp"
#include "utilities/bmi_primitive_type.hpp"
#include <optional>
#include <stdexcept>

// Define the configuration parameter names used in the realization/formulation config JSON file
// First the required:
#define BMI_REALIZATION_CFG_PARAM_REQ__INIT_CONFIG "init_config"
#define BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR "main_output_variable"
#define BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE "model_type_name"
// User defined name for the instance of the formulation identified by model_type_name
#define BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME "instance_name"
#define BMI_REALIZATION_CFG_PARAM_REQ__MODULES "modules"
#define BMI_REALIZATION_CFG_PARAM_OPT__DEFAULT_OUT_VALS "default_output_values"
#define BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS "model_params"

// Then the optional
#define BMI_REALIZATION_CFG_PARAM_OPT__USES_FORCINGS "uses_forcing_file"
#define BMI_REALIZATION_CFG_PARAM_OPT__FORCING_FILE "forcing_file"
#define BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES "variables_names_map"
// TODO: change this (and output_header_fields) to something like output_file_variables to distinguish from BMI output variables
#define BMI_REALIZATION_CFG_PARAM_OPT__OUT_VARS "output_variables"
#define BMI_REALIZATION_CFG_PARAM_OPT__OUT_HEADER_FIELDS "output_header_fields"
//! Which of a composition's values reach a nexus, each a depth in m routed on its own.
#define BMI_REALIZATION_CFG_PARAM_OPT__RUNOFF_DEPTH_VARS "runoff_depth_variables"
#define BMI_REALIZATION_CFG_PARAM_OPT__ALLOW_EXCEED_END "allow_exceed_end_time"
#define BMI_REALIZATION_CFG_PARAM_OPT__FIXED_TIME_STEP "fixed_time_step"
#define BMI_REALIZATION_CFG_PARAM_OPT__LIB_FILE "library_file"
#define BMI_REALIZATION_CFG_PARAM_OPT__PYTHON_TYPE_NAME "python_type"
#define BMI_REALIZATION_CFG_PARAM_OPT__PYTHON_MODULE_PATH "module_path"
#define BMI_REALIZATION_CFG_PARAM_OPT__REGISTRATION_FUNC "registration_function"
#define BMI_REALIZATION_CFG_PARAM_OPT__CPP_CREATE_FUNC "create_function"
#define BMI_REALIZATION_CFG_PARAM_OPT__CPP_DESTROY_FUNC "destroy_function"
#define BMI_REALIZATION_CFG_PARAM_OPT__CPP_CREATE_FUNC_DEFAULT "bmi_model_create"
#define BMI_REALIZATION_CFG_PARAM_OPT__CPP_DESTROY_FUNC_DEFAULT "bmi_model_destroy"
#define BMI_REALIZATION_CFG_PARAM_OPT__CACHE_INPUT_VAR_METADATA "cache_input_variable_metadata"

/* *************** See also the Forcing.h file for several CSDMS Standard Names definitions *************** */

// Forward declaration to provide access to protected items in testing
class Bmi_Formulation_Test;
class Bmi_C_Formulation_Test;
class Bmi_C_Pet_IT;

namespace realization {
  namespace detail {
    /** A type erased view of BMI values for moving across interface boundaries */
    struct Bmi_Values {
        models::bmi::primitive_type type;  //!< what @ref data points at
        std::shared_ptr<void> data;        //!< @ref count items of @ref type
        std::size_t count;                 //!< how many items @ref data holds
        std::optional<std::string> units;  //!< model's units, when available

        /**
         * The data as the typed vector.
         *
         * @throws std::logic_error Where @p T is not what @ref type says @ref data holds.
         */
        template <typename T>
        std::vector<T> as() const {
            if (models::bmi::primitive_type_of<T>() != type)
                throw std::logic_error(
                        std::string("Cannot get values as ")
                        + models::bmi::to_string(models::bmi::primitive_type_of<T>())
                        + ": the model reports the type as "
                        + models::bmi::to_string(type) + ".");
            const T *const first = static_cast<const T *>(data.get());
            return {first, first + count};
        }
    };
  } // namespace detail

    /**
     * Abstraction of formulation with backing model object(s) that implements the BMI.
     */
    class Bmi_Formulation : public Formulation, public data_access::GenericDataProvider {

    public:

        /**
         * Minimal constructor for objects initialized using the Formulation_Manager and subsequent calls to
         * ``create_formulation``.
         *
         * @param id
         * @param forcing
         */
        Bmi_Formulation(std::string id, std::shared_ptr<data_access::GenericDataProvider> forcing)
                : Formulation(id, forcing) { };


        virtual ~Bmi_Formulation() {};

        /**
         * Convert a time value from the model to an epoch time in seconds.
         *
         * Model time values are typically (though not always) 0-based totals count upward as time progresses.  The
         * units are not necessarily seconds.  This performs the necessary lookup and conversion for such units, and
         * then shifts the value appropriately for epoch time representation.
         *
         * @param model_time
         * @return
         */
        virtual time_t convert_model_time(const double &model_time) const = 0;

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
        virtual const bool &get_allow_model_exceed_end_time() const = 0;

        virtual const std::vector<std::string> get_bmi_input_variables() const = 0;

        /**
         * Supply the provider this formulation should read @p var_name from.
         *
         * The variable names come from the model, so a caller does not know them until this
         * formulation has been constructed.
         *
         * @param var_name The input variable the provider is for.
         * @param provider The provider to read it from.
         */
        virtual void set_input_provider(const std::string &var_name,
                                        std::shared_ptr<data_access::GenericDataProvider> provider) = 0;

        /**
         * Set @p name to @p values, where the values come from another model.
         *
         * The values arrive in the producing model's own type and units; both are converted
         * into this model's here.
         */
        virtual void set_bmi_parameter(const std::string &name,
                                   const detail::Bmi_Values &values) = 0;

        /**
         * Set @p name to @p value, extracted from the configuration.
         *
         * Nothing is converted: a configured value is assumed to have correct units.
         *
         * @p value is a number, or an array of them.
         */
        virtual void set_bmi_parameter(const std::string &name,
                                   const geojson::JSONProperty &value) = 0;

        /**
         * Get the values for the parameter @p name.
         *
         * @return The values, and the units the model reports for them where it reports any.
         * @throws std::logic_error Where this formulation runs no model of its own.
         */
        virtual detail::Bmi_Values get_bmi_parameter(const std::string &name) const {
            throw std::logic_error(get_formulation_type() + " holds no value of its own for '"
                                   + name + "'");
        }

        /**
         * Whether @p name is a parameter of the model this formulation runs.
         *
         * A parameter is a variable the model answers for and does not list as an input: an
         * input is refilled from its provider before every update. BMI enumerates only
         * inputs and outputs, so we query the model for a @ref name it may recognize.
         */
        virtual bool is_bmi_parameter(const std::string &name) const { return false; }

        const std::string &get_bmi_main_output_var() const {
            return bmi_main_output_var;
        }

        virtual const time_t &get_bmi_model_start_time_forcing_offset_s() const = 0;

        virtual const std::vector<std::string> get_bmi_output_variables() const = 0;

        /**
         * When possible, translate a variable name for a BMI model to an internally recognized name.
         *
         * @param model_var_name The BMI variable name to translate so its purpose is recognized internally.
         * @return Either the translated equivalent variable name, or the provided name if there is not a mapping entry.
         */
        virtual const std::string &get_config_mapped_variable_name(const std::string &model_var_name) const = 0;

        /**
         * Record that this formulation's @p model_var_name is known as @p identifier.
         *
         * @throws std::logic_error Where this formulation runs no model, and so has no
         *         variable to name.
         */
        virtual void set_identifier(const std::string &model_var_name,
                                    const std::string &identifier) {
            throw std::logic_error(
                    get_formulation_type() + " holds no model, and thus no variables. Variable '" + model_var_name
                    + "' cannot be identified as '" + identifier + "'");
        }

        /**
         * Get the current time for the backing BMI model in its native format and units.
         *
         * @return The current time for the backing BMI model in its native format and units.
         */
        virtual const double get_model_current_time() const = 0;

        /**
         * Get the end time for the backing BMI model in its native format and units.
         *
         * @return The end time for the backing BMI model in its native format and units.
         */
        virtual const double get_model_end_time() const = 0;

        /**
         * Get the name of the specific type of the backing model object.
         *
         * @return The name of the backing model object's type.
         */
        std::string get_model_type_name() const {
            return model_type_name;
        }

        /**
         * What this formulation instance is called.
         *
         * `model_type_name` says which model this runs; this says which instance of it this is.
         * Never empty: a formulation composing others names each one it builds, with the name
         * it gave itself or what it runs, and one that named itself nothing and that nothing
         * composed reports @ref default_instance_name.
         */
        const std::string &get_instance_name() const {
            return instance_name.empty() ? default_instance_name : instance_name;
        }

        /**
         * Get this formulation instance's compound identity.
         *
         * The feature it runs on, then the formulation on it as `<instance_name>:<model_type_name>`:
         *
         *   "cat-1@baseline:bmi_c_cfe"            a formulation named baseline on cat-1
         *   "cat-1@unnamed-instance:bmi_c_cfe"    the same, had it named itself nothing
         *
         * A composing formulation, such as Bmi_Multi_Formulation, should only append to the
         * existing identity (@ref nest_compound_id). So an identity always begins with its
         * feature and a `@`, and a composing formulation's identity is a prefix of every
         * identity beneath it.
         *
         * Created on first use and held for the lifetime of the formulation.
         *
         * @return This formulation's compound identity.
         */
        const std::string &compound_id() const {
            // No existing compound id, so encode from the base components.
            if (compound_id_.empty())
                compound_id_ = encode_compound_id(locator, get_instance_name(),
                                                  model_type_name);
            return compound_id_;
        }

        /**
         * Where this formulation sits within its feature: a path of instance names.
         *
         * This is the scope a name is resolved against while building, and it is the name
         * the response of this formulation is reported under.
         */
        const std::string &registered_path() const { return registered_path_; }

        /**
         * The registry id of this formulation's @ref registered_path.
         *
         * What identifies a response. A simulation can depend on it as a stable identity
         * throughout a single execution, so internal maps may key by it. A path is within a
         * feature, so this names a formulation only alongside a feature id -- that pair is
         * what a nexus is given. Every uncomposed formulation holds
         * @ref ngen::FormulationNameRegistry::unnamed, however differently each feature is
         * realized.
         *
         * @see ngen::FormulationNameRegistry
         */
        ngen::FormulationNameRegistry::Id registered_id() const {
            // Asked of the registry rather than kept, because @ref
            // ngen::FormulationNameRegistry::seal reassigns every id and a kept one would
            // then name a different formulation. The path is what does not move.
            return ngen::FormulationNameRegistry::id_of(registered_path_);
        }

        /**
         * Consult the unit conversion policy this formulation was configured with, and either
         * return @p unconverted or throw, where the conversion failed.
         *
         * @p unconverted is passed rather than read off @p uce because only some providers
         * put the raw values on the exception: one converting a whole buffer in a single call
         * does not, so the caller is the one that knows what it was holding.
         *
         * @return @p unconverted, where the configuration allows this conversion.
         * @throws realization::ConfigurationException when the policy is `strict`, 
         * or when no values are present to attempt converting.
         */
        std::vector<double> unconverted_or_refuse(const UnitsHelper::unit_conversion_exception &uce,
                                     const std::string &requester,
                                     const std::string &variable,
                                     std::vector<double> unconverted) const;

        /**
         * This formulation's identity with a level appended: @p instance running @p model_type.
         *
         * @ref nest_compound_id is the same append, taking the base identity as an argument
         * instead of using this formulation's own.
         */
        std::string compose_identity(const std::string& instance,
                                     const std::string& model_type) const {
            return nest_compound_id(compound_id(), instance, model_type);
        }

        /**
         * Separates the feature from the formulation identity that runs on it.
         *
         * Everything after it is the formulation path, which is recursively structured.
         */
        static constexpr std::string_view compound_id_feature_separator = "@";

        /** Separates one level of a formulation identity from the next. */
        static constexpr std::string_view compound_id_level_separator = "/";

        /**
         * Separates a level's name -- which instance it is -- from the model type running there.
         *
         * A level arriving without the separator is a model type naming itself, so `cfe` reads
         * as `cfe:cfe` -- which is how a configuration names a module given no `instance_name`
         * of its own.
         *
         * Nothing here writes that short form: what a level is called is settled before an
         * identity is composed. The rule is for reading identities written elsewhere.
         */
        static constexpr std::string_view compound_id_type_separator = ":";

        /**
         * @p scope and @p name joined by the level separator: `ens` and `Q` give `ens/Q`.
         *
         * An empty scope yields @p name alone. This is how every path in a composition is
         * built -- an availableData key, a formulation's @ref registered_path -- so they are
         * all the same shape and can be taken apart again by @ref unqualified.
         */
        static std::string qualified(const std::string &scope, const std::string &name) {
            return scope.empty() ? name
                                 : scope + std::string(compound_id_level_separator) + name;
        }

        /**
         * @p name with any scope taken off: `ens/cfe-A/Q` gives `Q`. Inverse of @ref qualified.
         *
         * What the formulation producing a variable calls it, whatever path was used to reach it.
         */
        static std::string unqualified(const std::string &name) {
            const auto at = name.rfind(compound_id_level_separator);
            return at == std::string::npos
                       ? name
                       : name.substr(at + compound_id_level_separator.size());
        }

        /**
         * Complete set of separators which can be used to decompose a compound identity.
         * Decomposition is only semantically meaningful to the Formulation, but the view
         * of the identity by segment can be useful for parsing or matching purposes.
         */
        static constexpr std::string_view compound_id_separators = "@/:";

        static_assert(
            compound_id_separators.find(compound_id_feature_separator) != std::string_view::npos &&
            compound_id_separators.find(compound_id_level_separator) != std::string_view::npos &&
            compound_id_separators.find(compound_id_type_separator) != std::string_view::npos,
            "compound_id_separators must list every separator an identity is encoded with"
        );

        /**
         * What a formulation calls itself where nothing named it and nothing composed it.
         *
         * One that something composes is named by whatever composes it, on that composer's own
         * terms -- see Bmi_Multi_Formulation.
         */
        static inline const std::string default_instance_name = "unnamed-instance";

        /**
         * The identity of the formulation @p instance running @p model_type on @p feature_id.
         *
         * The root of a formulation identity. Levels are appended to it with @ref nest_compound_id.
         *
         * @p instance and @p model_type are written as given, note the following contraints:
         *
         * @p instance and @p model_type must carry none of @ref compound_id_separators, and
         * this does not check: whoever supplies a name is where one is refused. An instance
         * holding `/` reads back as two levels, and one holding `:` as a shorter name whose
         * model type absorbs the rest.
         *
         * @p feature_id may hold any separator but the feature one, which is refused -- the
         * feature is everything before it, so the others survive the round trip.
         *
         * @throw std::runtime_error if @p feature_id carries the feature separator.
         */
        static std::string encode_compound_id(const std::string& feature_id,
                                              const std::string& instance,
                                              const std::string& model_type) {
            refuse_separator_in("feature id", feature_id, compound_id_feature_separator);
            std::string encoded = feature_id;
            encoded.append(compound_id_feature_separator)
                   .append(instance)
                   .append(compound_id_type_separator)
                   .append(model_type);
            return encoded;
        }

        /**
         * The identity of the submodule @p instance of the formulation identified by
         * @p composing, running @p model_type.
         *
         * Used only by a composing formulation to append a nested identity level to the existing compound id.
         *
         * @p instance and @p model_type are treated exactly as in @ref encode_compound_id:
         * written as given, with separators within either unchecked.
         */
        static std::string nest_compound_id(const std::string& composing,
                                            const std::string& instance,
                                            const std::string& model_type) {
            // No feature separator means this is not an identity to append to, so appending
            // would produce a level hanging off nothing. Rooting one is encode_compound_id.
            if (composing.find(compound_id_feature_separator) == std::string::npos) {
                throw std::runtime_error(
                        "cannot append a level to '" + composing + "': it contains no '"
                        + std::string(compound_id_feature_separator)
                        + "', so it is not a compound identity"
                          " -- root one on a feature with encode_compound_id");
            }
            std::string encoded = composing;
            encoded.append(compound_id_level_separator)
                   .append(instance)
                   .append(compound_id_type_separator)
                   .append(model_type);
            return encoded;
        }

        /**
         * One formulation named in an identity: the instance, and the model type running there.
         *
         * One segment of the identity read at the level separator, taken apart. A reader
         * cutting more finely sees the instance and the model type as separate segments.
         */
        struct NamedFormulation {
            std::string name;
            std::string model_type;
        };

        /** A compound identity taken apart: the feature it runs on, and the formulation on it. */
        struct DecodedIdentity {
            std::string feature;
            /** Outermost first. Never empty for an identity this class encoded. */
            std::vector<NamedFormulation> formulations;
        };

        /**
         * Split a compound identity into the feature and the formulation levels running on it.
         *
         * Each names an instance and the model type at it. A string carrying no feature
         * separator leaves the feature empty and reads entirely as formulations.
         *
         * A segment carrying no type separator reads as a model type naming itself.
         * @see compound_id_type_separator
         *
         * Levels are split by @ref ngen::serialization::segments; pairing each level's
         * instance with its model type. No part of a level may contain a separator, enforced
         * by @ref set_instance_name and @ref set_model_type_name.
         */
        static DecodedIdentity decode_compound_id(const std::string &compound) {
            DecodedIdentity decoded;
            std::string_view path{compound};
            const std::size_t at = path.find(compound_id_feature_separator);
            if (at != std::string_view::npos) {
                decoded.feature = std::string(path.substr(0, at));
                path = path.substr(at + compound_id_feature_separator.size());
            }
            for (std::string_view level :
                     ngen::serialization::segments(path, compound_id_level_separator)) {
                const std::size_t t = level.find(compound_id_type_separator);
                decoded.formulations.push_back(
                        t == std::string_view::npos
                                ? NamedFormulation{std::string(level), std::string(level)}
                                : NamedFormulation{std::string(level.substr(0, t)),
                                                   std::string(level.substr(t + 1))});
            }
            return decoded;
        }

        /**
         * Get the names of variables in formulation output.
         *
         * Get the names of the variables to include in the output from this formulation, which should be some ordered
         * subset of the BMI module output variables accessible to this instance.
         *
         * @return
         */
        // TODO: rename this function to make it more clear it is FORMULATION output contents, not simply BMI variables
        const std::vector<std::string> &get_output_variable_names() const {
            return output_variable_names;
        }

        const std::vector<std::string> &get_required_parameters() const override {
            return REQUIRED_PARAMETERS;
        }

        /**
         * What formulation contains the main output variable, and its variable name
         *
         * A formulation running a model answers with itself and its own main output.
         * Only a formulation with no model of its own needs to override.
         */
        virtual std::pair<std::shared_ptr<Bmi_Formulation>, std::string> main_output_source(
                const std::shared_ptr<Bmi_Formulation> &self) const {
            return {self, get_bmi_main_output_var()};
        }

        virtual bool is_bmi_input_variable(const std::string &var_name) const = 0;

        /**
         * Test whether backing model has fixed time step size.
         *
         * @return Whether backing model has fixed time step size.
         */
        virtual bool is_bmi_model_time_step_fixed() const = 0;

        virtual bool is_bmi_output_variable(const std::string &var_name) const = 0;

        /**
         * Test whether the backing model has been initialize using the BMI standard ``Initialize`` function.
         *
         * @return Whether backing model has been initialize using the BMI standard ``Initialize`` function.
         */
        virtual bool is_model_initialized() const = 0;

        void update(time_step_t t_index, time_step_t t_delta) override = 0;

    protected:

        /**
         * What this formulation does with a parameter it cannot set.
         *
         * Protected because the subtype that reads the configuration is the one that sets it.
         * @see realization::config::ParameterPolicy
         */
        realization::config::ParameterPolicy parameter_policy_;

        /**
         * What this formulation does with a value whose units are not convertible.
         *
         * Protected because the subtype that reads the configuration is the one that sets it:
         * a module in `inner_create_formulation`, a composition in `create_multi_formulation`.
         */
        realization::config::UnitConversionPolicy unit_conversions_;

        void set_bmi_main_output_var(const std::string &main_output_var) {
            bmi_main_output_var = main_output_var;
        }

        /**
         * Refuse @p value for @p what where it carries one of @p separators.
         *
         * @throw std::runtime_error naming @p what, the separator found, and @p value.
         */
        static void refuse_separator_in(const char *what, const std::string &value,
                                        std::string_view separators = compound_id_separators) {
            const std::size_t at = value.find_first_of(separators);
            if (at != std::string::npos) {
                throw std::runtime_error(
                        std::string(what) + " cannot contain '" + value[at] + "': '" + value + "'");
            }
        }

        /**
         * Set the name of the specific type of the backing model object.
         *
         * @param type_name The name of the backing model object's type.
         * @throw std::runtime_error if @p type_name carries a separator.
         */
        virtual void set_model_type_name(std::string type_name) {
            refuse_separator_in("model type", type_name);
            model_type_name = std::move(type_name);
        }

        /**
         * Put @p child at the level @p name under this formulation, running @p model_type.
         *
         * Sets everything that says where @p child sits, in one step: @ref get_instance_name
         * to @p name, @ref compound_id to this formulation's with @p name and @p model_type
         * appended, and @ref registered_path to this formulation's qualified by @p name.
         *
         * Call this before @p child's @ref Formulation::create_formulation: that is what
         * configures it, and everything it registers while being built has to land where it
         * belongs.
         */
        void place(Bmi_Formulation &child, const std::string &name,
                   const std::string &model_type) const {
            child.set_instance_name(name);
            child.set_compound_id(compose_identity(name, model_type));
            child.set_registered_path(qualified(registered_path(), name));
        }

        /**
         * Name this formulation instance.
         *
         * @param name What this instance is called.
         * @throw std::runtime_error if @p name carries a separator.
         */
        void set_instance_name(std::string name) {
            refuse_separator_in("instance name", name);
            instance_name = std::move(name);
        }

        void set_output_header_fields(const std::vector<std::string> &output_headers) {
            output_header_fields = output_headers;
        }

        /**
         * The configured/derived output header (display) field names, positionally parallel to
         * @ref get_output_variable_names -- header i is the output name for variable i. A concrete
         * subclass uses these as each column's output_name when building @ref get_output_fields.
         */
        std::span<const std::string> get_output_header_field_names() const {
            return output_header_fields.empty() ? std::span<const std::string>(output_variable_names)
                                                : std::span<const std::string>(output_header_fields);
        }

        /**
         * Set the names of variables in formulation output.
         *
         * Set the names of the variables to include in the output from this formulation, which should be some ordered
         * subset of the output variables from the model.
         *
         * @param out_var_names the names of variables in formulation output, in the order they should appear.
         */
        void set_output_variable_names(const std::vector<std::string> &out_var_names) {
            output_variable_names = out_var_names;
        }

    private:

        /**
         * Put this formulation at @p path, registering it.
         *
         * Afterwards @ref registered_path returns @p path and @ref registered_id its id.
         * @ref place is the only caller; a formulation nothing composes is never placed and
         * keeps the empty path, @ref ngen::FormulationNameRegistry::unnamed.
         */
        void set_registered_path(const std::string &path) {
            registered_path_ = path;
            ngen::FormulationNameRegistry::register_name(path);
        }

        /**
         * Override the compound identity this formulation reports.
         *
         * Afterwards @ref compound_id returns @p id_string rather than deriving one from the
         * feature, instance name and model type. @ref place is the only caller; a formulation
         * nothing composes keeps the derived identity.
         */
        void set_compound_id(std::string id_string) {
            compound_id_ = std::move(id_string);
        }

        std::string bmi_main_output_var;
        std::string model_type_name;

        /** @see get_instance_name */
        std::string instance_name;
        /**
         * What this formulation answers as its identity, settled once and kept.
         *
         * Empty until either @ref set_compound_id, or the FIRST call to
         * @ref compound_id which may provide a default identity:
         * `<locator>@<instance_name>:<model_type_name>`
         *
         * `mutable` so compound_id can lazily derive on first call. This is the only
         * const violation, so reaching a FIRST call from more than one thread is
         * what would need guarding.
         */
        mutable std::string compound_id_;
        /** The empty path until a composer places this formulation. @see registered_id */
        std::string registered_path_;
        /**
         * Output header field strings corresponding to the variables output by the realization, as defined in
         * `output_variable_names`.
         */
        std::vector<std::string> output_header_fields;
        /**
         * Names of the variables to include in the output from this formulation, which will be some ordered subset of
         * the BMI module output variables accessible to the instance.
         */
        std::vector<std::string> output_variable_names;

        const static std::vector<std::string> OPTIONAL_PARAMETERS;
        const static std::vector<std::string> REQUIRED_PARAMETERS;

        // Unit test access
        friend class ::Bmi_Formulation_Test;
        friend class ::Bmi_C_Formulation_Test;
    };
}

#endif //NGEN_BMI_FORMULATION_HPP
