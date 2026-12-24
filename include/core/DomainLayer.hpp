#ifndef NGEN_DOMAIN_LAYER
#define NGEN_DOMAIN_LAYER

#include "Formulation.hpp"
#include "Layer.hpp"
#include "State_Exception.hpp"

#include <memory>
#include <string>

namespace ngen
{
    class DomainLayer : public Layer
    {
        public:
        DomainLayer() = delete;
        /**
         * @brief Construct a new Domain Layer object.
         * 
         * Unlike HY_Features types, the feature relationship with a DomainLayer is
         * indirect.  The @p features collection defines features associated
         * (e.g. overlapping) with the Domain.  The domain must be further queried
         * in order to provide specific information at a particular feature,
         * e.g. a catchment which this domain overlaps with, or a nexus location
         * the domain may contribute to directly/indirectly via the catchment.
         * 
         * A domain layer associated with a set of catchment features will need to have
         * outputs of the domain resampled/aggregated to the catchment.
         * 
         * Currently unsupported, but a future extension of the DomainLayer is interactions
         * beetween two or more generic DomainLayers, perhaps each with its own internal grid,
         * and resampling between the layers would be required similarly to resampling from
         * a DomainLayer to the HY_Features catchment domain.
         * 
         * @param desc LayerDescription for the domain layer
         * @param s_t Simulation_Time object associated with the domain layer
         * @param features collection of HY_Features associated with the domain
         * @param formulation Formulation associated with the domain
         */
        DomainLayer(
                const LayerDescription& desc,
                const Simulation_Time& s_t,
                hy_features::HY_Features& features,
                std::shared_ptr<realization::Formulation> formulation):
                    Layer(desc, s_t, features), formulation(formulation)
        {
        }

        /***
         * @brief Return the domain's formulation
        */
        std::vector<std::shared_ptr<realization::Formulation>> get_formulations() const override { return {formulation}; }

        protected:

        /***
         * @brief Run one simulation timestep for this model associated with the domain
         * 
         * A domain layer update simply advances the attached domain formulation(s) in time. Since this is NOT
         * a HY_Features concept/class, it doesn't directly associate with HY_Features types (e.g. catchments,
         * nexus, ect)
         * 
         * Any required connection to other components, e.g. providing inputs to a catchment feature,
         * is not yet implemented in this class.
        */
        void update_models(const Step& step) override {
            try{
                // Advance the model, get outputs as needed through the output variables.
                // This doesn't use `get_response` since as of now, the semantics of
                // "distill a domain layer to a single value" aren't well established.
                formulation->update(step.index, simulation_time.get_output_interval_seconds());
                // Check mass balance and save state if they're configured, as is done for catchments
                formulation->check_mass_balance(step.index, simulation_time.get_total_output_times(), step.timestamp);
                formulation->checkpoint_state(step.index, simulation_time.get_total_output_times(), step.timestamp);
            }
            catch(models::external::State_Exception& e){
                std::string msg = e.what();
                msg = msg+" at timestep "+std::to_string(step.index)
                            +" ("+step.timestamp+")"
                            +" at domain layer "+description.name
                            +" (layer id: "+std::to_string(description.id)+")";
                throw models::external::State_Exception(msg);
            } 
        }

        private:
        std::shared_ptr<realization::Formulation> formulation;
    };
}

#endif // NGEN_DOMAIN_LAYER
