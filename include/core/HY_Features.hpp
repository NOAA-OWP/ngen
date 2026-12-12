#ifndef HY_FEATURES_H
#define HY_FEATURES_H

#include <unordered_map>
#include <set>
#include <memory>

#include <HY_Catchment.hpp>
#include <HY_HydroNexus.hpp>
#include <network.hpp>
#include <HY_Features_Ids.hpp>

namespace realization {
    class Formulation_Manager;
}

namespace hy_features {

    /**
     * @brief Collection interface to HY_Features objects and their associated model formulations.
     * 
     * A HY_Features collection provides organized access to HY_Features objects.  It is backed by a topologically
     * connected network::Network index and provides quick id based iteration of various feature types,
     * as well as helper functions for accessing pointers to the constructed features.
     * 
     * Simple usage example to execute model formulations for each catchment for a single time:
     * 
     * @code {.cpp}
     * geojson::GeoJSON catchment_collection = geojson::read("catchment_data.geojson", std::vector<std::string>());
     * std::shared_ptr<realization::Formulation_Manager> manager = std::make_shared<realization::Formulation_Manager>("realization_config.json");
     * simulation_time_params simulation_time_config("2015-12-01 00:00:00", "2015-12-30 23:00:00", 3600);
     * manager->read(simulation_time_config, catchment_collection);
     * 
     * hy_features::HY_Features features = hy_features::HY_Features(catchment_collection, manager);
     * int time_index = 0;
     * for(const auto& id : features.catchments()) {
     *     auto r = features.catchment_at(id);
     *     // this perspective's response for the step, as each quantity it expresses
     *     auto response = r->get_response(time_index, 3600.0);
     *     // outputs for the timestep as a vector<double> of values,
     *     // in the order the output fields are defined.
     *     auto fields = r->get_formulation()->get_output_fields();
     *     auto values = r->get_formulation()->get_output_values_for_timestep(time_index);
     * }
     * @endcode
     */
    class HY_Features {
      using Formulation_Manager = realization::Formulation_Manager;
      public:
        /**
         * @brief Construct a new, default HY_Features object
         * 
         */
        HY_Features() {}

        /**
         * @brief Construct a new HY_Features object from a GeoJSON feature collection and a set of formulations.
         * 
         * Constructs the network::Network index and then
         * \copydetails HY_Features::HY_Features(network::Network,std::shared_ptr<Formulation_Manager>)
         * 
         * @param fabric 
         * @param formulations 
         */
        HY_Features( geojson::GeoJSON fabric, std::shared_ptr<Formulation_Manager> formulations );

        /**
         * @brief Construct a new HY_Features object from a Network and a set of formulations.
         * 
         * Constructs the HY_Catchment objects for each catchment connecting them with the provided link_key attaches the formulation
         * associated with the catchment found in the Formulation_Manager.  Also constucts each nexus as a HY_PointHydroNexus.
         * 
         * @param catchments 
         * @param link_key
         * @param formulations 
         */

        HY_Features( geojson::GeoJSON catchments, std::string* link_key, std::shared_ptr<Formulation_Manager> formulations);

        /**
         * @brief Construct a new HY_Features object from a Network and a set of formulations.
         * 
         * Constructs the HY_Catchment objects for each catchment feature in the network, and attaches tha formaulation
         * associated with the catchment found in the Formulation_Manager.  Also constucts each nexus as a HY_PointHydroNexus.
         * 
         * @param network 
         * @param formulations 
        */
        HY_Features( network::Network network, std::shared_ptr<Formulation_Manager> formulations, geojson::GeoJSON fabric);

        /**
         * @brief Get the HY_CatchmentRealization pointer identified by @p id
         * 
         * If no realization exists for @p id, a nullptr is returned.
         * @throws std::runtime_error, saying why, if the feature @p id was skipped
         * 
         * @param id 
         * @return std::shared_ptr<HY_CatchmentRealization> 
         */
        std::shared_ptr<HY_CatchmentRealization> catchment_at(std::string id) const
        {
          throw_if_skipped(id, "Looked up catchment");
          auto iter = _catchments.find(id);
          if( iter != _catchments.end() )
            return iter->second->realization;
          return nullptr;
        }

        /**
         * @brief Get the HY_HydroNexus pointer identifed by @p id
         * 
         * If no nexus exists for @p id, a nullptr is returned.
         * @throws std::runtime_error, saying why, if the feature @p id was skipped
         * 
         * @param id 
         * @return std::shared_ptr<HY_HydroNexus> 
         */
        std::shared_ptr<HY_HydroNexus> nexus_at(const std::string& id) const
        {
          throw_if_skipped(id, "Looked up nexus");
          auto iter = _nexuses.find(id);
          if( iter != _nexuses.end() )
            return iter->second;
          return nullptr;
        }

        /**
         * @brief An iterator of only the catchment feature ids
         * 
         * @return auto 
         */
        inline auto catchments(){return network.filter(hy_features::identifiers::catchment);}

        /**
         * @brief An iterator of only the catchment feature ids from only the specified layer
         * 
         * @return auto 
         */
        inline auto catchments(long lyr) {
            return network.filter(hy_features::identifiers::catchment,lyr);
        }

        /**
         * @brief Return a set of layers that contain a catchment
         */

        inline const auto& layers() { return hf_layers; }

        /**
         * @brief An iterator of only the nexus feature ids
         * 
         * @return auto 
         */
        inline auto nexuses() const { return network.filter(hy_features::identifiers::nexus); }

        /**
         * @brief Get a vector of destination (downstream) nexus pointers.
         * 
         * If @p id is not a known catchment identifier, then an empty vector is returned.
         * 
         * @param id 
         * @return std::vector<std::shared_ptr<HY_HydroNexus>> 
         * @throws std::runtime_error if the catchment flows to a feature that isn't a nexus, saying
         *         why when it was skipped
         */
        std::vector<std::shared_ptr<HY_HydroNexus>> destination_nexuses(const std::string&  id) const;

        /**
         * @brief Validates that the feature topology is dendritic.
         * 
         */
        void validate_dendritic()
        {
          for(const auto& id : catchments())
          {
              auto downstream = network.get_destination_ids(id);
              if(downstream.size() > 1)
              {
                std::cerr << "Catchment " << id << " has more than one downstream connection." << std::endl;
                std::cerr << "Downstreams are: ";
                for(const auto& id : downstream){
                  std::cerr <<id<<" ";
                }
                std::cerr << std::endl;
                assert( false );
              }
              else if (downstream.size() == 0)
              {
                std::cerr << "Catchment " << id << " has 0 downstream connections, must have 1." << std::endl;
                assert( false );
              }
          }
          std::cout<<"Catchment topology is dendritic."<<std::endl;
        }

        /**
         * @brief Destroy the hy features object
         * 
         */
        virtual ~HY_Features();

      private:

        /**
         * @brief Internal mapping of catchment id -> HY_Catchment pointer.
         * 
         */
        std::unordered_map<std::string, std::shared_ptr<HY_Catchment>> _catchments;

        /**
         * @brief Internal mapping of nexus id -> HY_HydroNexus pointer.
         * 
         */
        std::unordered_map<std::string, std::shared_ptr<HY_HydroNexus>> _nexuses;

        /**
         * @brief Features skipped for having no type or a type of neither a catchment nor a nexus,
         * mapped to why, to fail with if something refers to one.
         */
        std::unordered_map<std::string, std::string> _skipped;

        /**
         * @brief Throw a std::runtime_error, saying @p use and why, if @p id was skipped.
         */
        void throw_if_skipped(const std::string& id, const std::string& use) const;

        /**
         * @brief network::Network graph of identities.
         * 
         */
        network::Network network;

        /**
         *  @brief The set of layers that contain at least one catchment
        */
        std::set<long> hf_layers;

    };
}

#endif //HY_FEATURES_H
