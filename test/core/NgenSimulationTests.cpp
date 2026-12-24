#include <gtest/gtest.h>

#include <HY_Features.hpp>
#include <NgenSimulation.hpp>
#include <SurfaceLayer.hpp>

#include <sstream>
#include <string>
#include <vector>

namespace {
    using Runs = std::vector<std::string>;

    /// A layer with no models, that notes when it's run
    class RecordingLayer : public ngen::Layer
    {
    public:
        RecordingLayer(std::string const& name, Simulation_Time const& time, hy_features::HY_Features& features, Runs& runs)
            : Layer({name, "s", 0, double(time.get_output_interval_seconds())}, time, features, 0, nullptr)
            , runs_(runs)
        {}

        void update_models(std::span<double>, std::unordered_map<std::string, int> const&, int) override
        {
            runs_.push_back(get_name() + " " + simulation_time.get_timestamp(output_time_index).substr(11, 5));
            ++output_time_index;
            if (output_time_index < simulation_time.get_total_output_times()) {
                simulation_time.advance_timestep();
            }
        }

    private:
        Runs& runs_;
    };

    /// Run a simulation from midnight to @p end, and list the steps its layers take
    Runs run_layers(std::string const& end, int output_interval, int upper_time_step, int surface_time_step)
    {
        Simulation_Time time(simulation_time_params("2025-10-15 00:00:00", "2025-10-15 " + end, output_interval));
        hy_features::HY_Features features;
        Runs runs;
        NgenSimulation simulation(time,
                                  {std::make_shared<RecordingLayer>("upper", Simulation_Time(time, upper_time_step), features, runs),
                                   std::make_shared<RecordingLayer>("surface", Simulation_Time(time, surface_time_step), features, runs)},
                                  {}, 0, 1);
        simulation.run_catchments();
        return runs;
    }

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
        return hy_features::HY_Features(std::move(fabric));
    }
}

//! Test that an instance of NgenSimulation can be created.
TEST(NgenSimulation_Test, Construction)
{
    simulation_time_params time_params("2025-10-15 08:00:00", "2025-11-13 15:00:00", 3600);
    Simulation_Time sim_time(time_params);
    std::vector<std::shared_ptr<ngen::Layer>> layers;
    std::unordered_map<std::string, int> nexus_indexes;
    int mpi_rank = 0;
    int mpi_num_procs = 1;

    std::unique_ptr<NgenSimulation> simulation{
        new NgenSimulation(
                           sim_time,
                           layers,
                           nexus_indexes,
                           mpi_rank,
                           mpi_num_procs
                           )};
}

/// At each step, layers run in the order they're given
TEST(NgenSimulation_Test, LayersWithTheSameTimeStep)
{
    EXPECT_EQ(Runs({
                "upper 00:00", "surface 00:00",
                "upper 01:00", "surface 01:00",
                "upper 02:00", "surface 02:00",
              }),
              run_layers("02:00:00", 3600, 3600, 3600));
}

/// A layer waits for those before it to get as far as it's about to
TEST(NgenSimulation_Test, FinerLayerFirst)
{
    EXPECT_EQ(Runs({
                "upper 00:00", "surface 00:00",
                "upper 00:30",
                "upper 01:00", "surface 01:00",
                "upper 01:30",
                "upper 02:00", "surface 02:00",
              }),
              run_layers("02:00:00", 3600, 1800, 3600));
}

TEST(NgenSimulation_Test, CoarserLayerFirst)
{
    EXPECT_EQ(Runs({
                "upper 00:00", "surface 00:00",
                               "surface 01:00",
                "upper 02:00", "surface 02:00",
              }),
              run_layers("02:00:00", 3600, 7200, 3600));
}

/// A layer that's taken the last of its steps isn't run again, however long the others go on
TEST(NgenSimulation_Test, CoarserLayerEndsEarly)
{
    EXPECT_EQ(Runs({
                "upper 00:00", "surface 00:00",
                               "surface 01:00",
                "upper 02:00", "surface 02:00",
                               "surface 03:00",
              }),
              run_layers("03:00:00", 3600, 7200, 3600));
}

/// Layers take all of the steps in an output interval, in time order
TEST(NgenSimulation_Test, LayersFinerThanTheOutputInterval)
{
    EXPECT_EQ(Runs({
                "upper 00:00", "surface 00:00",
                "upper 01:00", "surface 01:00",
                "upper 02:00", "surface 02:00",
              }),
              run_layers("02:00:00", 7200, 3600, 3600));
}

/// Catchments don't need to flow to a nexus, such as those of an aggregated model above the surface
TEST(NgenSimulation_Test, LayerOfCatchmentsWithoutNexuses)
{
    auto features = make_features("");
    Simulation_Time time(simulation_time_params("2025-10-15 00:00:00", "2025-10-15 02:00:00", 3600));

    EXPECT_NO_THROW(ngen::Layer({"upper", "s", 20, 3600}, time, features, 0, nullptr));
}

/// Nexuses can't combine flows from different time steps, but layers that don't use them can have any
TEST(NgenSimulation_Test, TimeStepsOfLayersThatUseNexuses)
{
    auto construct = [](std::string const& upper_nexus, int upper_time_step) {
        Simulation_Time time(simulation_time_params("2025-10-15 00:00:00", "2025-10-15 03:00:00", 3600));
        auto features = make_features(upper_nexus);
        NgenSimulation(time,
                       {std::make_shared<ngen::Layer>(
                            ngen::LayerDescription{"upper", "s", 20, double(upper_time_step)},
                            Simulation_Time(time, upper_time_step), features, 0, nullptr),
                        std::make_shared<ngen::SurfaceLayer>(
                            ngen::LayerDescription{"surface", "s", 0, 3600},
                            Simulation_Time(time, 3600), features, 0, nullptr, nullptr)},
                       {}, 0, 1);
    };

    EXPECT_NO_THROW(construct("nex-1", 3600));
    EXPECT_THROW(construct("nex-1", 1800), std::invalid_argument);
    EXPECT_THROW(construct("nex-1", 7200), std::invalid_argument);
    EXPECT_NO_THROW(construct("", 1800));
    EXPECT_NO_THROW(construct("", 7200));
}
