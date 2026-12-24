#include <gtest/gtest.h>

#include <DomainLayer.hpp>
#include <Formulation.hpp>
#include <HY_Features.hpp>

#include <memory>
#include <string>
#include <vector>

namespace {
    /// A formulation that notes what's asked of it
    class RecordingFormulation : public realization::Formulation
    {
    public:
        mutable std::vector<std::string> calls;

        RecordingFormulation() : Formulation("layer-7") {}

        std::string get_formulation_type() const override { return "recording"; }
        void create_formulation(boost::property_tree::ptree&, geojson::PropertyMap*) override {}
        void create_formulation(geojson::PropertyMap) override {}
        std::vector<utils::OutputField> get_output_fields() const override { return {}; }
        std::vector<double> get_output_values_for_timestep(int) override { return {}; }
        double get_response(time_step_t, time_step_t) override { return 0; }

        void update(time_step_t index, time_step_t) override { note("update", index); }
        void check_mass_balance(int const& step, int const&, std::string const&) const override { note("balance", step); }
        void checkpoint_state(int const& step, int const&, std::string const&) const override { note("save", step); }

    protected:
        const std::vector<std::string>& get_required_parameters() const override
        {
            static const std::vector<std::string> none;
            return none;
        }

    private:
        void note(std::string const& call, long step) const { calls.push_back(call + " " + std::to_string(step)); }
    };
}

/// A domain's formulation is checked and saved after each timestep, just as catchments' are
TEST(DomainLayer_Test, RunsProtocols)
{
    hy_features::HY_Features features;
    Simulation_Time time(simulation_time_params("2015-12-01 00:00:00", "2015-12-01 01:00:00", 3600));
    auto formulation = std::make_shared<RecordingFormulation>();
    ngen::DomainLayer layer({"domain", "s", 7, 3600}, time, features, 0, formulation, nullptr);

    layer.update_models({}, {}, 0);
    layer.update_models({}, {}, 1);

    EXPECT_EQ(std::vector<std::string>({
                "update 0", "balance 0", "save 0",
                "update 1", "balance 1", "save 1",
              }),
              formulation->calls);
}
