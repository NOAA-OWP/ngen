#include "tasks/SimulationTasks.hpp"

#include <DomainLayer.hpp>
#include <Formulation.hpp>
#include <SurfaceLayer.hpp>
#include "routing/NexusFlows.hpp"
#include "utilities/output/CatchmentOutputsMgr.hpp"
#include "utilities/output/NexusOutputsMgr.hpp"

#include <iostream>
#include <string>

namespace {
    utils::time_marker time_marker(ngen::Step const& step)
    {
        return {step.index, step.epoch_time, step.timestamp};
    }
}

void ngen::schedule_progress_reports(Layer& layer)
{
    layer.tasks().at_step_begin(every(100), [name = layer.get_name()](Step const& step) {
        std::cout << "Running timestep " << step.index << " (" << step.timestamp << ") of layer '" << name << "'" << std::endl;
    });
}

void ngen::schedule_catchment_output(Layer& layer, std::shared_ptr<utils::CatchmentOutputsMgr> outputs)
{
    layer.tasks().at_step_end(every(1), [formulations = layer.get_formulations(), outputs](Step const& step) {
        const utils::time_marker time = time_marker(step);
        for (auto const& formulation : formulations) {
            outputs->receive_data_entry(formulation->get_feature_id(), time,
                                        formulation->get_output_values_for_timestep(step.index));
        }
    });
}

void ngen::schedule_domain_output(DomainLayer& layer, std::shared_ptr<utils::CatchmentOutputsMgr> outputs)
{
    const std::string formulation_id = "layer_" + std::to_string(layer.get_id());
    layer.tasks().at_step_end(every(1), [formulation_id, name = layer.get_name(),
                                         formulation = layer.get_formulations().front(), outputs](Step const& step) {
        outputs->receive_data_entry(formulation_id, name, time_marker(step),
                                    formulation->get_output_values_for_timestep(step.index));
    });
}

void ngen::schedule_nexus_output(SurfaceLayer& layer, std::shared_ptr<utils::NexusOutputsMgr> outputs)
{
    layer.tasks().at_step_end(every(1), [&layer, outputs](Step const& step) {
        // TODO: (later) eventually may want to pass a formulation id, if we support multiple formulations per catchment
        auto step_output = outputs->prepare_for_step(time_marker(step));
        for (auto const& nexus : layer.get_nexus_flows()) {
            step_output->receive_data_entry(nexus.nexus_id, nexus.m3_s);
        }
        outputs->commit_writes();
    });
}

std::shared_ptr<const ngen::NexusFlows> ngen::record_nexus_flows(SurfaceLayer& layer)
{
    auto flows = std::make_shared<NexusFlows>();
    for (auto const& nexus : layer.get_nexus_flows()) {
        flows->nexus_ids.push_back(nexus.nexus_id);
    }
    flows->simulation_timesteps = layer.get_simulation_time().get_total_output_times();
    flows->m3_s.reserve(flows->simulation_timesteps * flows->nexus_ids.size());

    layer.tasks().at_step_end(every(1), [&layer, flows](Step const&) {
        for (auto const& nexus : layer.get_nexus_flows()) {
            flows->m3_s.push_back(nexus.m3_s);
        }
    });
    return flows;
}
