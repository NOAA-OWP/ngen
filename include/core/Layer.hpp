#ifndef __NGEN_LAYER__
#define __NGEN_LAYER__

#include <NGenConfig.h>

#include "LayerData.hpp"
#include "Simulation_Time.hpp"
#include "State_Exception.hpp"
#include "TimerWheel.hpp"
#include "geojson/FeatureBuilder.hpp"
#include <memory>
#include <vector>

namespace hy_features
{
    class HY_Features;
}

namespace realization
{
    class Formulation;
}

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
         */
        Layer(
                const LayerDescription& desc,
                const Simulation_Time& s_t,
                hy_features::HY_Features& f);

        virtual ~Layer();   // out-of-line; see Layer.cpp

        /***
         * @brief Return the next timestep that will be processed by this layer in epoch time units
         *
         * Once the layer has processed its last timestep, this is beyond the end of the execution
        */
        time_t next_timestep_epoch_time() const { return simulation_time.get_current_epoch_time(); }


        /***
         * @brief Return the clock that this layer is stepped by
        */
        const Simulation_Time& get_simulation_time() const { return simulation_time; }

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
         * @brief Return the formulations that this layer runs, in the order that it runs them
        */
        virtual std::vector<std::shared_ptr<realization::Formulation>> get_formulations() const;

        /***
         * @brief Return the tasks to run along with this layer's timesteps, to add to them
        */
        TimerWheel& tasks() { return timer_wheel; }

        /***
         * @brief Run this layer's next timestep, and the tasks that are due along with it
        */
        void run_timestep();

        protected:

        /***
         * @brief Run one simulation timestep for each model in this layer
        */
        virtual void update_models(const Step& step);

        const LayerDescription description;
        //TODO is this really required at the top level?
        //See "minimum" constructor above used for DomainLayer impl...
        const std::vector<std::shared_ptr<HY_CatchmentRealization>> processing_units;
        Simulation_Time simulation_time;
        hy_features::HY_Features& features;

        private:

        TimerWheel timer_wheel;
    };
}

#endif
