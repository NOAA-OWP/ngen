#ifndef __NGEN_SURFACE_LAYER__
#define __NGEN_SURFACE_LAYER__

#include "Layer.hpp"
#include "core/nexus/HY_HydroNexus.hpp"

#include <string>
#include <vector>

namespace ngen
{
    class SurfaceLayer : public Layer
    {
        public:

        /**
         * @brief The flow through a nexus during one timestep
         */
        struct NexusFlow
        {
            std::string nexus_id;
            double m3_s;
        };
        
        /**
         * @brief Construct a layer whose catchments' flows are collected at the nexuses of @p f
         *
         * Warns about any nexus that has no contributing catchments.
         */
        SurfaceLayer(
                const LayerDescription& desc, 
                const Simulation_Time& s_t, 
                hy_features::HY_Features& f);

        bool uses_nexuses() const override { return true; }

        /***
         * @brief Return the flow through every nexus during the last timestep that this layer ran
         *
         * The nexuses are always in the same order. Before the first timestep, their flows are zero.
        */
        const std::vector<NexusFlow>& get_nexus_flows() const { return nexus_flows; }

        protected:

        /***
         * @brief Run one simulation timestep for each model in this layer, and collect the flows at the nexuses
        */
        void update_models(const Step& step) override;

        private:
        std::vector<std::shared_ptr<HY_HydroNexus>> nexuses;
        std::vector<NexusFlow> nexus_flows;  // In the same order as nexuses
    };
}

#endif
