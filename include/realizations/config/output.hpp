#ifndef NGEN_REALIZATION_CONFIG_OUTPUT_H
#define NGEN_REALIZATION_CONFIG_OUTPUT_H

#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <stdexcept>
#include <vector>

#include <boost/property_tree/ptree.hpp>

#include "mediator/UnitsHelper.hpp"

namespace realization {
  namespace config {

    //! Key for the dedicated output configuration block in a realization config.
    static const std::string OUTPUT_CONFIG_KEY = "output";

    //! Deprecated top-level keys this block replaces.
    static const std::string LEGACY_OUTPUT_ROOT_KEY        = "output_root";
    static const std::string LEGACY_DISABLE_CATCHMENT_KEY  = "disable_catchment_output";
    static const std::string LEGACY_PER_FORMULATION_KEY    = "per_formulation_nexus_files";

    //! Serialization format for an output domain.
    enum class OutputFormat { csv, netcdf };

    //! How a domain's records are distributed across files (the file-*granularity* axis):
    //!   per_feature     - one file per feature (one CSV per catchment / per nexus)
    //!   per_formulation - the features of a formulation aggregate into one file (a feature-id
    //!                     column distinguishes their rows). Fewer, larger files; columns are
    //!                     uniform within a file by construction.
    //! Orthogonal to this is @ref OutputDomain::rank_subdir, the filesystem-*layout* axis.
    enum class OutputGrouping { per_feature, per_formulation };

    inline OutputFormat parse_output_format(const std::string& s)
    {
        if (s == "csv")    return OutputFormat::csv;
        if (s == "netcdf") return OutputFormat::netcdf;
        throw std::runtime_error("Invalid output format '" + s + "'; expected 'csv' or 'netcdf'.");
    }

    inline OutputGrouping parse_output_grouping(const std::string& s)
    {
        if (s == "per_feature")     return OutputGrouping::per_feature;
        if (s == "per_formulation") return OutputGrouping::per_formulation;
        throw std::runtime_error("Invalid output grouping '" + s + "'; expected 'per_feature' or 'per_formulation'.");
    }

    //! Settings for one output domain (catchment or nexus).
    struct OutputDomain {
        bool enable = true;
        OutputFormat format = OutputFormat::csv;
        OutputGrouping grouping = OutputGrouping::per_feature;
        //! Place each MPI rank's files under a "rank_<N>/" subdirectory (the filesystem-layout axis,
        //! orthogonal to @ref grouping). Only affects distributed (multi-rank) runs; a no-op in
        //! serial. It is a free preference for per_feature; for per_formulation under MPI it is
        //! required (else ranks would collide on one aggregated file) and applied regardless.
        //! @see rank_output_root
        bool rank_subdir = false;

        OutputDomain() = default;

        explicit OutputDomain(const boost::property_tree::ptree& tree) {
            enable = tree.get<bool>("enable", true);
            rank_subdir = tree.get<bool>("rank_subdir", false);
            if (auto f = tree.get_optional<std::string>("format"))   format   = parse_output_format(*f);
            if (auto g = tree.get_optional<std::string>("grouping")) grouping = parse_output_grouping(*g);
        }
    };

    //! A variable written by NetCDF catchment output.
    struct CatchmentOutputVariable {
        //! The name written to the file.
        std::string name;
        //! The name requested from each catchment's formulation. Defaults to @ref name.
        std::string source;
        //! The units to write the variable in, converted from those each formulation provides. Dimensionless
        //! variables use @ref DIMENSIONLESS_UNITS.
        std::string units;

        //! The one spelling of dimensionless units the configuration accepts.
        static constexpr const char* DIMENSIONLESS_UNITS = "1";
        //! The value written for a catchment whose formulation lacks @ref source. Empty means that is an error.
        std::optional<double> placeholder_if_missing;
        //! Which element of @ref source to write, counting from 0, when it is an array.
        int array_element = 0;

        CatchmentOutputVariable(std::string name, std::string source, std::string units,
                                std::optional<double> placeholder_if_missing = std::nullopt, int array_element = 0)
            : name(std::move(name)), source(std::move(source)), units(std::move(units)),
              placeholder_if_missing(placeholder_if_missing), array_element(array_element) {}

        //! The configuration tree this variable is parsed from, omitting what defaults would supply.
        boost::property_tree::ptree to_tree() const {
            boost::property_tree::ptree tree;
            tree.put("name", name);
            if (source != name) {
                tree.put("source", source);
            }
            if (array_element != 0) {
                tree.put("array_element", array_element);
            }
            tree.put("units", units);
            if (placeholder_if_missing) {
                if (std::isnan(*placeholder_if_missing)) {
                    tree.put("if_missing", "nan");
                } else {
                    tree.put("if_missing", *placeholder_if_missing);
                }
            }
            return tree;
        }

        explicit CatchmentOutputVariable(const boost::property_tree::ptree& tree) {
            auto n = tree.get_optional<std::string>("name");
            if (!n || n->empty()) {
                throw std::runtime_error("Each output.catchment.variables entry needs a 'name'.");
            }
            name = *n;
            source = tree.get<std::string>("source", name);
            auto u = tree.get_optional<std::string>("units");
            if (!u) {
                throw std::runtime_error("Output variable '" + name + "' needs 'units'; use \""
                                         + DIMENSIONLESS_UNITS + "\" for a dimensionless variable.");
            }
            units = *u;
            if (UnitsHelper::states_no_units(units)) {
                throw std::runtime_error("Output variable '" + name + "' has units '" + units + "'; write \""
                                         + DIMENSIONLESS_UNITS + "\" for a dimensionless variable.");
            }
            // Not tree.get<int>("array_element", 0), which takes the default if the value isn't an integer
            if (auto element = tree.get_child_optional("array_element")) {
                auto index = element->get_value_optional<int>();
                if (!index || *index < 0) {
                    throw std::runtime_error("Invalid array_element '" + element->data() + "' for output variable '"
                                             + name + "'; expected an integer, counting from 0.");
                }
                array_element = *index;
            }
            const std::string if_missing = tree.get<std::string>("if_missing", "error");
            if (if_missing != "error") {
                try {
                    size_t used = 0;
                    placeholder_if_missing = std::stod(if_missing, &used);
                    if (used != if_missing.size()) {
                        throw std::invalid_argument(if_missing);
                    }
                }
                catch (const std::logic_error&) {
                    throw std::runtime_error("Invalid if_missing '" + if_missing + "' for output variable '" + name
                                             + "'; expected \"error\" or a number to write in place of the value.");
                }
            }
        }
    };

    /**
     * Settings for catchment output when output.catchment.format is "netcdf".
     *
     * Each layer of catchments is written to one file, shared by every MPI rank, holding @ref variables for each
     * catchment at each of the layer's time steps.
     */
    struct CatchmentNetcdfOutput {
        static constexpr const char* DEFAULT_FILE_NAME = "catchment_output.nc";
        //! Replaced by the layer id in @ref file_name.
        static constexpr const char* LAYER_TOKEN = "{{layer}}";

        std::string file_name = DEFAULT_FILE_NAME;
        std::vector<CatchmentOutputVariable> variables;

        CatchmentNetcdfOutput() = default;

        CatchmentNetcdfOutput(std::string file_name, std::vector<CatchmentOutputVariable> variables)
            : file_name(std::move(file_name)), variables(std::move(variables)) {}

        //! The output.catchment configuration tree these settings are parsed from.
        boost::property_tree::ptree to_tree() const {
            boost::property_tree::ptree tree;
            tree.put("format", "netcdf");
            tree.put("file_name", file_name);
            boost::property_tree::ptree list;
            for (const auto& variable : variables) {
                list.push_back(std::make_pair("", variable.to_tree()));
            }
            tree.put_child("variables", list);
            return tree;
        }

        explicit CatchmentNetcdfOutput(const boost::property_tree::ptree& tree) {
            file_name = tree.get<std::string>("file_name", DEFAULT_FILE_NAME);
            if (tree.get_optional<std::string>("grouping")) {
                throw std::runtime_error("output.catchment.grouping does not apply to the netcdf format, which "
                                         "writes all of a layer's catchments to one file.");
            }
            if (tree.get<bool>("rank_subdir", false)) {
                throw std::runtime_error("output.catchment.rank_subdir does not apply to the netcdf format, whose "
                                         "files are shared by all ranks.");
            }
            std::set<std::string> names;
            if (auto vars = tree.get_child_optional("variables")) {
                for (const auto& entry : *vars) {
                    variables.emplace_back(entry.second);
                    if (!names.insert(variables.back().name).second) {
                        throw std::runtime_error("output.catchment.variables names '" + variables.back().name
                                                 + "' more than once.");
                    }
                }
            }
            if (variables.empty()) {
                throw std::runtime_error("The netcdf format for output.catchment requires a list of 'variables'.");
            }
        }

        //! Whether @ref file_name has a place for the layer id.
        bool names_layer() const { return file_name.find(LAYER_TOKEN) != std::string::npos; }

        //! @ref file_name with every @ref LAYER_TOKEN replaced by @p layer_id.
        std::string file_name_for_layer(int layer_id) const {
            std::string result = file_name;
            const std::string token = LAYER_TOKEN;
            for (size_t pos = result.find(token); pos != std::string::npos; pos = result.find(token, pos)) {
                result.replace(pos, token.size(), std::to_string(layer_id));
            }
            return result;
        }
    };

    /**
     * The output root for a rank's files in this domain: appends "rank_<N>/" to @p base_root when the
     * domain requests per-rank subdirectories, or when it aggregates per formulation (which requires
     * per-rank separation so ranks don't write the same file). Only distributed (@p mpi_num_procs > 1)
     * runs are affected; in serial @p base_root is returned unchanged. The directory is created
     * lazily by the backend when it opens files.
     */
    inline std::string rank_output_root(const std::string& base_root, const OutputDomain& domain,
                                        int mpi_rank, int mpi_num_procs)
    {
        const bool needs_rank_subdir = domain.rank_subdir
                                       || domain.grouping == OutputGrouping::per_formulation;
        if (mpi_num_procs > 1 && needs_rank_subdir) {
            return base_root + "rank_" + std::to_string(mpi_rank) + "/";
        }
        return base_root;
    }

    /**
     * Parsed representation of a realization config's output settings.
     *
     * Modern form (preferred):
     * @code{.json}
     * "output": {
     *     "root": "/path/to/output/",
     *     "catchment": { "enable": true, "format": "csv", "grouping": "per_feature" },
     *     "nexus":     { "enable": true, "format": "csv", "grouping": "per_feature" }
     * }
     * @endcode
     *
     * For backward compatibility, when no "output" block is present the
     * deprecated top-level keys output_root / disable_catchment_output /
     * per_formulation_nexus_files are honored instead (see from_realization).
     */
    struct Output {
        //! Significant digits applied uniformly when a text backend (CSV) renders values.
        static constexpr int DEFAULT_PRECISION = 9;

        //! Output directory. Built through from_realization this is the normalized root: a
        //! trailing-slash path ("./" when unset). The default constructor and the public
        //! parse_block / parse_legacy leave it as the raw configured value. Creating the directory
        //! on disk is a separate step -- see create_output_directory -- performed by the caller near
        //! where output is written, so config parsing has no filesystem side effect.
        std::string root;
        OutputDomain catchment;
        OutputDomain nexus;
        //! Present when @ref catchment is in the netcdf format.
        std::optional<CatchmentNetcdfOutput> catchment_netcdf;
        //! Global value precision for text output backends.
        int precision = DEFAULT_PRECISION;
        //! True when built from the deprecated top-level keys (used to warn).
        bool from_legacy_keys = false;

        Output() = default;

        //! Parse the modern "output" block sub-tree.
        static Output parse_block(const boost::property_tree::ptree& output_tree)
        {
            Output out;
            out.root = output_tree.get<std::string>("root", "");
            out.precision = output_tree.get<int>("precision", DEFAULT_PRECISION);
            if (auto c = output_tree.get_child_optional("catchment")) {
                out.catchment = OutputDomain(*c);
                if (out.catchment.format == OutputFormat::netcdf) {
                    out.catchment_netcdf = CatchmentNetcdfOutput(*c);
                }
            }
            if (auto n = output_tree.get_child_optional("nexus"))     out.nexus     = OutputDomain(*n);
            return out;
        }

        //! Build from the deprecated top-level keys.
        static Output parse_legacy(const boost::property_tree::ptree& realization_tree)
        {
            Output out;
            const auto root        = realization_tree.get_optional<std::string>(LEGACY_OUTPUT_ROOT_KEY);
            const auto disable_cat = realization_tree.get_optional<bool>(LEGACY_DISABLE_CATCHMENT_KEY);
            const auto per_form    = realization_tree.get_child_optional(LEGACY_PER_FORMULATION_KEY);

            if (root)        out.root = *root;
            if (disable_cat) out.catchment.enable = !(*disable_cat);
            if (per_form && per_form->get_value<bool>(false)) out.nexus.format = OutputFormat::netcdf;

            out.from_legacy_keys = static_cast<bool>(root) || static_cast<bool>(disable_cat) || static_cast<bool>(per_form);
            return out;
        }

        //! Prefer the modern "output" block; otherwise fall back to legacy keys, then normalize the
        //! root (see normalize_root) so an Output built through this entry point exposes a
        //! trailing-slash directory. parse_block / parse_legacy return the raw root. Creating the
        //! directory is left to the caller (see create_output_directory) -- parsing has no side effect.
        static Output from_realization(const boost::property_tree::ptree& realization_tree)
        {
            auto block = realization_tree.get_child_optional(OUTPUT_CONFIG_KEY);
            Output out = block ? parse_block(*block) : parse_legacy(realization_tree);
            out.root = normalize_root(out.root);
            return out;
        }

    private:
        //! Normalize a configured directory to a trailing-slash path, falling back to "./" when
        //! unset. Pure: creating the directory is a separate side effect (see create_output_directory).
        static std::string normalize_root(const std::string& configured_root)
        {
            if (configured_root.empty()) {
                return "./";
            }
            return configured_root.back() == '/' ? configured_root : configured_root + "/";
        }
    };

  }//end namespace config
}//end namespace realization
#endif //NGEN_REALIZATION_CONFIG_OUTPUT_H
