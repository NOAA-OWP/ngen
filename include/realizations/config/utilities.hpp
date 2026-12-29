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

#include <algorithm>
#include <cstddef>
#include <limits>
#include <map>
#include <utility>
#include <vector>

namespace realization {
namespace config {
namespace detail {

/**
 * The cyclic groups in @p precedes, canonically ordered.
 *
 * @p precedes is the graph: each node against the nodes it must come before. A group is a
 * set of mutually reachable nodes -- a strongly connected component -- kept only where it is a
 * cycle: more than one node, or one node reaching itself. Empty for an acyclic graph.
 *
 * @p rank gives a node its position. Groups come back in the rank of their first member, and
 * each group's members in rank order.
 */
template <class Key, class Rank>
std::vector<std::vector<Key>> mutually_waiting(const std::map<Key, std::vector<Key>> &precedes,
                                               Rank rank) {
    std::map<Key, std::size_t> index, low;
    std::map<Key, bool> stacked;
    std::vector<Key> stack;
    std::size_t next = 0;
    std::vector<std::vector<Key>> groups;
    // Tarjan's strongly connected components
    // self for recursion
    const auto strongly_connect = [&](const Key &from, auto &&self) -> void {
        index[from] = low[from] = next++;
        stack.push_back(from);
        stacked[from] = true;
        const auto reaching = precedes.find(from);
        if (reaching != precedes.end()) {
            for (const Key &to : reaching->second) {
                if (index.find(to) == index.end()) {
                    // check if the next node is part of the group
                    self(to, self);
                    low[from] = std::min(low[from], low[to]);
                } else if (stacked[to]) {
                    low[from] = std::min(low[from], index[to]);
                }
            }
        }
        if (low[from] != index[from]) return;
        std::vector<Key> group;
        while (true) {
            const Key one = stack.back();
            stack.pop_back();
            stacked[one] = false;
            group.push_back(one);
            if (one == from) break;
        }
        // Tarjan hands back every node as a component, so a group of one is only a cycle
        // where that node reaches itself.
        const bool waits_on_itself = reaching != precedes.end()
                && std::find(reaching->second.begin(), reaching->second.end(), from)
                        != reaching->second.end();
        if (group.size() > 1 || waits_on_itself) {
            // So `front()` below is the group's earliest node.
            std::sort(group.begin(), group.end(),
                      [&rank](const Key &a, const Key &b) { return rank(a) < rank(b); });
            groups.push_back(std::move(group));
        }
    };
    // Only nodes with something after them can be in a cycle, so those are the roots. Anything
    // reached from one is visited by the walk, and anything reached from nothing is a group of
    // one with no self-edge, which is dropped.
    for (const auto &entry : precedes) {
        if (index.find(entry.first) == index.end()) strongly_connect(entry.first, strongly_connect);
    }
    std::sort(groups.begin(), groups.end(),
              [&rank](const std::vector<Key> &a, const std::vector<Key> &b) {
                  return rank(a.front()) < rank(b.front());
              });
    return groups;
}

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
