#ifndef NGENSIMULATION_HPP
#define NGENSIMULATION_HPP

#include <NGenConfig.h>

#include <Simulation_Time.hpp>
#include <Layer.hpp>
#include <TimerWheel.hpp>

namespace ngen {
    struct NexusFlows;
}

namespace routing_py_adapter {
    class Routing_Py_Adapter;
}

#include <memory>
#include <vector>
#include <string>

// Contains all of the dynamic state and logic to run a NextGen hydrologic simulation
class NgenSimulation
{
public:
    /**
     * @throws std::invalid_argument If layers that use nexuses have different time steps
     */
    NgenSimulation(
                   Simulation_Time const& sim_time,
                   std::vector<std::shared_ptr<ngen::Layer>> layers,
                   int mpi_rank,
                   int mpi_num_procs
                   );
    NgenSimulation() = delete;

    ~NgenSimulation();

    /**
     * The tasks to run along with the simulation's output steps, to add to them
     *
     * At the end of an output step, every layer has run its timesteps up to and including that time. Tasks for the
     * timesteps of a particular layer belong with that layer's own.
     */
    ngen::TimerWheel& tasks() { return timer_wheel_; }

    /**
     * Run the catchment formulations for the full duration of this execution of the simulation, along with the tasks
     * that are due at each step of the simulation and of its layers
     */
    void run_catchments();

    /**
     * Run t-route on nexus outflow values written to files during
     * run_catchments() for the full configured duration of the
     * simulation
     */
    void run_routing(std::string const& t_route_config_file_with_path);

    /**
     * Run t-route via BMI on nexus outflow values for the full configured duration of the simulation
     */
    void run_routing_bmi(std::string const& t_route_config_file_with_path, ngen::NexusFlows const& nexus_flows);

private:
    void advance_layers_through(ngen::Step const& step);

    Simulation_Time sim_time_;

    // Catchment data
    std::vector<std::shared_ptr<ngen::Layer>> layers_;

    ngen::TimerWheel timer_wheel_;

    int mpi_rank_;
    int mpi_num_procs_;

#if NGEN_WITH_ROUTING
    std::unique_ptr<routing_py_adapter::Routing_Py_Adapter> router_;
#endif

    // Serialization template will be defined and instantiated in the .cpp file
    template <class Archive>
    void serialize(Archive& ar);
};

#endif
