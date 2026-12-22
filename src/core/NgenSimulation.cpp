#include <NgenSimulation.hpp>

#include <algorithm>
#include <stdexcept>

namespace {
    // Nexuses would otherwise pass on flows from the wrong time, or lose them
    void require_same_time_step_at_nexuses(std::vector<std::shared_ptr<ngen::Layer>> const& layers)
    {
        ngen::Layer const* first = nullptr;
        for (auto const& layer : layers) {
            if (!layer->uses_nexuses()) {
                continue;
            }
            if (!first) {
                first = layer.get();
            } else if (layer->get_time_step_seconds() != first->get_time_step_seconds()) {
                throw std::invalid_argument(
                    "Layers '" + first->get_name() + "' and '" + layer->get_name() + "' both use nexuses, but have time steps of "
                    + std::to_string(first->get_time_step_seconds()) + " and " + std::to_string(layer->get_time_step_seconds())
                    + " seconds. Layers whose catchments flow to nexuses must have the same time step as the surface layer.");
            }
        }
    }
}

NgenSimulation::NgenSimulation(
    Simulation_Time const& sim_time,
    std::vector<std::shared_ptr<ngen::Layer>> layers
                               )
    : sim_time_(sim_time)
    , layers_(std::move(layers))
{
    require_same_time_step_at_nexuses(layers_);
}

NgenSimulation::~NgenSimulation() = default;

void NgenSimulation::run_catchments()
{
    for (; !sim_time_.is_finished(); sim_time_.advance_timestep()) {
        const ngen::Step step = sim_time_.get_current_step();
        timer_wheel_.begin_step(step);
        advance_layers_through(step);
        timer_wheel_.end_step(step);
    }
}

void NgenSimulation::advance_layers_through(ngen::Step const& step)
{
    // Keep running whichever layer is furthest behind, until each one's next timestep is beyond this
    // output step. Layers at the same time run in order, so that none gets ahead of those before it.
    while (!layers_.empty()) {
        auto const& layer = *std::ranges::min_element(layers_, {}, &ngen::Layer::next_timestep_epoch_time);
        if (layer->next_timestep_epoch_time() > step.epoch_time) {
            break;
        }
        layer->run_timestep();
    }
}

template <class Archive>
void NgenSimulation::serialize(Archive& ar) {
    /* Handle `catchment_formulation_manager` specially in the
     * overall checkpoint/restart logic, so that we can subset
     * individual catchments and do other tricky things */
    //ar & catchment_formulation_manager

    ar & sim_time_;

    // Layers will be reconstructed, but their internal time keeping needs to be serialized
}
