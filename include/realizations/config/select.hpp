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

Selecting what a formulation writes, contributes to a nexus, and how its
output fields are labeled.
*/

#ifndef NGEN_REALIZATION_SELECT_H
#define NGEN_REALIZATION_SELECT_H

#include <algorithm>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "realizations/config/resolve.hpp"
#include "utilities/logging_utils.h"

namespace realization {
namespace config {
namespace multi {

/**
 * One VALUE an `output_variables` entry matched: the module that offers it, and under what.
 *
 * @ref producer and @ref own_name are the value's identity, which is what tells two of these
 * apart. @ref offered is the name the entry reached it by, and @ref label is the
 * `output_header_fields` entry where @ref label_stated, and otherwise the name the entry
 * wrote (as a name or a path).
 */
struct FieldMatch {
    /** the path of the module offering the value; empty where the forcing offers it */
    std::string producer;
    /** the producing model's own name for the value: half of what identifies the field */
    std::string own_name;
    /** the name the entry matched the value under, which is what addresses it */
    std::string offered;
    /** what the entry asks to head the value: the name it wrote, or a stated heading */
    std::string label;
    /** the path of the level whose `output_variables` matched it, empty at the root */
    std::string selected_at;
    /** whether @ref label was written in `output_header_fields` rather than derived */
    bool label_stated = false;
};

/** One field of what a formulation writes: a @ref FieldMatch, and every name written for it. */
struct Field : FieldMatch {
    /**
     * Every match after the first: the other levels that selected the same value.
     *
     * Empty for a field one level selected. Each is right in the vocabulary that wrote it,
     * which is why none of their labels wins over another.
     */
    std::vector<FieldMatch> others;
};

/** One value a composition routes: whose depth it is, and what a nexus knows it by. */
struct Routed {
    std::string producer;  //!< the path of the module producing the depth
    std::string offered;   //!< the identifier it is offered under, as its level publishes it

    /**
     * What a nexus knows this contribution by.
     *
     * The level's OWN path where it contributes one value, empty at the root.
     * @ref offered qualified by @ref producer where several contributions have to be told
     * apart.
     */
    std::string routed_as;
};

namespace detail {


/** @p path as a configuration location: the root has no path, so it is named for what it is. */
inline std::string level_written_in(const std::string &path) {
    return path.empty() ? std::string("the outermost `bmi_multi`") : "'" + path + "'";
}

/**
 * Appends a @ref FieldMatch for every name @p level selects, and for every level beneath it.
 *
 * A pre-order walk, each level's selections in written order. Deterministic, and it reads in
 * the order the configuration does. @p within is the path of @p level, empty at the root.
 */
inline void collect_writes(const ModuleTree &tree, const MultiModule &level,
                           const std::string &within, const Oracle &oracle,
                           std::vector<FieldMatch> &into, Diagnostics &found) {
    if (level.writes_stated) {
        std::vector<FieldMatch> outputs;
        for (const std::string &name : level.writes) {
            // Lookup the name under this level to see if any module offers it
            const std::vector<ModuleNode::Offered> offering = in_namespace(tree, within, name);
            const bool from_oracle = oracle.answers(name);
            if (offering.empty() && from_oracle) {
                // a forcing variable is its own name, offered, and label, with no producer
                outputs.push_back({"", name, name, name, within});
                continue;
            }
            if (offering.empty()) {
                found.add(Fault::nothing_beneath_offers_the_name, {name, within});
                continue;
            }
            if (from_oracle) {
                // Matched an output which is also a forcing variable, report the conflict
                // as the relative path to within
                found.add(Fault::a_module_and_the_oracle_both_offer_it,
                          {name, offering.front().variable.producer, within,
                           Bmi_Formulation::qualified(
                                   relative_to(offering.front().variable.producer, within),
                                   name)});
                continue;
            }
            // a name several modules offer writes a field for EACH of them.
            for (const auto &offer : offering) {
                outputs.push_back({offer.variable.producer, offer.variable.model_name,
                                   offer.variable.identifier, name, within});
            }
        }

        // Set and validate the output_header_fields per level
        if (level.labels_stated && !level.labels.empty()) {
            if (level.labels.size() != outputs.size()) {
                std::vector<std::string> written;
                for (const FieldMatch &output : outputs) {
                    written.push_back(output.label);
                }
                found.add(Fault::a_label_for_every_field_or_none,
                          {std::to_string(level.labels.size()),
                           std::to_string(written.size()), quoted_list(level.labels),
                           quoted_list(written), within});
            } else {
                for (std::size_t i = 0; i < outputs.size(); ++i) {
                    outputs[i].label = level.labels[i];
                    outputs[i].label_stated = true;
                }
            }
        }
        into.insert(into.end(), std::make_move_iterator(outputs.begin()),
                    std::make_move_iterator(outputs.end()));
    }

    for (const Member &module : level.modules) {
        if (!module.is_leaf()) {
            collect_writes(tree, *module.as_composition,
                           Bmi_Formulation::qualified(within, module.level_name), oracle, into,
                           found);
        }
    }
}

/** Whether any level of @p configured declares `runoff_depth_variables`. */
inline bool has_routed_variables(const MultiModule &configured) {
    if (configured.routed_variables_stated) return true;
    for (const Member &module : configured.modules) {
        if (!module.is_leaf() && has_routed_variables(*module.as_composition)) {
            return true;
        }
    }
    return false;
}

/**
 * Appends a @ref Routed for everything @p level contributes, and for every level beneath it.
 *
 * @p beneath is the flat pool a routed path is looked up in, and @p declared_routed is
 * asked of the WHOLE configuration rather than of @p level. @see has_routed_variables
 */
inline void collect_routes(const ModuleTree &tree, const std::vector<LeafVariable> &beneath,
                           const MultiModule &level, const std::string &within,
                           const Oracle &oracle, bool declared_routed,
                           std::vector<Routed> &into, Diagnostics &found) {
    // `runoff_depth_variables` replaces `main_output_variable`, which is kept for backwards
    // compatibility. Stating the newer key ANYWHERE supersedes the older one everywhere, and
    // says so rather than refusing.
    if (declared_routed && level.main_output_stated) {
        logging::warning(( (within.empty() ? std::string("this formulation")
                                           : "'" + within + "'")
                          + " names '" + level.main_output_variable
                          + "' as its main_output_variable, and also has "
                            "`runoff_depth_variables` declared. "
                          + "this `main_output_variable` will be ignored."
                          + "Remove the `main_output_variable` to stop this warning.\n").c_str());
    }

    // back-compatibility: if the level declares a main output but nothing is routed
    // we lookup that one variable by name, and it gets passed to the nexus accumulation
    if (level.main_output_stated && !declared_routed) {
        const std::vector<ModuleNode::Offered> offering =
                in_namespace(tree, within, level.main_output_variable);
        if (offering.empty()) {
            found.add(oracle.answers(level.main_output_variable)
                              ? Fault::a_runoff_routed_from_the_forcing
                              : Fault::nothing_beneath_offers_the_main_output,
                      {level.main_output_variable, within});
        }
        // A name several modules offer contributes EACH of them, qualified by the path
        // that reaches it.
        for (const auto &offer : offering) {
            into.push_back({offer.variable.producer, offer.variable.model_name,
                            offering.size() == 1 // collisions get qualified
                                    ? within
                                    : Bmi_Formulation::qualified(offer.variable.producer,
                                                                 offer.variable.identifier)});
        }
        return;
    }

    if (!level.routed_variables_stated) {
        // look for a declaration further down
        for (const Member &module : level.modules) {
            if (module.is_leaf()) continue;
            collect_routes(tree, beneath, *module.as_composition,
                           Bmi_Formulation::qualified(within, module.level_name), oracle,
                           declared_routed, into, found);
        }
        return;
    }
    // finally, collect the delcared routed variables
    for (const std::string &name : level.routed_variables) {
        // find the identifier through the tree
        const std::vector<const LeafVariable *> offering =
                find(beneath, within, name, NameKind::the_identifier);
        if (offering.empty()) { //the configuration tree doesn't know this identifier
            found.add(oracle.answers(name) ? Fault::a_runoff_routed_from_the_forcing
                                           : Fault::nothing_beneath_offers_the_routed_name,
                      {name, within.empty() ? level.model_type : within});
            continue;
        }
        // A bare name more than one module beneath offers routes EACH of them,
        // with the name qualified by the producing module
        for (const LeafVariable *leaf : offering) {
            into.push_back({leaf->producer, leaf->identifier,
                            Bmi_Formulation::qualified(leaf->producer, leaf->identifier)});
        }
    }
}

}  // namespace detail

/** Whether @p level, or anything it holds however deep, states what it writes. */
inline bool has_writes(const MultiModule &level) {
    if (level.writes_stated) return true;
    for (const Member &module : level.modules)
        if (!module.is_leaf() && has_writes(*module.as_composition)) return true;
    return false;
}

/**
 * Choose what a formulation writes, in the order it writes it.
 *
 * A composition reaches everything below it, so selection resolves
 * downward through the hierarchy.
 *
 * A selection may name an output by its bare name, and when a collision is detected,
 * each is written under its qualified path in the module tree.
 *
 * Forcing can be echoed by a module, but a collision between an oracle name and
 * a module name is refused.
 *
 * Headings come off each level as `output_header_fields` from @p configured.
 */
inline Checked<std::vector<Field>> select_outputs(const ModuleTree &tree, const Oracle &oracle,
                                          const MultiModule &configured) {
    Diagnostics found;

    std::vector<FieldMatch> matches;

    detail::collect_writes(tree, configured, "", oracle, matches, found);
    if (!found.empty()) return nonstd::make_unexpected(std::move(found));

    // need to de-dupe the fields, whether they were declared by name or path
    std::vector<Field> fields;
    // which field a value already has, by its identity. @see FieldMatch for what identifies one
    std::map<std::pair<std::string, std::string>, std::size_t> field_of;
    for (const FieldMatch &match : matches) {
        const auto identity = std::make_pair(match.producer, match.own_name);
        const auto seen = field_of.find(identity);
        if (seen != field_of.end()) {
            Field &prior_match = fields[seen->second];
            // dedupe across levels, refusing where the same value would be written twice
            // at the same level
            if (prior_match.selected_at == match.selected_at) {
                found.add(Fault::one_value_would_be_written_more_than_once,
                          {match.offered, match.producer});
            }
            prior_match.others.push_back(match);
            prior_match.label_stated = prior_match.label_stated || match.label_stated;
            continue;
        }
        // record the first match
        field_of.emplace(identity, fields.size());
        fields.push_back({match, {}});
    }

    // when two levels select the same field, only one output field is produced
    const auto agreed_on = [](const Field &field) {
        return std::all_of(field.others.begin(), field.others.end(),
                           [&field](const FieldMatch &one) { return one.label == field.label; });
    };
    // find any duplicated field labels
    std::map<std::string, std::size_t> wanting;
    for (const Field &field : fields) {
        if (agreed_on(field)) ++wanting[field.label];
    }

    for (std::size_t i = 0; i < fields.size(); ++i) {
        const bool agreed = agreed_on(fields[i]);
        // only a single selection, the field is fine as is
        if (agreed && wanting[fields[i].label] == 1) continue;
        // more than one selection, refuse a purely duplicate label
        if (fields[i].label_stated) {
            found.add(Fault::two_values_would_share_a_label, {fields[i].label});
            continue;
        }
        // the same name selected at multiple levels is fine as long as each
        // level uses the same label, otherwise the label uses the model's name
        // in either case the label becomes qualified by the producer's path
        const std::string label = Bmi_Formulation::qualified(
                fields[i].producer, agreed ? fields[i].offered : fields[i].own_name);
        // Where the author has to go to change it: the key, the level holding it, and every
        // other level that selected the same value under a different name.
        std::string also;
        for (const FieldMatch &other : fields[i].others) {
            if (other.label == fields[i].label) continue;
            also += (also.empty() ? "" : ", ")
                  + ("'" + other.label + "' in " + detail::level_written_in(other.selected_at));
        }
        logging::warning(("`output_variables` in " + detail::level_written_in(fields[i].selected_at)
                          + " selects '" + fields[i].label + "', which does not uniquely label "
                            "the output `" + fields[i].own_name + "` of '"
                          + fields[i].producer + "'"
                          + (also.empty() ? std::string{} : "; it is also selected as " + also)
                          + ". It will be written as '" + label + "' instead."
                            " Remove the duplicate labels to stop this warning.\n").c_str());
        fields[i].label = label;
    }

    if (!found.empty()) return nonstd::make_unexpected(std::move(found));
    return fields;
}

/**
 * Choose what a composition contributes to a nexus, in the order it was configured.
 *
 * A selection like @ref select_outputs, resolved by the same rule (@ref detail::find).
 *
 * `runoff_depth_variables` can pick any variable a module below it produces,
 * and the selection propagates up through the composition, resulting in a
 * fully qualified path as the identifier of the routed variable.
 *
 * A level stating none falls back to its `main_output_variable`, which reaches the nexus
 * under that level's own path unless several modules offer the name.
 *
 * A forcing variable asked to be routed is currently refused.
 *
 * Selected variable *must* be uniquely selected within the composition.
 */
inline Checked<std::vector<Routed>> select_routed_outputs(const ModuleTree &tree,
                                                          const Oracle &oracle,
                                                          const MultiModule &configured) {
    Diagnostics found;
    std::vector<Routed> routing;
    const std::vector<LeafVariable> beneath = tree.output_variables();
    const bool anything_is_routed = detail::has_routed_variables(configured);

    detail::collect_routes(tree, beneath, configured, "", oracle,
                           anything_is_routed, routing, found);

    std::map<std::string, std::size_t> contributing;
    for (const Routed &var : routing) {
        if (++contributing[var.routed_as] == 2)
            found.add(Fault::one_runoff_would_be_routed_more_than_once,
                      {var.offered, var.producer});
    }

    if (!found.empty()) return nonstd::make_unexpected(std::move(found));
    return routing;
}

}  // namespace multi
}  // namespace config
}  // namespace realization

#endif  // NGEN_REALIZATION_SELECT_H
