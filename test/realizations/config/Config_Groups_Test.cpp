#include "gtest/gtest.h"

#include "realizations/config/config.hpp"

#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace {

boost::property_tree::ptree parse(const std::string& json)
{
    std::stringstream stream(json);
    boost::property_tree::ptree tree;
    boost::property_tree::json_parser::read_json(stream, tree);
    return tree;
}

const std::string GROUPS = R"({
  "formulation_groups": {
    "multi": [
      {
        "name": "bmi_multi",
        "params": {
          "model_type_name": "multi_model",
          "main_output_variable": "Q_OUT",
          "output_variables": ["Q_OUT", "SNEQV"],
          "modules": [
            {
              "name": "bmi_c",
              "params": {
                "model_type_name": "first",
                "main_output_variable": "Q_OUT",
                "variables_names_map": { "a": "b" }
              }
            }
          ]
        }
      }
    ]
  },
  "forcing_groups": {
    "csv": {
      "path": "./data/forcing/",
      "file_pattern": ".*{{id}}.*.csv",
      "provider": "CsvPerFeature"
    }
  }
})";

struct Groups {
    std::unordered_map<std::string, realization::config::Formulation> formulations;
    std::unordered_map<std::string, realization::config::Forcing> forcings;
};

// Builds the group maps the same way Formulation_Manager::read() does
Groups make_groups()
{
    auto tree = parse(GROUPS);
    Groups groups;
    for (auto& entry : tree.get_child("formulation_groups")) {
        groups.formulations.emplace(entry.first, realization::config::Formulation(entry.second.get_child(".")));
    }
    for (auto& entry : tree.get_child("forcing_groups")) {
        groups.forcings.emplace(entry.first, realization::config::Forcing(entry.second));
    }
    return groups;
}

} // namespace

TEST(Config_Groups_Test, resolves_named_groups)
{
    auto catchment = parse(R"({ "formulations": "multi", "forcing": "csv" })");

    realization::config::Config config;
    {
        Groups groups = make_groups();
        config = realization::config::Config(catchment, groups.formulations, groups.forcings);
    }
    // The groups have been destroyed; the config must hold its own copies

    ASSERT_TRUE(config.has_formulation());
    EXPECT_EQ(config.formulation.type, "bmi_multi");
    EXPECT_EQ(config.formulation.parameters.at("main_output_variable").as_string(), "Q_OUT");

    auto outputs = config.formulation.parameters.at("output_variables").as_string_vector();
    ASSERT_EQ(outputs.size(), 2);
    EXPECT_EQ(outputs[0], "Q_OUT");
    EXPECT_EQ(outputs[1], "SNEQV");

    ASSERT_EQ(config.formulation.parameters.at("modules").as_list().size(), 1);
    ASSERT_EQ(config.formulation.nested.size(), 1);
    const auto& nested = config.formulation.nested[0];
    EXPECT_EQ(nested.type, "bmi_c");
    EXPECT_EQ(nested.parameters.at("model_type_name").as_string(), "first");
    EXPECT_EQ(nested.parameters.at("variables_names_map").get_values().at("a").as_string(), "b");

    EXPECT_EQ(config.forcing.parameters.at("path").as_string(), "./data/forcing/");
    EXPECT_EQ(config.forcing.parameters.at("provider").as_string(), "CsvPerFeature");
    EXPECT_EQ(config.forcing.parameters.at("file_pattern").as_string(), ".*{{id}}.*.csv");
}

TEST(Config_Groups_Test, clones_are_independent)
{
    Groups groups = make_groups();
    auto catchment = parse(R"({ "formulations": "multi", "forcing": "csv" })");

    realization::config::Config first(catchment, groups.formulations, groups.forcings);
    realization::config::Config second(catchment, groups.formulations, groups.forcings);

    first.formulation.parameters.at("model_type_name") = geojson::JSONProperty("model_type_name", "changed");
    first.forcing.parameters.erase("provider");

    EXPECT_EQ(second.formulation.parameters.at("model_type_name").as_string(), "multi_model");
    EXPECT_EQ(groups.formulations.at("multi").parameters.at("model_type_name").as_string(), "multi_model");
    EXPECT_TRUE(second.forcing.has_key("provider"));
    EXPECT_TRUE(groups.forcings.at("csv").has_key("provider"));
}

TEST(Config_Groups_Test, inline_definitions_take_precedence)
{
    Groups groups = make_groups();
    auto catchment = parse(R"({
      "formulations": [ { "name": "bmi_c", "params": { "model_type_name": "inline" } } ],
      "forcing": { "path": "./inline/", "provider": "CsvPerFeature" }
    })");

    realization::config::Config config(catchment, groups.formulations, groups.forcings);

    EXPECT_EQ(config.formulation.type, "bmi_c");
    EXPECT_EQ(config.formulation.parameters.at("model_type_name").as_string(), "inline");
    EXPECT_EQ(config.forcing.parameters.at("path").as_string(), "./inline/");
}

TEST(Config_Groups_Test, group_names_without_groups_leave_config_empty)
{
    auto catchment = parse(R"({ "formulations": "multi", "forcing": "csv" })");

    realization::config::Config config(catchment);

    EXPECT_FALSE(config.has_formulation());
    EXPECT_TRUE(config.forcing.parameters.empty());
}

TEST(Config_Groups_Test, unknown_group_names_are_rejected)
{
    Groups groups = make_groups();

    auto bad_formulation = parse(R"({ "formulations": "missing", "forcing": "csv" })");
    EXPECT_THROW(realization::config::Config(bad_formulation, groups.formulations, groups.forcings),
                 std::runtime_error);

    auto bad_forcing = parse(R"({ "formulations": "multi", "forcing": "missing" })");
    EXPECT_THROW(realization::config::Config(bad_forcing, groups.formulations, groups.forcings),
                 std::runtime_error);
}
