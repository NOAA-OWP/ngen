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
The order parameters are taken in, settled once before the run begins.

A parameter taken from another module is set ONCE, from whatever its producer holds before
any module updates. That is a different question from the run order, so it gets its own
ordering, over transfer operations rather than module updates.
*/

#ifndef NGEN_REALIZATION_PARAMETER_ORDER_H
#define NGEN_REALIZATION_PARAMETER_ORDER_H

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "realizations/config/resolve.hpp"
#include "realizations/config/utilities.hpp"
#include "utilities/logging_utils.h"

namespace realization {
namespace config {
namespace multi {

/** One parameter taken from another module: what is read, and where it is set. */
struct ParameterTransfer {
    /** The path of the module whose parameter should be set. */
    std::string into;
    /** the model's own name for the parameter */
    std::string slot;
    /** the identifier the configuration takes it from. A name, or a path. */
    std::string from;

    /** The path of the source module, or EMPTY where the value is already provided. */
    std::string producer;
    /** The model's own name. */
    std::string model_name;

    /**
     * The value to set when it isn't read from another module.
     *
     * A scalar or an array as `model_params` declares it.
     */
    std::shared_ptr<const geojson::JSONProperty> value;

    /**
     * The `model_params` key this was written under.
     *
     * The same as @ref slot for a module's own entry, where the key is the model's own name
     * for the parameter; the key the level wrote for a fan-out, which may be a name or a path.
     */
    std::string stated_as;
    /**
     * Where the model_params was declared.
     * 
     * A module's own entry is stated at the module itself; a fan-out at the level that wrote
     * it (empty for the root).
     */
    std::string stated_at;
};

namespace detail {

using config::detail::mutually_waiting;
using config::detail::nearest_of;

/** A fan-out that reached no module, held until the policy where it was written is applied. */
struct Unreached {
    std::string slot;      //!< the parameter the entry named
    std::string within;    //!< the level that wrote it, empty at the root
    std::string from;      //!< the source it would have been taken from
    bool refuses = false;  //!< whether the policy in force THERE asks to stop the run
};

/** What a walk over a configuration's `model_params` comes to. */
struct Statements {
    /** A module's own entries, each stated at the module itself. */
    std::vector<ParameterTransfer> own;
    /** A level's entries as applied to the modules beneath it, each stated at that level. */
    std::vector<ParameterTransfer> applied;
    /** The fan-outs that reached no module. @see Unreached */
    std::vector<Unreached> unreached;
};

/**
 * How far out @p parameter was stated from the module it reaches: the module itself is 0.
 */
inline std::size_t distance_of(const ParameterTransfer &parameter) {
    std::string path = parameter.into;
    std::size_t distance = 0;

    while (!path.empty() && path != parameter.stated_at) {
        ++distance;
        path = parent_of(path);
    }
    return distance;
}

/**
 * Appends a @ref ParameterTransfer for every entry in @p entries, all stated on one level.
 *
 * The two kinds of statement, which differ only in where the target is:
 *
 * - a LEAF states a parameter of its OWN model, so @p within is the only module it sets and
 *   the key is already the model's name for it
 * - a COMPOSITION has no model, so an entry on it names a parameter every module beneath may
 *   have. The targets are searched for with @ref detail::find, bounded by @p within.
 *   One entry reaches a module at any depth beneath, and makes one transfer per module.
 *
 * Everything after the target is the same question for both: where the value comes from, read
 * against the level the statement was written on. @p beneath is the pool that is read in, and
 * is separate from @p parameters, which is the pool the targets are found in.
 */
inline void apply_parameters(const ModuleTree &tree, const std::vector<LeafVariable> &beneath,
                             const std::vector<LeafVariable> &parameters,
                             const std::map<std::string, Parameter> &entries,
                             const std::string &within, bool is_leaf, const Oracle &oracle,
                             const ParameterPolicy &in_force, Statements &into,
                             Diagnostics &found) {
    const std::string written_on = is_leaf ? parent_of(within) : within;
    // The module an entry sets, where it runs a model; null for a composition, which has none.
    const ModuleNode *const receiving = is_leaf ? tree.at(within) : nullptr;

    for (const auto &entry : entries) {
        // Which modules this entry sets, and what each one's model calls the parameter.
        std::vector<std::pair<std::string, std::string>> onto;
        if (is_leaf) {
            onto.emplace_back(within, entry.first);
        } else {
            for (const LeafVariable *target : detail::find(parameters, within, entry.first)) {
                onto.emplace_back(target->producer, target->model_name);
            }
            // this entry reaches no module. @see Fault::a_fan_out_reaches_no_module
            if (onto.empty()) {
                into.unreached.push_back(
                        {entry.first, within, entry.second.from, in_force.refuses});
                continue;
            }
        }

        // Probably don't want to set a "parameter" on an input field...
        // refuses under strict policy, warns otherwise.
        if (receiving != nullptr && declares(receiving->model.inputs, entry.first)) {
            const Refusal reported{Fault::a_parameter_naming_an_input, {entry.first, within}};
            if (in_force.refuses) {
                found.add(reported.kind, reported.tokens);
                continue;
            }
            logging::warning((render(reported) + "\n").c_str());
        }

        std::string producer, model_name;
        if (entry.second.value == nullptr) {
            // probably don't want a paramter mapped to a forcing variable either
            // this is likely a mis-configuration.
            if (oracle.answers(entry.second.from)) {
                found.add(Fault::a_parameter_sourced_from_the_forcing,
                          {entry.second.from, within, entry.first});
                continue;
            }
            // only one supplier of the parameter is allowed (within the composition's scope)
            const std::vector<const LeafVariable *> producing =
                    detail::find_nearest(beneath, written_on, entry.second.from);
            if (producing.empty()) {
                found.add(Fault::a_parameter_source_produces_nothing,
                          {entry.second.from, within, entry.first});
                continue;
            }
            if (producing.size() > 1) {
                std::vector<std::string> paths;
                for (const LeafVariable *leaf : producing) paths.push_back(leaf->producer);
                found.add(Fault::a_parameter_source_is_contested,
                          {entry.second.from, within, entry.first, quoted_list(paths, " and ")});
                continue;
            }
            // found the single source producer
            producer = producing.front()->producer;
            model_name = producing.front()->model_name;
        }
        // Create the transfer record(s) and append
        for (const auto &target : onto) {
            ParameterTransfer param;
            param.into = target.first;
            param.slot = target.second;
            param.from = entry.second.from;
            param.producer = producer;
            param.model_name = model_name;
            param.value = entry.second.value;
            param.stated_as = entry.first;
            param.stated_at = within;
            (is_leaf ? into.own : into.applied).push_back(std::move(param));
        }
    }
}

/**
 * Appends a @ref ParameterTransfer for everything the modules of @p level state, and for every level
 * beneath it.
 *
 * A pre-order walk, each level's entries in configured order. Every member is handed to
 * @ref apply_parameters, which is the one place an entry becomes a transfer; the only thing
 * this decides is whether a member also holds a level to walk into.
 *
 * @p level's own `model_params` are applied only where @p prefix is empty, which is the
 * outermost level: the only one with no level above it. Every other level is a @ref Member of
 * the level above, so what it states is applied by that level's loop, like any member's.
 */
inline void collect_parameters(const ModuleTree &tree, const std::vector<LeafVariable> &beneath,
                               const std::vector<LeafVariable> &parameters,
                               const MultiModule &level, const std::string &prefix,
                               const Oracle &oracle, const ParameterPolicy &in_force,
                               Statements &into, Diagnostics &found) {
    if (prefix.empty()) {
        // apply the outermost level'smodel_params to every module beneath it.
        apply_parameters(tree, beneath, parameters, level.parameters, prefix, /*is_leaf*/ false,
                         oracle, in_force, into, found);
    }
    // work through each member of the level
    for (const Member &module : level.modules) {
        const std::string path = Bmi_Formulation::qualified(prefix, module.level_name);
        const ParameterPolicy in_force_here =
                parameter_policy_in(module.params).value_or(in_force);
        // apply what this member states, to itself or to what it holds
        apply_parameters(tree, beneath, parameters, module.parameters, path, module.is_leaf(),
                         oracle, in_force_here, into, found);
        if (!module.is_leaf()) {
            // move to the next level
            collect_parameters(tree, beneath, parameters, *module.as_composition, path, oracle,
                               in_force_here, into, found);
        }
    }
}

/**
 * Appends @p settled[from] after everything it waits on, following @p waits_on.
 *
 * Depth first, so what a transfer waits on is appended before it is. @p seen marks what the
 * walk has entered, one entry per transfer.
 */
inline void in_parameter_order(std::size_t from,
                              const std::map<std::size_t, std::vector<std::size_t>> &waits_on,
                              const std::vector<ParameterTransfer> &settled, std::vector<bool> &seen,
                              std::vector<ParameterTransfer> &into) {
    seen[from] = true;
    const auto waiting = waits_on.find(from);
    if (waiting != waits_on.end()) {
        for (const std::size_t next : waiting->second) {
            if (!seen[next]) in_parameter_order(next, waits_on, settled, seen, into);
        }
    }
    into.push_back(settled[from]);
}

}  // namespace detail

/**
 * Every @ref ParameterTransfer @p configured states, ordered so each comes after what it reads, or the
 * refusals no order settles.
 *
 * One transfer comes before another where the second READS a module the first SETS, compared
 * against BOTH names the value answers to, so a chain through a renamed variable is an edge
 * like any other. The order is over TRANSFERS rather than modules, since the module only needs
 * initializing, not updating, to support a parameter transfer.
 *
 * Where a parameter is taken from is settled by the rule @ref bind settles a read by, so the
 * two spellings of "what does this name mean from here" mean the same thing.
 *
 * Refused where transfers wait on each other in a loop, where one is taken from the module it
 * is set into, and for everything @ref detail::apply_parameters refuses about a single entry.
 */
inline Checked<std::vector<ParameterTransfer>> order_parameters(const ModuleTree &tree,
                                                         const MultiModule &configured,
                                                         const Oracle &oracle,
                                                         const ParameterPolicy &in_force = {}) {
    Diagnostics found;
    detail::Statements stated;

    // Every value a module holds before the run begins, by the path that reaches it. A
    // parameter may be taken from a value a module computes or from a parameter it was given.
    const std::vector<LeafVariable> beneath = tree.parameter_sources();
    // Every parameter any module beneath holds, which is what a fan-out names.
    const std::vector<LeafVariable> parameters = tree.variables(VariableKind::a_parameter);

    detail::collect_parameters(tree, beneath, parameters, configured, "", oracle, in_force,
                               stated, found);
    // report all unrachable parameters
    for (const detail::Unreached &parameter : stated.unreached) {
        if (parameter.refuses) {
            found.add(Fault::a_fan_out_reaches_no_module,
                      {parameter.slot, parameter.within, parameter.from});
            continue;
        }
        logging::warning(
            (render(Refusal{Fault::a_fan_out_reaches_no_module,
                            {parameter.slot, parameter.within, parameter.from}}) + "\n").c_str()
        );
    }

    // every statement reaching one module's parameter, under the <path, slot> it would set
    std::map<std::pair<std::string, std::string>, std::vector<ParameterTransfer>> connections;
    for (ParameterTransfer &t : stated.own) connections[{t.into, t.slot}].push_back(std::move(t));
    for (ParameterTransfer &t : stated.applied) connections[{t.into, t.slot}].push_back(std::move(t));

    std::vector<ParameterTransfer> settled;
    for (const auto &entry : connections) {
        const std::vector<ParameterTransfer> nearest =
                detail::nearest_of(entry.second, detail::distance_of);
        if (nearest.size() > 1) {
            // conflicting parameter sources
            std::vector<std::string> keys;
            for (const ParameterTransfer &t : nearest) keys.push_back(t.stated_as);
            found.add(Fault::a_parameter_is_given_two_sources,
                      {entry.first.second, entry.first.first, nearest.front().stated_at,
                       quoted_list(keys, " and ")});
            continue;
        }
        settled.push_back(nearest.front());
    }

    // build an index of each module's required parameter transfers
    std::map<std::string, std::vector<std::size_t>> index;
    for (std::size_t i = 0; i < settled.size(); ++i) {
        index[settled[i].into].push_back(i);
    }

    // each transfer against the ones it waits on: everything set into the module it reads,
    // itself included where it reads what it is set into
    std::map<std::size_t, std::vector<std::size_t>> waits_on;
    for (std::size_t j = 0; j < settled.size(); ++j) {
        if (settled[j].producer.empty()) continue;  // nothing upstream to wait on
        const auto writers = index.find(settled[j].producer);
        if (writers != index.end()) waits_on[j] = writers->second;
    }

    // cycles in the parameter dependencies
    const auto loops =
            detail::mutually_waiting(waits_on, [](std::size_t at) { return at; });

    for (const std::vector<std::size_t> &loop : loops) {
        // A transfer taken from the module it is set into is a cycle of one. Named whether it
        // stands alone or sits inside a larger cycle, since fixing the cycle around it would
        // not fix this.
        for (const std::size_t at : loop) {
            const ParameterTransfer &one = settled[at];
            if (one.producer == one.into) {
                found.add(Fault::a_parameter_sourced_from_its_own_module,
                          {one.slot, one.into, one.from});
            }
        }
        if (loop.size() == 1) continue;  // the self-read was the whole of it

        // each as a refusal names it: the module, and the parameter it takes
        std::string cycle;
        for (const std::size_t at : loop) {
            if (!cycle.empty()) cycle += ", ";
            cycle += "'" + settled[at].into + "' taking '" + settled[at].slot + "'";
        }
        found.add(Fault::parameters_sourced_in_a_loop, {cycle});
    }

    // positionally aligned with the settled transfers
    std::vector<bool> seen(settled.size(), false);
    std::vector<ParameterTransfer> ordered;
    if (loops.empty()) {
        // no cycles, safe to order the transfers
        for (std::size_t i = 0; i < settled.size(); ++i) {
            if (!seen[i]) detail::in_parameter_order(i, waits_on, settled, seen, ordered);
        }
    }

    if (!found.empty()) return nonstd::make_unexpected(std::move(found));
    return ordered;
}

}  // namespace multi
}  // namespace config
}  // namespace realization

#endif  // NGEN_REALIZATION_PARAMETER_ORDER_H
