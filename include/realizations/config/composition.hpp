/*
Author: Nels Frazier
Copyright (C) 2026 Lynker
------------------------------------------------------------------------
Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
------------------------------------------------------------------------
The concrete representation and utilities of a fully composite (nested) multi BMI
formulation, parsed into a structure which can be used to inform the construction and
execution of the multi-module model.

Validate's as much as possible from the realization config alone, beforea any
model is constructed and loaded.  Detected issues include only those static 
components, e.g. a key written where it does not belong, a name
carrying a separator, a composition holding nothing

@see realizations/config/module_tree.hpp for the dynamic validation

How to read the terms in this code:

  module       one entry of a `modules` array, bmi_multi OR a direct module.
  leaf         a direct module that runs a model of its own. `is_leaf` is this question, asked
               wherever a key is read differently depending on the answer.
  composition  a module that holds others instead of running a model, which is a `bmi_multi`.
  level        a position in the nesting: the composition at that position, and equally the
               segment of a compound identity that names it, which is why the separator
               between them is `compound_id_level_separator`.

A composition is a level AND a module: it is held by the level above as one of its modules,
and holds modules of its own.

The refusals these produce speak a reader's vocabulary rather than this one: `bmi_multi` for
a composition, `direct module` for a leaf. @see realization::config::render

*/

#ifndef NGEN_REALIZATION_COMPOSITION_H
#define NGEN_REALIZATION_COMPOSITION_H

#include <map>
#include <memory>
#include <set>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "JSONProperty.hpp"
#include "realizations/catchment/Bmi_Formulation.hpp"
#include "realizations/config/diagnostics.hpp"
#include "realizations/config/global_config.hpp"
#include "utilities/logging_utils.h"

namespace realization {
namespace config {
namespace multi {
/** Which value of the Update() step fills a slot.
 *
 * Enumerates the accepted values of `with`, written in an `inputs` entry on a module or on
 * the composition holding it.
 */
enum class WithStep {
    /**
     * The value at the current step, *after* an Update().
     *
     * The default of a simple input declaration, as well as of the row form's `with` key.
     * This selection means the producer of the input has to have *already* run this step
     * before it fills the input slot, which enforces an ordering.
     */
    current_step,
    /**
     * The value at the previous step, or *before* an Update().
     *
     * Requires no ordering, allowing a value to be read from the previous step without
     * waiting for the producer to update. There is no previous value before the first step;
     * @ref InputSlot::initialize is what stands in for one.
     */
    last_step,
};

/**
 * Configurable details about a model's input slot.
 *
 * A slot is an input the model requires and the engine is responsible for filling. This is
 * everything a configuration states about how to fill one: where the value is read from,
 * which value of the step it takes, and for @ref WithStep::last_step, what the first value
 * should be before the producer is run the first time.
 *
 * A slot is written under an `inputs` block, where the key is the slot's name, and the value
 * describes these fields, or is a simple string indicating the source variable, in which case
 * no additional details are available to the engine for filling it.
 */
struct InputSlot {
    /**
     * From the `from` configuration key: the identifier for the source the engine should use
     * to fill this input slot.
     *
     * When empty, the engine may attempt to infer the source.
     */
    std::string from;

    /**
     * From the `with` configuration key: when the value filling the slot is sampled in the
     * step sequence. @see WithStep
     */
    WithStep with = WithStep::current_step;

    /** Whether @ref with was stated, as opposed to being empty/defaulted. */
    bool timing_stated = false;

    /**
     * From the `initialize` configuration key: what fills the slot on the very first step,
     * before its producer has ever updated.
     *
     * Only meaningful with @ref WithStep::last_step, and applies only to that first fill.
     *
     * A list, because a variable may have more than one value; written as a number where it
     * has one, and empty where nothing was configured. Nothing here checks how
     * many it names against how many the variable has.
     */
    std::vector<double> initialize;

    /**
     * The level this entry's paths are read against, which is the one that wrote it.
     *
     * A path in @ref from resolves from here, and reaches only within this subtree, so the
     * same path text can be legal written at one level and not at another. Empty is the root.
     */
    std::string relative_to;
};

/**
 * Where a model parameter's value comes from.
 *
 * The parameter's own name is the key an entry is written under; this is what the
 * configuration sets it to -- a value written outright, or the identifier of a
 * variable another module holds.
 *
 * Taken ONCE, from whatever the producer holds before the run begins, which is what makes it
 * a parameter rather than an input: an input is refilled every step from whatever its producer
 * holds then.
 */
struct Parameter {
    /**
     * The identifier the value is read from, which may be a path naming the module holding it.
     *
     * Empty where @ref value is a non string type property type.
     */
    std::string from;

    /**
     * The value to set when the source isn't another module.
     *
     * The type of the property (string, array, scalar) is preserved.
     *
     * By handle because a geojson::JSONProperty holding a list or an object points into its
     * own storage, and does not reseat those pointers when one is assigned over another. Built
     * once and shared from there on, so none is ever assigned over.
     */
    std::shared_ptr<const geojson::JSONProperty> value;
};

struct MultiModule;

/**
 * One entry of a `modules` array, as the level holding it has it.
 *
 * What the level holding it configured for it: what it is called, what kind it is, what it
 * reads and publishes, and the parameters taken for it. Where the module is itself a composition,
 * what that composition declares as well.
 *
 * Its own @ref params block is the exception -- carried whole and not read here, because that
 * is the module's own configuration and the formulation running it is what parses one.
 */
struct Member {
    /**
     * From the `name` configuration key: the formulation kind, which decides what runs the
     * module -- `bmi_c`, `bmi_c++`, `bmi_fortran`, `bmi_python`, or `bmi_multi` for one that
     * holds others.
     *
     * Not the model's own name. That is @ref model_type. One entry carries both:
     * `"name": "bmi_c++"` beside `"model_type_name": "bmi_c++_sloth"`.
     */
    std::string type;

    /**
     * From the `model_type_name` configuration key: the model's own name.
     *
     * What @ref level_name falls back to where this level gives the module no
     * `instance_name`, and the model half of the identity it is known by. Required, so it is
     * set for every member of a configuration that was not refused.
     */
    std::string model_type;

    /**
     * From the `instance_name` configuration key: what this level calls the module, falling
     * back to its @ref model_type.
     *
     * Unique among the modules of one level: it is how a path addresses one (`cfe/Q_OUT`),
     * and the instance half of the identity the module is known by.
     *
     * `model_type_name` is WHAT a module is, `instance_name` is WHICH of them this one
     * is. Two modules running the same model share the first, so without the second they
     * collide. Where every module of a level runs a different model, the fallback is
     * sufficient to distinguish them.
     */
    std::string level_name;

    /**
     * @deprecated From the `variables_names_map` configuration key: what this module calls its
     * variables, the model's own name to the framework's.
     *
     * Undirected -- one map for inputs and outputs alike -- so which direction an entry means
     * is answered by asking the MODEL.
     *
     * @note Compatibility. States undirected what @ref inputs and @ref outputs state directed.
     * It stays undirected here because telling an entry's direction means asking a model
     * which of its variables that name is, and nothing at this point has a model loaded; the
     * entries are split into the two directed forms once one is. Writing the directed keys
     * needs no such step, which is why they are the spelling to use.
     */
    std::map<std::string, std::string> names;

    /**
     * From the `inputs` configuration key: the input slots of this module.
     *
     * Keys are the names to be filled, values are the details required to fill them. @see
     * InputSlot
     */
    std::map<std::string, InputSlot> inputs;

    /**
     * From the `outputs` configuration key: what each of the module's output variables is
     * published as.
     *
     * Allows a configuration to rename a model's output variables from their BMI names to
     * another name used throughout the simulation.
     *
     * The key is one of the module's own variables, the value the name it is published as.
     * @see MultiModule::publishes, which carries the same relationship written on the level.
     *
     * @ref names is the undirected holding and is deprecated in favour of this.
     */
    std::map<std::string, std::string> outputs;

    /**
     * From the `model_params` configuration key: what this member states about parameters, by
     * the parameter each sets.
     *
     * Either form of entry: a value written outright, or one named from another module's
     * variable. @see Parameter
     *
     * Where the member runs a model, an entry names a parameter of that model. Where it is
     * itself a composition it has no model of its own, so an entry instead feeds every module
     * beneath it that holds a parameter of that name. @see MultiModule::parameters
     */
    std::map<std::string, Parameter> parameters;

    /**
     * From the `params` configuration key: the module's configuration, carried for its own
     * formulation to parse.
     */
    geojson::PropertyMap params;

    /**
     * What this module declares, where it is itself a composition. Null where it runs a model.
     *
     * A composition is a module of the level holding it: named, ordered, and offering what it
     * publishes, like any other. It differs only in holding modules of its own, which is a
     * @ref MultiModule -- so this records what KIND of module this is, not what it contains.
     *
     * Not read from a key of its own: set where @ref type is `bmi_multi`.
     */
    std::shared_ptr<MultiModule> as_composition;

    /* Whether this module runs a model of its own, rather than holding others. */
    bool is_leaf() const { return as_composition == nullptr; }
};

/**
 * A composition's configuration as read, with nothing resolved and nothing built.
 *
 * One `bmi_multi` block, read: the modules it holds in configured order, what each reads and
 * publishes, what the level writes, labels and routes to a nexus, and the parameters stated
 * at it.
 *
 * The only thing that knows how a composition is SPELLED. A key renamed, a shape changed or a
 * deprecated spelling retired is a change to @ref parse alone -- whatever reads a
 * `MultiModule` sees fields, never keys. Those field names are this language's vocabulary
 * rather than the current spellings, and each names the key it is read from.
 */
struct MultiModule {
    /**
     * From the `model_type_name` configuration key: what this composition calls itself.
     */
    std::string model_type;


    /**
     * From the `modules` configuration key, in the order the configuration wrote them.
     */
    std::vector<Member> modules;

    /**
     * From the `main_output_variable` configuration key: the ONE routable variable this level
     * declares for what it holds.
     *
     * A composition has no model, but it does have a namespace -- what it publishes, and the
     * model names of the leaves it holds directly -- so naming a variable in it is a well-
     * formed statement about this collection.
     *
     * The one-value form of @ref routed_variables.
     *
     * @note Compatibility. This is the configuration surface of ONE response per formulation:
     * a leaf is required to name one, and a consumer that can hold only a single value for a
     * catchment takes that. @ref routed_variables is the general form, so this can be retired
     * once nothing requires a designated single value and configs migrate to the general form.
     */
    std::string main_output_variable;

    /** Whether @ref main_output_variable was stated at this level. */
    bool main_output_stated = false;

    /**
     * From the `publishes` configuration key: what this composition offers upward, and what it
     * calls it.
     *
     * The key names a child of this level and a name that child knows, joined as
     * `<child>/<name in that child>`. The value is the name this level offers it under.
     *
     * @see Member::outputs, which carries the same relationship written on the module.
     */
    std::map<std::string, std::string> publishes;

    /**
     * From the `inputs` configuration key written on this composition: one statement feeding
     * every slot of that name beneath it.
     *
     * A composition has no model, so an entry here cannot be a slot of its own. The entry
     * states that every module beneath holding a slot of that name reads the identifier named --
     * so a member added later is not forgotten, and a wiring shared by several modules is
     * stated once.
     *
     * The key is named bare, reaching every module beneath that holds the slot, or by a path,
     * reaching what that path addresses. A module's own entry for a slot is the more
     * particular statement and holds against it, as a nearer `model_params` does.
     */
    std::map<std::string, InputSlot> inputs;

    /**
     * From the `output_variables` configuration key: what is written, in field order. @see
     * writes_stated
     */
    std::vector<std::string> writes;

    /** Whether @ref writes was stated at all, which is not the same as being stated empty. */
    bool writes_stated = false;

    /**
     * From the `output_header_fields` configuration key: the labels those fields are written
     * under. @see labels_stated
     */
    std::vector<std::string> labels;

    /** Whether @ref labels was stated at all. */
    bool labels_stated = false;

    /**
     * From the `model_params` configuration key written on this composition: one value feeding
     * every module beneath it.
     *
     * A composition has no model, so an entry here cannot name a parameter of its own. The
     * entry states that every module beneath it holding a parameter of that name takes the one
     * value -- so a member added later is not forgotten, and it is stated once.
     *
     * A `model_params` written on a module is held on that member, @ref Member::parameters,
     * whether the member runs a model or holds others. The root is the one level with no
     * member of its own, so what is written on it is held here.
     *
     * `source` is what distinguishes the two forms, and `"module"` is the only value it is
     * read for here: an entry written `{"source": "module", ...}` takes its value from a
     * variable another module holds, and arrives as @ref Parameter::from.
     *
     * Everything else is a value given outright and arrives as @ref Parameter::value -- a
     * number or an array as written, or a hydrofabric attribute, which is replaced with the
     * feature's own value before this is read and so is an ordinary value by the time it
     * arrives. @see realization::config::Formulation::link_external
     */
    std::map<std::string, Parameter> parameters;

    /**
     * From the `runoff_depth_variables` configuration key: which values reach a nexus, each
     * routed on its own.
     *
     * Each entry names a variable produced somewhere beneath this level: by the producing
     * model's own name for it, by what a level publishes it as, or by a path reaching it.
     *
     * @see routed_variables_stated -- an absent key and an empty list are different
     * statements, so the two are kept apart.
     */
    std::vector<std::string> routed_variables;

    /**
     * Whether @ref routed_variables was stated at all, which is not the same as being stated
     * empty.
     */
    bool routed_variables_stated = false;

    /**
     * @deprecated From the `default_output_values` configuration key: a stand-in for a read
     * whose producer has not run.
     *
     * Written as a list of `{name, value}` and held here by the name. That name is an
     * identifier that gets READ, not a slot, so one entry covers every slot of this level
     * reading that identifier -- where @ref InputSlot::with and @ref InputSlot::initialize
     * say the same of one slot alone.
     *
     * @note Compatibility. Read as those two on every slot it covers, so a configuration
     * using it means what it always meant; saying it on the slot is explicit and preferred now.
     * It stays in this form here because turning it into slot entries takes knowing
     * which slots a module has, and that needs a built model, not discoverable from
     * configuration alone.
     */
    std::map<std::string, double> default_output_values;

    };

namespace detail {

/**
 * Whatever @p params holds in its @p key block, which may be nothing.
 *
 * Three spellings of nothing read alike here: the key left out, the key written empty, and the
 * key written as something that is not a block at all. A property tree cannot tell `{}` from
 * `""`, so an empty block arrives as a string, and neither key read this way records having
 * been written -- so for them the three are one fact. Where that difference IS the point, the
 * key is read by @ref configured_names instead.
 */
inline geojson::PropertyMap any_entries_in(const geojson::PropertyMap &params,
                                               const char *key) {
    const auto at = params.find(key);
    return at != params.end() && at->second.get_type() == geojson::PropertyType::Object
                   ? at->second.get_values()
                   : geojson::PropertyMap{};
}

/**
 * Whatever @p params lists under @p key, which may be nothing.
 *
 * The same spellings of nothing as @ref any_entries_in, and a further one: a list whose
 * entries are not records. A property tree cannot tell `[]` from `""`, so an empty list
 * arrives as a string, which reads back as one entry that is not a record -- so the entries
 * are judged on being records rather than counted.
 */
inline std::vector<geojson::JSONProperty> any_records_in(const geojson::PropertyMap &params,
                                                             const char *key) {
    const auto at = params.find(key);
    if (at == params.end() || at->second.get_type() != geojson::PropertyType::List) return {};
    std::vector<geojson::JSONProperty> listed = at->second.as_list();
    if (listed.empty() || listed.front().get_type() != geojson::PropertyType::Object) return {};
    return listed;
}

/**
 * Read one entry of `inputs`, which is either where the slot is filled from or everything about it.
 *
 * A bare string names where it wants to fill from. An object provides the explicit details.
 */
inline InputSlot create_slot(const std::string &slot, const geojson::JSONProperty &configured,
                             const std::string &separators, bool is_leaf, Diagnostics &found) {
    // Only a leaf's slots are its own, reached without a path. A composition addresses what it
    // holds, so the same key written on one is a path by design and is read as the fan-out
    // form by the level it belongs to. @see MultiModule::inputs
    if (is_leaf && slot.find_first_of(separators) != std::string::npos) {
        found.add(Fault::an_input_names_a_path, {slot, separators});
    }

    InputSlot reads;
    // Provided just a name to connect to the slot
    if (configured.get_type() != geojson::PropertyType::Object) {
        reads.from = configured.as_string();
        return reads;
    }

    const geojson::PropertyMap stated = configured.get_values();
    if (const auto from = stated.find("from"); from != stated.end()) {
        reads.from = from->second.as_string();
    }

    if (const auto with = stated.find("with"); with != stated.end()) {
        const std::string spelling = with->second.as_string();
        if (spelling == "last_step") reads.with = WithStep::last_step;
        else if (spelling == "current_step") reads.with = WithStep::current_step;
        else found.add(Fault::a_fill_timing_is_not_known, {slot, spelling});
        reads.timing_stated = true;
    }

    if (const auto first = stated.find("initialize"); first != stated.end()) {
        if (reads.with != WithStep::last_step) {
            found.add(Fault::an_initialize_without_a_lag, {slot});
        } else if (first->second.get_type() == geojson::PropertyType::List) {
            for (const geojson::JSONProperty &item : first->second.as_list()) {
                reads.initialize.push_back(item.as_real_number());
            }
        } else {
            reads.initialize.push_back(first->second.as_real_number());
        }
    }
    return reads;
}

/**
 * Read one entry of `outputs`: the name @p variable is published under.
 *
 * A publication has nothing to say beyond that name, so a bare string is the only form one
 * takes -- unlike a slot, which an object spells out. @p variable is one of the module's own
 * variables, which it reaches without a path, so a @p separators character in it names the
 * level form of the key where the module form belongs. @see MultiModule::publishes
 *
 * @return the name, or empty where the entry was refused.
 */
inline std::string create_publication(const std::string &variable,
                                      const geojson::JSONProperty &configured,
                                      const std::string &separators, bool is_leaf,
                                      Diagnostics &found) {
    if (variable.find_first_of(separators) != std::string::npos) {
        found.add(Fault::an_output_names_a_path, {variable, separators});
        return {};
    }
    // The shape of the entry is judged before where it was written, so an entry that is well
    // formed but in the wrong place can be reported with both of its halves.
    if (configured.get_type() != geojson::PropertyType::String) {
        found.add(Fault::a_publication_is_not_a_name, {variable});
        return {};
    }
    std::string name = configured.as_string();
    if (name.empty()) {
        found.add(Fault::a_publication_has_no_name, {variable});
        return {};
    }
    // The name a variable is published under is addressed exactly as the model's own is, so
    // it is held to the same rule. Caught here because it needs no model to see.
    const auto carries = name.find_first_of(separators);
    if (carries != std::string::npos) {
        found.add(Fault::a_variable_name_has_a_separator,
                  {std::string(1, name[carries]), name, variable, "published"});
        return {};
    }
    // A composition offers upward with `publishes`, keyed by the child and the name it knows.
    // Its own `outputs` is read by nothing, so an entry here states a rename that never
    // happens. @see MultiModule::publishes
    if (!is_leaf) {
        found.add(Fault::an_outputs_key_on_a_composition, {name, variable});
        return {};
    }
    return name;
}

/**
 * Map a module's statically described deprecated keys onto the structure.
 *
 * Statically described keys are those which need no running module to query.
 * `variables_names_map` is currently the only one that can be done here, and it only gets
 * part of the way. @see Member::names
 */
inline void map_deprecated_keys(const geojson::PropertyMap &params, Member &into) {
    const auto called = params.find(BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES);
    if (called == params.end()) return;
    for (const auto &entry : called->second.get_values()) {
        into.names[entry.first] = entry.second.as_string();
    }

    // deprecation warning, fires once
    static bool warned = false;
    if (!warned) {
        warned = true;
        logging::warning(
                ("DEPRECATED: '" + std::string(BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES)
                 + "' in '" + into.level_name + "' names a module's variables without saying "
                   "which of them it READS and which it PUBLISHES, so the direction of every "
                   "entry has to be worked out from the model once it is loaded. Say it "
                   "directly instead: \"inputs\": { \"<the slot>\": \"<what fills it>\" } "
                   "for what the module reads, and \"outputs\": { \"<the module's "
                   "variable>\": \"<the name it is published as>\" } for what it offers. It "
                   "is read for now and will be removed.\n")
                        .c_str());
    }
}

/**
 * Read a `model_params` @p block into @p into, and answer with what it still holds for whoever
 * owns it.
 *
 * On a direct module, three readings by what the entry is written as:
 *
 *   a value             COPIED. Collected into @p into AND answered back, so the module is
 *                       still given it as it is built.
 *   `{"source": "module", "from": <variable>}`
 *                       MOVED. Collected into @p into and not answered back -- there is no
 *                       value to hand over until it is resolved.
 *   any other object    LEFT. Not collected, answered back as written. A `source:
 *                       "hydrofabric"` whose attribute the feature has not got arrives here,
 *                       and the model objects when it is handed one.
 *
 * A composition has no model to be given anything, so nothing is answered back for one: every
 * entry it states is MOVED, and one this cannot read is told about rather than returned.
 *
 * @param into where the parameters are collected: @ref Member::parameters for a module,
 *        @ref MultiModule::parameters for a level's own block.
 * @param is_leaf true where the block belongs to a module running a model of its own, false
 *        for a composition -- either the level itself or a member holding others.
 */
inline geojson::PropertyMap take_model_params(const geojson::JSONProperty &block,
                                              std::map<std::string, Parameter> &into,
                                              bool is_leaf) {
    geojson::PropertyMap remaining;
    // A property tree cannot tell `{}` from `""`, so a block holding nothing arrives as a
    // string. It states there is nothing to set, which is what an absent key states.
    if (block.get_type() != geojson::PropertyType::Object) return remaining;

    for (const auto &entry : block.get_values()) {
        if (entry.second.get_type() != geojson::PropertyType::Object) {
            // an array or scalar
            Parameter given;
            given.value = std::make_shared<const geojson::JSONProperty>(entry.second);
            // note it on the members parameters
            into[entry.first] = std::move(given);
            // a leaf node keeps its own parameters
            if (is_leaf) remaining.emplace(entry.first, entry.second);
            continue;
        }
        // The object form has two shapes, see if it gives a source key
        const geojson::PropertyMap configured = entry.second.get_values();
        const auto source = configured.find("source");
        const bool from_a_module =
                source != configured.end() && source->second.as_string() == "module";
        // Not a module source, keep it in its current form
        // something consuming this is responsible for its validation
        if (!from_a_module) {
            remaining.emplace(entry.first, entry.second);
            continue;
        }
        // A module source names another variable to resolve the parameter to
        // That is what the composition cares about, put that into its parameters
        // and remove it from the property map so a consumer doesn't see it as such.
        //
        // `from` left out means the variable of the same name, which is what it means for a
        // hydrofabric source too. @see realization::config::Formulation::link_external
        // Whether anything answers to that name is not settled here.
        Parameter taken;
        const auto from = configured.find("from");
        taken.from = from != configured.end() ? from->second.as_string() : entry.first;
        into[entry.first] = std::move(taken);
    }

    if (is_leaf) return remaining;
    // hydrofabric sourced params should be linked in before this function,
    // so by the time we get here, this is really an unknown entry.
    for (const auto &entry : remaining){
        logging::warning(
                ("NOTE: the composition's 'model_params' entry '" + entry.first
                 + "' is not a recognized entry for a composition. Give it a value for "
                   "every module beneath to take, or say where to read it from with "
                   "{ \"source\": \"module\", \"from\": \"<the variable>\" }. If it "
                   "names the hydrofabric, check the feature carries that attribute.\n")
                        .c_str());
    }
    return {};
}

/**
 * Rewrite a module's `model_params` as what its formulation goes on setting: the entries
 * @ref take_model_params copied or left, and not the ones it moved.
 *
 * The rewriting half, which only a module needs -- a level's own params reach no formulation,
 * so @ref take_model_params is called directly for one.
 */
inline void split_model_params(geojson::PropertyMap &params,
                               std::map<std::string, Parameter> &into, bool is_leaf = true) {
    const auto stated = params.find(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS);
    if (stated == params.end()) return;
    geojson::PropertyMap remaining = take_model_params(stated->second, into, is_leaf);
    params.erase(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS);
    if (!remaining.empty()){
        params.emplace(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS,
                       geojson::JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS,
                                             remaining));
    }
}

/**
 * Build the `variables_names_map` a module reads, from the keys a level resolved.
 *
 * @note Compatibility, for `variables_names_map`. The directed `inputs` and `outputs` keys
 * are read by the level composing a module, since only that level can resolve what a source
 * names. A module reads neither: its naming is configured through `variables_names_map`
 * alone, so input/output configuration is converted into the internal variables_names_map.
 * A variable configured only in the deprecated map is carried through. If both configure the
 * same variable, the directed configuration takes precedence.
 *
 * Runs after @ref map_deprecated_keys, which is what put the configured map into
 * @ref Member::names for this to start from.
 *
 * **A path is taken off on the way down.** A path is an address, resolved by the level that
 * can see where modules sit; what a module does with the name afterwards is ask its provider
 * for it. That provider is the module the path reached, which answers to the leaf alone --
 * as its own name or as the alias configured for it. Asked by the whole path it has no such
 * variable, so stripping it here is what lets the read find the value.
 * 
 * This entire function can drop if the leaf module construction reads the directed keys during its
 * construction.
 */
inline void create_internal_var_names_map(const Member &configured, geojson::PropertyMap &params,
                                          bool is_leaf) {
    // Only a module's own formulation reads the key this writes, so a composition is handed
    // nothing. @see Bmi_Module_Formulation
    if (!is_leaf) return;

    // The deprecated map verbatim, which @ref map_deprecated_keys has already read out of
    // @p params, so it is taken from the model rather than read a second time. A copy, since
    // what follows merges the directed keys in and strips the path qualifiers, while the
    // member keeps the map as it was configured.
    std::map<std::string, std::string> named = configured.names;
    // copy the directed mappings
    for (const auto &entry : configured.inputs){
        if (!entry.second.from.empty()) named[entry.first] = entry.second.from;
    }
    for (const auto &entry : configured.outputs){
        if (!entry.second.empty()) named[entry.first] = entry.second;
    }
    if (named.empty()) return;

    // Strip any path qualifiers from the names
    for (auto &entry : named) {
        entry.second = Bmi_Formulation::unqualified(entry.second);
    }

    // Create the var_names_map to forward
    geojson::PropertyMap written;
    for (const auto &entry : named) {
        written.emplace(entry.first, geojson::JSONProperty(entry.first, entry.second));
    }
    params.erase(BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES);
    params.emplace(BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES,
                   geojson::JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES, written));
}

/**
 * @p from read as a list of names, with empty entries dropped.
 *
 * A property tree cannot tell `[]` from `""`, so a list configured empty arrives carrying one
 * entry that is the empty string. Dropping empties reads the two the same way -- as a list
 * naming nothing -- rather than as one name that nothing answers to.
 */
inline std::vector<std::string> as_names(const geojson::JSONProperty &from) {
    const std::vector<geojson::JSONProperty> entries = from.as_list();
    std::vector<std::string> names;
    names.reserve(entries.size());
    for (const geojson::JSONProperty &entry : entries) {
        std::string name = entry.as_string();
        if (!name.empty()) names.push_back(std::move(name));
    }
    return names;
}

/**
 * The names @p params lists under @p key, and in @p stated whether it wrote the key at all.
 *
 * Writing the key is a different fact from naming something in it: a level that states it and
 * names nothing has decided, where a level that leaves it out has deferred. That is the one
 * thing @ref any_entries_in and @ref any_records_in cannot answer, since each reads
 * an absent key and an empty one the same way. @see as_names for how the entries are read.
 */
inline std::vector<std::string> configured_names(const geojson::PropertyMap &params,
                                                 const char *key, bool &stated) {
    const auto at = params.find(key);
    stated = at != params.end();
    return stated ? as_names(at->second) : std::vector<std::string>{};
}

/**
 * The one name @p params gives under @p key, and in @p stated whether it gave one.
 *
 * An object states no name that can be read, so it is read as the key not being written --
 * which the key being required then refuses, rather than this failing on the type.
 */
inline std::string configured_name(const geojson::PropertyMap &params, const char *key,
                                   bool &stated) {
    const auto at = params.find(key);
    stated = at != params.end() && at->second.get_type() != geojson::PropertyType::Object;
    return stated ? at->second.as_string() : std::string{};
}

}  // namespace detail

/**
 * Create in @p configured the composition that @p properties configures.
 *
 * Decides only what reading the configuration alone can settle: that a name has no
 * separator, that two modules are not called the same thing, that an `initialize` is paired
 * with `last_step`. Anything whose meaning waits on what a model declares, on what
 * another module produces, or on the order things run in cannot be decided here.
 *
 * Faults accumulate rather than stopping at the first, so a configuration with several mistakes
 * in it costs one build, and they come back in the order they were found. A nested composition
 * accumulates into the same report as the level holding it.
 *
 * Declared here, between the two halves of `detail`, because the two recurse: this reads a
 * level by way of @ref detail::collect_modules, and that reads a nested composition by way of
 * this.
 *
 * @param at where this level sits: the positions in `modules` that reach it from the root,
 *        joined by `/`, and empty for the root itself since nothing holds it. A nested
 *        composition is both a member of the level above and a level of its own, so only one
 *        of the two refuses it for stating no `model_type_name`: its holder, which can say
 *        which member it is.
 */
inline void create_multi(const geojson::PropertyMap &properties, MultiModule &configured,
                         Diagnostics &found, const std::string &at);

namespace detail {

/**
 * Read the `modules` array into this level naming each as it goes.
 *
 * What a level calls a module is settled over the whole array rather than per entry, because
 * being distinct is a question about the set.
 */
inline void collect_modules(const std::vector<geojson::JSONProperty> &entries,
                            MultiModule &into, Diagnostics &found, const std::string &at) {
    const std::string separators{realization::Bmi_Formulation::compound_id_separators};

    into.modules.resize(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        // the adapter type
        into.modules[i].type = entries[i].at("name").as_string();
        into.modules[i].params = entries[i].at("params").get_values();
        geojson::PropertyMap &params = into.modules[i].params;
        // Where this module sits, which is a position at the root and a path below it. A bare
        // position repeats at every depth, so two modules of one shape would be one refusal.
        const std::string here = at.empty() ? std::to_string(i) : at + "/" + std::to_string(i);
        // What a member is read as: one that runs a model of its own, or one holding others.
        const bool is_leaf = into.modules[i].type != "bmi_multi";

        // What this level calls the module, where it calls it anything other than what it runs.
        const auto named = params.find(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME);
        const std::string name =
                named == params.end() ? std::string{} : named->second.as_string();

        // Validate the model type name for use in a compound identity. Where it is missing,
        // the module is located by whatever else the configuration gave it: the name this
        // level calls it, the adapter it is written as, its place in the list, and the level
        // holding it.
        const auto type = params.find(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE);
        if (type == params.end()) {
            // The name first, which is the one a reader can search for. @see Refusal::at
            found.add(Fault::nothing_states_the_model_type,
                      {name, here, into.modules[i].type, into.model_type});
        } else {
            const std::string model_type = type->second.as_string();
            if (model_type.find_first_of(separators) != std::string::npos){
                found.add(Fault::model_type_has_a_separator, {model_type, separators});
            }
            into.modules[i].model_type = model_type;
            // by name, so the id is relocatable positionally
            into.modules[i].level_name = model_type;
        }
        // unique instance name replaces model_type if it is provided
        if (!name.empty()) {
            if (name.find_first_of(separators) != std::string::npos) {
                found.add(Fault::instance_name_has_a_separator, {name, separators});
            }
            into.modules[i].level_name = name;
        }

        // Create the InputSlot for each declared input
        for (const auto &entry : any_entries_in(params, "inputs")) {
            into.modules[i].inputs[entry.first] =
                    create_slot(entry.first, entry.second, separators, is_leaf, found);
        }
        // The <name>:<alias> form of the directed output mapping
        for (const auto &entry : any_entries_in(params, "outputs")) {
            std::string published =
                    create_publication(entry.first, entry.second, separators, is_leaf, found);
            if (!published.empty()) {
                into.modules[i].outputs[entry.first] = std::move(published);
            }
        }
        // handle the var_names_map
        map_deprecated_keys(params, into.modules[i]);
        // Take the parameters this level is responsible for, leave the rest
        split_model_params(into.modules[i].params, into.modules[i].parameters, is_leaf);
        create_internal_var_names_map(into.modules[i], into.modules[i].params, is_leaf);

        // Nesting to any depth, collect all faults from sub-compositions
        if (!is_leaf) {
            into.modules[i].as_composition = std::make_shared<MultiModule>();
            create_multi(params, *into.modules[i].as_composition, found, here);
        }
    }

    // Validate unique names across all siblings. Reported once per name with every module
    // sharing it, not once per pair: three modules of one name are one mistake, and the
    // repair is to tell them apart, which is the same work however many there are.
    std::set<std::string> seen;
    for (std::size_t i = 0; i < into.modules.size(); ++i) {
        const std::string &name = into.modules[i].level_name;
        // An unnamed module is already refused for stating no `model_type_name`; two of them
        // sharing that emptiness says nothing more.
        if (name.empty() || !seen.insert(name).second) continue;
        std::vector<std::string> sharing{name};
        for (std::size_t j = 0; j < into.modules.size(); ++j) {
            if (into.modules[j].level_name == name) sharing.push_back(std::to_string(j));
        }
        if (sharing.size() > 2) found.add(Fault::modules_are_known_by_one_name,
                                          std::move(sharing));
    }
}

}  // namespace detail

/**
 * Collect into @p into every parameter name a loaded model has to be asked about, at any depth.
 *
 * These are the parameter names which need to fan out to modules.  These exist 
 * on nodes which have no model (not a leaf) to accept the parameter, so the parameter
 * is passed on to all modules beneath which *might* accept it.
 * An entry on a leaf already names the model it sets, so it is never
 * looked up.
 *
 * A `from` is always collected since it asks for an explicit source.
 *
 * @see split_model_params for which entries reach @ref Member::parameters in the first place.
 */
inline void collect_model_parameter_names(const MultiModule &configured,
                                          std::set<std::string> &into) {

    //both the slot and the source of the transfer are a model's name once unqualified
    const auto mentioned = [&into](const std::map<std::string, Parameter> &entries,
                                   bool is_leaf) {
        for (const auto &entry : entries) {
            // no model of its own, so the name has to be looked up: push it unqualified
            if (!is_leaf) into.insert(Bmi_Formulation::unqualified(entry.first));
            if (!entry.second.from.empty()) {
                // a source named parameter
                into.insert(Bmi_Formulation::unqualified(entry.second.from));
            }
        }
        // leaf params are already local to their module's scope
    };
    // determine if this modules parameters need to be looked up 
    // from loaded modules
    mentioned(configured.parameters, /*is_leaf*/ false);
    // then check each of its sub-modules
    for (const Member &module : configured.modules) {
        mentioned(module.parameters, module.is_leaf());
        if (!module.is_leaf()) {
            collect_model_parameter_names(*module.as_composition, into);
        }
    }
}

/**
 * @copybrief collect_model_parameter_names
 *
 * The whole of the walk above, for a caller with nothing of its own to add to: the set is
 * declared here and handed back, rather than by each caller to be written into.
 */
inline std::set<std::string> collect_model_parameter_names(const MultiModule &configured) {
    std::set<std::string> found;
    collect_model_parameter_names(configured, found);
    return found;
}

/**
 * Read @p properties into a @ref MultiModule, or the faults that stopped it.
 *
 * @see create_multi for what reading the configuration alone settles.
 */
inline Checked<MultiModule> parse(const geojson::PropertyMap &properties) {
    Diagnostics found;
    MultiModule configured;
    create_multi(properties, configured, found, /*at*/ "");
    if (!found.empty()) return nonstd::make_unexpected(std::move(found));
    return configured;
}

inline void create_multi(const geojson::PropertyMap &properties, MultiModule &configured,
                         Diagnostics &found, const std::string &at) {
    // The level's model_type_name
    const auto type = properties.find(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE);
    if (type != properties.end()) configured.model_type = type->second.as_string();
    else if (at.empty()) found.add(Fault::nothing_states_the_model_type, {});
    // leaf names are validated by collect_modules

    const std::string separators{realization::Bmi_Formulation::compound_id_separators};
    // The inputs configured for the multi itself
    for (const auto &entry : detail::any_entries_in(properties, "inputs")) {
        configured.inputs[entry.first] = detail::create_slot(
                entry.first, entry.second, separators, /*is_leaf*/ false, found);
    }
    // The one routable variable this level declares.
    configured.main_output_variable = detail::configured_name(
            properties, BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR,
            configured.main_output_stated);

    // What this level offers upward, and under what name. @see MultiModule::publishes
    for (const auto &entry : detail::any_entries_in(properties, "publishes")) {
        configured.publishes[entry.first] = entry.second.as_string();
    }
    if (const std::vector<geojson::JSONProperty> defaults = detail::any_records_in(
                properties, BMI_REALIZATION_CFG_PARAM_OPT__DEFAULT_OUT_VALS);
            !defaults.empty()) {
        for (const geojson::JSONProperty &entry : defaults) {
            configured.default_output_values[entry.at("name").as_string()] =
                    entry.at("value").as_real_number();
        }
        // warn once for the deprecated key
        static bool warned = false;
        if (!warned) {
            warned = true;
            logging::warning(
                    ("DEPRECATED: '" + std::string(BMI_REALIZATION_CFG_PARAM_OPT__DEFAULT_OUT_VALS)
                     + "' in '" + configured.model_type + "' names a value for an identifier at a "
                       "level, so every slot of that level reading it shares the one entry. Say "
                       "it on the slot that reads it instead: \"inputs\": { \"<the slot>\": "
                       "{ \"from\": \"<what it reads>\", \"with\": \"last_step\", "
                       "\"initialize\": <value> } }. It is read for now and will be removed.\n")
                            .c_str());
        }
    }

    // This level's own `model_params`: a composition has no parameter of its own, so an entry
    // here feeds every module beneath it. @see MultiModule::parameters
    if (const auto own = properties.find(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS);
            own != properties.end()){
        (void) detail::take_model_params(own->second, configured.parameters, /*is_leaf*/ false);
    }

    const std::vector<geojson::JSONProperty> entries =
            detail::any_records_in(properties, BMI_REALIZATION_CFG_PARAM_REQ__MODULES);

    // A composition holding nothing has no model anywhere under it: nothing to run, nothing to
    // answer a nexus with, and nothing to write.
    if (entries.empty()) {
        found.add(Fault::a_composition_holds_no_modules, {configured.model_type});
        return;
    }

    detail::collect_modules(entries, configured, found, at);

    configured.writes = detail::configured_names(
            properties, BMI_REALIZATION_CFG_PARAM_OPT__OUT_VARS, configured.writes_stated);
    configured.labels = detail::configured_names(
            properties, BMI_REALIZATION_CFG_PARAM_OPT__OUT_HEADER_FIELDS,
            configured.labels_stated);
    configured.routed_variables = detail::configured_names(
            properties, BMI_REALIZATION_CFG_PARAM_OPT__RUNOFF_DEPTH_VARS,
            configured.routed_variables_stated);
}

}  // namespace multi
}  // namespace config
}  // namespace realization

#endif  // NGEN_REALIZATION_COMPOSITION_H
