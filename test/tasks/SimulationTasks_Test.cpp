#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "tasks/SimulationTasks.hpp"

#include <Bmi_Cpp_Formulation.hpp>
#include <DomainLayer.hpp>
#include <file_backend.hpp>
#include <forcing/CsvPerFeatureForcingProvider.hpp>
#include <Formulation.hpp>
#include <Formulation_Manager.hpp>
#include <HY_Features.hpp>
#include <SurfaceLayer.hpp>
#include "routing/NexusFlows.hpp"
#include "utilities/output/CatchmentOutputsMgr.hpp"
#include "utilities/output/CatchmentStepWriter.hpp"
#include "utilities/output/NexusOutputsMgr.hpp"

#include "../utils/bmi/MockConfig.hpp"
#include "Bmi_Testing_Util.hpp"
#include "test_temp_paths.hpp"

#include <memory>
#include <regex>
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

    /// Gets the values of a layer's catchments for itself
    struct RecordingStepWriter : utils::CatchmentStepWriter
    {
        Layer const& layer;
        Lines lines;

        explicit RecordingStepWriter(Layer const& l) : layer(l) {}

        void update(long time_index, time_t epoch_time) override
        {
            lines.push_back(line(time_index, " ", epoch_time));
            for (auto const& formulation : layer.get_formulations()) {
                lines.push_back(line(formulation->get_feature_id(), ": ",
                                     formulation->get_output_values_for_timestep(time_index).at(0)));
            }
        }
        void close() override { lines.push_back("close"); }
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
    hy_features::HY_Features
    make_features(std::shared_ptr<realization::Formulation> cat_1 = std::make_shared<StubFormulation>("cat-1", 1),
                  std::shared_ptr<realization::Formulation> cat_2 = std::make_shared<StubFormulation>("cat-2", 10))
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
        formulations->add_formulation(cat_1);
        formulations->add_formulation(cat_2);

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

    /// A formulation of test_bmi_cpp that fails every check of its mass balance, and saves its states in a file
    std::shared_ptr<realization::Formulation> make_bmi_formulation(std::string const& id, std::string const& states,
                                                                   int balance_frequency, int save_frequency,
                                                                   bool balance_fatal = false)
    {
        test::Bmi_Testing_Util files;
        boost::property_tree::ptree config;
        config.put("model_type_name", "test_bmi_cpp");
        config.put("library_file", files.getModuleFilePath(BMI_CPP_TYPE));
        config.put("init_config", files.getBmiInitConfigFilePath(BMI_C_TYPE, 0));
        config.put("main_output_variable", "OUTPUT_VAR_1");
        config.put("variables_names_map.INPUT_VAR_1", "precip_rate");
        config.put("variables_names_map.INPUT_VAR_2", "TMP_2maboveground");
        config.put("uses_forcing_file", false);
        config.put_child("mass_balance", MassBalanceMock(balance_fatal, /*tolerance*/ -1, balance_frequency).get());
        config.put_child("serialization", SerializationMock(states, /*fatal*/ true, save_frequency).get());

        const Simulation_Time time = make_time("2015-12-02 00:00:00");
        const forcing_params forcing(files.getForcingFilePath("cat-27"), "legacy",
                                     time.get_start_epoch_time(), time.get_end_epoch_time());
        auto formulation = std::make_shared<realization::Bmi_Cpp_Formulation>(
            id, std::make_shared<CsvPerFeatureForcingProvider>(forcing), time.get_start_epoch_time());
        formulation->create_formulation(config);
        return formulation;
    }

    using Steps = std::vector<int>;

    /// The timesteps at which a feature's mass balance was checked, going by the resulting warnings
    Steps checked_steps(std::string const& warnings, std::string const& id)
    {
        const std::regex pattern("mass_balance: at timestep ([0-9]+) .* at feature id " + id + "\n");
        Steps steps;
        for (std::sregex_iterator match(warnings.begin(), warnings.end(), pattern), end; match != end; ++match) {
            steps.push_back(std::stoi((*match)[1]));
        }
        return steps;
    }

    /// The timesteps, of those before `limit`, at which a feature's state was saved
    Steps saved_steps(std::string const& states, std::string const& id, int limit)
    {
        auto reader = serialization::FileBackend::create(states)->reader();
        Steps steps;
        for (int step = 0; step < limit; ++step) {
            if (reader.value()->find_at_step(id + ":test_bmi_cpp", step)) {
                steps.push_back(step);
            }
        }
        return steps;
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

TEST(SimulationTasks_Test, Protocols)
{
    const std::string states = test::test_temp_path("states.ckpt").string();
    auto features = make_features(make_bmi_formulation("cat-1", states, 3, 0),
                                  make_bmi_formulation("cat-2", states, -1, 2));
    SurfaceLayer layer({"surface", "s", 0, 3600}, make_time("2015-12-01 07:00:00"), features);
    schedule_protocols(layer);

    testing::internal::CaptureStderr();
    run(layer);
    const std::string warnings = testing::internal::GetCapturedStderr();
    EXPECT_EQ(Steps({0, 3, 6}), checked_steps(warnings, "cat-1"));
    EXPECT_EQ(Steps({7}), checked_steps(warnings, "cat-2"));
    EXPECT_EQ(Steps({}), saved_steps(states, "cat-1", 8));
    EXPECT_EQ(Steps({0, 2, 4, 6}), saved_steps(states, "cat-2", 8));
}

/// When only some of a simulation's timesteps are executed, there's a state to resume from after the last of them
TEST(SimulationTasks_Test, ProtocolsOfPartialExecution)
{
    const std::string states = test::test_temp_path("states.ckpt").string();
    auto features = make_features(make_bmi_formulation("cat-1", states, 3, -1),
                                  make_bmi_formulation("cat-2", states, -1, 3));
    Simulation_Time time = make_time("2015-12-01 07:00:00");
    time.limit_execution(2, 4);
    SurfaceLayer layer({"surface", "s", 0, 3600}, time, features);
    schedule_protocols(layer);

    testing::internal::CaptureStderr();
    run(layer);
    const std::string warnings = testing::internal::GetCapturedStderr();
    EXPECT_EQ(Steps({3}), checked_steps(warnings, "cat-1"));
    EXPECT_EQ(Steps({4}), checked_steps(warnings, "cat-2"));
    EXPECT_EQ(Steps({4}), saved_steps(states, "cat-1", 8));
    EXPECT_EQ(Steps({3}), saved_steps(states, "cat-2", 8));
}

/// Nothing is kept from a timestep in which any catchment fails a fatal check
TEST(SimulationTasks_Test, FailedMassBalance)
{
    const std::string states = test::test_temp_path("states.ckpt").string();
    auto features = make_features(make_bmi_formulation("cat-1", states, 0, 1),
                                  make_bmi_formulation("cat-2", states, -1, 1, /*balance_fatal*/ true));
    SurfaceLayer layer({"surface", "s", 0, 3600}, make_time("2015-12-01 02:00:00"), features);
    auto outputs = std::make_shared<RecordingNexusOutputs>();
    schedule_protocols(layer);
    schedule_nexus_output(layer, outputs);

    layer.run_timestep();
    layer.run_timestep();
    const Lines lines = outputs->lines;
    try {
        layer.run_timestep();
        FAIL() << "The mass balance of cat-2 should have been checked";
    }
    catch (std::runtime_error const& e) {
        EXPECT_THAT(e.what(), testing::HasSubstr("mass_balance: at timestep 2"));
        EXPECT_THAT(e.what(), testing::EndsWith(" at timestep 2 (2015-12-01 02:00:00) at feature id cat-2"));
    }
    EXPECT_EQ(Steps({0, 1}), saved_steps(states, "cat-1", 3));
    EXPECT_EQ(Steps({0, 1}), saved_steps(states, "cat-2", 3));
    EXPECT_EQ(lines, outputs->lines);
}

TEST(SimulationTasks_Test, DomainProtocols)
{
    const std::string states = test::test_temp_path("states.ckpt").string();
    auto features = make_features();
    DomainLayer layer({"groundwater", "s", 7, 3600}, make_time("2015-12-01 05:00:00"), features,
                      make_bmi_formulation("layer-7", states, -1, 2));
    schedule_protocols(layer);

    testing::internal::CaptureStderr();
    run(layer);
    EXPECT_EQ(Steps({5}), checked_steps(testing::internal::GetCapturedStderr(), "layer-7"));
    EXPECT_EQ(Steps({0, 2, 4}), saved_steps(states, "layer-7", 6));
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

TEST(SimulationTasks_Test, CatchmentStepWriter)
{
    auto features = make_features();
    SurfaceLayer layer({"surface", "s", 0, 3600}, make_time("2015-12-01 01:00:00"), features);
    auto writer = std::make_shared<RecordingStepWriter>(layer);
    schedule_catchment_output(layer, writer);

    run(layer);
    EXPECT_EQ(Lines({
                "0 1448928000", "cat-1: 1", "cat-2: 10",
                "1 1448931600", "cat-1: 2", "cat-2: 20",
                "close",
              }),
              writer->lines);
}

/// A writer that doesn't get to write everything that it has space for still needs closing
TEST(SimulationTasks_Test, CatchmentStepWriterOfPartialExecution)
{
    auto features = make_features();
    Simulation_Time time = make_time("2015-12-01 05:00:00");
    time.limit_execution(0, 1);
    SurfaceLayer layer({"surface", "s", 0, 3600}, time, features);
    auto writer = std::make_shared<RecordingStepWriter>(layer);
    schedule_catchment_output(layer, writer);

    run(layer);
    EXPECT_EQ(Lines({
                "0 1448928000", "cat-1: 1", "cat-2: 10",
                "1 1448931600", "cat-1: 2", "cat-2: 20",
                "close",
              }),
              writer->lines);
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
