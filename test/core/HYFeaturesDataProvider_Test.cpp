#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "gtest/gtest.h"

#include "FeatureBuilder.hpp"
#include "Formulation.hpp"
#include "Formulation_Manager.hpp"
#include "GenericDataProvider.hpp"
#include "HYFeaturesDataProvider.hpp"
#include "HY_Features.hpp"

namespace {

/** A formulation without data to provide. Everything here is the interface, not the subject. */
class Plain_Formulation : public realization::Formulation {
  public:
    explicit Plain_Formulation(const std::string& id) : realization::Formulation(id) {}

    std::string get_formulation_type() const override { return "plain_stub"; }
    void create_formulation(boost::property_tree::ptree&, geojson::PropertyMap*) override {}
    void create_formulation(geojson::PropertyMap) override {}
    void update(time_step_t, time_step_t) override {}
    double get_response(time_step_t, time_step_t) override { return 0.0; }
    std::vector<utils::OutputField> get_output_fields() const override { return {}; }
    std::vector<double> get_output_values_for_timestep(int) override { return {}; }

  protected:
    const std::vector<std::string>& get_required_parameters() const override {
        static const std::vector<std::string> none;
        return none;
    }
};

/** A formulation providing fixed values for the named variables, recording the last selector it was given. */
class Providing_Formulation : public Plain_Formulation, public data_access::GenericDataProvider {
  public:
    Providing_Formulation(const std::string& id, std::vector<std::string> names, double value)
        : Plain_Formulation(id), names(std::move(names)), value(value) {}

    std::span<const std::string> get_available_variable_names() const override { return names; }

    double get_value(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod) override {
        last_selector = selector;
        return value;
    }

    std::vector<double> get_values(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod) override {
        last_selector = selector;
        return {value, value};
    }

    std::optional<CatchmentAggrDataSelector> last_selector;

  private:
    std::vector<std::string> names;
    double value;
};

} // namespace

class HYFeaturesDataProvider_Test : public ::testing::Test {
  protected:
    std::shared_ptr<Providing_Formulation> cat_1;
    std::shared_ptr<Providing_Formulation> cat_2;
    std::unique_ptr<hy_features::HY_Features> features;

    /** cat-1 provides Q_OUT and SOIL; cat-2 provides only Q_OUT; cat-3's formulation provides no data. */
    void SetUp() override {
        std::stringstream data;
        data << R"({"type": "FeatureCollection", "features": [)";
        for (std::string id : {"cat-1", "cat-2", "cat-3"}) {
            data << R"({"type": "Feature", "id": ")" << id << R"(", "properties": {"toid": "nex-1", "areasqkm": 1.0},)"
                 << R"( "geometry": {"type": "Point", "coordinates": [0.0, 0.0]}},)";
        }
        data << R"({"type": "Feature", "id": "nex-1", "properties": {},)"
             << R"( "geometry": {"type": "Point", "coordinates": [0.0, 0.0]}}]})";
        geojson::GeoJSON fabric = geojson::read(data);
        std::string link_key = "toid";
        fabric->link_features_from_property(nullptr, &link_key);

        auto manager = std::make_shared<realization::Formulation_Manager>(boost::property_tree::ptree());
        cat_1 = std::make_shared<Providing_Formulation>("cat-1", std::vector<std::string>{"Q_OUT", "SOIL"}, 1.5);
        cat_2 = std::make_shared<Providing_Formulation>("cat-2", std::vector<std::string>{"Q_OUT"}, 2.5);
        manager->add_formulation(cat_1);
        manager->add_formulation(cat_2);
        manager->add_formulation(std::make_shared<Plain_Formulation>("cat-3"));

        features = std::make_unique<hy_features::HY_Features>(fabric, manager);
    }

    data_access::HYFeaturesDataProvider provider() {
        return data_access::HYFeaturesDataProvider(features.get(), {
            {"flow",     "Q_OUT", std::nullopt},
            {"storage",  "SOIL",  -9999.0},
            {"strict",   "SOIL",  std::nullopt},
        });
    }

    static CatchmentAggrDataSelector select(const std::string& id, const std::string& name) {
        return CatchmentAggrDataSelector(id, name, 1000, 3600, "m3 s-1");
    }
};

TEST_F(HYFeaturesDataProvider_Test, PublishesVariableNamesInOrder) {
    auto p = provider();
    auto names = p.get_available_variable_names();
    ASSERT_EQ(std::vector<std::string>(names.begin(), names.end()),
              (std::vector<std::string>{"flow", "storage", "strict"}));
}

TEST_F(HYFeaturesDataProvider_Test, PassesRequestToTheSelectedCatchmentUnderItsSourceName) {
    auto p = provider();
    EXPECT_EQ(p.get_value(select("cat-1", "flow"), data_access::MEAN), 1.5);
    EXPECT_EQ(p.get_value(select("cat-2", "flow"), data_access::MEAN), 2.5);

    ASSERT_TRUE(cat_1->last_selector.has_value());
    EXPECT_EQ(cat_1->last_selector->get_id(), "cat-1");
    EXPECT_EQ(cat_1->last_selector->get_variable_name(), "Q_OUT");
    EXPECT_EQ(cat_1->last_selector->get_init_time(), 1000);
    EXPECT_EQ(cat_1->last_selector->get_duration_secs(), 3600);
    EXPECT_EQ(cat_1->last_selector->get_output_units(), "m3 s-1");
}

TEST_F(HYFeaturesDataProvider_Test, GetValuesPassesThrough) {
    auto p = provider();
    EXPECT_EQ(p.get_values(select("cat-1", "storage"), data_access::MEAN), (std::vector<double>{1.5, 1.5}));
    EXPECT_EQ(cat_1->last_selector->get_variable_name(), "SOIL");
}

TEST_F(HYFeaturesDataProvider_Test, MissingVariableYieldsPlaceholder) {
    auto p = provider();
    EXPECT_EQ(p.get_value(select("cat-2", "storage"), data_access::MEAN), -9999.0);
    EXPECT_EQ(p.get_values(select("cat-2", "storage"), data_access::MEAN), (std::vector<double>{-9999.0}));
    EXPECT_FALSE(cat_2->last_selector.has_value());
}

TEST_F(HYFeaturesDataProvider_Test, FormulationWithoutDataIsMissingEveryVariable) {
    auto p = provider();
    EXPECT_EQ(p.get_value(select("cat-3", "storage"), data_access::MEAN), -9999.0);
    EXPECT_THROW(p.get_value(select("cat-3", "flow"), data_access::MEAN), std::runtime_error);
}

TEST_F(HYFeaturesDataProvider_Test, MissingVariableWithoutPlaceholderThrows) {
    auto p = provider();
    EXPECT_THROW(p.get_value(select("cat-2", "strict"), data_access::MEAN), std::runtime_error);
    EXPECT_THROW(p.get_values(select("cat-2", "strict"), data_access::MEAN), std::runtime_error);
}

TEST_F(HYFeaturesDataProvider_Test, UnknownVariableOrCatchmentThrows) {
    auto p = provider();
    EXPECT_THROW(p.get_value(select("cat-1", "Q_OUT"), data_access::MEAN), std::invalid_argument);
    EXPECT_THROW(p.get_value(select("cat-9", "flow"), data_access::MEAN), std::invalid_argument);
}

TEST_F(HYFeaturesDataProvider_Test, RejectsDuplicateNamesAndNullFeatures) {
    EXPECT_THROW(data_access::HYFeaturesDataProvider(features.get(), {{"a", "Q_OUT", std::nullopt},
                                                                      {"a", "SOIL", std::nullopt}}),
                 std::invalid_argument);
    EXPECT_THROW(data_access::HYFeaturesDataProvider(nullptr, {}), std::invalid_argument);
}
