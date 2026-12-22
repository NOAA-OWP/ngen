#include <gtest/gtest.h>

#include "tasks/SimulationTasks.hpp"

#include <DomainLayer.hpp>
#include <Formulation.hpp>
#include <Formulation_Manager.hpp>
#include <HY_Features.hpp>
#include <SurfaceLayer.hpp>
#include "routing/NexusFlows.hpp"
#include "utilities/output/CatchmentOutputsMgr.hpp"
#include "utilities/output/NexusOutputsMgr.hpp"

#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace ngen;

namespace {
    using Lines = std::vector<std::string>;

    template <typename... Parts>
    std::string line(Parts const&... parts)
    {
        std::ostringstream text;
        (text << ... << parts);
        return text.str();
    }

    /// A model whose value is some multiple of the number of timesteps it has run
    class StubFormulation : public realization::Formulation
    {
    public:
        StubFormulation(std::string const& id, double scale) : Formulation(id), scale_(scale) {}

        std::string get_formulation_type() const override { return "stub"; }
        void create_formulation(boost::property_tree::ptree&, geojson::PropertyMap*) override {}
        void create_formulation(geojson::PropertyMap) override {}
        void check_mass_balance(const int&, const int&, const std::string&) const override {}
        void checkpoint_state(const int&, const int&, const std::string&) const override {}
        void update(time_step_t index, time_step_t) override { value_ = scale_ * (index + 1); }
        std::vector<utils::OutputField> get_output_fields() const override { return {{"value", "value", "m3 s-1"}}; }
        std::vector<double> get_output_values_for_timestep(int) override { return {value_}; }

        /// The depth, in meters, for which its catchment's flow is the model's value
        double get_response(time_step_t index, time_step_t delta) override
        {
            update(index, delta);
            return value_ * delta / catchment_area_m2;
        }

        static constexpr double catchment_area_m2 = 2e6;

    protected:
        const std::vector<std::string>& get_required_parameters() const override
        {
            static const std::vector<std::string> none;
            return none;
        }

    private:
        double scale_;
        double value_ = 0;
    };

    struct RecordingCatchmentOutputs : utils::CatchmentOutputsMgr
    {
        Lines lines;

        void receive_data_entry(std::string const& formulation_id, std::string const& catchment_id,
                                utils::time_marker const& time, std::vector<double> const& values) override
        {
            lines.push_back(line(time.sim_time_index, " ", time.epoch_time, " ", time.time_stamp, " ",
                                 formulation_id, " ", catchment_id, ": ", values.at(0)));
        }
        void commit_writes() override {}
        void close() override {}
        bool is_closed() override { return false; }
    };

    struct RecordingNexusOutputs : utils::NexusOutputsMgr
    {
        Lines lines;

        struct StepOutput : utils::FormulationStepOutput
        {
            Lines& lines;

            explicit StepOutput(Lines& l) : lines(l) {}
            void receive_data_entry(std::string const& nexus_id, double flow) override
            {
                lines.push_back(line(nexus_id, ": ", flow));
            }
        };

        std::unique_ptr<utils::FormulationStepOutput>
        prepare_for_step(std::string const&, utils::time_marker const& time) override
        {
            lines.push_back(line(time.sim_time_index, " ", time.epoch_time, " ", time.time_stamp));
            return std::make_unique<StepOutput>(lines);
        }
        void receive_data_entry(std::string const&, std::string const&, utils::time_marker const&, double) override {}
        void commit_writes() override { lines.push_back("commit"); }
        void close() override {}
        bool is_closed() override { return false; }
    };

    /// The features of cat-1, which flows through nex-1 to cat-2, and on through nex-2
    hy_features::HY_Features make_features()
    {
        std::stringstream json(R"({"type": "FeatureCollection", "features": [
            {"type": "Feature", "id": "cat-1", "properties": {"toid": "nex-1", "area_sqkm": 2.0},
             "geometry": {"type": "Polygon", "coordinates": [[[0, 0], [0, 1], [1, 1], [0, 0]]]}},
            {"type": "Feature", "id": "nex-1", "properties": {"toid": "cat-2"},
             "geometry": {"type": "Point", "coordinates": [0, 0]}},
            {"type": "Feature", "id": "cat-2", "properties": {"toid": "nex-2", "area_sqkm": 2.0},
             "geometry": {"type": "Polygon", "coordinates": [[[0, 0], [0, 1], [1, 1], [0, 0]]]}},
            {"type": "Feature", "id": "nex-2", "properties": {"toid": ""},
             "geometry": {"type": "Point", "coordinates": [1, 1]}}
        ]})");
        geojson::GeoJSON fabric = geojson::read(json);
        std::string link_key = "toid";
        fabric->link_features_from_property(nullptr, &link_key);

        auto formulations = std::make_shared<realization::Formulation_Manager>(boost::property_tree::ptree{});
        formulations->add_formulation(std::make_shared<StubFormulation>("cat-1", 1));
        formulations->add_formulation(std::make_shared<StubFormulation>("cat-2", 10));

        return hy_features::HY_Features(fabric, formulations);
    }

    Simulation_Time make_time(std::string const& end)
    {
        return Simulation_Time(simulation_time_params("2015-12-01 00:00:00", end, 3600));
    }

    void run(Layer& layer)
    {
        while (!layer.get_simulation_time().is_finished()) {
            layer.run_timestep();
        }
    }
}

TEST(SimulationTasks_Test, ProgressReports)
{
    auto features = make_features();
    SurfaceLayer layer({"surface", "s", 0, 3600}, make_time("2015-12-05 11:00:00"), features);
    schedule_progress_reports(layer);

    testing::internal::CaptureStdout();
    run(layer);
    EXPECT_EQ("Running timestep 0 (2015-12-01 00:00:00) of layer 'surface'\n"
              "Running timestep 100 (2015-12-05 04:00:00) of layer 'surface'\n",
              testing::internal::GetCapturedStdout());
}

TEST(SimulationTasks_Test, CatchmentOutput)
{
    auto features = make_features();
    SurfaceLayer layer({"surface", "s", 0, 3600}, make_time("2015-12-01 01:00:00"), features);
    auto outputs = std::make_shared<RecordingCatchmentOutputs>();
    schedule_catchment_output(layer, outputs);

    run(layer);
    EXPECT_EQ(Lines({
                "0 1448928000 2015-12-01 00:00:00 default cat-1: 1",
                "0 1448928000 2015-12-01 00:00:00 default cat-2: 10",
                "1 1448931600 2015-12-01 01:00:00 default cat-1: 2",
                "1 1448931600 2015-12-01 01:00:00 default cat-2: 20",
              }),
              outputs->lines);
}

TEST(SimulationTasks_Test, DomainOutput)
{
    auto features = make_features();
    DomainLayer layer({"groundwater", "s", 7, 3600}, make_time("2015-12-01 01:00:00"), features,
                      std::make_shared<StubFormulation>("layer-7", 5));
    auto outputs = std::make_shared<RecordingCatchmentOutputs>();
    schedule_domain_output(layer, outputs);

    run(layer);
    EXPECT_EQ(Lines({
                "0 1448928000 2015-12-01 00:00:00 layer_7 groundwater: 5",
                "1 1448931600 2015-12-01 01:00:00 layer_7 groundwater: 10",
              }),
              outputs->lines);
}

TEST(SimulationTasks_Test, NexusOutput)
{
    auto features = make_features();
    SurfaceLayer layer({"surface", "s", 0, 3600}, make_time("2015-12-01 01:00:00"), features);
    auto outputs = std::make_shared<RecordingNexusOutputs>();
    schedule_nexus_output(layer, outputs);

    run(layer);
    EXPECT_EQ(Lines({
                "0 1448928000 2015-12-01 00:00:00", "nex-1: 1", "nex-2: 10", "commit",
                "1 1448931600 2015-12-01 01:00:00", "nex-1: 2", "nex-2: 20", "commit",
              }),
              outputs->lines);
}

TEST(SimulationTasks_Test, RecordNexusFlows)
{
    auto features = make_features();
    SurfaceLayer layer({"surface", "s", 0, 3600}, make_time("2015-12-01 01:00:00"), features);
    auto flows = record_nexus_flows(layer);

    EXPECT_EQ(Lines({"nex-1", "nex-2"}), flows->nexus_ids);
    EXPECT_EQ(2, flows->simulation_timesteps);
    EXPECT_TRUE(flows->m3_s.empty());

    run(layer);
    EXPECT_EQ(std::vector<double>({1, 10, 2, 20}), flows->m3_s);
}
