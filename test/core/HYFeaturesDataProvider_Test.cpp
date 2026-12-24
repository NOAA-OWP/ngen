#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "gtest/gtest.h"

#include "HYFeaturesDataProvider.hpp"
#include "HY_Features_Test_Helpers.hpp"

using hy_features_test::Plain_Formulation;
using hy_features_test::Providing_Formulation;

class HYFeaturesDataProvider_Test : public ::testing::Test {
  protected:
    std::shared_ptr<Providing_Formulation> cat_1;
    std::shared_ptr<Providing_Formulation> cat_2;
    std::unique_ptr<hy_features::HY_Features> features;

    /** cat-1 provides Q_OUT and SOIL; cat-2 provides only Q_OUT; cat-3's formulation provides no data. */
    void SetUp() override {
        cat_1 = std::make_shared<Providing_Formulation>("cat-1", std::vector<std::string>{"Q_OUT", "SOIL"}, 1.5);
        cat_2 = std::make_shared<Providing_Formulation>("cat-2", std::vector<std::string>{"Q_OUT"}, 2.5);
        features = hy_features_test::make_features({cat_1, cat_2, std::make_shared<Plain_Formulation>("cat-3")});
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

TEST_F(HYFeaturesDataProvider_Test, PassesArrayElementToTheSource) {
    auto p = provider();
    p.get_value(select("cat-1", "flow"), data_access::MEAN);
    EXPECT_EQ(cat_1->last_selector->get_array_element(), 0);
    p.get_value(CatchmentAggrDataSelector("cat-1", "flow", 1000, 3600, "m3 s-1", 3), data_access::MEAN);
    EXPECT_EQ(cat_1->last_selector->get_array_element(), 3);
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
