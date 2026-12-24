#ifndef __NGEN_LAYER__
#define __NGEN_LAYER__

#include <NGenConfig.h>

#include "LayerData.hpp"
#include "Simulation_Time.hpp"
#include "State_Exception.hpp"
#include "geojson/FeatureBuilder.hpp"
#include <span>
#include <memory>

namespace hy_features
{
    class HY_Features;
}

namespace utils { class CatchmentOutputsMgr; }

class HY_CatchmentRealization;

namespace ngen
{

    class Layer
    {    
        public:

        /**
         * @brief Construct a layer that runs the catchments of @p f in it (those whose layer is
         * @p desc 's id), in order of their destination nexus
         *
         * @param desc
         * @param s_t
         * @param f
         * @param idx
         * @param cat_output_mgr Catchment output sink for this layer (may be null when output is disabled)
         */
        Layer(
                const LayerDescription& desc,
                const Simulation_Time& s_t,
                hy_features::HY_Features& f,
                long idx,
                std::shared_ptr<utils::CatchmentOutputsMgr> cat_output_mgr);

        virtual ~Layer();   // out-of-line; see Layer.cpp

        /***
         * @brief Return the next timestep that will be processed by this layer in epoch time units
         *
         * Once the layer has processed its last timestep, this is beyond the end of the simulation
        */
        time_t next_timestep_epoch_time() const {
            return simulation_time.get_start_epoch_time()
                + time_t(output_time_index) * simulation_time.get_output_interval_seconds();
        }


        /***
         * @brief Return the numeric id of this layer
        */
        int get_id() const { return this->description.id; }

        /***
         * @brief Return the name of this layer
        */
        const std::string& get_name() const { return this->description.name; }

        /***
         * @brief Return this time_step interval used for this layer
        */
        const double get_time_step() const { return this->description.time_step; }

        /***
         * @brief Return the units for the time_step value of this layer
        */
        const std::string& get_time_step_units() const { return this->description.time_step_units; }

        /***
         * @brief Return the time between this layer's timesteps, in seconds
        */
        int get_time_step_seconds() const { return simulation_time.get_output_interval_seconds(); }

        /***
         * @brief Whether this layer adds flows to nexuses, or collects them
         *
         * Flows are matched up by the index of the timestep, so all layers that do either need the same time step
        */
        virtual bool uses_nexuses() const;

        /***
         * @brief Run one simulation timestep for each model in this layer
        */
        virtual void update_models(std::span<double> nexus_downstream_flows,
                                   std::unordered_map<std::string, int> const& nexus_indexes,
                                   int current_step);

        protected:

        const LayerDescription description;
        //TODO is this really required at the top level?
        //See "minimum" constructor above used for DomainLayer impl...
        const std::vector<std::shared_ptr<HY_CatchmentRealization>> processing_units;
        Simulation_Time simulation_time;
        hy_features::HY_Features& features;
        long output_time_index;
        //! Catchment output sink for this layer's per-timestep push; null when output is disabled.
        std::shared_ptr<utils::CatchmentOutputsMgr> catchment_output_mgr = nullptr;

    };
}

#endif
