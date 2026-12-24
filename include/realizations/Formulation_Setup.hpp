#ifndef NGEN_REALIZATIONS_FORMULATION_SETUP_HPP
#define NGEN_REALIZATIONS_FORMULATION_SETUP_HPP

#include <memory>
#include <string>

#include <boost/property_tree/ptree.hpp>

#include "Simulation_Time.hpp"
#include "geojson/FeatureBuilder.hpp"

namespace realization
{
    class Formulation_Manager;

    //! The formulations of a run, and the time they run over.
    struct FormulationSetup
    {
        Simulation_Time simulation_time;
        std::shared_ptr<Formulation_Manager> manager;
    };

    /**
     * Join any auxiliary attribute tables a realization configuration declares onto @p catchments, so that a joined
     * column resolves like any other divides-layer property when their formulations read parameters.
     *
     * @param realization_config The parsed realization configuration.
     * @param catchments The catchments to join attributes onto.
     * @param catchment_data_path The hydrofabric file @p catchments were read from, holding any auxiliary tables.
     * @param catchments_from_geopackage Whether @p catchments were read from a GeoPackage.
     * @throws std::runtime_error If the configuration declares auxiliary tables in a build without SQLite support.
     */
    void join_auxiliary_attributes(const boost::property_tree::ptree& realization_config,
                                   geojson::FeatureCollection& catchments,
                                   const std::string& catchment_data_path,
                                   bool catchments_from_geopackage);

    /**
     * Construct and initialize the catchment formulations a realization configuration describes.
     *
     * Initializes the unit system, then has a @ref Formulation_Manager read the configuration for @p catchments,
     * which initializes each formulation's models.
     *
     * @param realization_config The parsed realization configuration.
     * @param catchments The catchments to construct formulations for, with any auxiliary attributes already joined.
     * @throws std::runtime_error If the configuration has no time period.
     */
    FormulationSetup set_up_formulations(const boost::property_tree::ptree& realization_config,
                                         geojson::GeoJSON catchments);
}

#endif // NGEN_REALIZATIONS_FORMULATION_SETUP_HPP
