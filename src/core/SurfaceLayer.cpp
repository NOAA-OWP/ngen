#include "SurfaceLayer.hpp"

#include <map>
#include <memory>
#include <optional>

#include "HY_Features.hpp"

void ngen::SurfaceLayer::update_models(std::span<double> catchment_outflows,
                                       std::unordered_map<std::string, int> const& catchment_indexes,
                                       std::span<double> nexus_downstream_flows,
                                       std::unordered_map<std::string, int> const& nexus_indexes,
                                       int current_step)
{
    long current_time_index = output_time_index;
    
    // Grab time details (but only once since the output_time_index doesn't (and shouldn't) change
    std::string current_timestamp = simulation_time.get_timestamp(current_time_index);
    time_t current_date_time_epoch = simulation_time.get_current_epoch_time();

    utils::time_marker current_time_marker(current_time_index, current_date_time_epoch, current_timestamp);

    Layer::update_models(catchment_outflows, catchment_indexes, nexus_downstream_flows, nexus_indexes, current_step);

    // On the first time step, check all the nexuses and warn user about ones have no contributing catchments
    if (current_time_index == 0) {
        auto nexuses_iterator = features.nexuses();
        nexuses.reserve(size(nexuses_iterator));
        for(const auto& id : nexuses_iterator) {
            if (features.nexus_at(id)->get_contributing_catchments().size() == 0)
            {
                // Likely this means a flow value of 0.0, but that's dependent on the nexus class implementation
                std::cout << "WARNING: Nexus "<< id << " has no contributing catchments for flow values!" << std::endl;
            }
            nexuses.push_back(features.nexus_at(id));
        }
    }

    // One step output per formulation, so an ensemble's members each get their own rather than
    // overwriting one another. What is routed decides both this and which manager was built for
    // it, so the two agree by construction.
    std::map<ngen::FormulationNameRegistry::Id, std::unique_ptr<utils::FormulationStepOutput>> step_outputs;
    // A step no formulation contributed to is not any formulation's, so it is held apart
    // from them -- one for the whole step, however many nexuses go unfed.
    std::unique_ptr<utils::FormulationStepOutput> uncontributed;
    auto output_for = [&](ngen::FormulationNameRegistry::Id formulation) -> utils::FormulationStepOutput * {
        if (!nexus_outputs_mgr) return nullptr;
        auto held = step_outputs.find(formulation);
        if (held == step_outputs.end()) {
            held = step_outputs.emplace(
                    formulation,
                    formulation == ngen::FormulationNameRegistry::unnamed
                        ? nexus_outputs_mgr->prepare_for_step(current_time_marker)
                        : nexus_outputs_mgr->prepare_for_step(
                              ngen::FormulationNameRegistry::name(formulation),
                              current_time_marker)).first;
        }
        return held->second.get();
    };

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

        // Each formulation is released on its own: they are alternative answers for the same
        // water, so adding them would make an ensemble's mean look like its total. A nexus fed
        // only by catchments realized as a single formulation holds just the unnamed one.
        std::vector<ngen::FormulationNameRegistry::Id> formulations =
            nexus->get_formulations(current_time_index);
        for (const ngen::FormulationNameRegistry::Id f : formulations) {
            //std::cerr << "Requesting water from nexus, id = " << id << " at time = " <<current_time_index << ",  percent = 100, destination = " << cat_id << std::endl;
            double contribution_at_t =
                nexus->get_downstream_flow(cat_id, current_time_index, 100.0, f);

#if NGEN_WITH_ROUTING && NGEN_WITH_ROUTING_TROUTE_BMI
            // TODO:for now, only the "main output variable", or unnamed formulation,
            // is passed to the t-route BMI, this is at least backwards compatible.
            // Multiple runoff variables needs more consideration.
            if (f == ngen::FormulationNameRegistry::unnamed) {
                int nexus_index = nexus_indexes.at(id);
                nexus_downstream_flows[nexus_index] += contribution_at_t;
            }
#endif // NGEN_WITH_ROUTING && NGEN_WITH_ROUTING_TROUTE_BMI

            if (auto *step_output = output_for(f)) {
                step_output->receive_data_entry(id, contribution_at_t);
            }
        }

        // Nothing was contributed for this nexus this step. It still owes its row, and no
        // formulation produced it, so it is written under none. Asking for the flow is also
        // what tells the two apart: a nexus with no contributing catchments answers 0, while
        // one that should have been fed and was not raises rather than going quiet.
        if (formulations.empty()) {
            double contribution_at_t = nexus->get_downstream_flow(
                    cat_id, current_time_index, 100.0, ngen::FormulationNameRegistry::unnamed);

#if NGEN_WITH_ROUTING && NGEN_WITH_ROUTING_TROUTE_BMI
            // Added the same way the loop adds any other contribution, rather than leaving
            // this nexus's slot to whatever it already held.
            int nexus_index = nexus_indexes.at(id);
            nexus_downstream_flows[nexus_index] += contribution_at_t;
#endif // NGEN_WITH_ROUTING && NGEN_WITH_ROUTING_TROUTE_BMI

            if (nexus_outputs_mgr) {
                if (!uncontributed) {
                    uncontributed = nexus_outputs_mgr->prepare_for_step(std::nullopt,
                                                                        current_time_marker);
                }
                uncontributed->receive_data_entry(id, contribution_at_t);
            }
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
