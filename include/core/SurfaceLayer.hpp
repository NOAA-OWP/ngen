#ifndef __NGEN_SURFACE_LAYER__
#define __NGEN_SURFACE_LAYER__

#include "Layer.hpp"
#include "core/nexus/HY_HydroNexus.hpp"
#include "utilities/output/NexusOutputsMgr.hpp"

namespace ngen
{
    class SurfaceLayer : public Layer
    {
        public:
        
        /**
         * @brief Construct a layer whose catchments' flows are collected at the nexuses of @p f
         *
         * Warns about any nexus that has no contributing catchments.
         */
        SurfaceLayer(
                const LayerDescription& desc, 
                const Simulation_Time& s_t, 
                hy_features::HY_Features& f,
                long idx,
                const std::shared_ptr<utils::NexusOutputsMgr> &nexus_outputs_mgr,
                std::shared_ptr<utils::CatchmentOutputsMgr> catchment_output_mgr);

        bool uses_nexuses() const override { return true; }

        /***
         * @brief Run one simulation timestep for each model in this layer
        */
        void update_models(std::span<double> nexus_downstream_flows,
                           std::unordered_map<std::string, int> const& nexus_indexes,
                           int current_step) override;

        private:
        std::shared_ptr<utils::NexusOutputsMgr> nexus_outputs_mgr;
        std::vector<std::shared_ptr<HY_HydroNexus>> nexuses;
    };
}

#endif
