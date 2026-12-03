#ifdef ROUTING_PYBIND_TESTS_ACTIVE
#include "gtest/gtest.h"
#include "Routing_Py_Adapter.hpp"
#include "FileChecker.h"
#include <string>
#include <pybind11/embed.h>
#include <pybind11/stl.h>

#ifdef NGEN_WITH_NETCDF
#include "PerFormulationNexusOutputMgr.hpp"
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <vector>
#endif // NGEN_WITH_NETCDF

namespace py = pybind11;

class RoutingPyBindTest : public ::testing::Test {
private:
  static std::shared_ptr<utils::ngenPy::InterpreterUtil> interpreter;

protected:

    RoutingPyBindTest() {

    }

    ~RoutingPyBindTest() override {

    }

    /**
     * Find a routing test config file under ``test/data/routing``, relative to the working directory or its parents.
     *
     * @param file_name The config file's name.
     * @return The first readable path, or an empty string if none is found.
     */
    static std::string find_config(const std::string& file_name) {
        return utils::FileChecker::find_first_readable({
            "./test/data/routing/" + file_name,
            "../test/data/routing/" + file_name,
            "../../test/data/routing/" + file_name
        });
    }
};
//Make sure the interpreter is instantiated and lives throughout the test class
std::shared_ptr<utils::ngenPy::InterpreterUtil> RoutingPyBindTest::interpreter = utils::ngenPy::InterpreterUtil::getInstance();

TEST_F(RoutingPyBindTest, TestRoutingPyBind)
{

  //Use below if calling constructor that includes nexus values
  //std::vector<double> nexus_values_vec{1.1, 2.2, 3.3, 4.4, 5.5};

  //SET THESE AS INPUTS
  std::string t_route_config_file_with_path = find_config("ngen_routing_config_unit_test.yaml");
  //Note: Currently, delta_time is set in the t-route yaml configuration file, and the
  //number_of_timesteps is determined from the total number of nexus outputs in t-rout
  //It is recommended to still pass these values to the routing_py_adapter object in
  //case a future implmentation needs these two values from the ngen framework.
  int number_of_timesteps = 10;
  int delta_time = 3600;

  routing_py_adapter::Routing_Py_Adapter routing_py_adapter(t_route_config_file_with_path);
  routing_py_adapter.route(number_of_timesteps, delta_time);

  ASSERT_TRUE(true);

}

#ifdef NGEN_WITH_NETCDF
namespace {
    /** One ngen ``nex-*_output.csv`` file: timestamps and flows by time step. */
    struct NexusCsvSeries {
        std::vector<std::string> time_stamps;
        std::vector<double> flows;
    };

    /**
     * Read an ngen ``nex-*_output.csv`` file (lines of ``<index>, <YYYY-mm-dd HH:MM:SS>, <flow>``).
     *
     * @param path The file's path.
     * @return The file's timestamps and flows.
     */
    NexusCsvSeries read_nexus_csv(const std::filesystem::path& path) {
        NexusCsvSeries series;
        std::ifstream in(path);
        std::string line;
        while (std::getline(in, line)) {
            std::stringstream fields(line);
            std::string index, time_stamp, flow;
            std::getline(fields, index, ',');
            std::getline(fields, time_stamp, ',');
            std::getline(fields, flow, ',');
            series.time_stamps.push_back(time_stamp.substr(time_stamp.find_first_not_of(' ')));
            series.flows.push_back(std::stod(flow));
        }
        return series;
    }

    /**
     * Convert a ``YYYY-mm-dd HH:MM:SS`` UTC timestamp to seconds since the epoch.
     *
     * @param time_stamp The timestamp.
     * @return Seconds since 1970-01-01 00:00:00 UTC.
     */
    time_t to_epoch_seconds(const std::string& time_stamp) {
        std::tm tm = {};
        std::istringstream(time_stamp) >> std::get_time(&tm, "%Y-%m-%d %H:%M:%S");
        return timegm(&tm);
    }

    /**
     * Read routed flows from the single t-route stream output CSV file in a directory.
     *
     * @param dir The stream output directory.
     * @return Flow keyed by ``<featureID>,<current_time>``.
     */
    std::map<std::string, double> read_stream_output_flows(const std::filesystem::path& dir) {
        std::vector<std::filesystem::path> files;
        for (const auto& entry : std::filesystem::directory_iterator(dir)) {
            if (entry.path().extension() == ".csv") {
                files.push_back(entry.path());
            }
        }
        EXPECT_EQ(files.size(), 1) << "expected one stream output CSV file in " << dir;
        std::map<std::string, double> flows;
        if (files.empty()) {
            return flows;
        }
        std::ifstream in(files[0]);
        std::string line;
        std::getline(in, line); // featureID,Type,current_time,flow,velocity,depth,nudge
        while (std::getline(in, line)) {
            std::stringstream fields(line);
            std::string feature_id, type, current_time, flow;
            std::getline(fields, feature_id, ',');
            std::getline(fields, type, ',');
            std::getline(fields, current_time, ',');
            std::getline(fields, flow, ',');
            flows[feature_id + "," + current_time] = std::stod(flow);
        }
        return flows;
    }

    /**
     * Run t-route with a config file, after emptying its stream output directory.
     *
     * @param config_path The t-route config file.
     * @param stream_output_dir The config's stream output directory.
     */
    void route_with_config(const std::string& config_path, const std::filesystem::path& stream_output_dir) {
        std::filesystem::remove_all(stream_output_dir);
        std::filesystem::create_directories(stream_output_dir);
        routing_py_adapter::Routing_Py_Adapter adapter(config_path);
        adapter.route(10, 3600);
    }
}

/**
 * Route lateral inflow read from ngen's shared nexus output NetCDF file.
 *
 * The NetCDF file is written here with ngen's PerFormulationNexusOutputMgr from the same nex-*_output.csv data the CSV
 * test uses, so this checks that t-route reads the file ngen writes.  The routed flows must match a run on the CSV
 * files, and must not all be zero (as they would be if t-route matched none of the file's nexus ids).
 */
TEST_F(RoutingPyBindTest, TestRoutingPyBindNetCDF)
{
    std::string csv_config = find_config("ngen_routing_config_unit_test.yaml");
    std::string nc_config = find_config("ngen_routing_config_unit_test_netcdf.yaml");
    ASSERT_FALSE(csv_config.empty());
    ASSERT_FALSE(nc_config.empty());
    std::filesystem::path data_dir = std::filesystem::path(csv_config).parent_path();

    // Read the nexus CSV forcing files
    std::vector<std::string> nexus_ids;
    std::vector<NexusCsvSeries> series;
    for (const auto& entry : std::filesystem::directory_iterator(data_dir)) {
        std::string name = entry.path().filename().string();
        if (name.rfind("nex-", 0) == 0 && name.size() > 11 && name.substr(name.size() - 11) == "_output.csv") {
            nexus_ids.push_back(name.substr(0, name.size() - 11));
        }
    }
    std::sort(nexus_ids.begin(), nexus_ids.end());
    ASSERT_FALSE(nexus_ids.empty());
    for (const auto& id : nexus_ids) {
        series.push_back(read_nexus_csv(data_dir / (id + "_output.csv")));
        ASSERT_EQ(series.back().time_stamps, series.front().time_stamps);
    }
    const size_t num_steps = series.front().flows.size();

    // Write them to ngen's nexus NetCDF output file
    std::filesystem::path nc_dir = data_dir / "netcdf_forcing";
    std::filesystem::remove_all(nc_dir);
    {
        utils::PerFormulationNexusOutputMgr mgr_impl(nexus_ids, nullptr, nc_dir.string(), num_steps);
        utils::NexusOutputsMgr& mgr = mgr_impl;
        for (size_t t = 0; t < num_steps; ++t) {
            const std::string& time_stamp = series.front().time_stamps[t];
            auto step_output = mgr.prepare_for_step(
                utils::time_marker(t, to_epoch_seconds(time_stamp), time_stamp));
            for (size_t n = 0; n < nexus_ids.size(); ++n) {
                step_output->receive_data_entry(nexus_ids[n], series[n].flows[t]);
            }
            mgr.commit_writes();
        }
        mgr.close();
    }
    ASSERT_TRUE(std::filesystem::exists(nc_dir / "formulation_default_nexuses.nc"));

    // Route with each forcing source and compare
    std::filesystem::path csv_out = data_dir / "output" / "csv";
    std::filesystem::path nc_out = data_dir / "output" / "netcdf";
    route_with_config(csv_config, csv_out);
    route_with_config(nc_config, nc_out);

    std::map<std::string, double> csv_flows = read_stream_output_flows(csv_out);
    std::map<std::string, double> nc_flows = read_stream_output_flows(nc_out);
    ASSERT_FALSE(nc_flows.empty());
    ASSERT_EQ(nc_flows.size(), csv_flows.size());
    double total_flow = 0.0;
    for (const auto& [key, flow] : nc_flows) {
        ASSERT_EQ(csv_flows.count(key), 1) << key;
        EXPECT_NEAR(flow, csv_flows.at(key), 1e-6) << key;
        total_flow += flow;
    }
    EXPECT_GT(total_flow, 0.0);
}
#endif // NGEN_WITH_NETCDF

#endif  // ROUTING_PYBIND_TESTS_ACTIVE
