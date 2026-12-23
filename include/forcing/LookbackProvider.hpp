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
What a producer held at each of the last N steps.

Answers from what was kept rather than from whatever the producer holds now, so a read does
not change with what has run since. When a step is kept is the caller's to decide, and that
is what decides what the window holds.
*/

#ifndef NGEN_LOOKBACKPROVIDER_HPP
#define NGEN_LOOKBACKPROVIDER_HPP

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "WrappedDataProvider.hpp"
#include "UnitsHelper.hpp"

namespace data_access {

    /**
     * What a producer held at each of the last N steps.
     *
     * Only @ref variable is answered this way. Everything else forwards, so a provider that
     * answers for more than one name still does for the rest.
     *
     * Each step holds whatever the variable from the provider has (scalar or array).
     * The step values are stored as a flat ring buffer, allocated once for N steps.
     */
    class LookbackProvider : public WrappedDataProvider {
    public:
        /**
         * @param producer The provider of the original data
         * @param variable The variable to hold the lookback for
         * @param steps How many steps to keep. At least one.
         * @param initial An (optional) history to start from, oldest first, shaped as
         * @ref get_values_window returns a window. Shorter than @p steps, the window starts
         * short and grows as more are kept; longer, only its most recent @p steps are taken.
         *
         * Units of @ref variable are mirrored from the @ref producer.
         */
        LookbackProvider(GenericDataProvider *producer, const std::string &variable,
                         std::size_t steps,
                         std::optional<std::vector<std::vector<double>>> initial = {})
            : WrappedDataProvider(producer), variable(variable), max(steps),
              units(producer->units_of(variable)) {
            if (max == 0) {
                throw std::invalid_argument("A lookback window must have at least one step.");
            }
            if (!initial || initial->empty()) return;

            // Only the most recent fit; the rest are neither taken nor examined.
            const std::size_t taken = std::min(initial->size(), max);
            const std::size_t oldest_taken = initial->size() - taken;

            width = (*initial)[oldest_taken].size(); // 1 for a scalar, more for an array
            if (width == 0) {
                throw std::invalid_argument("An initial step of '" + variable +
                                            "' has no values.");
            }
            window.resize(max * width);
            for (std::size_t step = 0; step < taken; ++step) {
                const std::vector<double> &init = (*initial)[oldest_taken + step];
                if (init.size() != width) {
                    throw std::invalid_argument("The initial values for '" + variable +
                                                "' has incompatible steps of different sizes: " 
                                                + std::to_string(width) +
                                                " and " + std::to_string(init.size()) +
                                                ".");
                }
                std::copy(init.begin(), init.end(), window.begin() + step * width);
            }
            current = taken;
        }

        /**
         * Take what the producer holds for @ref variable now, into the window.
         *
         * Called once per step, from one place: when it is called decides which step's value
         * lands, and calling it again within a step holds that step twice. A step given as a
         * history is already held, so keeping it again holds it twice as well. Once @ref max
         * steps are held, the oldest is the one overwritten.
         *
         * Data is asked for and kept in the producer's units.
         * These selector arguments are passed on to the provider.
         *
         * @param feature_id The subject the producer is asked about.
         * @param init_time  The epoch at the start of the step being kept.
         * @param duration_s The length of the step the data covers.
         */
        void keep(const std::string &feature_id, time_t init_time, long duration_s) {
            const CatchmentAggrDataSelector select(feature_id, variable, init_time, duration_s, "");
            const std::vector<double> fresh = wrapped_provider->get_values(select, MEAN);
            if (window.empty()) {
                // How many values the variable carries is not known until one arrives.
                width = fresh.size();
                window.resize(max * width);
            } else if (fresh.size() != width) {
                throw std::runtime_error("'" + variable + "' reported " +
                                         std::to_string(fresh.size()) +
                                         " values after previously reporting " +
                                         std::to_string(width) + ".");
            }
            std::copy(fresh.begin(), fresh.end(), window.begin() + (current % max) * width);
            ++current;
        }

        /**
         * The scalar read, at each step held, oldest first.
         *
         * One value per step, so the result is as long as @ref window_size, and it ends on
         * the step @ref get_value answers with. Given in @p output_units, or as kept when
         * those are empty.
         */
        std::vector<double> get_value_window(const std::string &output_units = "") const {
            const std::size_t steps = window_size();
            std::vector<double> result;
            result.reserve(steps);
            for (std::size_t step = 0; step < steps; ++step) {
                // The first value of a step, as a scalar read of any variable gives.
                result.push_back(window[((oldest() + step) % max) * width]);
            }
            return in_output_units(std::move(result), output_units);
        }

        /**
         * Every value the variable carries, at each step held, oldest first.
         *
         * Ends on the step @ref get_values answers with. Given in @p output_units, or as
         * kept when those are empty.
         */
        std::vector<std::vector<double>>
        get_values_window(const std::string &output_units = "") const {
            const std::size_t steps = window_size();
            std::vector<std::vector<double>> result;
            result.reserve(steps);
            for (std::size_t step = 0; step < steps; ++step) {
                const std::size_t slot = (oldest() + step) % max;
                result.push_back(in_output_units(window_at(slot), output_units));
            }
            return result;
        }

        /** How many steps are held, which is @ref max once that many steps have run. */
        std::size_t window_size() const { return window.empty() ? 0 : std::min(current, max); }

        /**
         * The scalar read of the newest step held, the step @ref get_value_window ends on.
         *
         * Any other name is answered by the producer.
         */
        double get_value(const CatchmentAggrDataSelector &selector, ReSampleMethod m) override {
            if (selector.get_variable_name() != variable) {
                // The producer's own scalar read, a separate question from its vector one.
                return WrappedDataProvider::get_value(selector, m);
            }
            try {
                const std::vector<double> newest = get_values(selector, m);
                if (newest.empty()) {
                    throw std::out_of_range("'" + variable + "': no value has been kept "
                                            "and no initial value was given.");
                }
                // The first, as a scalar read of any multi-valued variable gives.
                return newest.front();
            } catch (UnitsHelper::unit_conversion_exception &uce) {
                if (uce.unconverted_values.size() > 1) uce.unconverted_values.resize(1);
                throw;
            }
        }

        /**
         * Every value of the newest step held, the step @ref get_values_window ends on.
         *
         * Nothing is held until the first @ref keep, and a read made before it answers with
         * nothing. Any other name is answered by the producer.
         */
        std::vector<double> get_values(const CatchmentAggrDataSelector &selector,
                                       ReSampleMethod m) override {
            if (selector.get_variable_name() != variable) {
                return WrappedDataProvider::get_values(selector, m);
            }
            if (window_size() == 0) return {};
            return in_output_units(window_at((current - 1) % max),
                                   selector.get_output_units());
        }

    private:
        /** The step in @p slot, copied out of the ring. */
        std::vector<double> window_at(std::size_t slot) const {
            return {window.begin() + slot * width, window.begin() + (slot + 1) * width};
        }

        /** The slot holding the oldest step in the window. */
        std::size_t oldest() const { return current < max ? 0 : current % max; }

        /** @p values in @p output_units rather than the ones they were kept in. */
        std::vector<double> in_output_units(std::vector<double> values,
                                            const std::string &output_units) const {
            if (!units || output_units.empty() || values.empty()) return values;
            try {
                UnitsHelper::convert_values(*units, values.data(), output_units, values.data(),
                                            values.size());
            } catch (UnitsHelper::unit_conversion_exception &uce) {
                // name the error source and propagate the unconverted values
                uce.provider_var_name = variable;
                if (uce.unconverted_values.empty()) uce.unconverted_values = std::move(values);
                throw;
            }
            return values;
        }

        /** The variable to keep in the window. Every other name forwards. */
        std::string variable;
        /** How many steps are kept at once. */
        std::size_t max;
        /** How many values each step holds. Not known until the first one arrives. */
        std::size_t width = 0;
        /** How many steps have been kept, which is where the next one is written. */
        std::size_t current = 0;
        /** @ref max steps of @ref width values, written as a ring. */
        std::vector<double> window;
        /** What the producer reports @ref variable in. */
        std::optional<std::string> units;
    };
}

#endif // NGEN_LOOKBACKPROVIDER_HPP
