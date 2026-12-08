#include <Bmi_Formulation.hpp>

#include <sstream>
#include <vector>

#include "ConfigurationException.hpp"
#include "utilities/logging_utils.h"
#include <mediator/UnitsHelper.hpp>

namespace realization
{
    const std::vector<std::string> Bmi_Formulation::OPTIONAL_PARAMETERS = {
                BMI_REALIZATION_CFG_PARAM_OPT__USES_FORCINGS
                BMI_REALIZATION_CFG_PARAM_OPT__FORCING_FILE,
                BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES,
                BMI_REALIZATION_CFG_PARAM_OPT__OUT_VARS,
                BMI_REALIZATION_CFG_PARAM_OPT__OUT_HEADER_FIELDS,
                BMI_REALIZATION_CFG_PARAM_OPT__ALLOW_EXCEED_END,
                BMI_REALIZATION_CFG_PARAM_OPT__FIXED_TIME_STEP,
                BMI_REALIZATION_CFG_PARAM_OPT__LIB_FILE
        };
        const std::vector<std::string> Bmi_Formulation::REQUIRED_PARAMETERS = {
                BMI_REALIZATION_CFG_PARAM_REQ__INIT_CONFIG,
                BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR,
                BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
        };

std::vector<double> Bmi_Formulation::unconverted_or_refuse(
        const UnitsHelper::unit_conversion_exception &uce, const std::string &requester,
        const std::string &variable, std::vector<double> unconverted) const {
    // builder for the conversion message
    const auto described = [&]() {
        std::stringstream ss;
        ss << " requester {'" << requester << "' catchment '" << get_feature_id()
           << "' variable '" << variable << "' units '" << uce.to_units << "'}"
           << " provider {'" << uce.provider_model_name << "' source variable '"
           << uce.provider_var_name << "' units '" << uce.provider_units << "'"
           << " raw value "
           << (unconverted.empty() ? 0.0 : unconverted[0]) << "}"
           << " message \"" << uce.what() << "\"";
        return ss.str();
    };

    if (!unit_conversions_.allow_unconverted(uce.provider_units, uce.to_units)) {
        // The framework does not know what this number means, so it does not pass it on. What
        // to write to let it through is the pair named right here, which is why both ends are
        // in the message.
        throw ConfigurationException(
                "Unit conversion failure for " + unit_conversions_.stated()
                + ":" + described()
                + ". Either correct the units one of the two reports, or allow this one "
                  "conversion through with `\"unit_conversion\": { \"relax\": [ { \"from\": \""
                + uce.provider_units + "\", \"to\": \"" + uce.to_units
                + "\" } ] }`.");
    }

    // Allowed to carry on -- but only where there is something to carry on with. A provider
    // that reported no value leaves nothing to use, whatever the policy says about the pair.
    if (unconverted.empty()) {
        throw ConfigurationException(
                "Unit conversion failure, and the provider reported no value to carry on with,"
                " so there is nothing to use:" + described());
    }

    // Allowed, and recorded once per requester and variable
    if (UnitsHelper::record_unit_conversion_fault(uce, requester, variable))
        logging::warning(("Unit conversion failure, allowed by unit_conversion:" + described() + "\n").c_str());
    return unconverted;
}

}
