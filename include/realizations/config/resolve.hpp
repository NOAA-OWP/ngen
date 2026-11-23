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
Every connection a composition states, with everything that could complete it.

Provides an in-order traversal of the ModuleTree structure, finding relative paths
OR namespace lookups resolved to paths.  The resulting Request will contain any candidates
found that could satisfy the connection, with a distance set to indicate how far from the
stated connection the resolver had to traverse.
*/

#ifndef NGEN_REALIZATION_RESOLVE_H
#define NGEN_REALIZATION_RESOLVE_H

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "realizations/config/module_tree.hpp"

namespace realization {
namespace config {
namespace multi {

/** The read-only slots the framework itself answers for, at the outermost scope. */
struct Oracle {
    /** The identifiers it answers for -- a flat list of names, not a namespace. */
    std::vector<std::string> offers;

    bool answers(const std::string &identifier) const {
        return detail::declares(offers, identifier);
    }
};

/**
 * One thing that could provide the value, and what is known about it.
 *
 * A candidate, not a decision: the one eventually selected is what the engine builds a
 * `DataProvider` from.
 */
struct Candidate {
    /** The path of the leaf producing it. Empty where the oracle answers. */
    std::string producer;

    /**
     * How far out the search went: 0 is the level holding the module that needs the value,
     * 1 the level holding that one, and so on. The oracle is further out than any level.
     */
    std::size_t distance = 0;

    /**
     * The producing MODEL's own name, whatever the slot asked for.
     *
     * One value may be published under different names at different levels, so no alias
     * would do: this is the one spelling every level agrees on.
     */
    std::string model_name;

    /** Whether the oracle is what offers it. @see Oracle */
    bool from_the_oracle() const { return producer.empty(); }
};

/**
 * All providers which could complete a connection between a slot and the value it needs.
 *
 * Records who needs a value, which slot it lands in, and what can satisfy it.
 * Where module `l1/cfe` has an input its model calls `IN_1`, and the configuration states
 * `RAIN` fills it, they are `l1/cfe`, `IN_1` and `RAIN`.
 *
 * Also notes the providers which have a requested name, but are not reachable under the
 * resolution rules which filled the request.
 */
struct Request {
    /** WHO needs it: the path of the module holding the slot. */
    std::string needed_by;

    /** WHICH slot it lands in, by the model's own name for it. Never a path. */
    std::string slot;

    /**
     * WHAT fills it, as the configuration wrote it. A name, or a path.
     *
     * @ref InputSlot::from, resolved
     */
    std::string from;

    /** Whether @ref from named a producer outright rather than leaving it to be searched. */
    bool by_path = false;

    /**
     * Everything that could fill @ref slot, including the module's own output where it
     * reads what it produces.
     */
    std::vector<Candidate> providers;

    /** Modules publishing this name that this slot cannot reach. */
    std::vector<std::string> published_out_of_reach;
};

namespace detail {

/**
 * Which modules publish each name, anywhere in the tree, keyed by the name.
 */
using Publishers = std::map<std::string, std::vector<std::string>>;

/**
 * What the tree can provide, in the two UNSCOPED views. Built once, asked per slot.
 *
 * @ref ModuleNode::offers is the scoped view and is read per node, so it is not here.
 */
struct Providers {
    Publishers publishers;              //!< who publishes each name, anywhere
    std::vector<LeafVariable> outputs;  //!< the flat pool a path is looked up in
};


/**
 * Whether a statement written at @p stated_at follows @p path down from @p node.
 *
 * A statement reaches only within the subtree of the level that wrote it, to any depth --
 * which is what stops cousins naming each other. @see InputSlot::relative_to, and
 * @ref lookup_in_namespace for how a name crosses that boundary instead.
 *
 * A leaf has no inside, so landing on one crosses nothing and is always allowed. EVERY node
 * the path steps through is asked, not only the one it ends at:
 *
 *     root          @p node       -- what this attempt resolves from
 *       holder/
 *         consumer  @p stated_at  -- wrote `from`: `other/producer/OUT_1`
 *       other/      @p path is `other/producer`, so this is stepped into on the way --
 *                   and `holder/consumer` does not hold it: OUT OF REACH
 *         producer  where @p path ends -- a leaf, so it crosses nothing
 *
 * `holder` and `other` sit side by side, so nothing written in `holder` may step into
 * `other`. Walking back up from `producer`: the leaf is skipped, then `other` is asked
 * whether `holder/consumer` contains it. It does not and reaches(...) is false.
 */
inline bool reaches(const ModuleTree &tree, const std::string &stated_at,
                    const std::string &node, const std::string &path) {
    //start at the end of the qualified path relative to @p node
    std::string entered = Bmi_Formulation::qualified(node, path);
    while (entered != node && !entered.empty()) {
        const ModuleNode *const step = tree.at(entered);
        if (step == nullptr) return false;  // can't reach what doesn't exist
        // skip leaf nodes, check if the current step is a sub-path of the container
        // stated_at
        if (!step->is_leaf() && !contains(stated_at, step->path)) return false;
        entered = parent_of(entered);
    }
    return true;
}

/**
 * Fills @p request's providers with everything its path reaches, from each of @p ancestors.
 *
 * The path is joined to each of @p ancestors in turn -- that is what it is relative to.
 * @p module only says which level WROTE the statement, its own entry if it has one, and that
 * level bounds how far the path may reach.
 *
 * A path may name a composition and ask it for something it reaches, not only a module and
 * one of its own slots. The producer recorded is still the leaf: a path has to reach a model.
 */
inline void lookup_by_path(const ModuleTree &tree,
                           const std::vector<const ModuleNode *> &ancestors,
                           const ModuleNode &module, const Providers &providers,
                           Request &request) {
    const std::string path = parent_of(request.from);
    const std::string target_variable = Bmi_Formulation::unqualified(request.from);

    const auto configured = module.filled_by.find(request.slot);
    const std::string &stated_at = configured == module.filled_by.end()
                                           ? module.path
                                           : configured->second.relative_to;

    for (std::size_t distance = 0; distance < ancestors.size(); ++distance) {
        const ModuleNode &node = *ancestors[distance];
        const ModuleNode *const named = tree.at(Bmi_Formulation::qualified(node.path, path));
        if (named == nullptr) continue;
        if (!reaches(tree, stated_at, node.path, path)) continue;

        // Either spelling, since a path is already scoped to one module: what the level
        // holding it publishes the value as, or what the model calls it.
        for (const LeafVariable *found : find_unqualified(providers.outputs, named->path,
                                                          target_variable,
                                                          NameKind::either_name)) {
            request.providers.push_back({found->producer, distance, found->model_name});
        }
    }
}

/**
 * Fills @p request's providers from the namespace of each of @p ancestors, nearest first.
 *
 * The way past a container, which @ref reaches refuses to a path: a published name relays up
 * to a level both sit under, and this walk passes through it.
 *
 * Taken straight from @ref ModuleNode::offers, which already names the producing leaf rather
 * than the container that relayed it.
 */
inline void lookup_in_namespace(const std::vector<const ModuleNode *> &ancestors,
                                const Oracle &oracle, Request &request) {
    for (std::size_t distance = 0; distance < ancestors.size(); ++distance) {
        const ModuleNode &node = *ancestors[distance];
        for (const ModuleNode::Offered &offer : node.offers) {
            if (offer.variable.identifier != request.from) continue;
            // A name the oracle answers is not carried up out of a nesting: outside it that
            // name means the framework's driving data, and a module inside taking the name
            // for its own result does not change what it means for everyone above.
            const bool through_a_nesting =
                    relative_to(offer.variable.producer, node.path)
                            .find(Bmi_Formulation::compound_id_level_separator)
                    != std::string::npos;
            if (through_a_nesting && oracle.answers(request.from)) continue;
            request.providers.push_back(
                    {offer.variable.producer, distance, offer.variable.model_name});
        }
    }
}

/**
 * Appends every module at or beneath @p node to @p into, under each name it is published as.
 *
 * A fact about the tree, not about any one slot, so it is built once and asked many times.
 * Each producer appears ONCE per name: a published name relays, so one producer sits in the
 * namespace of every level between it and the root.
 */
inline void collect_publishers(const ModuleNode &node, Publishers &into) {
    for (const ModuleNode::Offered &offered : node.offers) {
        std::vector<std::string> &by_name = into[offered.variable.identifier];
        if (!declares(by_name, offered.variable.producer)) {
            by_name.push_back(offered.variable.producer);
        }
    }
    for (const ModuleNode &child : node.children) {
        collect_publishers(child, into);
    }
}

/**
 * Appends a Request for every slot of every leaf at or beneath @p node.
 *
 * @p above is what holds @p node, and @p node joins its
 * front to make the ancestors of every module @p node holds.
 */
inline void collect_requests(const ModuleTree &tree, const ModuleNode &node,
                             const std::vector<const ModuleNode *> &above,
                             const Oracle &oracle, const Providers &providers,
                             std::vector<Request> &into) {
    // Add the node to the front of the list of ancestors
    std::vector<const ModuleNode *> ancestors;
    ancestors.reserve(above.size() + 1);
    ancestors.push_back(&node);
    ancestors.insert(ancestors.end(), above.begin(), above.end());
    // traverse in-order
    for (const ModuleNode &module : node.children) {
        if (!module.is_leaf()) {
            collect_requests(tree, module, ancestors, oracle, providers, into);
            continue;
        }
        // leaf nodes are what require input/output connections
        for (const std::string &slot : module.model.inputs) {
            Request request;
            request.needed_by = module.path;
            request.slot = slot;
            request.from = module.identifier_for(slot, VariableKind::an_input);
            // a path trumps relative lookup of a single name, no search required
            if (!parent_of(request.from).empty()) {
                request.by_path = true;
                lookup_by_path(tree, ancestors, module, providers, request);
                into.push_back(std::move(request));
                continue;
            }

            // lookup the name at every level above, collecting any providers found
            lookup_in_namespace(ancestors, oracle, request);

            // an oracle can satisfy the request for any module
            // and is considered at the outermost distance
            if (oracle.answers(request.from)) {
                request.providers.push_back({"", ancestors.size(), request.from});
            }
            // Everything publishing this name that we couldn't legally reach
            const auto published = providers.publishers.find(request.from);
            if (published != providers.publishers.end()) {
                for (const std::string &producer : published->second) {
                    const bool reachable =
                            std::any_of(request.providers.begin(), request.providers.end(),
                                        [&producer](const Candidate &candidate) {
                                            return candidate.producer == producer;
                                        });
                    if (!reachable) request.published_out_of_reach.push_back(producer);
                }
            }

            into.push_back(std::move(request));
        }
    }
}

}  // namespace detail

/**
 * Every connection @p tree states, with everything that could complete it, nearest first.
 *
 * @p tree holds a parsed configuration. Each slot's source name -- a path, or a name in
 * the namespaces -- is resolved to the providers that could fill it.
 *
 * A slot nothing can fill comes back with no providers, and one two modules could
 * both fill comes back with both.
 */
inline std::vector<Request> resolve_slots(const ModuleTree &tree, const Oracle &oracle) {
    detail::Providers providers;
    providers.outputs = tree.output_variables();
    detail::collect_publishers(tree.root(), providers.publishers);

    std::vector<Request> requests;
    detail::collect_requests(tree, tree.root(), {}, oracle, providers, requests);
    return requests;
}

}  // namespace multi
}  // namespace config
}  // namespace realization

#endif  // NGEN_REALIZATION_RESOLVE_H
