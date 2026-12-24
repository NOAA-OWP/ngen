#include "realizations/Formulation_Setup.hpp"

#include <iostream>
#include <stdexcept>

#include <NGenConfig.h>

#include "Formulation_Manager.hpp"
#include "UnitsHelper.hpp"
#include "realizations/config/auxiliary_attributes.hpp"
#include "realizations/config/time.hpp"
#if NGEN_WITH_SQLITE
#include <attribute_join.hpp>
#endif

void realization::join_auxiliary_attributes(const boost::property_tree::ptree& realization_config,
                                            geojson::FeatureCollection& catchments,
                                            const std::string& catchment_data_path,
                                            bool catchments_from_geopackage)
{
    #if NGEN_WITH_SQLITE
    ngen::geopackage::join_all(
        catchments,
        realization::config::parse_auxiliary_attributes(realization_config),
        catchment_data_path,
        catchments_from_geopackage,
        realization::config::AUX_ATTRIBUTES_CONFIG_KEY
    );
    #else
    if (realization_config.get_child_optional(realization::config::AUX_ATTRIBUTES_CONFIG_KEY)) {
        throw std::runtime_error(
            "SQLite support required to read the tables declared in '" +
            realization::config::AUX_ATTRIBUTES_CONFIG_KEY + "'."
        );
    }
    #endif
}

realization::FormulationSetup realization::set_up_formulations(const boost::property_tree::ptree& realization_config,
                                                               geojson::GeoJSON catchments)
{
    auto possible_simulation_time = realization_config.get_child_optional("time");
    if (!possible_simulation_time) {
        throw std::runtime_error("ERROR: No simulation time period defined.");
    }
    const Simulation_Time sim_time(realization::config::Time(*possible_simulation_time).make_params());

    init_unit_system();
    std::cout<<"Initializing formulations" << std::endl;

    auto manager = std::make_shared<realization::Formulation_Manager>(realization_config);
    manager->read(sim_time, std::move(catchments));

    return {sim_time, manager};
}
