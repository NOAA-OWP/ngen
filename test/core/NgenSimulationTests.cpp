#include <gtest/gtest.h>

#include <Formulation_Manager.hpp>
#include <HY_Features.hpp>
#include <Layer.hpp>
#include <NgenSimulation.hpp>

#include <memory>
#include <sstream>
#include <string>

namespace {
    /// Gives the catchments of make_features() no formulations
    struct NoFormulations : realization::Formulation_Manager
    {
        NoFormulations() : Formulation_Manager(boost::property_tree::ptree{})
        {
            formulations = {{"cat-1", nullptr}, {"agg-1", nullptr}, {"agg-2", nullptr}};
        }
    };

    /// The features of cat-1 in the surface layer, which flows to nex-1, and two catchments in layer 20
    hy_features::HY_Features make_features(std::string const& upper_nexus)
    {
        const std::string polygon = R"("geometry": {"type": "Polygon", "coordinates": [[[0, 0], [0, 1], [1, 1], [0, 0]]]}})";
        const std::string upper = R"("properties": {"layer": 20, "areasqkm": 1.0)"
            + (upper_nexus.empty() ? "" : R"(, "toid": ")" + upper_nexus + "\"") + "}, " + polygon;
        std::stringstream json(R"({"type": "FeatureCollection", "features": [
            {"type": "Feature", "id": "cat-1", "properties": {"areasqkm": 1.0, "toid": "nex-1"}, )" + polygon + R"(,
            {"type": "Feature", "id": "agg-1", )" + upper + R"(,
            {"type": "Feature", "id": "agg-2", )" + upper + R"(,
            {"type": "Feature", "id": "nex-1", "properties": {}, "geometry": {"type": "Point", "coordinates": [0, 0]}}
        ]})");
        geojson::GeoJSON fabric = geojson::read(json);
        std::string link_key = "toid";
        fabric->link_features_from_property(nullptr, &link_key);
        return hy_features::HY_Features(std::move(fabric), std::make_shared<NoFormulations>());
    }
}

//! Test that an instance of NgenSimulation can be created.
TEST(NgenSimulation_Test, Construction)
{
    simulation_time_params time_params("2025-10-15 08:00:00", "2025-11-13 15:00:00", 3600);
    Simulation_Time sim_time(time_params);
    std::vector<std::shared_ptr<ngen::Layer>> layers;
    std::unordered_map<std::string, int> catchment_indexes;
    std::unordered_map<std::string, int> nexus_indexes;
    int mpi_rank = 0;
    int mpi_num_procs = 1;

    std::unique_ptr<NgenSimulation> simulation{
        new NgenSimulation(
                           sim_time,
                           layers,
                           catchment_indexes,
                           nexus_indexes,
                           mpi_rank,
                           mpi_num_procs
                           )};
}

/// Catchments don't need to flow to a nexus, such as those of an aggregated model above the surface
TEST(NgenSimulation_Test, LayerOfCatchmentsWithoutNexuses)
{
    auto features = make_features("");
    Simulation_Time time(simulation_time_params("2025-10-15 00:00:00", "2025-10-15 02:00:00", 3600));

    EXPECT_NO_THROW(ngen::Layer({"upper", "s", 20, 3600}, time, features, 0, nullptr));
}
