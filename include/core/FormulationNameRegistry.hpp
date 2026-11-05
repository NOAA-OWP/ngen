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
Every formulation name a run can produce, held once and given a dense id.
*/

#ifndef NGEN_FORMULATION_NAME_REGISTRY_H
#define NGEN_FORMULATION_NAME_REGISTRY_H

#include <utility>
#include <cstdint>
#include <deque>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace ngen {

    /**
     * Every formulation name a run can produce, each held once and given an id.
     *
     * A name is a string, such as `member_a/cfe`, and distinct names take distinct ids. Ids
     * are dense, so anything kept per formulation can be a sequence indexed by them, and
     * @ref unnamed is always held and always zero -- so @ref count is
     * never zero.
     *
     * One registry serves the process. Registration takes the lock exclusively and lookup
     * takes it shared, so concurrent lookups do not contend.
     *
     * A caller registers names as it builds, then @ref sync to decide the ids from the whole
     * set and @ref seal to hold them there. Parts of one run that each register a share of
     * the names -- MPI ranks over a partition -- sync on the union of what they
     * registered, which is what makes an id mean the same thing on all of them.
     *
     * After a sync the ids are purely a function of the names the registry holds.
     * Registries holding the same names hold the same ids.
     *
     * An id is void after a @ref sync, and a reference from @ref name is void after a
     * @ref clear. Hold the name and ask again.
     */
    class FormulationNameRegistry {
      public:
        using Id = std::uint32_t;

        /** The id of the empty name, reserved and always registered. */
        static constexpr Id unnamed = 0;

        /**
         * The id for @p name, assigning one where it has not been seen before.
         *
         * Safe to call repeatedly with the same name: a name already registered takes no
         * second id, and every later call for it answers with the one it holds. So a caller
         * that does not know whether a name has been registered simply registers it.
         *
         * The empty name is always @ref unnamed, which registers nothing.
         *
         * @param name The string identifying a formulation.
         * @return Its id.
         * @throws std::logic_error Where the registry is @ref seal "sealed". Sealed, it
         *         registers nothing at all, whether or not @p name is one it already holds;
         *         @ref id_of is what reads an id afterwards.
         */
        static Id register_name(const std::string &name) {
            if (name.empty()) return unnamed;
            std::unique_lock lock(mutex());
            if (is_sealed()) {
                throw std::logic_error(
                        "the formulation registry is sealed, so '" + name + "' cannot be "
                        "registered.");
            }
            auto &ids = by_name();
            const auto held = ids.find(name);
            if (held != ids.end()) return held->second;
            auto &names = by_id();
            const Id assigned = static_cast<Id>(names.size());
            names.push_back(name);
            ids.emplace(name, assigned);
            return assigned;
        }

        /**
         * The name @p id was registered for.
         *
         * @throws std::out_of_range Where @p id was never assigned.
         */
        static const std::string &name(Id id) {
            std::shared_lock lock(mutex());
            const auto &names = by_id();
            if (id >= names.size()) {
                throw std::out_of_range("no formulation has name id " + std::to_string(id));
            }
            return names[id];
        }

        /**
         * The id @p name holds, without registering it.
         *
         * @throws std::out_of_range Where @p name was never registered.
         */
        static Id id_of(const std::string &name) {
            if (name.empty()) return unnamed;
            std::shared_lock lock(mutex());
            const auto &ids = by_name();
            const auto held = ids.find(name);
            if (held == ids.end()) {
                throw std::out_of_range("no formulation is registered as '" + name + "'");
            }
            return held->second;
        }

        /** Every name registered, in id order. */
        static std::vector<std::string> registered() {
            std::shared_lock lock(mutex());
            const auto &names = by_id();
            return {names.begin(), names.end()};
        }

        /**
         * Take @p names into the registry, and re-assign every id from the whole set.
         *
         * With no @p names, re-assigns from what is already held, which decides the ids by
         * the names rather than by the order they were registered in.
         *
         * Every id handed out before this is void.
         *
         * @throws std::logic_error Where the registry is already @ref seal "sealed".
         */
        static void sync(const std::set<std::string> &names = {}) {
            std::unique_lock lock(mutex());
            if (is_sealed()) {
                throw std::logic_error("the formulation registry was sealed, so its ids cannot "
                                       "be re-assigned by a sync.");
            }
            auto &ids = by_name();
            auto &in_order = by_id();

            std::set<std::string> all(names.begin(), names.end());
            for (const std::string &known : in_order) {
                if (!known.empty()) all.insert(known);
            }

            ids.clear();
            in_order.clear();
            in_order.emplace_back();  // the empty name, at `unnamed`
            for (const std::string &name : all) {
                if (name.empty()) continue;
                ids.emplace(name, static_cast<Id>(in_order.size()));
                in_order.push_back(name);
            }
        }

        /**
         * Refuse any further name, providing stable ids and and count while it is sealed.
         */
        static void seal() {
            std::unique_lock lock(mutex());
            sealed() = true;
        }

        /**
         * Let names be registered again, lifting @ref seal.
         *
         * The ids are unsettled again: a name registered now moves them at the next @ref sync.
         */
        static void unseal() {
            std::unique_lock lock(mutex());
            sealed() = false;
        }

        /**
         * Forget every name, leaving the registry as it begins: @ref unnamed alone, unsealed.
         *
         * For a caller running more than one simulation in a process, and for tests, which
         * share this with everything else in their binary.
         *
         * Every id is void afterwards, and so is every reference @ref name handed out: this
         * empties the storage they point into. A caller clearing the registry keeps nothing
         * it held from before.
         */
        static void clear() {
            std::unique_lock lock(mutex());
            by_name().clear();
            auto &in_order = by_id();
            in_order.clear();
            in_order.emplace_back();  // the empty name, at `unnamed`
            sealed() = false;
        }

        /**
         * How many names are registered, which is one past the largest id.
         *
         * Never zero: @ref unnamed is always registered.
         */
        static std::size_t count() {
            std::shared_lock lock(mutex());
            return by_id().size();
        }

      private:
        /** @copydoc sealed -- read where the lock is already held. */
        static bool is_sealed() { return sealed(); }

        /** Whether @ref seal has run, which is what refuses a later registration. */
        static bool &sealed() {
            static bool yes = false;
            return yes;
        }

        static std::shared_mutex &mutex() {
            static std::shared_mutex m;
            return m;
        }
        /**
         * Indexed by id, and where @ref unnamed comes from: it is constructed holding one
         * element, the empty name at index 0. Nothing registers it, so it is there before any
         * caller runs and this is never empty.
         *
         * A deque because @ref name hands out a reference into this that callers keep. A
         * vector would move its elements on the next registration and dangle them.
         */
        static std::deque<std::string> &by_id() {
            static std::deque<std::string> names(1);  // the empty name, at `unnamed`
            return names;
        }

        /**
         * The reverse lookup, which holds no entry for the empty name: @ref register_name
         * answers that from @ref unnamed without consulting this, so the two containers
         * differ by exactly that entry.
         */
        static std::unordered_map<std::string, Id> &by_name() {
            static std::unordered_map<std::string, Id> ids;
            return ids;
        }
    };

}

#endif // NGEN_FORMULATION_NAME_REGISTRY_H
