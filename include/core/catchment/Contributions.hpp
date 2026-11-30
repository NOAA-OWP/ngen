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
What a step is answered with. Quantity is the forms a value can take; Response is one value
in each form it has been expressed as; Contributions is one Response per formulation.
*/

#ifndef NGEN_CONTRIBUTIONS_H
#define NGEN_CONTRIBUTIONS_H

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <FormulationNameRegistry.hpp>

namespace ngen {

/**
 * A quantity a value can be expressed as, each in one canonical unit.
 *
 * Unit conversion should be handled elsewhere.
 */
enum class Quantity {
    //! Meters.
    depth,
    //! Cubic meters, over the step.
    volume,
    //! Cubic meters per second.
    volumetric_flow
};

/**
 * How many @ref Quantity there are, for anything sizing itself by them.
 */
inline constexpr std::size_t quantity_count = 3;

/**
 * One value a step produced, held in each @ref Quantity it has been expressed as.
 *
 * Each quantity is present or absent on its own (optional), and absent means this 
 * does not express the value that way. See @ref in
 */
class Response {
  public:
    //! A response expressing nothing yet.
    Response() = default;

    //! A response expressing @p value as @p quantity.
    Response(Quantity quantity, double value) { set(quantity, value); }

    /** The value as @p quantity, or empty where it is not expressed as one. */
    std::optional<double> in(Quantity quantity) const {
        return values[static_cast<std::size_t>(quantity)];
    }

    /** Offer @p value as @p quantity, in that quantity's canonical unit. */
    void set(Quantity quantity, double value) {
        values[static_cast<std::size_t>(quantity)] = value;
    }

  private:
    std::array<std::optional<double>, quantity_count> values{};
};

/** @p quantity as a message names it. */
inline const char *name_of(Quantity quantity) {
    switch (quantity) {
        case Quantity::depth: return "depth";
        case Quantity::volume: return "volume";
        case Quantity::volumetric_flow: return "volumetric flow";
    }
    return "unrecognized quantity";
}

/**
 * What @p response does express, as a human-readable string.
 *
 * Expressing nothing at all is different from expressing the wrong thing.
 */
inline std::string expressed_by(const Response &response) {
    std::string named;
    for (std::size_t q = 0; q < quantity_count; ++q) {
        const Quantity quantity = static_cast<Quantity>(q);
        if (!response.in(quantity)) continue;
        if (!named.empty()) named += " and a ";
        named += name_of(quantity);
    }
    return named.empty() ? std::string("nothing at all") : "a " + named;
}

/**
 * A value per formulation, keyed by the registry id naming each one.
 *
 * One entry per formulation that contributes, in the order they were added.
 *
 * Keyed by id rather than by name, @see FormulationNameRegistry
 */
template <typename T>
class Contributions {
  public:
    // bind the id to its value of type T
    using Contribution = std::pair<FormulationNameRegistry::Id, T>;
    using const_iterator = typename std::vector<Contribution>::const_iterator;
    using iterator = typename std::vector<Contribution>::iterator;

    Contributions() = default;
    Contributions(FormulationNameRegistry::Id formulation, T value)
        : contributions_{{formulation, std::move(value)}} {}

    void add(FormulationNameRegistry::Id formulation, T value) {
        contributions_.emplace_back(formulation, std::move(value));
    }

    const_iterator begin() const { return contributions_.begin(); }
    const_iterator end() const { return contributions_.end(); }
    iterator begin() { return contributions_.begin(); }
    iterator end() { return contributions_.end(); }
    std::size_t size() const { return contributions_.size(); }
    bool empty() const { return contributions_.empty(); }

    /**
     * The primary contribution.
     *
     * The single formulation case, and the backwards compatible representation
     * of a single contribution for the entire realization (using the last one added).
     *
     * @see primary, which reads one quantity out of it and throws where it is absent.
     *
     * @throws std::out_of_range Where nothing was contributed for this step.
     */
    const T &primary_contribution() const {
        if (contributions_.empty()) {
            throw std::out_of_range("no value was contributed for this step");
        }
        return contributions_.back().second;
    }

    /**
     * The primary value, read as @p quantity.
     *
     * A depth unless the caller says otherwise.
     *
     * @throws std::bad_optional_access Where the contribution does not express @p quantity.
     * @throws std::out_of_range Where nothing was contributed for this step.
     */
    double primary(Quantity quantity = Quantity::depth) const {
        return primary_contribution().in(quantity).value();
    }

  private:
    std::vector<Contribution> contributions_;
};

}  // namespace ngen

#endif  // NGEN_CONTRIBUTIONS_H
