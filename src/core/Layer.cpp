#include <Layer.hpp>

#include <algorithm>
#include <optional>

#include <boost/type_index.hpp>
#include <Formulation.hpp>
#include <CatchmentOutputsMgr.hpp>

#include "HY_Features.hpp"

namespace {
    // The catchments of features in layer lyr, sorted by their destination nexus, so that they're
    // grouped when updating their downstream contributions
    std::vector<std::shared_ptr<HY_CatchmentRealization>>
    layer_catchments(hy_features::HY_Features& features, long lyr)
    {
        std::vector<std::shared_ptr<HY_CatchmentRealization>> cats;
        for (std::string id : features.catchments(lyr)) {
            cats.push_back(features.catchment_at(id));
        }
        std::ranges::sort(cats, {},
                          [](auto const& cat) -> auto const&
                          { return cat->get_realized_catchment()->get_outflow_nexuses(); } );
        return cats;
    }
}

ngen::Layer::Layer(
        const LayerDescription& desc,
        const Simulation_Time& s_t,
        hy_features::HY_Features& f,
        std::shared_ptr<utils::CatchmentOutputsMgr> cat_output_mgr) :
    description(desc),
    processing_units(layer_catchments(f, desc.id)),
    simulation_time(s_t),
    features(f),
    catchment_output_mgr(cat_output_mgr)
{
}

// Out-of-line so the shared_ptr members are destroyed where their (possibly forward-declared) types
// are complete.
ngen::Layer::~Layer() = default;

bool ngen::Layer::uses_nexuses() const
{
    return std::ranges::any_of(processing_units, [](auto const& cat) {
        return !cat->get_realized_catchment()->get_outflow_nexuses().empty();
    });
}

void ngen::Layer::update_models(std::span<double> nexus_downstream_flows,
                                std::unordered_map<std::string, int> const& nexus_indexes,
                                int current_step)
{
    const Simulation_Time::Step step = simulation_time.get_current_step();
    if(step.index%1000 == 0) std::cout<<"Running timestep " << step.index <<std::endl;
    // Catchment output (if enabled) is pushed to this layer's output manager, which owns the
    // sinks and decides formatting/aggregation. Build the time marker once for all catchments
    // in this timestep (mirrors SurfaceLayer).
    utils::time_marker current_time_marker(step.index, step.epoch_time, step.timestamp);
    // The time duration passed to the model for this step is the output interval in seconds.
    // TODO output_interval is really not the best thing here, but it is what we have for now...
    const long model_step_seconds = simulation_time.get_output_interval_seconds();

    for(const auto& realization : processing_units) {
        const std::string& id = realization->get_catchment_id();
        //std::cout<<"Running cat "<<id<<std::endl;
        auto formulation = realization->get_formulation();
        HY_CatchmentRealization::Response response;
        try{
            response = realization->get_response(step.index, model_step_seconds);
            // Check mass balance if able
            formulation->check_mass_balance(step.index, simulation_time.get_total_output_times(), step.timestamp);
            // Checkpoint state via the serialization protocol (no-op when unconfigured)
            formulation->checkpoint_state(step.index, simulation_time.get_total_output_times(), step.timestamp);
        }
        catch(models::external::State_Exception& e){
            std::string msg = e.what();
            msg = msg+" at timestep "+std::to_string(step.index)
                +" ("+step.timestamp+")"
                +" at feature id "+id;
            throw models::external::State_Exception(msg);
        }
        catch(std::exception& e){
            std::string msg = e.what();
            msg = msg+" at timestep "+std::to_string(step.index)
                +" ("+step.timestamp+")"
                +" at feature id "+id;
            throw std::runtime_error(msg);
        }
        if (catchment_output_mgr) {
            catchment_output_mgr->receive_data_entry(
                id, current_time_marker,
                formulation->get_output_values_for_timestep(step.index));
        }
        // Get the volumetric flow rate from the realization's response
        std::optional<double> flow_m3_s =
            response.in(HY_CatchmentRealization::Quantity::volumetric_flow);
        if (!flow_m3_s) {
            throw std::runtime_error(
                "Catchment '" + id + "' is realized as " +
                boost::typeindex::type_id_runtime(*realization).pretty_name() +
                ", which does not express its value as a volumetric flow.");
        }
        //update the nexus with this flow
        for(auto& nexus : features.destination_nexuses(id)) {
            //TODO in a DENDRITIC network, only one destination nexus per catchment
            //If there is more than one, some form of catchment partitioning will be required.
            //for now, only contribute to the first one in the list
            if(nexus == nullptr){
                throw std::runtime_error("Invalid (null) nexus instantiation downstream of '"+id+"'");
            }
            nexus->add_upstream_flow(*flow_m3_s, id, step.index);
            break;
        }
                
    } //done catchments

    simulation_time.advance_timestep();
}
