#include "realizations/config/catchment_output_discovery.hpp"

#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <unordered_map>

#include "Bmi_Formulation.hpp"
#include "Formulation_Manager.hpp"
#include "UnitsHelper.hpp"

namespace realization {
namespace config {

std::vector<CatchmentOutputFields> available_catchment_output_fields(const Formulation_Manager& manager)
{
    std::vector<CatchmentOutputFields> result;
    for (const auto& [id, formulation] : manager) {
        CatchmentOutputFields catchment{id, {}};
        if (auto bmi = std::dynamic_pointer_cast<Bmi_Formulation>(formulation)) {
            catchment.fields = bmi->get_available_output_fields();
        }
        result.push_back(std::move(catchment));
    }
    return result;
}

namespace {

    //! The configuration's spelling of @p units: dimensionless units are pinned to one spelling.
    std::string config_units(const std::string& units)
    {
        return UnitsHelper::states_no_units(units) ? CatchmentOutputVariable::DIMENSIONLESS_UNITS : units;
    }

    //! What is seen of one output name across catchments.
    struct Sightings
    {
        //! Catchments reporting each spelling of units, in the order the spellings were first seen.
        std::vector<std::pair<std::string, std::vector<std::string>>> units;
        //! Catchments whose model reports no units for it.
        std::vector<std::string> no_units;
        size_t catchments = 0;

        void add(const std::string& catchment_id, const std::optional<std::string>& reported)
        {
            if (!reported) {
                no_units.push_back(catchment_id);
                return;
            }
            std::string spelling = config_units(*reported);
            for (auto& [seen, ids] : units) {
                if (seen == spelling) {
                    ids.push_back(catchment_id);
                    return;
                }
            }
            units.push_back({spelling, {catchment_id}});
        }
    };

    std::string describe(const std::vector<std::string>& catchment_ids)
    {
        std::string text = catchment_ids.front();
        if (catchment_ids.size() > 1) {
            text += " and " + std::to_string(catchment_ids.size() - 1) + " more";
        }
        return text;
    }
}

std::vector<CatchmentOutputVariable> catchment_output_variables(const std::vector<CatchmentOutputFields>& catchments)
{
    std::vector<std::string> order;
    std::unordered_map<std::string, Sightings> by_name;
    for (const auto& catchment : catchments) {
        std::map<std::string, bool> seen_here;
        for (const auto& field : catchment.fields) {
            auto [it, inserted] = by_name.try_emplace(field.output_name);
            if (inserted) {
                order.push_back(field.output_name);
            }
            it->second.add(catchment.catchment_id, field.units);
            if (!seen_here[field.output_name]) {
                seen_here[field.output_name] = true;
                ++it->second.catchments;
            }
        }
    }

    std::vector<std::string> conflicts;
    std::vector<CatchmentOutputVariable> variables;
    for (const auto& name : order) {
        const Sightings& seen = by_name.at(name);
        if (!seen.no_units.empty()) {
            conflicts.push_back("'" + name + "' has no units reported by " + describe(seen.no_units));
        }
        if (seen.units.empty()) {
            continue;
        }
        const std::string& chosen = seen.units.front().first;
        for (size_t i = 1; i < seen.units.size(); ++i) {
            if (!UnitsHelper::are_convertible(seen.units[i].first, chosen)) {
                conflicts.push_back("'" + name + "' is in '" + chosen + "' for " + describe(seen.units.front().second)
                                    + " but in '" + seen.units[i].first + "' for "
                                    + describe(seen.units[i].second) + ", which cannot be converted");
            }
        }
        std::optional<double> placeholder;
        if (seen.catchments < catchments.size()) {
            placeholder = std::nan("");
        }
        // The formulations provide each field under its output name, so that is the name to request
        variables.emplace_back(name, name, chosen, placeholder);
    }

    if (!conflicts.empty()) {
        std::string message = "Catchment output variables have inconsistent units:";
        for (const auto& conflict : conflicts) {
            message += "\n  " + conflict;
        }
        throw std::runtime_error(message);
    }
    return variables;
}

boost::property_tree::ptree output_config_tree(const boost::property_tree::ptree& existing_output,
                                               const CatchmentNetcdfOutput& catchment)
{
    boost::property_tree::ptree tree = existing_output;
    tree.put_child("catchment", catchment.to_tree());
    return tree;
}

} // namespace config
} // namespace realization
