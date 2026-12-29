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
Helpers over a configuration tree, written against no part of one in particular.

Each is parameterized by what it works on, so a phase needing one does not depend on the phase
it was first written for.
*/

#ifndef NGEN_REALIZATION_CONFIG_UTILITIES_H
#define NGEN_REALIZATION_CONFIG_UTILITIES_H

#include <cstddef>
#include <limits>
#include <vector>

namespace realization {
namespace config {
namespace detail {

/**
 * Everything in @p among at the smallest distance @p how_far reports, in the order given.
 *
 * Nothing is assumed about the order of @p among; empty only where @p among is empty.
 * 
 * Returns the subset of @p among that is at the smallest distance according to @p how_far.
 */
template <class Item, class Distance>
std::vector<Item> nearest_of(const std::vector<Item> &among, Distance how_far) {
    // One pass: the set is thrown away and begun again each time something nearer turns up,
    // so @p how_far is asked once per item rather than once to find the least and again to
    // collect everything at it.
    std::vector<Item> nearest;
    std::size_t least = std::numeric_limits<std::size_t>::max();
    for (const Item &one : among) {
        const std::size_t distance = how_far(one);
        if (distance > least) continue;
        if (distance < least) {
            least = distance;
            nearest.clear();
        }
        nearest.push_back(one);
    }
    return nearest;
}

}  // namespace detail
}  // namespace config
}  // namespace realization

#endif // NGEN_REALIZATION_CONFIG_UTILITIES_H
