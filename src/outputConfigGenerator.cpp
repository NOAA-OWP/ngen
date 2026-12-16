/**
 * Generate a realization's output configuration, writing every variable its catchment formulations can provide to
 * NetCDF catchment output.
 *
 * The formulations are constructed and initialized as for a run, then asked what output variables their BMI models
 * make available, and in what units. The result is printed as JSON holding an "output" block to copy into the
 * realization configuration.
 */

#include <NGenConfig.h>

#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

#include <boost/algorithm/string/replace.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include "Formulation_Manager.hpp"
#include "HydrofabricReaderFactory.hpp"
#include "realizations/Formulation_Setup.hpp"
#include "realizations/config/catchment_output_discovery.hpp"
#include "utilities/JSON_Reader.hpp"
#include "utilities/subset_ids.hpp"
#if NGEN_WITH_PYTHON
#include "python/InterpreterUtil.hpp"
#endif

namespace {

    void usage(const char* program)
    {
        std::cerr << "Usage: " << program
                  << " <catchment_data_path> <catchment subset ids> <nexus_data_path> <nexus subset ids>"
                     " <realization_config_path> <output_json_path>\n"
                     "\n"
                     "The first five arguments are as for ngen. Use \"all\" for no subset. The output block is\n"
                     "written to <output_json_path>, or to standard output for \"-\", which models may also\n"
                     "print to.\n";
    }

    /**
     * The realization's output block, with catchment output written as NetCDF holding every variable the
     * formulations of @p catchments can provide.
     */
    boost::property_tree::ptree generate(const std::string& catchment_data_path,
                                         const std::string& catchment_subset_ids,
                                         const std::string& nexus_data_path,
                                         const boost::property_tree::ptree& realization_config)
    {
        auto hydrofabric = ngen::hydrofabric::make_hydrofabric_reader(catchment_data_path, nexus_data_path);
        geojson::GeoJSON catchments =
            hydrofabric->read_divides(utils::parse_subset_ids(catchment_subset_ids.c_str()));

        realization::join_auxiliary_attributes(
            realization_config, *catchments, catchment_data_path,
            hydrofabric->version() != ngen::hydrofabric::HydrofabricVersion::V1_GEOJSON);

        auto setup = realization::set_up_formulations(realization_config, catchments);

        auto variables = realization::config::catchment_output_variables(
            realization::config::available_catchment_output_fields(*setup.manager));
        setup.manager->finalize();

        boost::property_tree::ptree existing_output;
        if (auto output = realization_config.get_child_optional(realization::config::OUTPUT_CONFIG_KEY)) {
            existing_output = *output;
        }
        // Keep a file name already configured for NetCDF catchment output
        std::string file_name = existing_output.get<std::string>(
            "catchment.file_name", realization::config::CatchmentNetcdfOutput::DEFAULT_FILE_NAME);

        return realization::config::output_config_tree(
            existing_output, realization::config::CatchmentNetcdfOutput(file_name, std::move(variables)));
    }
}

int main(int argc, char* argv[])
{
    if (argc != 7) {
        usage(argv[0]);
        return 1;
    }
    const std::string output_path = argv[6];

    try {
#if NGEN_WITH_PYTHON
        // Held while formulations exist, which Python models may need
        auto interpreter = utils::ngenPy::InterpreterUtil::getInstance();
#endif
        boost::property_tree::ptree realization_config = ptree_from_json_file(argv[5]);

        boost::property_tree::ptree document;
        document.put_child(realization::config::OUTPUT_CONFIG_KEY,
                           generate(argv[1], argv[2], argv[3], realization_config));

        std::ostringstream json;
        boost::property_tree::json_parser::write_json(json, document);
        // The writer escapes every '/' as "\/"; unescaping all of them leaves the same JSON, easier to read
        const std::string text = boost::replace_all_copy(json.str(), "\\/", "/");

        if (output_path == "-") {
            std::cout << text;
        } else {
            std::ofstream out(output_path);
            if (!out) {
                throw std::runtime_error("Could not open '" + output_path + "' for writing.");
            }
            out << text;
            std::cerr << "Wrote output configuration to '" << output_path << "'." << std::endl;
        }
    }
    catch (const std::exception& e) {
        std::cerr << "ERROR: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
