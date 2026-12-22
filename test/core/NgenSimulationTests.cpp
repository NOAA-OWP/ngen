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
            : Layer({name, "s", 0, double(time.get_output_interval_seconds())}, time, features)
            , runs_(runs)
        {}

    protected:
        void update_models(ngen::Step const& step) override
        {
            runs_.push_back(get_name() + " " + step.timestamp.substr(11, 5));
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
                                  0, 1);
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
    int mpi_rank = 0;
    int mpi_num_procs = 1;

    std::unique_ptr<NgenSimulation> simulation{
        new NgenSimulation(
                           sim_time,
                           layers,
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

    EXPECT_NO_THROW(ngen::Layer({"upper", "s", 20, 3600}, time, features));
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
                            Simulation_Time(time, upper_time_step), features),
                        std::make_shared<ngen::SurfaceLayer>(
                            ngen::LayerDescription{"surface", "s", 0, 3600},
                            Simulation_Time(time, 3600), features)},
                       0, 1);
    };

    EXPECT_NO_THROW(construct("nex-1", 3600));
    EXPECT_THROW(construct("nex-1", 1800), std::invalid_argument);
    EXPECT_THROW(construct("nex-1", 7200), std::invalid_argument);
    EXPECT_NO_THROW(construct("", 1800));
    EXPECT_NO_THROW(construct("", 7200));
}

namespace {
    /// Run part of an hourly simulation with one half-hourly layer, and list the timesteps and tasks in the order they run
    Runs run_with_tasks(int first_step, int last_step)
    {
        Simulation_Time time(simulation_time_params("2025-10-15 00:00:00", "2025-10-15 03:00:00", 3600));
        time.limit_execution(first_step, last_step);
        hy_features::HY_Features features;
        Runs runs;
        auto layer = std::make_shared<RecordingLayer>("layer", Simulation_Time(time, 1800), features, runs);
        NgenSimulation simulation(time, {layer}, 0, 1);

        auto note = [&runs](std::string const& event) {
            return [&runs, event](ngen::Step const& step) { runs.push_back(event + " " + step.timestamp.substr(11, 5)); };
        };
        simulation.tasks().at_step_begin(ngen::every(1), note("begin"));
        simulation.tasks().at_step_end(ngen::every(1), note("end"));
        simulation.tasks().at_step_end(ngen::execution_end, note("finish"));
        layer->tasks().at_step_begin(ngen::every(1), note("before"));
        layer->tasks().at_step_end(ngen::every(1), note("after"));

        simulation.run_catchments();
        return runs;
    }
}

/// The simulation's tasks go around everything in its steps, and a layer's go around that layer's own timesteps
TEST(NgenSimulation_Test, Tasks)
{
    EXPECT_EQ(Runs({
                "begin 00:00",
                    "before 00:00", "layer 00:00", "after 00:00",
                "end 00:00",
                "begin 01:00",
                    "before 00:30", "layer 00:30", "after 00:30",
                    "before 01:00", "layer 01:00", "after 01:00",
                "end 01:00", "finish 01:00",
              }),
              run_with_tasks(0, 1));
}

/// An execution that resumes a simulation starts with the first timestep after those of the last execution
TEST(NgenSimulation_Test, TasksOfResumedExecution)
{
    EXPECT_EQ(Runs({
                "begin 02:00",
                    "before 01:30", "layer 01:30", "after 01:30",
                    "before 02:00", "layer 02:00", "after 02:00",
                "end 02:00",
                "begin 03:00",
                    "before 02:30", "layer 02:30", "after 02:30",
                    "before 03:00", "layer 03:00", "after 03:00",
                "end 03:00", "finish 03:00",
              }),
              run_with_tasks(2, 3));
}
