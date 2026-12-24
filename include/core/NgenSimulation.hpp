#ifndef NGENSIMULATION_HPP
#define NGENSIMULATION_HPP

#include <Simulation_Time.hpp>
#include <Layer.hpp>
#include <TimerWheel.hpp>

#include <memory>
#include <vector>

// Contains all of the dynamic state and logic to run a NextGen hydrologic simulation
class NgenSimulation
{
public:
    /**
     * @throws std::invalid_argument If layers that use nexuses have different time steps
     */
    NgenSimulation(
                   Simulation_Time const& sim_time,
                   std::vector<std::shared_ptr<ngen::Layer>> layers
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

private:
    void advance_layers_through(ngen::Step const& step);

    Simulation_Time sim_time_;

    // Catchment data
    std::vector<std::shared_ptr<ngen::Layer>> layers_;

    ngen::TimerWheel timer_wheel_;

    // Serialization template will be defined and instantiated in the .cpp file
    template <class Archive>
    void serialize(Archive& ar);
};

#endif
