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
What the configured order answers, and what it cannot.

Modules update in the order the configuration lists them. Every binding is read against that
order; one taking a value from a module listed later is refused rather than rearranged.
*/

#ifndef NGEN_REALIZATION_ORDER_H
#define NGEN_REALIZATION_ORDER_H

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "realizations/config/bind.hpp"
#include "realizations/config/utilities.hpp"

namespace realization {
namespace config {
namespace multi {

/**
 * One ordering constraint: @ref producer has to have run before @ref consumer does.
 *
 * Carried with what it is about rather than as a bare pair, because that is what a refusal
 * names.
 */
struct Edge {
    std::string producer;
    std::string consumer;
    std::string about;  //!< the identifier read, which is what the refusal names
};

/** What the check over the configured order found. */
struct Ordering {
    /** Every node in the order the configuration lists it, as paths. */
    std::vector<std::string> running;

    /** The edges a declaration excused, which bind nothing. */
    std::vector<Edge> lagged;
};

namespace detail {

using config::detail::mutually_waiting;

/**
 * Every node in the order the configuration lists it.
 *
 * A pre-order traversal of the module tree.
 */
inline void in_run_order(const ModuleNode &from, std::vector<std::string> &into) {
    into.push_back(from.path);
    for (const ModuleNode &child : from.children) in_run_order(child, into);
}

/**
 * Whether the configured order answers every one of @p edges.
 *
 * Each producer has to sit at or before what reads it.
 */
inline bool in_order(const std::vector<const Edge *> &edges,
                     const std::map<std::string, std::size_t> &runs_at) {
    for (const Edge *edge : edges)
        if (runs_at.at(edge->producer) > runs_at.at(edge->consumer)) return false;
    return true;
}

/** Whether @p group holds BOTH ends of @p edge, so the edge is one of its own. */
inline bool within(const std::vector<std::string> &group, const Edge &edge) {
    return declares(group, edge.producer) && declares(group, edge.consumer);
}

/**
 * The declarations that *might* fix @p group_reads, as a refusal lists them.
 *
 * Each of the group's reads is dropped in turn and the REST asked whether they still circle,
 * and whether the configured order answers them. Empty where no single read passes.
 */
inline std::string might_fix(const std::vector<const Edge *> &group_reads,
                             const std::map<std::string, std::size_t> &runs_at) {
    std::string fixes;
    for (const Edge *candidate : group_reads) {
        std::vector<const Edge *> rest;
        for (const Edge *edge : group_reads)
            if (edge != candidate) rest.push_back(edge);
        std::map<std::string, std::vector<std::string>> precedes;
        for (const Edge *edge : rest) precedes[edge->producer].push_back(edge->consumer);
        if (!mutually_waiting(precedes, [&runs_at](const std::string &path) {
                 return runs_at.at(path);
             }).empty()
            || !in_order(rest, runs_at)) {
            continue;
        }
        fixes += (fixes.empty() ? "" : ", ")
               + ("'" + candidate->consumer + "' reading '" + candidate->about + "'");
    }
    return fixes;
}

}  // namespace detail

/**
 * The configured order of @p tree, and the @p bindings it cannot answer.
 *
 * The order is the pre-order walk of @p tree (@see detail::in_run_order). Every binding is
 * checked against it: the producer must sit at or before what reads it. Returned as it stands
 * where they all do, and refused where any does not -- never reordered. @see Ordering
 *
 * A binding the oracle answers makes no edge. One declared `last_step` makes none either and
 * comes back in @ref Ordering::lagged. A cycle is refused naming the reads that declaring
 * `last_step` on would break it.
 */
inline Checked<Ordering> order(const ModuleTree &tree, const std::vector<Binding> &bindings) {
    Diagnostics found;
    Ordering settled;
    detail::in_run_order(tree.root(), settled.running);

    std::map<std::string, std::size_t> runs_at;
    for (std::size_t i = 0; i < settled.running.size(); ++i) runs_at[settled.running[i]] = i;

    std::vector<Edge> binding_edges;
    for (const Binding &bound : bindings) {
        const ModuleNode *const reading = tree.at(bound.needed_by);
        const bool last_step =
                reading != nullptr && reading->timing_for(bound.slot) == WithStep::last_step;

        if (bound.from_the_oracle()) {
            // A last_step on a forcing provider variable isn't valid
            if (last_step)
                found.add(Fault::a_start_of_step_read_of_the_forcing,
                          {bound.from, bound.needed_by});
            continue;
        }

        const Edge edge{bound.producer, bound.needed_by, bound.from};
        if (last_step) {
            settled.lagged.push_back(edge);
            continue;
        }
        binding_edges.push_back(edge);
    }

    std::vector<const Edge *> between;
    for (const Edge &edge : binding_edges) between.push_back(&edge);

    // Find any cyclic groups, over modules: each against the modules that must run after it
    std::map<std::string, std::vector<std::string>> precedes;
    for (const Edge *edge : between) precedes[edge->producer].push_back(edge->consumer);
    const auto groups = detail::mutually_waiting(
            precedes, [&runs_at](const std::string &path) { return runs_at.at(path); });

    // A read with BOTH ends in one group is reported as that group, so it is noted here and
    // left out of the backwards-read pass below.
    std::set<const Edge *> reported_with_a_group;
    // groups is empty if there are no cycles to report
    for (const auto &group : groups) {
        std::vector<const Edge *> group_reads;
        for (const Edge *edge : between)
            if (detail::within(group, *edge)) {
                reported_with_a_group.insert(edge);
                group_reads.push_back(edge);
            }

        // A module reading its own output is a cycle of one. Named whether it stands alone or
        // sits inside a larger cycle, since no declaration excuses it either way and fixing
        // the cycle around it would not fix this.
        for (const Edge *edge : group_reads) {
            if (edge->producer == edge->consumer) {
                found.add(Fault::a_module_reads_its_own_output, {edge->consumer, edge->about});
            }
        }
        if (group.size() == 1) continue;  // the self-read was the whole of it

        const std::string fix = detail::might_fix(group_reads, runs_at);
        found.add(fix.empty() ? Fault::reads_cannot_be_ordered_by_one_declaration
                                   : Fault::reads_cannot_all_be_ordered,
                  {quoted_list(group, " and "), fix});
    }
    //check for any single backwards edges that weren't part of a larger cyclic group
    for (const Edge *edge : between)
        if (reported_with_a_group.count(edge) == 0
            && runs_at[edge->producer] > runs_at[edge->consumer])
            found.add(Fault::a_read_runs_backwards,
                      {edge->consumer, edge->about, edge->producer});

    if (!found.empty()) return nonstd::make_unexpected(std::move(found));
    // The ordering satisfies all produce/consumer pairs
    return settled;
}

}  // namespace multi
}  // namespace config
}  // namespace realization

#endif  // NGEN_REALIZATION_ORDER_H
