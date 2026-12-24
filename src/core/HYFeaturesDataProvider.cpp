#include "HYFeaturesDataProvider.hpp"

#include <algorithm>
#include <stdexcept>

#include "Formulation.hpp"
#include "HY_CatchmentRealization.hpp"
#include "HY_Features.hpp"

using namespace data_access;

HYFeaturesDataProvider::HYFeaturesDataProvider(const hy_features::HY_Features* features,
                                               std::vector<HYFeaturesVariable> variables)
    : features(features)
    , variables(std::move(variables))
{
    if (this->features == nullptr) {
        throw std::invalid_argument("HYFeaturesDataProvider requires a HY_Features collection.");
    }
    names.reserve(this->variables.size());
    for (size_t i = 0; i < this->variables.size(); ++i) {
        const auto& name = this->variables[i].name;
        if (!index_by_name.emplace(name, i).second) {
            throw std::invalid_argument("HYFeaturesDataProvider given variable '" + name + "' more than once.");
        }
        names.push_back(name);
    }
}

std::span<const std::string> HYFeaturesDataProvider::get_available_variable_names() const
{
    return names;
}

double HYFeaturesDataProvider::get_value(const CatchmentAggrDataSelector& selector, ReSampleMethod m)
{
    const auto& var = variable(selector.get_variable_name());
    if (GenericDataProvider* provider = source(selector, var)) {
        return provider->get_value(source_selector(selector, var), m);
    }
    if (var.placeholder_if_missing) {
        return *var.placeholder_if_missing;
    }
    throw_missing(selector, var);
}

std::vector<double> HYFeaturesDataProvider::get_values(const CatchmentAggrDataSelector& selector, ReSampleMethod m)
{
    const auto& var = variable(selector.get_variable_name());
    if (GenericDataProvider* provider = source(selector, var)) {
        return provider->get_values(source_selector(selector, var), m);
    }
    if (var.placeholder_if_missing) {
        return {*var.placeholder_if_missing};
    }
    throw_missing(selector, var);
}

const HYFeaturesVariable& HYFeaturesDataProvider::variable(const std::string& name) const
{
    auto it = index_by_name.find(name);
    if (it == index_by_name.end()) {
        throw std::invalid_argument("HYFeaturesDataProvider has no variable '" + name + "'.");
    }
    return variables[it->second];
}

GenericDataProvider* HYFeaturesDataProvider::source(const CatchmentAggrDataSelector& selector,
                                                    const HYFeaturesVariable& variable) const
{
    auto realization = features->catchment_at(selector.get_id());
    if (realization == nullptr) {
        throw std::invalid_argument("HYFeaturesDataProvider has no catchment '" + selector.get_id() + "'.");
    }
    auto provider = std::dynamic_pointer_cast<GenericDataProvider>(realization->get_formulation());
    if (provider == nullptr) {
        return nullptr;
    }
    auto available = provider->get_available_variable_names();
    if (std::find(available.begin(), available.end(), variable.source_name) == available.end()) {
        return nullptr;
    }
    return provider.get();
}

CatchmentAggrDataSelector HYFeaturesDataProvider::source_selector(const CatchmentAggrDataSelector& selector,
                                                                  const HYFeaturesVariable& variable)
{
    CatchmentAggrDataSelector result = selector;
    result.set_variable_name(variable.source_name);
    return result;
}

void HYFeaturesDataProvider::throw_missing(const CatchmentAggrDataSelector& selector,
                                           const HYFeaturesVariable& variable)
{
    throw std::runtime_error("Catchment '" + selector.get_id() + "' does not provide '" + variable.source_name
                             + "' for variable '" + variable.name + "', which has no placeholder for missing values.");
}
