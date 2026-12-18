#include <NGenConfig.h>
#include <all.h>

#include "Bmi_Multi_Formulation.hpp"
#include "realizations/config/composition.hpp"
#include "realizations/config/module_tree.hpp"
#include "realizations/config/resolve.hpp"
#include "realizations/config/bind.hpp"
#include "realizations/config/order.hpp"
#include "realizations/config/select.hpp"
#include "realizations/config/parameter_order.hpp"
#include "Formulation_Constructors.hpp"
#include "Bmi_Formulation.hpp"
#include <iostream>
#include <numeric>
#include "Bmi_Py_Formulation.hpp"
#include <WrappedDataProvider.hpp>

#include "Bmi_Cpp_Formulation.hpp"
#include "Bmi_C_Formulation.hpp"
#include "Bmi_Fortran_Formulation.hpp"
#include "Bmi_Py_Formulation.hpp"
#include "realizations/config/global_config.hpp"

using namespace realization;

namespace cfg = realization::config::multi;

const std::vector<std::string> Bmi_Multi_Formulation::REQUIRED_PARAMETERS = {
        BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
        BMI_REALIZATION_CFG_PARAM_REQ__MODULES,
};

/**
 * Loading a library, reading a forcing file, and naming a main output are only
 * relevant to a model, not a composition.
 *
 * `allow_exceed_end_time` and `fixed_time_step` are allowed on a composition.
 */
void Bmi_Multi_Formulation::refuse_keys(
        const geojson::PropertyMap &properties) const {
    static const std::vector<std::string> rejected = {
            // Loading -- names one particular model.
            BMI_REALIZATION_CFG_PARAM_REQ__INIT_CONFIG,
            BMI_REALIZATION_CFG_PARAM_OPT__LIB_FILE,
            BMI_REALIZATION_CFG_PARAM_OPT__REGISTRATION_FUNC,
            BMI_REALIZATION_CFG_PARAM_OPT__CPP_CREATE_FUNC,
            BMI_REALIZATION_CFG_PARAM_OPT__CPP_DESTROY_FUNC,
            BMI_REALIZATION_CFG_PARAM_OPT__PYTHON_TYPE_NAME,
            BMI_REALIZATION_CFG_PARAM_OPT__PYTHON_MODULE_PATH,
            // Run settings one BMI formulation consumes.
            BMI_REALIZATION_CFG_PARAM_OPT__USES_FORCINGS,
            BMI_REALIZATION_CFG_PARAM_OPT__FORCING_FILE,
            BMI_REALIZATION_CFG_PARAM_OPT__CACHE_INPUT_VAR_METADATA,
    };

    std::vector<std::string> present;
    for (const std::string &key : rejected)
        if (properties.count(key) != 0) present.push_back(key);
    if (present.empty()) return;

    realization::config::Diagnostics found;
    found.add(realization::config::Fault::invalid_bmi_multi_keys,
              {realization::config::quoted_list(present, ", ", std::string{})});
    // Named from the configuration rather than the member: this runs before
    // set_model_type_name, so the member has nothing in it yet.
    const auto stated = properties.find(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE);
    realization::config::refuse(stated != properties.end() ? stated->second.as_string()
                                                           : get_formulation_type(),
                                found);
}

std::vector<cfg::ModuleMetaData> Bmi_Multi_Formulation::collect_metadata(
        Bmi_Multi_Formulation &level, const std::set<std::string> &asked_about) {
    std::vector<cfg::ModuleMetaData> loaded(level.modules.size());
    for (std::size_t i = 0; i < level.modules.size(); ++i) {
        if (auto *const held = dynamic_cast<Bmi_Multi_Formulation *>(level.modules[i].get())) {
            loaded[i].holds = collect_metadata(*held, asked_about);
            continue;
        }
        cfg::ModelMetaData model;
        model.inputs = level.modules[i]->get_bmi_input_variables();
        model.outputs = level.modules[i]->get_bmi_output_variables();
        for (const std::string &name : asked_about)
            if (level.modules[i]->is_bmi_parameter(name)) model.parameters.push_back(name);
        loaded[i].model = std::move(model);
    }
    return loaded;
}

std::map<std::string, Bmi_Multi_Formulation::nested_module_ptr>
Bmi_Multi_Formulation::collect_modules_by_path(Bmi_Multi_Formulation &level) {
    std::map<std::string, nested_module_ptr> found;
    gather_by_path("", level, found);
    return found;
}

void Bmi_Multi_Formulation::gather_by_path(const std::string &prefix,
                                           Bmi_Multi_Formulation &level,
                                           std::map<std::string, nested_module_ptr> &into) {
    for (std::size_t i = 0; i < level.modules.size(); ++i) {
        const std::string path = realization::Bmi_Formulation::qualified(
                prefix, level.modules[i]->get_instance_name());
        into[path] = level.modules[i];
        if (auto *const held = dynamic_cast<Bmi_Multi_Formulation *>(level.modules[i].get()))
            gather_by_path(path, *held, into);
    }
}

void Bmi_Multi_Formulation::register_data(
        const cfg::ModuleTree &tree,
        const std::map<std::string, nested_module_ptr> &formulation_at_path) {
    // count collisions from the loaded modules
    std::map<std::string, std::size_t> offered_by;
    for (const auto &leaf : tree.output_variables()) ++offered_by[leaf.identifier];

    for (const auto &leaf : tree.output_variables()) {
        // identifier may be an alias or the model's name
        available_forcings.push_back(leaf.identifier);
        const auto held = formulation_at_path.find(leaf.producer);
        // this shouldn't happen by construction, if it does its a bug in
        // the tree build
        if (held == formulation_at_path.end())
            throw std::logic_error(get_formulation_type() + " built a tree holding '"
                                   + leaf.producer
                                   + "', and no module was collected at that path"
                                   + SOURCE_LOC);
        // fully qualified model name and alias are from the same module
        availableData[realization::Bmi_Formulation::qualified(leaf.producer, leaf.identifier)] =
                held->second;
        availableData[realization::Bmi_Formulation::qualified(leaf.producer, leaf.model_name)] =
                held->second;
        // Unqualified only when the identifier is uncontested amongst all leaves
        if (offered_by[leaf.identifier] == 1) availableData[leaf.identifier] = held->second;
    }
}

void Bmi_Multi_Formulation::resolve_configuration(
        const cfg::ModuleTree &tree,
        const cfg::MultiModule &configured,
        const std::map<std::string, nested_module_ptr> &formulation_at_path,
        const realization::config::ParameterPolicy &policy,
        const std::shared_ptr<data_access::WrappedDataProvider> &forcing_provider) {
    // Fill the oracle with the available forcing variables before any module is loaded
    cfg::Oracle oracle;
    for (const std::string &name : forcing->get_available_variable_names())
        oracle.offers.push_back(name);

    // vector<Request> for all required input variables, mapped to the
    // forcing or moudle that satisfies it.
    const auto asked = cfg::resolve_slots(tree, oracle);
    // Reconciled requests, or an error
    const auto settled = cfg::bind(asked);
    if (!settled) realization::config::refuse(get_model_type_name(), settled.error());
    // Valid config Ordering of modules or an error
    const auto order = cfg::order(tree, settled->bindings);
    if (!order) realization::config::refuse(get_model_type_name(), order.error());

    const Context context{tree, configured, oracle, formulation_at_path};
    // These two can be run in any order...
    handle_outputs(context);
    handle_routing(context);
    // These two should probably keep this order, since technically a parameter
    // can be assigned to an output variable as its "initial value" which matters
    // when an input wants the "last_step" value from that output...a sublte edge
    // case I think, but makes sense to order this way regardless.
    handle_parameters(context, policy);
    handle_providers(context, *settled, forcing_provider);
}

void Bmi_Multi_Formulation::handle_outputs(const Context &context) {
    const auto &tree = context.tree;
    const auto &configured = context.configured;
    const auto &oracle = context.oracle;

    std::vector<std::string> address;
    std::vector<std::string> label;
    // an 'output_variables: []' disables output alltogether, omitted, use last module output
    if (cfg::has_writes(configured)) {
        // a vector<Field> containing declared fields to write, or an error
        const auto fields = cfg::select_outputs(tree, oracle, configured);
        if (!fields) realization::config::refuse(get_model_type_name(), fields.error());

        // A field is addressed by the path to the value, which is registered for every
        // leaf and is unique to that path
        for (const cfg::Field &field : *fields) {
            address.push_back(realization::Bmi_Formulation::qualified(field.producer,
                                                                       field.offered));
            label.push_back(field.label);
        }
    }
    else {
        // no writes configured, use the *roots* last module as the default output variables
        const cfg::ModuleNode *const last =
                tree.at(realization::Bmi_Formulation::qualified(
                        std::string{}, modules.back()->get_instance_name()));
        if (last != nullptr && !last->is_leaf()) {
            // get the output variables reachable under this node (last->path)
            for (const auto &leaf : tree.output_variables(last->path)) {
                address.push_back(realization::Bmi_Formulation::qualified(leaf.producer,
                                                                          leaf.identifier));
            }
            // label by qualified path
            label = address;
        }
        else {
            // last module is a flat module (single level composition)
            // label with the model's names, the ordering between these should
            // be stable and determistic
            label = modules.back()->get_output_variable_names();
            address.reserve(label.size());
            for (const std::string &name : label) {
                // @ref register_data registers a name unqualified only where one leaf offers it,
                // so a name in `availableData` is an uncontested one, if it isn't present, we
                // add it under its qualified path
                address.push_back(availableData.count(name) > 0
                                          ? name
                                          : realization::Bmi_Formulation::qualified(
                                                    modules.back()->get_instance_name(), name));
            }
        }

        // TODO should this just be a configuration error early on?
        // the case where labels were stated but the output variables not selected
        // when this starts nesting, there's very little we can do to ensure this is
        // correct unless we simply require the user to map "label to variable" explicitly
        if (configured.labels_stated && !configured.labels.empty()) {
            if (configured.labels.size() != address.size()) {
                realization::config::Diagnostics issue;
                issue.add(realization::config::Fault::a_label_for_every_field_or_none,
                          {std::to_string(configured.labels.size()),
                           std::to_string(address.size()),
                           realization::config::quoted_list(configured.labels),
                           realization::config::quoted_list(address), ""});
                realization::config::refuse(get_model_type_name(), issue);
            }
            // enough labels for each module produced output, use them
            label = configured.labels;
        }
    }
    set_output_variable_names(address);
    set_output_header_fields(label);

}

void Bmi_Multi_Formulation::handle_routing(const Context &context) {
    const auto &tree = context.tree;
    const auto &configured = context.configured;
    const auto &oracle = context.oracle;
    const auto &formulation_at_path = context.at_path;

    // vector<Routed> entry for all declared variables that need accumulated, or an error
    const auto routing = cfg::select_routed_outputs(tree, oracle, configured);
    if (!routing) realization::config::refuse(get_model_type_name(), routing.error());

    for (const cfg::Routed &var : *routing) {
        const auto producing = formulation_at_path.find(var.producer);
        // again, should be unreachable, if this happens, there's a bug
        // in the build of the tree
        if (producing == formulation_at_path.end())
            throw std::logic_error(
                    get_formulation_type() + " settled a routed runoff '" + var.routed_as
                    + "' produced by '" + var.producer
                    + "', and no formulation answers to that path" + SOURCE_LOC);
        // register this name as a stable integer identifier for the rest of the run
        ngen::FormulationNameRegistry::register_name(var.routed_as);
        // record the variable and its producer
        routable_runoff.push_back({var.routed_as, producing->second, var.offered});
    }

    // A composition routing nothing by name still contributes one runoff: its main output,
    // under this formulation's own identity.
    // at the root which calls this function, the path is empty and the id is `unnamed`.
    if (routable_runoff.empty()) {
        const nested_module_ptr &last = modules.back();
        const auto source = last->main_output_source(last);
        // So that anything else asking this level what its main output is called gets the
        // name it answers with, rather than nothing.
        set_bmi_main_output_var(source.second);
        ngen::FormulationNameRegistry::register_name(registered_path());
        routable_runoff.push_back({registered_path(), source.first, source.second});
    }

}

void Bmi_Multi_Formulation::handle_parameters( const Context &context,
        const realization::config::ParameterPolicy &policy) {
    const auto &tree = context.tree;
    const auto &configured = context.configured;
    const auto &oracle = context.oracle;
    const auto &formulation_at_path = context.at_path;

    // Parameters taken from another module.
    // Get a vector<ParameterTransfer> in the order they should be applied to the modules,
    // or an error where the ordering could not be determined.
    const auto model_parameters = cfg::order_parameters(
            tree, configured, oracle, policy);
    if (!model_parameters) realization::config::refuse(get_model_type_name(), model_parameters.error());

    // now apply the parameter set/exchange
    for (const cfg::ParameterTransfer &param : *model_parameters) {
        const auto receiving = formulation_at_path.find(param.into);
        // shouldn't happen, and if it does, there's a likely a bug in order_parameters
        if (receiving == formulation_at_path.end())
            throw std::logic_error(
                    get_formulation_type() + " settled a parameter into '" + param.into
                    + "', and no formulation answers to that path" + SOURCE_LOC);

        // The paramter was listed in the config, set it on the reciever
        if (param.value != nullptr) {
            receiving->second->set_bmi_parameter(param.slot, *param.value);
            continue;
        }
        // Otherwise, the parameter is looked up from another module
        const auto producing = formulation_at_path.find(param.producer);
        // shouldn't happen, and if it does, there's a likely a bug in order_parameters
        if (producing == formulation_at_path.end())
            throw std::logic_error(
                    get_formulation_type() + " settled a parameter into '" + param.into
                    + "' from '" + param.producer
                    + "', and no formulation answers to THAT path" + SOURCE_LOC);
        // read the parameter from the producer, hand that value to the reciever
        receiving->second->set_bmi_parameter(
                param.slot, producing->second->get_bmi_parameter(param.model_name));
    }

}

void Bmi_Multi_Formulation::handle_providers( const Context &context, 
        const cfg::Bound &settled,
        const std::shared_ptr<data_access::WrappedDataProvider> &forcing_provider) {
    const auto &tree = context.tree;
    const auto &formulation_at_path = context.at_path;

    // Now we can hook all the BMI output -> input connections, creating and setting
    // providers based on the bound connection
    for (const cfg::Binding &bound : settled.bindings) {
        const auto consumer = formulation_at_path.find(bound.needed_by);
        const auto producer = formulation_at_path.find(bound.producer);
        // should be unreachable, if this throws, the configuration building has a bug
        if (consumer == formulation_at_path.end()
                || (!bound.from_the_oracle() && producer == formulation_at_path.end()))
            throw std::logic_error(
                    get_formulation_type() + " resolved '" + bound.from + "' for '"
                    + bound.needed_by + "' from '" + bound.producer
                    + "', and no formulation answers to one of those paths" + SOURCE_LOC);
        std::shared_ptr<data_access::GenericDataProvider> provider =
                bound.from_the_oracle()
                        ? std::static_pointer_cast<data_access::GenericDataProvider>(forcing_provider)
                        : std::static_pointer_cast<data_access::GenericDataProvider>(producer->second);

        // get the slot info and check for a lookback
        const auto *const slot = tree.slot_for(bound.needed_by, bound.slot);
        const bool last_step =
                slot != nullptr && slot->with == cfg::WithStep::last_step;

        if (last_step && !bound.from_the_oracle()) {
            // setup the lookback provider
            const std::string &name = bound.model_name;
            const CatchmentAggrDataSelector initial(get_feature_id(), name, 0,
                                                   record_duration(), "");
            // BMI does not guarantee a variable is readable prior to Update()
            // so if the selection fails, we stop here
            std::vector<double> values;
            try {
                values = provider->get_values(initial, data_access::MEAN);
            } catch (const std::exception &e) {
                realization::config::Diagnostics about;
                about.add(realization::config::Fault::nothing_answers_the_first_step,
                          {bound.from, bound.needed_by, bound.producer, e.what()});
                realization::config::refuse(get_model_type_name(), about);
            }

            // config provided initialization, size must match what the model expects
            // use the queried values to check against
            const bool given = !slot->initialize.empty();
            if (given && slot->initialize.size() != values.size()) {
                realization::config::Diagnostics about;
                about.add(realization::config::Fault::an_initialize_of_the_wrong_size,
                          {bound.from, bound.needed_by,
                           std::to_string(slot->initialize.size()),
                           std::to_string(values.size())});
                realization::config::refuse(get_model_type_name(), about);
            }

            // last_step is a lookback of one step, construct the provider
            // with the initial values seeded from config if they exist.
            // if the initial value comes from the model, they will be set
            // at the beginning of the step.
            std::optional<std::vector<std::vector<double>>> starts_with;
            if (given) starts_with = {{slot->initialize}};
            auto lookback = std::make_shared<data_access::LookbackProvider>(
                    provider.get(), name, std::size_t{1}, std::move(starts_with));
            lookback_providers.push_back(lookback);
            provider = lookback;
        }

        // the binding has resolved the connection, add it to the formulation's lookup map.
        // The consumer knows the name `bound.slot`, the producer know the name `bound.model_name`
        // and the configuration may have mapped either through `bound.from`
        std::string as;
        if (bound.from_the_oracle()) as = realization::Bmi_Formulation::unqualified(bound.from);
        else as = bound.model_name;
        // finalize the module setup
        consumer->second->set_identifier(bound.slot, as);
        consumer->second->set_input_provider(bound.slot, provider);
    }
}


void Bmi_Multi_Formulation::create_multi_formulation(const geojson::PropertyMap &properties, bool needs_param_validation) {
    // early stop if any keys are rejected
    refuse_keys(properties);
    // get the unit conversion policy for this formulation
    unit_conversions_ = realization::config::unit_conversion_in(properties);

    if (needs_param_validation) {
        validate_parameters(properties);
    }
    set_model_type_name(properties.at(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE).as_string());

    // Everything the configuration says about this level, read once and in one place. What
    // follows builds from the model and never from the property tree.
    // @see realization::config::multi::MultiModule
    const realization::config::Checked<cfg::MultiModule> read =
            cfg::parse(properties);
    if (!read) realization::config::refuse(get_model_type_name(), read.error());
    const cfg::MultiModule &configured = *read;

    std::shared_ptr<data_access::WrappedDataProvider> forcing_provider = std::make_shared<data_access::WrappedDataProvider>(forcing.get());
    for (const std::string &forcing_name_or_alias : forcing->get_available_variable_names()) {
        availableData[forcing_name_or_alias] = forcing_provider;
    }

    // By default, have the "primary" module be the last
    primary_module_index = configured.modules.size() - 1;
    modules = std::vector<nested_module_ptr>(configured.modules.size());
    module_types = std::vector<std::string>(configured.modules.size());

    /* ************************ Begin outer loop: "for sub_formulations_list" ************************ */
    for (size_t i = 0; i < configured.modules.size(); ++i) {
        const std::string &type_name = configured.modules[i].type;
        // Where this module sits, not what it is: positional, and rebuilt each run.
        const std::string locator = get_locator() + "." + std::to_string(i);
        nested_module_ptr module = nullptr;
        bool inactive_type_requested = false;
        module_types[i] = type_name;

        // Build the submodule's params map, inheriting any realization-
        // level defaults (e.g. `serialization`) from the multi's own
        // params when the submodule doesn't declare its own. Each
        // submodule owns its own NgenBmiProtocols container so these
        // blocks must reach every leaf of the formulation tree.
        geojson::PropertyMap submodule_params = configured.modules[i].params;

        // limit seralization configuration to the composition as a whole,
        // so only the top level block is accepted and used, any submodule
        // block is rejected.
        if (configured.modules[i].params.count(realization::config::to_key_string(
                    realization::config::GlobalConfigKey::SERIALIZATION)) != 0) {
            realization::config::Diagnostics found;
            found.add(realization::config::Fault::a_child_states_serialization,
                      {configured.modules[i].level_name});
            realization::config::refuse(get_model_type_name(), found);
        }

        // propagate configuration keys to each submodule
        for (auto which : realization::config::every_global_config_key) {
            realization::config::apply_config(submodule_params, properties, which);
        }

        // What this level calls the module, and the model at it. The same for whichever
        // type answers below, and what `place` puts on the formulation once it is built.
        const Bmi_Formulation::NamedFormulation identity{configured.modules[i].level_name,
                                                        configured.modules[i].model_type};

        if (type_name == "bmi_c++") {
            module = init_nested_module<Bmi_Cpp_Formulation>(
                    identity, locator, submodule_params);
        }
        if (type_name == "bmi_c") {
            #if NGEN_WITH_BMI_C
            module = init_nested_module<Bmi_C_Formulation>(
                    identity, locator, submodule_params);
            #else
            inactive_type_requested = true;
            #endif
        }
        if (type_name == "bmi_fortran") {

            #if NGEN_WITH_BMI_FORTRAN
            module = init_nested_module<Bmi_Fortran_Formulation>(
                    identity, locator, submodule_params);
            #else
            inactive_type_requested = true;
            #endif
        }
        if (type_name == "bmi_multi") {
            module = init_nested_module<Bmi_Multi_Formulation>(
                    identity, locator, submodule_params);
        }
        if (type_name == "bmi_python") {
            #if NGEN_WITH_PYTHON
            module = init_nested_module<Bmi_Py_Formulation>(
                    identity, locator, submodule_params);
            #else // NGEN_WITH_PYTHON
            inactive_type_requested = true;
            #endif // NGEN_WITH_PYTHON
        }
        if (inactive_type_requested) {
            throw std::runtime_error(
                    get_formulation_type() + " could not initialize sub formulation of type " + type_name +
                    " due to support for this type not being activated.");
        }
        if (module == nullptr) {
            throw std::runtime_error(get_formulation_type() + " received unexpected subtype formulation " + type_name);
        }
        modules[i] = module;

    } /* ************************ End outer loop: "for sub_formulations_list" ************************ */

    // TODO: get synced start_time values for all models
    // TODO: get synced end_time values for all models
    // collect all the required names the formulation offers
    // only known once the backing model has been initialized and is queryable
    const std::set<std::string> param_names =
            cfg::collect_model_parameter_names(configured);
    // the vector of ModuleMetaData loaded from the backing models
    const auto loaded = collect_metadata(*this, param_names);

    //map<std::string, nested_module_ptr>  keyed by the path reaching each module
    const auto formulation_at_path = collect_modules_by_path(*this);

    // Build the complete ModuleTree under this node, or get an error if it cannot be constructed.
    // Can only get a complete tree once we know the meta data from the loaded bmi moudles
    // to query input/ouptput vars ect.  Once we have that, the tree can reconcile against
    // the rest of the configuraiton, and error out where needed
    const auto tree = cfg::build(configured, loaded);
    if (!tree) realization::config::refuse(get_model_type_name(), tree.error());

    // Every output a module holds can be another module's "forcing"
    register_data(*tree, formulation_at_path);

    // everything needed from this node is done, unless it is the outermost "root"
    if (is_nested) return;
    // every submodule at every depth has been loaded and setup, so now we can completely
    // resolve the configuration and each of its components against what is available at runtime
    resolve_configuration(*tree, configured, formulation_at_path,
                          realization::config::parameter_policy_in(properties)
                                  .value_or(realization::config::ParameterPolicy{}),
                          forcing_provider);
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
const bool &Bmi_Multi_Formulation::get_allow_model_exceed_end_time() const {
    for (const nested_module_ptr &m : modules) {
        if (!m->get_allow_model_exceed_end_time())
            return m->get_allow_model_exceed_end_time();
    }
    return modules.back()->get_allow_model_exceed_end_time();
}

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
std::span<const std::string> Bmi_Multi_Formulation::get_available_variable_names() const {
    return available_forcings;
}

const time_t &Bmi_Multi_Formulation::get_bmi_model_start_time_forcing_offset_s() const {
    return modules[0]->get_bmi_model_start_time_forcing_offset_s();
}


/**
 * When possible, translate a variable name for a BMI model to an internally recognized name.
 *
 * Because of the implementation of this type, this function can only translate variable names for input or
 * output variables of either the first or last nested BMI module.  In cases when this is not possible, it will
 * return the original parameter.
 *
 * The function will check the first module first, returning if it finds a translation.  Only then will it check the
 * last module.
 *
 * To perform a similar translation between modules, see the overloaded function
 * @ref get_config_mapped_variable_name(string, shared_ptr, shared_ptr).
 *
 * @param model_var_name The BMI variable name to translate so its purpose is recognized internally.
 * @return Either the translated equivalent variable name, or the provided name if there is not a mapping entry.
 * @see get_config_mapped_variable_name(string, shared_ptr, shared_ptr)
 */
const std::string &Bmi_Multi_Formulation::get_config_mapped_variable_name(const std::string &model_var_name) const {
    return get_config_mapped_variable_name(model_var_name, true, true);
}

const std::string &Bmi_Multi_Formulation::get_config_mapped_variable_name(const std::string &model_var_name, bool check_first,
                                                                     bool check_last) const
{
    if (check_first) {
        // If an input var in first module, see if we get back a mapping (i.e., not the same thing), and return if so
        if (modules[0]->is_bmi_input_variable(model_var_name)) {
            const std::string &mapped_name = modules[0]->get_config_mapped_variable_name(model_var_name);
            if (mapped_name != model_var_name)
                return mapped_name;
        }
        // But otherwise, we must continue and (potentially) try the last module
    }

    if (check_last && modules.back()->is_bmi_output_variable(model_var_name))
        return modules.back()->get_config_mapped_variable_name(model_var_name);

    // If we haven't already  returned, there isn't a valid mapping in anything we can check, so return the original
    return model_var_name;
}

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
const std::string &Bmi_Multi_Formulation::get_config_mapped_variable_name(const std::string &output_var_name,
                                                                     const std::shared_ptr<Bmi_Formulation>& out_module,
                                                                     const std::shared_ptr<Bmi_Formulation>& in_module) const
{
    if (!out_module->is_bmi_output_variable(output_var_name))
        return output_var_name;

    const std::string &mapped_output = out_module->get_config_mapped_variable_name(output_var_name);
    if (in_module->is_bmi_input_variable(mapped_output))
        return mapped_output;

    for (const std::string &s : in_module->get_bmi_input_variables()) {
        const std::string &mapped_s = in_module->get_config_mapped_variable_name(s);
        if (mapped_s == output_var_name || mapped_s == mapped_output)
            return mapped_s;
    }
    return output_var_name;
}

std::vector<utils::OutputField> Bmi_Multi_Formulation::get_output_fields() const {
    // output variables and fields were established in @ref handle_outputs
    // and collected up to the root of a nested formulation
    const std::vector<std::string> &variables = get_output_variable_names();
    std::span<const std::string> headers = get_output_header_field_names();
    std::vector<utils::OutputField> fields;
    fields.reserve(variables.size());
    for (std::size_t i = 0; i < variables.size(); ++i) {
        const auto provider = availableData.find(variables[i]);
        fields.emplace_back(variables[i], headers[i],
                            provider == availableData.end()
                                    ? std::nullopt
                                    : provider->second->units_of(
                                              Bmi_Formulation::unqualified(variables[i])));
    }
    return fields;
}

std::vector<double> Bmi_Multi_Formulation::get_output_values_for_timestep(int timestep) {
    // TODO: something must be added to store values if more than the current time step is wanted
    // TODO: if such a thing is added, it should probably be configurable to turn it off
    if (timestep != (next_time_step_index - 1)) {
        throw std::invalid_argument("Only current time step valid when getting multi-module BMI formulation output");
    }

    // Each name is the path reaching one leaf, conflicts are refused before 
    // this function is ever called. @see handle_outputs
    const std::vector<std::string> &output_var_names = get_output_variable_names();
    std::vector<double> values;
    values.reserve(output_var_names.size());
    // Fetch values through the unit-checked/converting get_value path; output_units is empty, so
    // values are returned unconverted, positionally aligned with the names.
    // TODO if the output variable happens to be a forcing provider echoed to the output,
    // this can get "off by one window" in time (step_last_computed.duration_s) and may 
    // be a little confusing in the output.
    const time_t reported_at = convert_model_time(get_model_current_time())
                               + get_bmi_model_start_time_forcing_offset_s();
    for (const std::string &name : output_var_names) {
        std::string output_units = "";
        values.push_back(get_value(
                CatchmentAggrDataSelector(this->get_feature_id(), name, reported_at,
                                          step_last_computed.duration_s, output_units),
                MEAN));
    }
    return values;
}

void Bmi_Multi_Formulation::update(time_step_t t_index, time_step_t t_delta) {
    if (modules.empty()) {
        throw std::runtime_error("Trying to get response of improperly created empty BMI multi-module formulation.");
    }
    if (t_index < 0) {
        throw std::invalid_argument(
                "Getting response of negative time step in BMI multi-module formulation is not allowed.");
    }
    // Use (next_time_step_index - 1) so that second call with current time step index still works
    if (t_index < (next_time_step_index - 1)) {
        // Make sure to support if we ever in the future (optionally) store and return historic values
        throw std::invalid_argument("Getting response of previous time step in BMI C formulation is not allowed.");
    }

    // The time step delta size, expressed in the units internally used by the model
    double t_delta_model_units;
    if (next_time_step_index <= t_index && is_time_step_beyond_end_time(t_index)) {
        throw std::invalid_argument("Cannot process BMI multi-module formulation to get response of future time "
                                    "step that exceeds model end time.");
    }

    // We need to make sure we can safely move forward this far in time for all the modules
    time_t initial_time_seconds, model_end_time_seconds, post_processing_time_seconds;
    // I.e., "current" time step is one less than the "next" one
    int num_time_steps_to_process = t_index - (next_time_step_index - 1);
    // Also, we should only need this once, because the models should remain in sync (just use first module)
    initial_time_seconds = modules[0]->convert_model_time(modules[0]->get_model_current_time());
    post_processing_time_seconds = initial_time_seconds + (num_time_steps_to_process * t_delta);

    for (nested_module_ptr &module : modules) {
        // We are good for any that are allow to exceed end_time
        if (module->get_allow_model_exceed_end_time()) {
            continue;
        }
        model_end_time_seconds = module->convert_model_time(module->get_model_end_time());

        if (post_processing_time_seconds > model_end_time_seconds) {
            throw std::invalid_argument("Cannot process BMI multi-module formulation to get response of future time "
                                        "step that exceeds model end time.");
        }
    }

    // Where the step being opened starts.
    // One pass of this loop is one step, named two ways: `this_step` is its index, and
    // `step_last_computed` is the period it covers on the forcing clock. `t_index` is the
    // LAST step asked for -- where the loop stops.
    time_t forcing_time = initial_time_seconds + get_bmi_model_start_time_forcing_offset_s();
    while (next_time_step_index <= t_index) {
        const time_step_t this_step = next_time_step_index;
        // keep the forcing clock for the beginning of the step
        // so outputs can report over the period (with values valid at the *end* of the period)
        step_last_computed = {forcing_time, t_delta};
        open_the_step(step_last_computed);
        run_the_modules(this_step, t_delta);
        // if a close hook is needed, do this...
        // close_the_step(step_last_computed);
        forcing_time += t_delta;
        next_time_step_index++;
    }
}

void Bmi_Multi_Formulation::open_the_step(const StepPeriod &step) {
    // each lookback provider needs to snapshot current value before the step advances
    for (const auto &held : lookback_providers){
        // if the initial value was given at config time, the window has the correct first step
        // value, so we don't want to overwrite it on that one, every other step gets the most 
        // recent from the provider.
        if (next_time_step_index == 0 && held->window_size() > 0) continue;
        held->keep(get_feature_id(), step.start_s, step.duration_s);
    }
    // any other pre-step actions can be added here.
}

void Bmi_Multi_Formulation::run_the_modules(time_step_t step, time_step_t t_delta) {
    for (const nested_module_ptr &module : modules) {
        module->update(step, t_delta);
    }
}

ngen::Response Bmi_Multi_Formulation::read_runoff(
        data_access::GenericDataProvider &from, const std::string &variable) const {
    try {
        return {ngen::Quantity::depth,
                from.get_value(
                        CatchmentAggrDataSelector(get_feature_id(), variable, 0, 0, "m"),
                        data_access::MEAN)};
    }
    catch (UnitsHelper::unit_conversion_exception &uce) {
        // need the single value if it is permitted through the conversion policy
        const std::vector<double> unconverted = unconverted_or_refuse(
                uce, get_formulation_type() + "::get_response", variable,
                uce.unconverted_values);
        return {ngen::Quantity::depth, unconverted.front()};
    }
}

Responses Bmi_Multi_Formulation::get_response(time_step_t t_index, time_step_t t_delta) {
    update(t_index, t_delta);
    // One answer per contributed value, each dispatched straight to the module producing it.
    // A composition routing nothing by name has one entry from the "main output variable"
    Responses responses;
    for (const RoutableRunoff &routable : routable_runoff)
        responses.add(routable.id(), read_runoff(*routable.from, routable.variable));
    return responses;
}

bool Bmi_Multi_Formulation::is_bmi_input_variable(const std::string &var_name) const {
    return modules[0]->is_bmi_input_variable(var_name);
}

bool Bmi_Multi_Formulation::is_bmi_model_time_step_fixed() const {
    return std::all_of(modules.cbegin(), modules.cend(),
                       [](const std::shared_ptr<Bmi_Formulation>& m) { return m->is_bmi_model_time_step_fixed(); });
}

bool Bmi_Multi_Formulation::is_bmi_output_variable(const std::string &var_name) const {
    return modules.back()->is_bmi_output_variable(var_name);
}

bool Bmi_Multi_Formulation::is_model_initialized() const {
    return std::all_of(modules.cbegin(), modules.cend(),
                       [](const std::shared_ptr<Bmi_Formulation>& m) { return m->is_model_initialized(); });
}

/**
 * Get whether this time step goes beyond this formulation's (i.e., any of it's modules') end time.
 *
 * @param t_index The time step index in question.
 * @return Whether this time step goes beyond this formulations (i.e., any of it's modules') end time.
 */
bool Bmi_Multi_Formulation::is_time_step_beyond_end_time(time_step_t t_index) {
    // TODO: implement
    return false;
}
