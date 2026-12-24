#ifndef NGEN_REALIZATION_CONFIG_CATCHMENT_OUTPUT_DISCOVERY_HPP
#define NGEN_REALIZATION_CONFIG_CATCHMENT_OUTPUT_DISCOVERY_HPP

#include <string>
#include <vector>

#include <boost/property_tree/ptree.hpp>

#include "realizations/config/output.hpp"
#include "utilities/output/CatchmentOutputsMgr.hpp"

namespace realization
{
    class Formulation_Manager;

    namespace config
    {
        //! The output fields a catchment's formulation makes available.
        struct CatchmentOutputFields
        {
            std::string catchment_id;
            std::vector<utils::OutputField> fields;
        };

        /**
         * The output fields each catchment formulation of @p manager makes available, in catchment id order.
         *
         * A catchment whose formulation is not a BMI formulation makes none available. The formulations' models must
         * be initialized, as by @ref Formulation_Manager::read.
         */
        std::vector<CatchmentOutputFields> available_catchment_output_fields(const Formulation_Manager& manager);

        /**
         * One NetCDF output variable for each name under which any of the catchments makes a field available.
         *
         * Variables appear in the order their names are first seen. Each is written in the units first seen for it,
         * with dimensionless units written as @ref CatchmentOutputVariable::DIMENSIONLESS_UNITS. A variable some
         * catchments do not provide is written as NaN, the file's fill value, for them; the others are required of
         * every catchment.
         *
         * @throws std::runtime_error Listing every variable whose fields report units that cannot be converted to
         *         one another, or report no units at all.
         */
        std::vector<CatchmentOutputVariable> catchment_output_variables(
                const std::vector<CatchmentOutputFields>& catchments);

        /**
         * A realization's output configuration, with catchment output written as NetCDF per @p catchment.
         *
         * Settings in @p existing_output, the realization's current output block (possibly empty), are kept,
         * except that its catchment block is replaced.
         */
        boost::property_tree::ptree output_config_tree(const boost::property_tree::ptree& existing_output,
                                                       const CatchmentNetcdfOutput& catchment);
    }
}

#endif // NGEN_REALIZATION_CONFIG_CATCHMENT_OUTPUT_DISCOVERY_HPP
