#ifndef NGEN_BMI_FORMULATION_HPP
#define NGEN_BMI_FORMULATION_HPP

#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <memory>
#include <span>
#include "Formulation.hpp"
#include "GenericDataProvider.hpp"
#include "utilities/serialization/id_predicates.hpp"

// Define the configuration parameter names used in the realization/formulation config JSON file
// First the required:
#define BMI_REALIZATION_CFG_PARAM_REQ__INIT_CONFIG "init_config"
#define BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR "main_output_variable"
#define BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE "model_type_name"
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
         * Get this formulation instance's compound identity.
         *
         * Default composition for a single-BMI formulation:
         *   "<this->id>:<model_type_name>"             e.g. "cat-1:bmi_c_cfe"
         *
         * For a Bmi_Multi_Formulation submodule, `Bmi_Multi_Formulation`
         * injects a three-part compound via `set_compound_id()` before
         * `create_formulation()` runs:
         *   "<this->id>:<submodule-mtn>:<multi-mtn>"   e.g. "cat-1.0:bmi_c_cfe:bmi_multi_noahowp_cfe"
         *
         * Uniqueness
         * ------------------------------
         * The composition is unique in practice: single-BMI keys are
         * unique because `id` is a catchment identifier and one catchment
         * has at most one realization; multi-submodule keys are unique
         * because the submodule index suffix in `this->id` (e.g. the `.0`
         * in `cat-1.0`) already disambiguates siblings even when two
         * submodules share a `model_type_name`.
         *
         * One scenario that could break that assumption in the future:
         * if the engine ever instantiates two *different* multi
         * formulations for the same `id` (e.g. A/B comparison runs on
         * the same catchment within a single process), the outer
         * `<multi-mtn>` suffix becomes the sole discriminator and must
         * actually differ. Callers would need to set distinct
         * `model_type_name` values on the two multi formulations, or
         * pass a unique string via `set_compound_id()`.
         *
         * @return The compound identity string, or the default composition
         *         when `set_compound_id` was never called.
         */
        std::string compound_id() const {
            if (!compound_id_.empty()) return compound_id_;
            return id + ":" + model_type_name;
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
         * An empty scope yields @p name alone. This is how a path into a composition is
         * built, so every one of them is the same shape and can be taken apart again by
         * @ref unqualified.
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
         */
        static std::string encode_compound_id(const std::string& feature_id,
                                              const std::string& instance,
                                              const std::string& model_type) {
            // A feature separator here means an identity was passed where a feature belongs,
            // which would root one identity inside another. Appending to one is nest_compound_id.
            if (feature_id.find(compound_id_feature_separator) != std::string::npos) {
                throw std::runtime_error(
                        "cannot create a compound identity for feature '" + feature_id + "': it contains '"
                        + std::string(compound_id_feature_separator)
                        + "', so it is already an identity rather than a feature id"
                          " -- append a level to it with nest_compound_id");
            }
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
         * instance with its model type.
         *
         * Reads back what @ref encode_compound_id and @ref nest_compound_id wrote, and carries
         * their precondition: an instance name or model type holding a separator does not come
         * back as it was written.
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

        void set_bmi_main_output_var(const std::string &main_output_var) {
            bmi_main_output_var = main_output_var;
        }

        /**
         * Set the name of the specific type of the backing model object.
         *
         * @param type_name The name of the backing model object's type.
         */
        virtual void set_model_type_name(std::string type_name) {
            model_type_name = std::move(type_name);
        }

        /**
         * Override this formulation's compound identity.
         *
         * Callable (notably `Bmi_Multi_Formulation` during
         * submodule setup) when the default `compound_id()` composition
         * isn't appropriate — e.g., to prepend multi-formulation context
         * An empty string restores the default.
         */
        void set_compound_id(std::string id_string) {
            compound_id_ = std::move(id_string);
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
            return output_header_fields;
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

        std::string bmi_main_output_var;
        std::string model_type_name;
        /** Explicit compound identity override. Empty string signals the default
         *  `<id>:<model_type_name>` in `compound_id()`. */
        std::string compound_id_;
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
