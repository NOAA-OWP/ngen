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
One provider per slot, or a refusal.

Collapses what resolve.hpp collected: of the providers a slot could be filled from, the
nearest level offering the name is the one that fills it. Every rule about which of several
wins is here, and the configuration is refused where no rule can say.
*/

#ifndef NGEN_REALIZATION_BIND_H
#define NGEN_REALIZATION_BIND_H

#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "realizations/config/resolve.hpp"
#include "realizations/config/utilities.hpp"

namespace realization {
namespace config {
namespace multi {

/** What fills one slot. One per slot, always, or the configuration was refused. */
struct Binding {
    std::string needed_by;  //!< the path of the module holding the slot
    std::string slot;       //!< the model's own name for the input
    std::string from;       //!< the identifier the configuration fills it from
    std::string producer;   //!< the path of what fills it; empty where the oracle does

    /** What to ask the producer for: its model's own name. @see Candidate::model_name */
    std::string model_name;

    bool from_the_oracle() const { return producer.empty(); }
};

/** What arbitration settled. */
struct Bound {
    std::vector<Binding> bindings;
};

namespace detail {

using config::detail::nearest_of;

/** The producers of @p among, as a refusal lists them. */
inline std::string producers_of(const std::vector<Candidate> &among) {
    std::vector<std::string> producers;
    for (const Candidate &candidate : among) producers.push_back(candidate.producer);
    return quoted_list(producers, ", ", std::string{});
}

}  // namespace detail

/**
 * Settle what fills each slot, from what @ref resolve_slots collected.
 *
 * Which of a request's providers is nearest is asked of @ref detail::nearest_of rather than
 * read off the front, so nothing here depends on the order @ref resolve_slots collected them
 * in.
 *
 * The binding rules for a valid configuration, and why each one is a rule:
 *
 * - **No provider at all** is refused. What this settles is one provider per slot or a
 *   refusal, and nothing here can invent what fills a slot nothing offers. @see Binding
 * - **One provider at the nearest distance offering it** fills the slot. Nearest wins, which
 *   is what lets a name be used without saying where it comes from -- and so what lets a
 *   level be moved, or reused under a different parent, without rewriting the names inside it.
 * - **Several at that distance** are refused. Nothing here can say which was meant, and the
 *   alternative is worse than being unable to choose: passing over the contest and taking one
 *   from further out fills the slot from a level it never named, and makes ADDING a module
 *   beside an existing one silently move that module's value to an outer level. The numbers
 *   change and nothing refuses.
 * - **The oracle answers a name a module also publishes, out of this slot's reach** is
 *   refused. Only the oracle is reachable, so the rules above would take it -- but nothing
 *   written tells a configuration that meant the forcing apart from one that meant that
 *   module, and the two produce different numbers.
 *
 * One rule, whether the identifier was written bare or as a path: a path merely starts the
 * search at the level it names.
 */
inline Checked<Bound> bind(const std::vector<Request> &requests) {
    Bound settled;
    Diagnostics found;

    for (const Request &request : requests) {
        if (request.providers.empty()) {
            found.add(Fault::nothing_offers_the_name,
                      {request.from, request.needed_by, request.slot});
            continue;
        }

        // The nearest level that offers the name at all is the one that fills the slot, and
        // if it offers the name more than once, nothing here can say which was meant.
        const std::vector<Candidate> offering = detail::nearest_of(
                request.providers,
                [](const Candidate &candidate) { return candidate.distance; });

        if (offering.size() > 1) {
            found.add(Fault::the_nearest_offer_of_the_name_is_contested,
                      {request.from, request.needed_by, request.slot,
                       detail::producers_of(offering)});
            continue;
        }

        const Candidate &nearest = offering.front();
        if (nearest.from_the_oracle() && !request.published_out_of_reach.empty()) {
            const std::string elsewhere =
                    quoted_list(request.published_out_of_reach, ", ", std::string{});
            found.add(Fault::the_oracle_answers_a_name_a_module_publishes,
                      {request.from, request.needed_by, request.slot, elsewhere});
            continue;
        }

        settled.bindings.push_back({request.needed_by, request.slot, request.from,
                                    nearest.producer, nearest.model_name});
    }

    if (!found.empty()) return nonstd::make_unexpected(std::move(found));
    return settled;
}

}  // namespace multi
}  // namespace config
}  // namespace realization

#endif  // NGEN_REALIZATION_BIND_H
