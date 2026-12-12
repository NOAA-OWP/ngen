#include <HY_Features.hpp>
#include <HY_PointHydroNexus.hpp>
#include <Formulation_Manager.hpp>
#include <HY_CatchmentArea.hpp>
#include "utilities/logging_utils.h"

#include <stdexcept>

using namespace hy_features;

HY_Features::HY_Features( geojson::GeoJSON fabric, std::shared_ptr<Formulation_Manager> formulations)
  :HY_Features(network::Network(fabric), formulations, fabric)
{
  /* If you nest the constuctor calls like this, then the network, while valid in the next constructor,
     is empty once the collection is fully instansiated...
    HY_Features(network::Network(fabric));
  */
}

HY_Features::HY_Features( geojson::GeoJSON catchments, std::string* link_key, std::shared_ptr<Formulation_Manager> formulations):
    HY_Features(network::Network(catchments, link_key), formulations, catchments){  
}

HY_Features::HY_Features(network::Network network, std::shared_ptr<Formulation_Manager> formulations, geojson::GeoJSON fabric)
  :network(network)
{
      std::string feat_id;
      std::string_view feat_type;
      std::vector<std::string> origins, destinations;

      for(const auto& feat_idx : network){
        feat_id = network.get_id(feat_idx);//feature->get_id();
        feat_type = hy_features::identifiers::id_type(feat_id);

        destinations  = network.get_destination_ids(feat_id);
        if(hy_features::identifiers::isCatchment(feat_type))
        {
          //Find and prepare formulation
          auto formulation = formulations->get_formulation(feat_id);

          //Find upstream nexus ids
          origins = network.get_origination_ids(feat_id);

          // get the catchment layer from the hydro fabric
          const auto& cat_json_node = fabric->get_feature(feat_id);
          long lyr = cat_json_node->has_key("layer") ? cat_json_node->get_property("layer").as_natural_number() : 0;

          // add this layer to the set of layers if needed
          if (hf_layers.find(lyr) == hf_layers.end() )
          {
              hf_layers.insert(lyr);
          }

          //Realize the catchment as the face it covers, modeled by the formulation
          auto realization = std::make_shared<HY_CatchmentArea>(feat_id, formulation, cat_json_node);
          std::shared_ptr<HY_Catchment> c = realization->realize(origins, destinations, lyr);

          _catchments.emplace(feat_id, c);
        }
        else if(hy_features::identifiers::isNexus(feat_type))
        {
            origins = network.get_origination_ids(feat_id);
            _nexuses.emplace(feat_id, std::make_unique<HY_PointHydroNexus>(
                                          feat_id, destinations, origins ));
        }
        else
        {
          // Skip it, which only matters if something refers to it, which then fails, saying why
          std::string reason = feat_type.empty()
              ? "has no type before a '" + hy_features::identifiers::separator + "' in its id"
              : "has type '" + std::string(feat_type) + "', which is neither a catchment's nor a nexus's";
          logging::warning(("Skipping feature '" + feat_id + "', which " + reason + "\n").c_str());
          _skipped.emplace(feat_id, std::move(reason));
        }
      }

}

void HY_Features::throw_if_skipped(const std::string& id, const std::string& use) const
{
  auto iter = _skipped.find(id);
  if (iter != _skipped.end()) {
    throw std::runtime_error(use + " feature '" + id + "', which was skipped because it " + iter->second);
  }
}

std::vector<std::shared_ptr<HY_HydroNexus>> HY_Features::destination_nexuses(const std::string& id) const
{
  std::vector<std::shared_ptr<HY_HydroNexus>> downstream;
  auto iter = _catchments.find(id);
  if (iter != _catchments.end())
  {
    auto const& catchment = iter->second;
    for (const auto& nex_id : catchment->get_outflow_nexuses())
    {
      throw_if_skipped(nex_id, "Catchment '" + id + "' flows to");
      auto nexus = _nexuses.find(nex_id);
      if (nexus == _nexuses.end()) {
        throw std::runtime_error("Catchment '" + id + "' flows to '" + nex_id + "', which is not a nexus");
      }
      downstream.push_back(nexus->second);
    }
  }
  return downstream;
}

HY_Features::~HY_Features() = default;
