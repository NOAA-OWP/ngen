#ifndef FORMULATION_H
#define FORMULATION_H

#include <memory>
#include <string>
#include <map>
#include <exception>
#include <vector>

#include "JSONProperty.hpp"
#include "Contributions.hpp"
#include "GenericDataProvider.hpp"
#include "utilities/output/CatchmentOutputsMgr.hpp"   // utils::OutputField
#include <FormulationNameRegistry.hpp>

#include <boost/property_tree/ptree.hpp>
#include <boost/algorithm/string.hpp>

namespace realization {

    /**
     * What a formulation answers a step with: one @ref ngen::Response per formulation
     * beneath it.
     *
     * Each is filed under the @ref ngen::Quantity the formulation read it as.
     */
    using Responses = ngen::Contributions<ngen::Response>;

    /**
     * A model attached to a feature: what is run for that feature, and what it emits.
     *
     * A formulation is driven by a forcing provider, advances a time step at a time, and emits a
     * set of named output fields. It is identified both by its own `id` and by the id of the
     * feature it is attached to, which an @ref HY_CatchmentRealization uses to realize that feature.
     */
    class Formulation {
        public:
            typedef long time_step_t;

            Formulation(const std::string& locator, std::shared_ptr<data_access::GenericDataProvider> forcing);
            Formulation(const std::string& locator);

            virtual ~Formulation(){};

            virtual std::string get_formulation_type() const = 0;

            // TODO: to truly make this properly generalized (beyond catchments, and to some degree even in that
            //  context) a more complex type for the entirety of the response/output is needed, perhaps with independent
            //  access functions

            // TODO: a reference to the actual time of the initial time step is needed

            // TODO: a reference to the last calculated time step is needed

            // TODO: a mapping of previously calculated time steps to the size/delta of each is needed (unless we
            //  introduce a way to enforce immutable time step delta values for an object)

            // TODO: a convenience method for getting the actual time of calculated time steps (at least the last)

            /**
             * @name Identity
             *
             * Three names, and they are not independent.
             *
             * - **subject** -- @ref get_feature_id. The feature whose data this model reads
             *   and produces. Not unique: every model on one catchment shares it. It reaches
             *   forcing and feature data, names a catchment in a message, and substitutes
             *   `{{id}}` in a config path.
             * - **locator** -- @ref get_locator. Unique among the models on one subject, for the
             *   length of one run, and equal to the subject where nothing composes this.
             *   What Formulation_Manager keys on.
             * - **identity** -- unique among every model in the run, and the same string on
             *   the next run. Serialization records are keyed by it, so a restore loads a
             *   record into the model it came from; a nexus is handed it beside the feature
             *   id to tell one contribution from another.
             *
             * Subject and locator diverge only under composition. A composer hands each
             * module its own subject untouched, so the module still reads the same forcing,
             * while the locator gains a qualification. `Bmi_Multi_Formulation` qualifies a
             * module's locator with its index:
             *
             * |                                   | subject  | locator      |
             * | --------------------------------- | -------- | ------------ |
             * | built against `cat-27`            | `cat-27` | `cat-27`     |
             * | module 0 of a composition on it   | `cat-27` | `cat-27.0`   |
             * | module 1 of a composition in that | `cat-27` | `cat-27.0.1` |
             *
             * An identity has to hold across runs, which a locator does not, so it cannot be
             * built the same way:
             *
             * - no part of it is a position, so it survives the models of a level being
             *   reordered;
             * - each level of composition adds one step, saying which model of that level
             *   this is and what that model is;
             * - the models of one level are distinctly named, or the configuration is
             *   refused.
             *
             * A subclass that composes others is what applies these, since it is what names
             * what it holds. `Bmi_Formulation` does so; see it for the grammar an identity is
             * written in and what it refuses in a name.
             *
             * A domain layer has no hydrofabric feature, but the layer is still what its
             * model belongs to, so it stands as the subject.
             */
            ///@{

            //! See @ref Identity.
            const std::string &get_locator() const {
                return this->locator;
            }

            virtual void create_formulation(boost::property_tree::ptree &config, geojson::PropertyMap *global = nullptr) = 0;
            virtual void create_formulation(geojson::PropertyMap properties) = 0;

            virtual void check_mass_balance(const int& iteration, const int& total_steps, const std::string& timestamp) const = 0;

            /**
             * @brief Invoke the state-save side of the ngen BMI Serialization Protocol.
             *
             * Called from the per-timestep driver (see `core/Layer.cpp`) alongside
             * `check_mass_balance`. Implementations build a protocol Context from
             * the arguments and the formulation's own compound identity, then
             * forward to the `NgenBmiProtocols` container. Non-BMI formulations
             * may implement as a no-op; unconfigured save protocols short-circuit
             * inside `run()` so the cost is just the virtual dispatch.
             */
            virtual void checkpoint_state(const int& iteration, const int& total_steps, const std::string& timestamp) const = 0;

            /**
             * Advance the backing model formulation through the given time step.
             *
             * @param t_index The index of the time step to run.
             * @param t_delta The duration, in seconds, of that time step.
             */
            virtual void update(time_step_t t_index, time_step_t t_delta) = 0;

            /**
             * Advance the backing model through the given time step and return what it
             * produced: one value for each @ref response_ids the formulation provides.
             *
             * An implementation files each value under the @ref ngen::Quantity it read that
             * value as.
             *
             * Any inputs and additional parameters must be made available as instance members.
             *
             * Types should clearly document anything further about their particular answers.
             *
             * @param t_index The index of the time step for which to run model calculations.
             * @param t_delta The duration, in seconds, of the time step for which to run model calculations.
             * @return One value per formulation, each under the
             *         @ref ngen::FormulationNameRegistry id of the formulation producing it.
             */
            virtual Responses get_response(time_step_t t_index, time_step_t t_delta) = 0;

            /**
             * The runoff names this formulation will contribute, one per entry of the
             * @ref Responses it returns.
             *
             * Determined when the formulation is built, and fixed for the run.
             *
             * @return The ids, as @ref ngen::FormulationNameRegistry registers them. Never
             *         empty: a formulation that routes nothing of its own contributes the
             *         unnamed one.
             */
            virtual std::vector<ngen::FormulationNameRegistry::Id> response_ids() const {
                return {ngen::FormulationNameRegistry::unnamed};
            }

            /**
             * Get this formulation's output fields -- name plus metadata (units, ...) -- in the same
             * order as the values returned by @ref get_output_values_for_timestep.
             *
             * The name is the output header field (configured, or defaulting to the output variable
             * name); the units come from the same source that produces each value. So each field is
             * positionally aligned with, and describes, the corresponding value.
             *
             * @return The ordered output fields.
             */
            virtual std::vector<utils::OutputField> get_output_fields() const = 0;

            /**
             * Get the output values for the given time step, positionally aligned with @ref get_output_fields.
             *
             * Values are returned as raw doubles, with no formatting or precision applied by the formulation.
             *
             * @param timestep The time step for which values are desired.
             * @return The output values for @p timestep, one per output column.
             */
            virtual std::vector<double> get_output_values_for_timestep(int timestep) = 0;

            /**
             * Release resources of the given forcing provider
             */
            void finalize();

            //! The feature whose data this model reads and produces; see @ref Identity.
            const std::string& get_feature_id() const {
                return this->feature_id;
            }

            /**
             * Associate this formulation with a feature other than the one it is named for.
             *
             * For a formulation composing others: a nested module's id names its position within
             * the composition, so the composing formulation gives it the feature they share.
             */
            void set_feature_id(const std::string& feature_id) {
                this->feature_id = feature_id;
            }
            ///@} // Identity

        protected:

            virtual const std::vector<std::string>& get_required_parameters() const = 0;
            geojson::PropertyMap interpret_parameters(boost::property_tree::ptree &config, geojson::PropertyMap *global = nullptr);
            void validate_parameters(const geojson::PropertyMap &options);

            //! See @ref get_locator.
            std::string locator;

            std::shared_ptr<data_access::GenericDataProvider> forcing;

        private:
            //! This formulation's subject; see @ref get_feature_id.
            std::string feature_id;
    };

}
#endif // FORMULATION_H
