#include <gtest/gtest.h>

#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "UnitsHelper.hpp"
#include "realizations/config/catchment_output_discovery.hpp"

using realization::config::CatchmentNetcdfOutput;
using realization::config::CatchmentOutputFields;
using realization::config::CatchmentOutputVariable;
using realization::config::catchment_output_variables;
using realization::config::output_config_tree;

namespace {
    utils::OutputField field(const std::string& name, std::optional<std::string> units) {
        return utils::OutputField("bmi_" + name, name, std::move(units));
    }
}

class CatchmentOutputDiscovery_Test : public ::testing::Test {
  protected:
    void SetUp() override { init_unit_system(); }
};

TEST_F(CatchmentOutputDiscovery_Test, OneVariablePerNameInFirstSeenOrder) {
    auto variables = catchment_output_variables({
        {"cat-1", {field("Q_OUT", "m"), field("SOIL", "m")}},
        {"cat-2", {field("SOIL", "mm"), field("Q_OUT", "m")}},
    });
    ASSERT_EQ(variables.size(), 2u);
    EXPECT_EQ(variables[0].name, "Q_OUT");
    EXPECT_EQ(variables[0].source, "Q_OUT");
    EXPECT_EQ(variables[0].units, "m");
    EXPECT_FALSE(variables[0].placeholder_if_missing.has_value());
    // Convertible units are fine; the first seen are written
    EXPECT_EQ(variables[1].name, "SOIL");
    EXPECT_EQ(variables[1].units, "m");
    EXPECT_FALSE(variables[1].placeholder_if_missing.has_value());
}

TEST_F(CatchmentOutputDiscovery_Test, VariablesSomeCatchmentsLackAreFilledWithNaN) {
    auto variables = catchment_output_variables({
        {"cat-1", {field("Q_OUT", "m"), field("SNOW", "m")}},
        {"cat-2", {field("Q_OUT", "m")}},
        {"cat-3", {}},
    });
    ASSERT_EQ(variables.size(), 2u);
    ASSERT_TRUE(variables[0].placeholder_if_missing.has_value());
    EXPECT_TRUE(std::isnan(*variables[0].placeholder_if_missing));
    ASSERT_TRUE(variables[1].placeholder_if_missing.has_value());
}

TEST_F(CatchmentOutputDiscovery_Test, DimensionlessUnitsArePinnedToOneSpelling) {
    auto variables = catchment_output_variables({
        {"cat-1", {field("frac", "-"), field("pct", "%")}},
        {"cat-2", {field("frac", "none"), field("pct", "%")}},
    });
    EXPECT_EQ(variables[0].units, "1");
    // Only spellings of no units are respelled: a percentage stays a percentage
    EXPECT_EQ(variables[1].units, "%");
}

TEST_F(CatchmentOutputDiscovery_Test, InconvertibleOrMissingUnitsAreAllReported) {
    try {
        catchment_output_variables({
            {"cat-1", {field("Q_OUT", "m"), field("RATE", "m s-1"), field("ODD", std::nullopt)}},
            {"cat-2", {field("Q_OUT", "kg"), field("RATE", "mm h-1")}},
        });
        FAIL() << "expected inconsistent units to throw";
    } catch (const std::runtime_error& e) {
        std::string message = e.what();
        EXPECT_NE(message.find("'Q_OUT' is in 'm' for cat-1 but in 'kg' for cat-2"), std::string::npos) << message;
        EXPECT_NE(message.find("'ODD' has no units reported by cat-1"), std::string::npos) << message;
        EXPECT_EQ(message.find("RATE"), std::string::npos) << message;
    }
}

TEST_F(CatchmentOutputDiscovery_Test, OutputTreeKeepsOtherSettingsAndReplacesCatchment) {
    boost::property_tree::ptree existing;
    existing.put("root", "/out/");
    existing.put("nexus.format", "netcdf");
    existing.put("catchment.grouping", "per_formulation");

    auto tree = output_config_tree(existing, CatchmentNetcdfOutput("c.nc", {CatchmentOutputVariable("a", "a", "m")}));
    EXPECT_EQ(tree.get<std::string>("root"), "/out/");
    EXPECT_EQ(tree.get<std::string>("nexus.format"), "netcdf");
    EXPECT_FALSE(tree.get_optional<std::string>("catchment.grouping").has_value());
    EXPECT_EQ(tree.get<std::string>("catchment.format"), "netcdf");
    EXPECT_EQ(tree.get_child("catchment.variables").size(), 1u);
}
