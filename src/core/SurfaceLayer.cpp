#include "SurfaceLayer.hpp"

#include "HY_Features.hpp"

ngen::SurfaceLayer::SurfaceLayer(
        const LayerDescription& desc,
        const Simulation_Time& s_t,
        hy_features::HY_Features& f,
        long idx,
        const std::shared_ptr<utils::NexusOutputsMgr> &nexus_outputs_mgr,
        std::shared_ptr<utils::CatchmentOutputsMgr> catchment_output_mgr) :
    Layer(desc, s_t, f, idx, catchment_output_mgr),
    nexus_outputs_mgr(nexus_outputs_mgr)
{
    for (const auto& id : features.nexuses()) {
        nexuses.push_back(features.nexus_at(id));
        if (nexuses.back()->get_contributing_catchments().empty()) {
            // Likely this means a flow value of 0.0, but that's dependent on the nexus class implementation
            std::cout << "WARNING: Nexus "<< id << " has no contributing catchments for flow values!" << std::endl;
        }
    }
}

void ngen::SurfaceLayer::update_models(std::span<double> nexus_downstream_flows,
                                       std::unordered_map<std::string, int> const& nexus_indexes,
                                       int current_step)
{
    long current_time_index = output_time_index;
    
    // Grab time details (but only once since the output_time_index doesn't (and shouldn't) change
    std::string current_timestamp = simulation_time.get_timestamp(current_time_index);
    time_t current_date_time_epoch = simulation_time.get_current_epoch_time();

    utils::time_marker current_time_marker(current_time_index, current_date_time_epoch, current_timestamp);

    Layer::update_models(nexus_downstream_flows, nexus_indexes, current_step);

    std::unique_ptr<utils::FormulationStepOutput> step_output;
    if (nexus_outputs_mgr) {
        // TODO: (later) eventually may want to use this form, if we support multiple formulations per catchment
        //step_output = nexus_outputs_mgr->prepare_for_step(form_id, current_time_marker);
        step_output = nexus_outputs_mgr->prepare_for_step(current_time_marker);
    }

    // Once contributing catchments are updated for this timestep, dump the nexus output
    for(const auto& nexus : nexuses)
    {
        // Get the correct "requesting" id for downstream_flow
        const auto& cat_ids = nexus->get_receiving_catchments();
        const auto& id = nexus->get_id();

        if (cat_ids.size() > 1) {
            std::string error = "Nexus '" + id + "' violates dendritic hydrofabric network assumption";
            throw std::runtime_error(error);
        }

        std::string cat_id;
        if( cat_ids.size() == 1 ) {
            // With a dendritic network, there can only be a single downstream. It will consume 100%  of the available flow
            cat_id = cat_ids[0];
        }
        else {
            // This is a terminal node, so ID shouldn't matter too much
            cat_id = "terminal";
        }

        //std::cerr << "Requesting water from nexus, id = " << id << " at time = " <<current_time_index << ",  percent = 100, destination = " << cat_id << std::endl;
        double contribution_at_t = features.nexus_at(id)->get_downstream_flow(cat_id, current_time_index, 100.0);

#if NGEN_WITH_ROUTING && NGEN_WITH_ROUTING_TROUTE_BMI
        int nexus_index = nexus_indexes.at(id);
        nexus_downstream_flows[nexus_index] += contribution_at_t;
#endif // NGEN_WITH_ROUTING && NGEN_WITH_ROUTING_TROUTE_BMI

        if (step_output) {
            step_output->receive_data_entry(id, contribution_at_t);
        }

        // Release this nexus's accumulated per-timestep state to bound memory on
        // long runs. clear_completed=true is safe here: this nexus's contribution
        // for the current time step has just been collected and committed, and
        // nothing re-reads it afterward for this step.
        nexus->flush(true);
    } //done nexuses
    if (nexus_outputs_mgr) {
        nexus_outputs_mgr->commit_writes();
    }
}
