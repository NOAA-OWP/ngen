#include "SurfaceLayer.hpp"

#include "HY_Features.hpp"

ngen::SurfaceLayer::SurfaceLayer(
        const LayerDescription& desc,
        const Simulation_Time& s_t,
        hy_features::HY_Features& f) :
    Layer(desc, s_t, f)
{
    for (const auto& id : features.nexuses()) {
        nexuses.push_back(features.nexus_at(id));
        nexus_flows.push_back({id, 0.0});
        if (nexuses.back()->get_contributing_catchments().empty()) {
            // Likely this means a flow value of 0.0, but that's dependent on the nexus class implementation
            std::cout << "WARNING: Nexus "<< id << " has no contributing catchments for flow values!" << std::endl;
        }
    }
}

void ngen::SurfaceLayer::update_models(const Step& step)
{
    Layer::update_models(step);

    // Once contributing catchments are updated for this timestep, collect the flow through each nexus
    for (std::size_t i = 0; i < nexuses.size(); ++i)
    {
        const auto& nexus = nexuses[i];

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

        nexus_flows[i].m3_s = nexus->get_downstream_flow(cat_id, step.index, 100.0);

        // Release this nexus's accumulated per-timestep state to bound memory on
        // long runs. clear_completed=true is safe here: this nexus's contribution
        // for the current time step has just been collected, and nothing re-reads
        // it afterward for this step.
        nexus->flush(true);
    } //done nexuses
}
