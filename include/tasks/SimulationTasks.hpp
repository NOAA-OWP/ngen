#ifndef NGEN_SIMULATION_TASKS_HPP
#define NGEN_SIMULATION_TASKS_HPP

#include <memory>

namespace utils
{
    class CatchmentOutputsMgr;
    class CatchmentStepWriter;
    class NexusOutputsMgr;
}

/**
 * @file
 * The tasks that go along with running the layers of a simulation
 *
 * Each of these functions adds one activity to a layer's tasks. Those due at the same point in a timestep run in the
 * order that they were added.
 */
namespace ngen
{
    class DomainLayer;
    class Layer;
    class SurfaceLayer;
    struct NexusFlows;

    /// Print the timestep that a layer is about to run, every 100 timesteps
    void schedule_progress_reports(Layer& layer);

    /**
     * Run the protocols of a layer's BMI modules, each as often as it's configured to
     *
     * Mass balance is checked before saving any state, so none is saved at a timestep that fails a fatal check. A
     * negative frequency is for only running a protocol at the last timestep of an execution.
     *
     * Restoring a saved state isn't something to schedule. That's done when formulations are created.
     */
    void schedule_protocols(Layer& layer);

    /// Write the outputs of each of a layer's catchments, at every timestep
    void schedule_catchment_output(Layer& layer, std::shared_ptr<utils::CatchmentOutputsMgr> outputs);

    /**
     * Have a writer of its own get and write the outputs of a layer's catchments, at every timestep
     *
     * The writer is closed after the last timestep of the execution.
     */
    void schedule_catchment_output(Layer& layer, std::shared_ptr<utils::CatchmentStepWriter> writer);

    /**
     * Write the outputs of a domain layer, at every timestep
     *
     * @param layer
     * @param outputs Must have been set up with a feature that has the layer's name, of formulation "layer_<layer id>"
     */
    void schedule_domain_output(DomainLayer& layer, std::shared_ptr<utils::CatchmentOutputsMgr> outputs);

    /// Write the flow through each nexus, at every timestep
    void schedule_nexus_output(SurfaceLayer& layer, std::shared_ptr<utils::NexusOutputsMgr> outputs);

    /**
     * Keep the flow through each nexus, at every timestep
     *
     * @return The flows, which are complete once the simulation is
     */
    std::shared_ptr<const NexusFlows> record_nexus_flows(SurfaceLayer& layer);
}

#endif // NGEN_SIMULATION_TASKS_HPP
