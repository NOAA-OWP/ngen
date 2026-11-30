#include <algorithm>
#include <iostream>
#include <fstream>
#include <string>
#include <optional>
#include <vector>
#include <unordered_map>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>

#include <span>

#include "realizations/catchment/Formulation_Manager.hpp"
#include <Formulation.hpp>
#include <HY_Features.hpp>

#include <HydrofabricReaderFactory.hpp>

#include "NGenConfig.h"

#include <FileChecker.h>
#include <boost/algorithm/string.hpp>

#include <NgenSimulation.hpp>

#ifdef WRITE_PID_FILE_FOR_GDB_SERVER
#include <unistd.h>
#endif // WRITE_PID_FILE_FOR_GDB_SERVER

#if NGEN_WITH_PYTHON
#include <pybind11/embed.h>
#include <pybind11/pybind11.h>
#include "python/InterpreterUtil.hpp"
#endif // NGEN_WITH_PYTHON
#include "utilities/Logger.hpp"
    
#if NGEN_WITH_ROUTING
#include "routing/Routing_Py_Adapter.hpp"
#endif // NGEN_WITH_ROUTING

#if NGEN_WITH_MPI

// No longer supported, but still recognized so that it can be ignored with a warning
#ifndef MPI_HF_SUB_CLI_FLAG
#define MPI_HF_SUB_CLI_FLAG "--subdivided-hydrofabric"
#endif

// Given in place of a partition file path, partition automatically during initialization
#ifndef AUTOMATIC_PARTITION_ARG
#define AUTOMATIC_PARTITION_ARG "--auto-partition"
#endif

#include <mpi.h>
#include "partitioning/Partition_Automatic.hpp"

#endif // NGEN_WITH_MPI

#include <Layer.hpp>
#include <SurfaceLayer.hpp>
#include <DomainLayer.hpp>
#include <set>

#include "utilities/logging_utils.h"
#include "utilities/output/NexusOutputsMgr.hpp"
#include "utilities/output/PerNexusCsvOutputMgr.hpp"
#include "utilities/output/PerRunoffNexusOutputMgr.hpp"
#include "utilities/output/CatchmentOutputsMgr.hpp"
#include "realizations/config/catchment_output.hpp"
#include "realizations/config/auxiliary_attributes.hpp"
#if NGEN_WITH_SQLITE
#include <attribute_join.hpp>
#endif
#if NGEN_WITH_NETCDF
#include "utilities/output/PerFormulationNexusOutputMgr.hpp"
#endif

#include "utilities/JSON_Reader.hpp"

#include <mediator/UnitsHelper.hpp>

/**
 * Print the build and runtime configuration summaries, for `ngen --info`.
 *
 * @param out Where to print them
 * @param mpi_num_procs The number of MPI processes (1 without MPI)
 * @param mpi_rank This process's MPI rank (0 without MPI)
 */
void ngen::exec_info::runtime_summary(std::ostream& out, int mpi_num_procs, int mpi_rank) noexcept
{
    // Collect the summaries to print them in one piece
    std::ostringstream stream;
    stream << build_summary;

    stream << "Runtime configuration summary:\n";

#if NGEN_WITH_PYTHON // -------------------------------------------------------
    { // START RAII
        const auto python_venv = std::getenv("VIRTUAL_ENV") == nullptr ? "<none>" : std::getenv("VIRTUAL_ENV");
        stream << "  Python:\n"
               << "    Virtual Env: " << python_venv << "\n";

        // Hold the interpreter through InterpreterUtil rather than a separate
        // py::scoped_interpreter, to show the paths InterpreterUtil sets up
        std::shared_ptr<utils::ngenPy::InterpreterUtil> interp;
        try {
            interp = utils::ngenPy::InterpreterUtil::getInstance();
        } catch (std::exception const& e) {
            stream << "    Error starting the interpreter: " << e.what() << "\n";
        }
        if (interp) {
            // What's being gathered, to say in reporting a failure in place of the rest of the Python summary, rather
            // than letting the exception escape this noexcept function. Each part is gathered before it's printed, so
            // that a failure doesn't leave a line half printed.
            char const* gathering = "the sys and sysconfig modules";
            try {
                auto sys       = py::module_::import("sys");
                auto sysconfig = py::module_::import("sysconfig");

                gathering = "the Python version and executable";
                const auto version    = sys.attr("version").cast<std::string>();
                const auto executable = sys.attr("executable").cast<std::string>();
                stream << "    Version: "         << version << "\n"
                       << "    Discovered Venv: " << interp->getDiscoveredVenvPath() << "\n"
                       << "    Executable: "      << executable << "\n";

                gathering = "the Python installation paths";
                std::unordered_map<std::string, std::string> python_paths;
                for (const auto& kv : sysconfig.attr("get_paths")().cast<py::dict>()) {
                    python_paths[kv.first.cast<std::string>()] = kv.second.cast<std::string>();
                }
                const auto& site_library    = python_paths.at("purelib");
                const auto& include         = python_paths.at("include");
                const auto& runtime_library = python_paths.at("stdlib");
                stream << "    Site Library: "    << site_library << "\n"
                       << "    Include: "         << include << "\n"
                       << "    Runtime Library: " << runtime_library << "\n";

                gathering = "the Python system path";
                const auto system_path = interp->getSystemPath();
                stream << "    System Paths:\n";
                for (const std::string& path : std::get<1>(system_path)) {
                    stream << "      " << path << "\n";
                }

                gathering = "the NumPy version and include path";
                py::module_ numpy;
                try {
                    numpy = py::module_::import("numpy");
                } catch (py::error_already_set& e) {
                    // Report a failed import in place of NumPy's details
                    stream << "    NumPy: " << e.what() << "\n";
                }
                if (numpy) {
                    const auto numpy_version = numpy.attr("version").attr("version").cast<std::string>();
                    const auto numpy_include = numpy.attr("get_include")().cast<std::string>();
                    stream << "    NumPy Version: " << numpy_version << "\n"
                           << "    NumPy Include: " << numpy_include << "\n";
                }
            } catch (std::exception const& e) {
                stream << "    Error getting " << gathering << ": " << e.what() << "\n";
            } catch (...) {
                stream << "    Error getting " << gathering << ": unknown exception\n";
            }
        }

#if NGEN_WITH_ROUTING

        // TODO: Maybe hash the package sources?
        //
        // In site-packages, the RECORD file for dist contains
        // hashes generated for all files -- maybe parse this and
        // pull a combined hash?

#endif // NGEN_WITH_ROUTING
    } // END RAII
#endif // NGEN_WITH_PYTHON // -------------------------------------------------

#if NGEN_WITH_MPI
    stream << "  MPI:\n"
           << "    Rank: " << mpi_rank << "\n"
           << "    Processors: " << mpi_num_procs << "\n";
#endif // NGEN_WITH_MPI

    out << stream.str() << std::endl;
} // ngen::exec_info::runtime_summary

#if NGEN_WITH_MPI
/**
 * Collect every rank's formulation names into @p names, so all of them hold the same set.
 *
 * Each rank registers only what the catchments it holds produce, and a partition need not
 * hold one of every formulation, so the sets differ until this.
 *
 * Gathered as text, because this is what makes the ids agree: until it has run, the same name
 * holds a different id on every rank, so there is nothing smaller to send. Once the registry
 * is synced from the union, anything else crossing ranks can go by id.
 *
 * The union goes back into the ordered set, so every rank also holds them in the same order.
 */
static void collect_formulation_names(std::set<std::string> &names, int mpi_num_procs)
{
    std::string local;
    for (const std::string &name : names) local += name + '\n';
    int local_bytes = static_cast<int>(local.size());
    std::vector<int> global_bytes(static_cast<std::size_t>(mpi_num_procs), 0);
    // gather each rank's byte count
    MPI_Allgather(&local_bytes, 1, MPI_INT, global_bytes.data(), 1, MPI_INT, MPI_COMM_WORLD);

    std::vector<int> offsets(static_cast<std::size_t>(mpi_num_procs), 0);
    int total = 0;
    for (int rank = 0; rank < mpi_num_procs; ++rank) {
        offsets[static_cast<std::size_t>(rank)] = total;
        total += global_bytes[static_cast<std::size_t>(rank)];
    }
    // now gather all the bytes
    std::vector<char> all_names(static_cast<std::size_t>(total));
    MPI_Allgatherv(local.data(), local_bytes, MPI_CHAR, all_names.data(), global_bytes.data(),
                   offsets.data(), MPI_CHAR, MPI_COMM_WORLD);
    //convert to string, split on the added \n, then add each to the set
    const std::string joined(all_names.begin(), all_names.end());
    std::vector<std::string> fields;
    boost::split(fields, joined, boost::is_any_of("\n"));
    for (std::string &name : fields) {
        // Every name was written with a trailing separator, so the last field is empty.
        if (!name.empty()) names.insert(std::move(name));
    }
}
#endif // NGEN_WITH_MPI

/**
 * Print usage, build and environment information, for when ngen is run without arguments.
 *
 * @param program The name the program was invoked as (argv[0])
 */
void ngen_usage(char const* program) {
    // Usage
    std::cout << "Usage: " << std::endl;
    std::cout << program << " <catchment_data_path> <catchment subset ids> <nexus_data_path> <nexus subset ids>"
              << " <realization_config_path>" << std::endl
              << "Arguments for <catchment subset ids> and <nexus subset ids> must be given." << std::endl
              << "Use \"all\" as explicit argument when no subset is needed." << std::endl;

    // Build and environment information
    std::cout<<std::endl<<"Build Info:"<<std::endl;
    std::cout<<"  NGen version: " // This is here mainly so that there will be *some* output if somehow no other options are enabled.
      << ngen_VERSION_MAJOR << "."
      << ngen_VERSION_MINOR << "."
      << ngen_VERSION_PATCH << std::endl;
    #if NGEN_WITH_MPI
    std::cout<<"  Parallel build"<<std::endl;
    #endif
    #if NGEN_WITH_NETCDF
    std::cout<<"  NetCDF lumped forcing enabled"<<std::endl;
    #endif
    #if NGEN_WITH_BMI_FORTRAN
    std::cout<<"  Fortran BMI enabled"<<std::endl;
    #endif
    #if NGEN_WITH_BMI_C
    std::cout<<"  C BMI enabled"<<std::endl;
    #endif
    #if NGEN_WITH_PYTHON
    std::cout<<"  Python active"<<std::endl;
    std::cout<<"    Embedded interpreter version: "<<PY_MAJOR_VERSION<<"."<<PY_MINOR_VERSION<<"."<<PY_MICRO_VERSION<<std::endl;
    #endif
    #if NGEN_WITH_ROUTING
    std::cout<<"  Routing active"<<std::endl;
    #endif
    #if NGEN_WITH_PYTHON
    std::cout<<std::endl<<"Python Environment Info:"<<std::endl;
    std::cout<<"  VIRTUAL_ENV environment variable: "<<(std::getenv("VIRTUAL_ENV") == nullptr ? "(not set)" : std::getenv("VIRTUAL_ENV"))<<std::endl;
    #endif
    std::cout<<std::endl;
    std::cout<<"Run '"<<program<<" --info' for a summary of the build and runtime configuration"
    #if NGEN_WITH_PYTHON
             <<", including detailed Python runtime information"
    #endif
             <<"."<<std::endl;
    std::cout<<std::endl;
}

/**
 * The simulation inputs given on the command line.
 */
struct NgenArgs {
    std::string catchment_data_path;
    //! Catchments to simulate; empty for all
    std::vector<std::string> catchment_subset_ids;
    std::string nexus_data_path;
    //! Nexuses to simulate; empty for all
    std::vector<std::string> nexus_subset_ids;
    std::string realization_config_path;
    //! Partition config file; empty when none was given, or AUTOMATIC_PARTITION_ARG was given, to partition automatically
    std::optional<std::string> partition_path;
};

/**
 * Split a comma separated list of ids from the command line, treating "all" or an empty string as no subset.
 */
std::vector<std::string> parse_subset_ids(char const* arg) {
    std::vector<std::string> ids;
    boost::split(ids, arg, [](char c){return c == ','; } );
    //If a single id or no id is passed, the subset vector will have size 1 and be the id or the ""
    if (ids.size() == 1 && (ids[0] == "all" || ids[0] == "")) {
        ids.pop_back();
    }
    return ids;
}

/**
 * Read the command line: print usage or the configuration summaries if asked, or read the simulation inputs.
 *
 * @param mpi_num_procs The number of MPI processes (1 without MPI)
 * @param mpi_rank This process's MPI rank (0 without MPI)
 * @return The simulation inputs, or nothing after printing usage or the configuration summaries
 */
std::optional<NgenArgs> parse_ngen_args(int argc, char* argv[], int mpi_num_procs, int mpi_rank) {
    if (argc < 2) {
        if (mpi_rank == 0) {
            ngen_usage(argv[0]);
        }
        return std::nullopt;
    }
    if (std::string{argv[1]} == "--info") {
        if (mpi_rank == 0) {
            ngen::exec_info::runtime_summary(std::cout, mpi_num_procs, mpi_rank);
        }
        return std::nullopt;
    }

    //Pull a few "options" from the cli input, this is a temporary solution to CLI parsing!
    //Use "positional args"
    //arg 0 is program name
    //arg 1 is catchment_data file path
    //arg 2 is catchment subset ids, comma seperated string of ids (no spaces!), "all" for all
    //arg 3 is nexus_data file path
    //arg 4 is nexus subset ids, comma seperated string of ids (no spaces!), "all" for all
    //arg 5 is realization config path
    //arg 6 is the partition file path, or "--auto-partition" or nothing to partition automatically during initialization
    //arg 7 may be the no longer supported --subdivided-hydrofabric flag, which is ignored
    if (argc < 6) {
        std::string message = std::string("Missing required args: ") + argv[0]
            + " <catchment_data_path> <catchment subset ids> <nexus_data_path> <nexus subset ids>"
              " <realization_config_path>";
        if (argc > 3) {
            message += "\nArguments for <catchment subset ids> and <nexus subset ids> must be given."
                       "\nUse \"all\" as explicit argument when no subset is needed.";
        }
        throw std::runtime_error(message);
    }

    #if NGEN_WITH_MPI
    if (argc >= 8) {
        if (strcmp(argv[7], MPI_HF_SUB_CLI_FLAG) == 0) {
            if (mpi_rank == 0) {
                std::cerr << "Warning: " << MPI_HF_SUB_CLI_FLAG << " is no longer supported, and is ignored" << std::endl;
            }
        }
        else if (mpi_num_procs > 1) {
            throw std::runtime_error(std::string("Unexpected arg '") + argv[7] + "'");
        }
    }
    #endif // NGEN_WITH_MPI

    NgenArgs args;
    args.catchment_data_path = argv[1];
    args.catchment_subset_ids = parse_subset_ids(argv[2]);
    args.nexus_data_path = argv[3];
    args.nexus_subset_ids = parse_subset_ids(argv[4]);
    args.realization_config_path = argv[5];

    #if NGEN_WITH_MPI
    if (argc >= 7 && std::string{argv[6]} != AUTOMATIC_PARTITION_ARG) {
        args.partition_path = argv[6];
    }
    #endif // NGEN_WITH_MPI

    return args;
}

int run_ngen(NgenArgs const& args, int mpi_num_procs, int mpi_rank) {
    auto time_start = std::chrono::steady_clock::now();

    bool error = !utils::FileChecker::file_is_readable(args.catchment_data_path, "Catchment data") ||
            !utils::FileChecker::file_is_readable(args.nexus_data_path, "Nexus data") ||
            !utils::FileChecker::file_is_readable(args.realization_config_path, "Realization config");

    if(error) throw std::runtime_error("Missing or unreadable input files");

    //Read the collection of nexus
    std::cout << "Building Nexus collection" << std::endl;

    // The two data paths may name one hydrofabric or two halves of one, in either supported format;
    // the factory settles all of that, and detects the schema version where the format has one.
    std::unique_ptr<ngen::hydrofabric::HydrofabricReader> hydrofabric =
        ngen::hydrofabric::make_hydrofabric_reader(args.catchment_data_path, args.nexus_data_path);

    // TODO: Instead of iterating through a collection of FeatureBase objects mapping to nexi, we instead want to iterate through HY_HydroLocation objects
    geojson::GeoJSON nexus_collection = hydrofabric->read_nexus(args.nexus_subset_ids);
    std::cout << "Building Catchment collection" << std::endl;

    // TODO: Instead of iterating through a collection of FeatureBase objects mapping to catchments, we instead want to iterate through HY_Catchment objects
    geojson::GeoJSON catchment_collection = hydrofabric->read_divides(args.catchment_subset_ids);
    
    for(auto& feature: *catchment_collection)
    {
        //feature->set_id(feature->get_property("id").as_string());
        nexus_collection->add_feature(feature);
        //std::cout<<"Catchment "<<feature->get_id()<<" -> Nexus "<<feature->get_property("toid").as_string()<<std::endl;
    }
    //Update the feature ids for the combined collection, using the alternative property 'id'
    //to map features to their primary id as well as the alternative property
    nexus_collection->update_ids("id");

    boost::property_tree::ptree realization_config = ptree_from_json_file(args.realization_config_path);

    std::shared_ptr<Simulation_Time> sim_time;

    auto possible_simulation_time = realization_config.get_child_optional("time");
    if (!possible_simulation_time) {
        throw std::runtime_error("ERROR: No simulation time period defined.");
    }

    auto simulation_time_config = realization::config::Time(*possible_simulation_time).make_params();

    sim_time = std::make_shared<Simulation_Time>(simulation_time_config);

    // Join declared auxiliary attribute tables onto the catchments before the formulations read their
    // parameters, so a joined column resolves like any other divides-layer property.
    #if NGEN_WITH_SQLITE
    ngen::geopackage::join_all(
        *catchment_collection,
        realization::config::parse_auxiliary_attributes(realization_config),
        args.catchment_data_path,
        hydrofabric->version() != ngen::hydrofabric::HydrofabricVersion::V1_GEOJSON,
        realization::config::AUX_ATTRIBUTES_CONFIG_KEY
    );
    #else
    if (realization_config.get_child_optional(realization::config::AUX_ATTRIBUTES_CONFIG_KEY)) {
        throw std::runtime_error(
            "SQLite support required to read the tables declared in '" +
            realization::config::AUX_ATTRIBUTES_CONFIG_KEY + "'."
        );
    }
    #endif

    init_unit_system();
    std::cout<<"Initializing formulations" << std::endl;

    std::shared_ptr<realization::Formulation_Manager> manager =
        std::make_shared<realization::Formulation_Manager>(realization_config);
    manager->read(simulation_time_config, catchment_collection);


    std::set<std::string> all_names;
    #if NGEN_WITH_MPI
    {
        // Each rank built only its own partition's formulations, so each registered only the
        // names it happened to see -- and the same name holds a different id on every rank.
        // The union is what makes an id mean the same thing on all of them.
        for (std::string &name : ngen::FormulationNameRegistry::registered()) {
            all_names.insert(std::move(name));
        }
        collect_formulation_names(all_names, mpi_num_procs);
    }
    #endif // NGEN_WITH_MPI
    // Ensure the registry contains all formualtion names
    ngen::FormulationNameRegistry::sync(all_names);
    // freeze the name -> id mapping
    ngen::FormulationNameRegistry::seal();

    //TODO refactor manager->read so certain configs can be queried before the entire
    //realization collection is created
    #if NGEN_WITH_ROUTING
    std::unique_ptr<routing_py_adapter::Routing_Py_Adapter> router;
    if( mpi_rank == 0 )
    { // Run t-route from single process
    if(manager->get_using_routing()) {
      std::cout<<"Using Routing"<<std::endl;
    }
    else {
      std::cout<<"Not Using Routing"<<std::endl;
    }
    }
    #endif //NGEN_WITH_ROUTING
    std::cout<<"Building Feature Index" <<std::endl;;
    std::string link_key = "toid";
    nexus_collection->link_features_from_property(nullptr, &link_key);

    hy_features::HY_Features features = hy_features::HY_Features(nexus_collection, manager);

    //validate dendritic connections
    features.validate_dendritic();

    // Build the catchment output manager now that the features (and their formulations) exist: gather
    // every catchment's output columns, then construct the manager with the full set up front. 
    // Under MPI each rank's files go in a rank_<N>/ subdirectory when the domain requests it,
    // or always for per_formulation (so ranks never share a file) -- resolved once into the root here.
    std::shared_ptr<utils::CatchmentOutputsMgr> catchment_outputs_mgr;
    std::shared_ptr<utils::CatchmentOutputsMgr> domain_outputs_mgr;
    const auto& catchment_output = manager->get_output_config().catchment;
    if (catchment_output.enable) {
        std::vector<utils::FeatureDescriptor> descriptors;
        for (const auto& id : features.catchments()) {
            descriptors.emplace_back(id, manager->get_formulation(id)->get_output_fields());
        }
        realization::config::Output cat_config = manager->get_output_config();
        cat_config.root = realization::config::rank_output_root(
            cat_config.root, cat_config.catchment, mpi_rank, mpi_num_procs);
        catchment_outputs_mgr = realization::config::make_catchment_output_mgr(
            cat_config, std::move(descriptors));
    }

    //A domain formulation is domain-wide and runs
    // identically on every rank, so writing it once here avoids N redundant per-rank copies; the root
    // is not rank-scoped (single writer). Each domain layer is its own feature
    // ("layer_<id>", layer name), landing under "<root>/layer_<id>/".
    if (catchment_output.enable && mpi_rank == 0) {
        std::vector<utils::FeatureDescriptor> descriptors;
        auto& layer_meta = manager->get_layer_metadata();
        for (int layer_key : layer_meta.get_keys()) {
            if (manager->has_domain_formulation(layer_key)) {
                const auto& layer_desc = layer_meta.get_layer(layer_key);
                descriptors.emplace_back("layer_" + std::to_string(layer_desc.id), layer_desc.name,
                                         manager->get_domain_formulation(layer_key)->get_output_fields());
            }
        }
        if (!descriptors.empty()) {
            domain_outputs_mgr = realization::config::make_catchment_output_mgr(
                manager->get_output_config(), std::move(descriptors));
        }
    }
    // TODO don't really need catchment_collection once catchments are added to nexus collection
    // Still using  catchments for geometry at the moment, fix this later
    // catchment_collection.reset();

    // T-ROUTE data storage
    std::unordered_map<std::string, int> nexus_indexes;
#if NGEN_WITH_ROUTING
    int nexus_index = 0;
    for (int i = 0; i < nexus_collection->get_size(); ++i) {
        auto feature = nexus_collection->get_feature(i);
        std::string feature_id = feature->get_id();
        if (hy_features::identifiers::isNexus(feature_id.substr(0, 3))) {
            nexus_indexes[feature_id] = nexus_index;
            ++nexus_index;
        }
    }
#endif // NGEN_WITH_ROUTING

    nexus_collection.reset();

    std::shared_ptr<utils::NexusOutputsMgr> nexus_outputs_mgr;
    const auto& nexus_output = manager->get_output_config().nexus;
    // Routing consumes nexus output, so a routing run with nexus output disabled cannot work.
    if (manager->get_using_routing() && !nexus_output.enable) {
        throw std::runtime_error(
            "Routing is enabled but nexus output is disabled (output.nexus.enable = false); "
            "the routing run has no nexus output to consume.");
    }
    std::vector<std::string> nexus_ids(features.nexuses().begin(), features.nexuses().end());

    // the formulations which contribute to a nexus, and will need output managed
    // the registry is reconciled and seal()'ed at this point so contributed is 
    // simply a flag over all features` response_ids()
    std::vector<std::uint8_t> contributed(ngen::FormulationNameRegistry::count(), 0);
    // `unnamed` is flagged here like any other, so that whether anything answers under no
    // name is carried by the same reduce rather than needing a second one of its own.
    for (const auto& catchment_id : features.catchments()) {
        for (const auto runoff_id : manager->get_formulation(catchment_id)->response_ids()) {
            contributed[runoff_id] = 1;
        }
    }
    #if NGEN_WITH_MPI
    // Ensure all ranks agree on which formulations are tied to a nexus
    MPI_Allreduce(MPI_IN_PLACE, contributed.data(), static_cast<int>(contributed.size()),
                  MPI_UINT8_T, MPI_LOR, MPI_COMM_WORLD);
    #endif // NGEN_WITH_MPI

    // Named in id order, which is the same order on every rank. `unnamed` is not among
    // them: it names no directory, and whether it is written is asked separately below.
    std::vector<std::string> routable_runoffs;
    for (std::size_t id = 0; id < contributed.size(); ++id) {
        if (contributed[id] != 0 && id != ngen::FormulationNameRegistry::unnamed) {
            routable_runoffs.push_back(ngen::FormulationNameRegistry::name(
                    static_cast<ngen::FormulationNameRegistry::Id>(id)));
        }
    }
    const bool fan_out_by_runoff = !routable_runoffs.empty();
    // Whether a catchment answers under no name, so the fan-out needs a writer at the root
    // as well as one per runoff. Agreed across ranks by the reduce above, which matters: a
    // backing manager may be collective, and one built on some ranks only is a deadlock.
    const bool writes_unnamed = contributed[ngen::FormulationNameRegistry::unnamed] != 0;

#if NGEN_WITH_ROUTING
    // Punting on complete handling of t-route with mutliple routeded runoff variables for now
    if (manager->get_using_routing() && !routable_runoffs.empty()) {
        std::string listed;
        for (const auto &name : routable_runoffs)
            listed += (listed.empty() ? "'" : ", '") + name + "'";
#if NGEN_WITH_ROUTING_TROUTE_BMI
        // Only what a formulation contributes under no name of its own reaches t-route over
        // BMI. A named runoff would have to be picked out of the several a nexus may hold,
        // and nothing in the configuration says which, so this is refused rather than chosen.
        throw std::runtime_error(
                "Cannot hand a named runoff to t-route over BMI: only what a formulation "
                "contributes under no name of its own is routed there. Remove " + listed
                + " from `runoff_depth_variables` and name the one to route as the "
                  "`main_output_variable` of the level that produces it. Or remove the routing "
                  "configuration and run t-route over the nexus output files as a "
                  "post-processing step.");
#else
        // Since t-route config can point to the directory to route, this may be reasonable to allow
        // but warn them just in case...
        if (routable_runoffs.size() > 1) {
            logging::warning(("This run routes " + std::to_string(routable_runoffs.size())
                              + " runoffs (" + listed + "), each written to its own directory under '"
                              + manager->get_output_config().root
                              + "'. t-route reads the one directory its own configuration names, so "
                                "only the runoff written there is routed and the rest are not.\n").c_str());
        }
#endif // NGEN_WITH_ROUTING_TROUTE_BMI
    }
#endif // NGEN_WITH_ROUTING

    if (nexus_output.enable && nexus_output.format == realization::config::OutputFormat::netcdf) {
        // TODO: (later) use nullptr for now, until full support for multiple formulations per catchment is available
        std::shared_ptr<std::vector<std::string>> formulation_ids = nullptr;

        size_t timesteps = sim_time->get_total_output_times();
        #if NGEN_WITH_MPI
        int local_nexus_write_offset, total_nexus_count;
        int local_nexus_count = nexus_ids.size();

        // Get offset as sum of nexus counts for all ranks before this one
        MPI_Exscan(&local_nexus_count, &local_nexus_write_offset, 1, MPI_INT, MPI_SUM, MPI_COMM_WORLD);
        // Above not defined for 0, so manually set
        if (mpi_rank == 0)
            local_nexus_write_offset = 0;

        // Calc total count in the last rank based on its (max) offset, then broadcast to the others
        if (mpi_rank == mpi_num_procs - 1)
            total_nexus_count = local_nexus_write_offset + local_nexus_count;
        MPI_Bcast(&total_nexus_count, 1, MPI_INT, mpi_num_procs - 1, MPI_COMM_WORLD);

        #if NGEN_WITH_NETCDF
        {
            // Each writer gathers to rank 0 on every step, so every rank has to take part in
            // every one of those gathers. Both halves of that hold here: the names were agreed
            // across ranks above, so every rank builds the same writers in the same order, and a
            // writer commits a step whether or not this rank fed it -- including a runoff no
            // catchment of this rank realizes, which it commits as fill.
            // @see utils::PerFormulationNexusOutputMgr::commit_writes
            auto netcdf_in = [&](const std::string &root) -> std::shared_ptr<utils::NexusOutputsMgr> {
                return std::make_shared<utils::PerFormulationNexusOutputMgr>(nexus_ids, formulation_ids, root, timesteps, mpi_rank, local_nexus_write_offset, mpi_num_procs, total_nexus_count);
            };
            nexus_outputs_mgr = fan_out_by_runoff
                ? std::static_pointer_cast<utils::NexusOutputsMgr>(
                      std::make_shared<utils::PerRunoffNexusOutputMgr>(
                          routable_runoffs, manager->get_output_config().root, netcdf_in,
                          writes_unnamed))
                : netcdf_in(manager->get_output_config().root);
        }
        #else
        throw std::runtime_error("NetCDF support required to use per-formulation nexus files.");
        #endif

        // One more barrier here to make sure other ranks wait while rank 0 creates the per-formulation nexus file
        MPI_Barrier(MPI_COMM_WORLD);
        #else
        #if NGEN_WITH_NETCDF
        {
            auto netcdf_in = [&](const std::string &root) -> std::shared_ptr<utils::NexusOutputsMgr> {
                return std::make_shared<utils::PerFormulationNexusOutputMgr>(nexus_ids, formulation_ids, root, timesteps);
            };
            nexus_outputs_mgr = fan_out_by_runoff
                ? std::static_pointer_cast<utils::NexusOutputsMgr>(
                      std::make_shared<utils::PerRunoffNexusOutputMgr>(
                          routable_runoffs, manager->get_output_config().root, netcdf_in,
                          writes_unnamed))
                : netcdf_in(manager->get_output_config().root);
        }
        #else
        throw std::runtime_error("NetCDF support required to use per-formulation nexus files.");
        #endif

        #endif
    }
    else if (nexus_output.enable && nexus_output.format == realization::config::OutputFormat::csv) {
        // CSV nexus output: one file per nexus. Under MPI, when the domain sets rank_subdir, each
        // rank's files go in a rank_<N>/ subdirectory to cut filesystem contention from many ranks
        // sharing a directory. Resolved once into the root here (same helper as catchment output).
        const std::string nexus_root = realization::config::rank_output_root(
            manager->get_output_config().root, nexus_output, mpi_rank, mpi_num_procs);
        auto csv_in = [&](const std::string &root) -> std::shared_ptr<utils::NexusOutputsMgr> {
            return std::make_shared<utils::PerNexusCsvOutputMgr>(nexus_ids, root);
        };
        nexus_outputs_mgr = fan_out_by_runoff
            ? std::static_pointer_cast<utils::NexusOutputsMgr>(
                  std::make_shared<utils::PerRunoffNexusOutputMgr>(
                      routable_runoffs, nexus_root, csv_in, writes_unnamed))
            : csv_in(nexus_root);
    }
    // else: nexus output disabled -- nexus_outputs_mgr stays null.

    std::cout<<"Running Models"<<std::endl;

    // check the time loops for the existing layers
    ngen::LayerDataStorage& layer_meta_data = manager->get_layer_metadata();

    // get the keys for the existing layers
    std::vector<int>& keys = layer_meta_data.get_keys();

    //FIXME refactor the layer building to avoid this mess
    std::vector<double> time_steps;
    for(int i = 0; i < keys.size(); ++i)
    {
        auto& m_data = layer_meta_data.get_layer(keys[i]);
        double c_value = UnitsHelper::get_converted_value(m_data.time_step_units,m_data.time_step,"s");
        time_steps.push_back(c_value);
    }

    // now create the layer objects

    // first make sure that the layer are listed in decreasing order
    std::ranges::sort(keys, std::greater<int>());

    std::vector<std::shared_ptr<ngen::Layer>> layers;
    layers.resize(keys.size());

    for (long i = 0; i < keys.size(); ++i) {
        auto& desc = layer_meta_data.get_layer(keys[i]);
        std::vector<std::string> cat_ids;

        // make a new simulation time object with a different output interval
        Simulation_Time layer_sim_time(*sim_time, time_steps[i]);
        if (manager->has_domain_formulation(keys[i])) {
            // create a domain wide layer
            auto formulation = manager->get_domain_formulation(keys[i]);
            layers[i] =
                std::make_shared<ngen::DomainLayer>(desc, layer_sim_time, features, 0, formulation,
                                                    domain_outputs_mgr);
        } else {
            for (std::string id : features.catchments(keys[i])) {
                cat_ids.push_back(id);
            }
            // Sort catchments by their destination nexus, so that
            // they're grouped when updating their downstream
            // contributions
            std::ranges::sort(cat_ids, {},
                              [&features](auto const& cat)
                              { return features.destination_nexuses(cat).at(0); } );
            if (keys[i] != 0) {
                layers[i] = std::make_shared<ngen::Layer>(
                    desc,
                    cat_ids,
                    layer_sim_time,
                    features,
                    0,
                    catchment_outputs_mgr
                );
            } else {
                layers[i] = std::make_shared<ngen::SurfaceLayer>(
                    desc,
                    cat_ids,
                    layer_sim_time,
                    features,
                    0,
                    nexus_outputs_mgr,
                    catchment_outputs_mgr
                );
            }
        }
    }

    // T-ROUTE data storage
    std::unordered_map<std::string, int> catchment_indexes;
#if NGEN_WITH_ROUTING && NGEN_WITH_ROUTING_TROUTE_BMI
    size_t catchment_collection_size = catchment_collection->get_size();
    for (int i = 0; i < catchment_collection_size; ++i) {
        auto feature = catchment_collection->get_feature(i);
        std::string feature_id = feature->get_id();
        catchment_indexes[feature_id] = i;
    }
#endif // NGEN_WITH_ROUTING && NGEN_WITH_ROUTING_TROUTE_BMI

    auto simulation = std::make_unique<NgenSimulation>(*sim_time,
                                                       layers,
                                                       std::move(catchment_indexes),
                                                       std::move(nexus_indexes),
                                                       mpi_rank,
                                                       mpi_num_procs);

    auto time_done_init                             = std::chrono::steady_clock::now();
    std::chrono::duration<double> time_elapsed_init = time_done_init - time_start;

    simulation->run_catchments();

    // Close output file(s). close() flushes and commits everything received, so no separate
    // end-of-run commit_writes() is needed (writes buffer normally during the run).
    if (nexus_outputs_mgr) {
        nexus_outputs_mgr->close();
    }
    if (catchment_outputs_mgr) {
        catchment_outputs_mgr->close();
    }
    if (domain_outputs_mgr) {
        domain_outputs_mgr->close();
    }

#if NGEN_WITH_MPI
    MPI_Barrier(MPI_COMM_WORLD);
#endif

    if (mpi_rank == 0) {
        std::cout << "Finished " << sim_time->get_total_output_times() << " timesteps." << std::endl;
    }

    auto time_done_simulation = std::chrono::steady_clock::now();
    std::chrono::duration<double> time_elapsed_simulation = time_done_simulation - time_done_init;

#if NGEN_WITH_MPI
    MPI_Barrier(MPI_COMM_WORLD);
#endif

    if (manager->get_using_routing()) {
        std::string t_route_config_file_with_path = manager->get_t_route_config_file_with_path();
#if NGEN_WITH_ROUTING_TROUTE_BMI
        simulation->run_routing_bmi(t_route_config_file_with_path);
#else
        simulation->run_routing(t_route_config_file_with_path);
#endif // NGEN_WITH_ROUTING_TROUTE_BMI
    }

    auto time_done_routing = std::chrono::steady_clock::now();
    std::chrono::duration<double> time_elapsed_routing = time_done_routing - time_done_simulation;

    if (mpi_rank == 0)
    {
        std::cout << "NGen top-level timings:"
                  << "\n\tNGen::init: " << time_elapsed_init.count()
                  << "\n\tNGen::simulation: " << time_elapsed_simulation.count()
#if NGEN_WITH_ROUTING
                  << "\n\tNGen::routing: " << time_elapsed_routing.count()
#endif
                  << std::endl;
    }

  manager->finalize();

    return 0;
}

namespace {

/**
 * Log the exception that ends the run, with its message where it has one.
 */
void log_fatal_exception(std::exception_ptr error) noexcept {
    try {
        try {
            std::rethrow_exception(error);
        }
#if NGEN_WITH_PYTHON
        catch (pybind11::error_already_set& e) {
            LOG(LogLevel::FATAL, std::string("Uncaught python error: ") + e.what());
        }
#endif // NGEN_WITH_PYTHON
        catch (std::exception& e) {
            LOG(LogLevel::FATAL, std::string(e.what()));
        }
        catch (...) {
            LOG(LogLevel::FATAL, std::string("Unknown exception"));
        }
    }
    catch (...) {
        // Logging failed, and there is nothing else to do about that here
    }
}

/**
 * Handler for std::terminate: log the exception that ends the run, if there is one, and with MPI end every process
 * in the job, since the others may wait forever on this one.
 *
 * With more than one MPI process, main() leaves exceptions uncaught so that they arrive here without unwinding the
 * stack. Unwinding would run destructors and models' finalize(), which may wait in MPI calls on the other processes
 * while they are still running the simulation, and then Python atexit handlers, which may do the same.
 */
[[noreturn]] void terminate_run() noexcept {
    if (std::exception_ptr error = std::current_exception()) {
        log_fatal_exception(error);
    } else {
        try {
            LOG(LogLevel::FATAL, std::string("Terminated without an exception"));
        }
        catch (...) {
        }
    }
    std::cout.flush();
    std::cerr.flush();
    std::fflush(nullptr);
#if NGEN_WITH_MPI
    int mpi_initialized = 0;
    int mpi_finalized = 0;
    if (MPI_Initialized(&mpi_initialized) == MPI_SUCCESS && mpi_initialized
        && MPI_Finalized(&mpi_finalized) == MPI_SUCCESS && !mpi_finalized) {
        MPI_Abort(MPI_COMM_WORLD, 1);
    }
#endif // NGEN_WITH_MPI
    std::abort();
}

#ifdef WRITE_PID_FILE_FOR_GDB_SERVER
/**
 * Write this process's PID to ./.ngen_pid, with the MPI rank appended in MPI builds, then wait for up to 3 minutes,
 * until the file is removed, for a debugger to attach.
 */
void write_pid_file_for_gdb_server([[maybe_unused]] int mpi_rank) {
    std::string pid_file_name = "./.ngen_pid";
#if NGEN_WITH_MPI
    pid_file_name += "." + std::to_string(mpi_rank);
#endif // NGEN_WITH_MPI
    std::ofstream outfile;
    outfile.open(pid_file_name, std::ios::out | std::ios::trunc);
    outfile << getpid();
    outfile.close();
    int total_time = 0;
    while (utils::FileChecker::file_is_readable(pid_file_name) && total_time < 180) {
        total_time += 30;
        sleep(30);
    }
}
#endif // WRITE_PID_FILE_FOR_GDB_SERVER

} // namespace

/**
 * This function acts as a wrapper around the main executing body of NGEN.
 * Currently, the end of the `run_ngen` triggers the destruction of the catchment BMIs.
 * A future improvement would be to turn `run_ngen` into `main` and have a cleaner ownership model of the BMIs
 * so they can be finalized explicitly instead of when their `shared_ptr` reference count goes to zero.
 */
int main(int argc, char* argv[]) {
    // Before any I/O, since calling it afterward has implementation-defined effects
    std::ios::sync_with_stdio(false);

    std::cout << "NGen Framework " << ngen_VERSION_MAJOR << "."
              << ngen_VERSION_MINOR << "."
              << ngen_VERSION_PATCH << std::endl;

    // This default value should lead to behavior matching the single-process case in the standalone or non-MPI case
    int mpi_num_procs = 1;
    // Define in the non-MPI case so that we don't need to conditionally compile `if (mpi_rank == 0)`
    int mpi_rank = 0;
    // exit code result of the simulation run
    int result;

#if NGEN_WITH_MPI
    // initialize MPI if needed
    MPI_Init(nullptr, nullptr);
    MPI_Comm_rank(MPI_COMM_WORLD, &mpi_rank);
    MPI_Comm_size(MPI_COMM_WORLD, &mpi_num_procs);
#endif

    // Log whatever ends the run through std::terminate, and with MPI end the whole job then
    std::set_terminate(terminate_run);

#if NGEN_WITH_PYTHON
    // Holds the Python interpreter while the simulation runs, so that it can be released, running any Python
    // atexit handlers, before MPI_Finalize
    std::shared_ptr<utils::ngenPy::InterpreterUtil> interp;
#endif // NGEN_WITH_PYTHON

    // Print usage, print the configuration summaries, or run the simulation
    auto run = [&]() -> int {
        std::optional<NgenArgs> parsed = parse_ngen_args(argc, argv, mpi_num_procs, mpi_rank);
        if (!parsed) {
            return 0;
        }
        NgenArgs& args = *parsed;
#ifdef WRITE_PID_FILE_FOR_GDB_SERVER
        // Only for a simulation run, so that usage and --info don't wait for a debugger
        write_pid_file_for_gdb_server(mpi_rank);
#endif // WRITE_PID_FILE_FOR_GDB_SERVER
#if NGEN_WITH_MPI
        // Narrow the subsets to this process's part of the hydrofabric
        ngen::partitioning::read_partition_data(args.catchment_data_path, args.nexus_data_path, args.partition_path,
                                                args.catchment_subset_ids, args.nexus_subset_ids, MPI_COMM_WORLD);
#endif // NGEN_WITH_MPI
#if NGEN_WITH_PYTHON
        // Start the Python interpreter via the manager singleton, only to run the simulation, so that usage and
        // --info don't depend on it
        interp = utils::ngenPy::InterpreterUtil::getInstance();
#endif // NGEN_WITH_PYTHON
        return run_ngen(args, mpi_num_procs, mpi_rank);
    };

    if (mpi_num_procs > 1) {
        // Leave exceptions uncaught, so that terminate_run() ends the whole job without unwinding the stack, which
        // could wait forever on the other processes
        result = run();
    } else {
        // With only this process, unwinding the stack finalizes the models, and the Python atexit handlers run as
        // the interpreter is released below
        try {
            result = run();
        }
        catch (...) {
            log_fatal_exception(std::current_exception());
            result = 1;
        }
    }

#if NGEN_WITH_PYTHON
    // explicitly destroy the interpreter before calling MPI_Finalize
    interp.reset();
#endif // NGEN_WITH_PYTHON

#if NGEN_WITH_MPI
    // ensure all interpreters are fully closed between MPI ranks before calling MPI_Finalize below
    // this is needed if any python atexit registered functions would interact with MPI
    MPI_Barrier(MPI_COMM_WORLD);

    MPI_Finalize();
#endif

    return result;
}
