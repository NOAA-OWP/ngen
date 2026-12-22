#include <gtest/gtest.h>

#include <cmath>
#include <sstream>
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>

#include "realizations/config/output.hpp"

using realization::config::Output;
using realization::config::OutputDomain;
using realization::config::OutputFormat;
using realization::config::OutputGrouping;
using realization::config::rank_output_root;

namespace {
    boost::property_tree::ptree parse(const std::string& json) {
        boost::property_tree::ptree tree;
        std::stringstream ss(json);
        boost::property_tree::json_parser::read_json(ss, tree);
        return tree;
    }
}

// Defaults when no output settings are present at all.
TEST(Output_Config_Test, DefaultsWhenAbsent)
{
    auto out = Output::from_realization(parse(R"({"time": {}})"));
    EXPECT_FALSE(out.from_legacy_keys);
    EXPECT_EQ(out.root, "./");   // an unset root resolves to "./"
    EXPECT_TRUE(out.catchment.enable);
    EXPECT_TRUE(out.nexus.enable);
    EXPECT_EQ(out.catchment.format, OutputFormat::csv);
    EXPECT_EQ(out.nexus.format, OutputFormat::csv);
    EXPECT_EQ(out.catchment.grouping, OutputGrouping::per_feature);
    EXPECT_EQ(out.nexus.grouping, OutputGrouping::per_feature);
    EXPECT_FALSE(out.catchment.rank_subdir);   // rank subdirectories are opt-in
    EXPECT_FALSE(out.nexus.rank_subdir);
}

// The modern "output" block is parsed across both domains, including grouping and rank_subdir.
TEST(Output_Config_Test, ParsesModernBlock)
{
    const std::string json = R"({
        "output": {
            "root": "/tmp/out/",
            "catchment": { "enable": false, "format": "csv", "grouping": "per_formulation", "rank_subdir": true },
            "nexus":     { "enable": true,  "format": "netcdf", "grouping": "per_feature" }
        }
    })";
    auto out = Output::from_realization(parse(json));
    EXPECT_FALSE(out.from_legacy_keys);
    EXPECT_EQ(out.root, "/tmp/out/");
    EXPECT_FALSE(out.catchment.enable);
    EXPECT_EQ(out.catchment.grouping, OutputGrouping::per_formulation);
    EXPECT_TRUE(out.catchment.rank_subdir);
    EXPECT_TRUE(out.nexus.enable);
    EXPECT_EQ(out.nexus.format, OutputFormat::netcdf);
    EXPECT_EQ(out.nexus.grouping, OutputGrouping::per_feature);
    EXPECT_FALSE(out.nexus.rank_subdir);
}

// Precision: DEFAULT_PRECISION when unset; an explicit value in the modern block is parsed.
TEST(Output_Config_Test, PrecisionDefaultsAndParses)
{
    Output defaulted = Output::from_realization(parse(R"({"time": {}})"));
    EXPECT_EQ(defaulted.precision, Output::DEFAULT_PRECISION);

    Output configured_a = Output::from_realization(parse(R"({"output": {"precision": 4}})"));
    EXPECT_EQ(configured_a.precision, 4);

    Output configured_b = Output::from_realization(parse(R"({"output": {"precision": 12}})"));
    EXPECT_EQ(configured_b.precision, 12);
}

// Legacy top-level keys map onto the new structure and flag deprecation.
TEST(Output_Config_Test, LegacyKeysMapped)
{
    const std::string json = R"({
        "output_root": "./legacy_dir",
        "disable_catchment_output": true,
        "per_formulation_nexus_files": true
    })";
    auto out = Output::from_realization(parse(json));
    EXPECT_TRUE(out.from_legacy_keys);
    EXPECT_EQ(out.root, "./legacy_dir/");                // resolved: normalized to a trailing slash
    EXPECT_FALSE(out.catchment.enable);                  // disable_catchment_output: true
    EXPECT_EQ(out.nexus.format, OutputFormat::netcdf);   // per_formulation_nexus_files: true
}

// Legacy disable_catchment_output=false explicitly keeps catchment output enabled.
TEST(Output_Config_Test, LegacyDisableCatchmentFalseKeepsEnabled)
{
    auto out = Output::from_realization(parse(R"({ "disable_catchment_output": false })"));
    EXPECT_TRUE(out.from_legacy_keys);
    EXPECT_TRUE(out.catchment.enable);
}

// The modern block takes precedence; legacy keys are ignored when it is present.
TEST(Output_Config_Test, ModernBlockWinsOverLegacy)
{
    const std::string json = R"({
        "output_root": "./legacy_dir",
        "disable_catchment_output": true,
        "output": { "root": "./modern_dir" }
    })";
    auto out = Output::from_realization(parse(json));
    EXPECT_FALSE(out.from_legacy_keys);
    EXPECT_EQ(out.root, "./modern_dir/");   // resolved: normalized to a trailing slash
    EXPECT_TRUE(out.catchment.enable);   // legacy disable ignored
}

// Invalid enum values are rejected with a clear error.
TEST(Output_Config_Test, InvalidValuesThrow)
{
    EXPECT_THROW(Output::from_realization(parse(R"({"output":{"nexus":{"format":"parquet"}}})")),
                 std::runtime_error);
    EXPECT_THROW(Output::from_realization(parse(R"({"output":{"catchment":{"grouping":"per_node"}}})")),
                 std::runtime_error);
}

// rank_output_root: serial runs are never rank-partitioned, regardless of settings.
TEST(Output_Config_Test, RankRootUnchangedInSerial)
{
    OutputDomain d;
    d.rank_subdir = true;
    d.grouping = OutputGrouping::per_formulation;
    EXPECT_EQ(rank_output_root("/out/", d, /*rank*/0, /*num_procs*/1), "/out/");
}

// rank_output_root: per_feature only nests under rank_<N>/ when rank_subdir is set (MPI).
TEST(Output_Config_Test, RankRootPerFeatureHonorsFlag)
{
    OutputDomain d;   // per_feature, rank_subdir defaults false
    EXPECT_EQ(rank_output_root("/out/", d, 3, 4), "/out/");
    d.rank_subdir = true;
    EXPECT_EQ(rank_output_root("/out/", d, 3, 4), "/out/rank_3/");
}

// rank_output_root: per_formulation forces rank_<N>/ under MPI even with rank_subdir off,
// so ranks never collide on a shared aggregated file.
TEST(Output_Config_Test, RankRootPerFormulationForcesSubdir)
{
    OutputDomain d;
    d.grouping = OutputGrouping::per_formulation;
    d.rank_subdir = false;
    EXPECT_EQ(rank_output_root("/out/", d, 2, 8), "/out/rank_2/");
}

// The netcdf catchment format carries its file name and variables, with their sources, units and missing policies.
TEST(Output_Config_Test, ParsesCatchmentNetcdf)
{
    const std::string json = R"({
        "output": {
            "catchment": {
                "format": "netcdf",
                "file_name": "cats_{{layer}}.nc",
                "variables": [
                    { "name": "Q_OUT", "units": "m3 s-1" },
                    { "name": "storage", "source": "SOIL_STORAGE", "units": "1", "if_missing": -9999.0 },
                    { "name": "strict", "units": "m", "if_missing": "error" },
                    { "name": "layer_3", "source": "SMC", "units": "1", "array_element": 2 }
                ]
            }
        }
    })";
    auto out = Output::from_realization(parse(json));
    EXPECT_EQ(out.catchment.format, OutputFormat::netcdf);
    ASSERT_TRUE(out.catchment_netcdf.has_value());
    const auto& nc = *out.catchment_netcdf;
    EXPECT_TRUE(nc.names_layer());
    EXPECT_EQ(nc.file_name_for_layer(0), "cats_0.nc");
    ASSERT_EQ(nc.variables.size(), 4u);
    EXPECT_EQ(nc.variables[0].name, "Q_OUT");
    EXPECT_EQ(nc.variables[0].source, "Q_OUT");
    EXPECT_EQ(nc.variables[0].units, "m3 s-1");
    EXPECT_FALSE(nc.variables[0].placeholder_if_missing.has_value());
    EXPECT_EQ(nc.variables[1].source, "SOIL_STORAGE");
    EXPECT_EQ(nc.variables[1].units, "1");
    EXPECT_EQ(nc.variables[1].placeholder_if_missing, -9999.0);
    EXPECT_FALSE(nc.variables[2].placeholder_if_missing.has_value());
    EXPECT_EQ(nc.variables[2].array_element, 0);
    EXPECT_EQ(nc.variables[3].source, "SMC");
    EXPECT_EQ(nc.variables[3].array_element, 2);
}

TEST(Output_Config_Test, CatchmentNetcdfDefaultsAndAbsence)
{
    auto out = Output::from_realization(parse(
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"Q_OUT","units":"m"}]}}})"));
    ASSERT_TRUE(out.catchment_netcdf.has_value());
    EXPECT_EQ(out.catchment_netcdf->file_name, "catchment_output.nc");
    EXPECT_FALSE(out.catchment_netcdf->names_layer());

    EXPECT_FALSE(Output::from_realization(parse(R"({"output":{"catchment":{"format":"csv"}}})"))
                     .catchment_netcdf.has_value());
}

TEST(Output_Config_Test, InvalidCatchmentNetcdfThrows)
{
    const std::vector<std::string> invalid = {
        R"({"output":{"catchment":{"format":"netcdf"}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"units":"m"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"m"},{"name":"a","units":"m"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"m","if_missing":"zero"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"m","if_missing":"1x"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","grouping":"per_feature","variables":[{"name":"a","units":"m"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","rank_subdir":true,"variables":[{"name":"a","units":"m"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":""}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"none"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"-"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"dimensionless"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"m","array_element":-1}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"m","array_element":1.5}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"m","array_element":"last"}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"m","array_element":""}]}}})",
        R"({"output":{"catchment":{"format":"netcdf","variables":[{"name":"a","units":"m","array_element":[0, 1]}]}}})",
    };
    for (const auto& json : invalid) {
        EXPECT_THROW(Output::from_realization(parse(json)), std::runtime_error) << json;
    }
}

// Serializing NetCDF catchment settings yields a tree that parses back to the same settings.
TEST(Output_Config_Test, CatchmentNetcdfRoundTrips)
{
    using realization::config::CatchmentNetcdfOutput;
    using realization::config::CatchmentOutputVariable;
    CatchmentNetcdfOutput original("cats_{{layer}}.nc", {
        CatchmentOutputVariable("Q_OUT", "Q_OUT", "m"),
        CatchmentOutputVariable("storage", "SOIL_STORAGE", "1", -9999.0),
        CatchmentOutputVariable("partial", "partial", "m s-1", std::nan("")),
        CatchmentOutputVariable("layer_3", "SMC", "1", std::nullopt, 2),
    });
    boost::property_tree::ptree output;
    output.put_child("catchment", original.to_tree());
    boost::property_tree::ptree realization;
    realization.put_child("output", output);

    // Through JSON text, as the tree would be shared
    std::stringstream json;
    boost::property_tree::json_parser::write_json(json, realization);
    auto out = Output::from_realization(parse(json.str()));

    ASSERT_TRUE(out.catchment_netcdf.has_value());
    EXPECT_EQ(out.catchment.format, OutputFormat::netcdf);
    const auto& parsed = *out.catchment_netcdf;
    EXPECT_EQ(parsed.file_name, original.file_name);
    ASSERT_EQ(parsed.variables.size(), 4u);
    for (size_t i = 0; i < 4; ++i) {
        EXPECT_EQ(parsed.variables[i].name, original.variables[i].name);
        EXPECT_EQ(parsed.variables[i].source, original.variables[i].source);
        EXPECT_EQ(parsed.variables[i].units, original.variables[i].units);
        EXPECT_EQ(parsed.variables[i].array_element, original.variables[i].array_element);
    }
    EXPECT_FALSE(parsed.variables[0].placeholder_if_missing.has_value());
    EXPECT_EQ(parsed.variables[1].placeholder_if_missing, -9999.0);
    ASSERT_TRUE(parsed.variables[2].placeholder_if_missing.has_value());
    EXPECT_TRUE(std::isnan(*parsed.variables[2].placeholder_if_missing));
    // The default source and array element are left out
    EXPECT_FALSE(original.variables[0].to_tree().get_optional<std::string>("source").has_value());
    EXPECT_FALSE(original.variables[0].to_tree().get_optional<int>("array_element").has_value());
}
