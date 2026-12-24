#ifndef NGEN_HYFEATURESDATAPROVIDER_HPP
#define NGEN_HYFEATURESDATAPROVIDER_HPP

#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "GenericDataProvider.hpp"

namespace hy_features
{
    class HY_Features;
}

namespace data_access
{
    /**
     * A variable published by a @ref HYFeaturesDataProvider, and where its values come from.
     */
    struct HYFeaturesVariable
    {
        //! The name the provider publishes, which selectors passed to the provider name.
        std::string name;

        //! The name requested from the formulation of each catchment realization.
        std::string source_name;

        /**
         * What a request yields for a catchment whose realization does not provide @ref source_name.
         *
         * When set, the request yields this value. When empty, the request throws.
         */
        std::optional<double> placeholder_if_missing;
    };

    /**
     * Provides data for the catchments of a @ref hy_features::HY_Features collection, from their realizations.
     *
     * A request names a catchment (the selector's id) and one of the published variables. The provider passes the
     * request on to the formulation realizing that catchment, asking for the variable's source name, with the
     * selector's time span and output units unchanged.
     *
     * A catchment's realization is missing a variable when it has no formulation, its formulation is not a data
     * provider, or its formulation does not list the variable's source name among its available variables. The
     * variable's @ref HYFeaturesVariable::placeholder_if_missing decides what such a request yields.
     */
    class HYFeaturesDataProvider : public GenericDataProvider
    {
      public:
        /**
         * @param features The catchments to provide data for. Not owned; it must outlive this provider.
         * @param variables The variables to publish. Their published names must be unique.
         * @throws std::invalid_argument If @p features is null or two variables share a published name.
         */
        HYFeaturesDataProvider(const hy_features::HY_Features* features, std::vector<HYFeaturesVariable> variables);

        //! The published names of this provider's variables, in the order they were given.
        std::span<const std::string> get_available_variable_names() const override;

        /**
         * @throws std::invalid_argument If the selector names an unknown variable or catchment.
         * @throws std::runtime_error If the catchment's realization is missing the variable and the variable has no
         *         placeholder.
         */
        double get_value(const CatchmentAggrDataSelector& selector, ReSampleMethod m) override;

        /**
         * A missing variable with a placeholder yields a single-element vector holding the placeholder.
         *
         * @throws std::invalid_argument If the selector names an unknown variable or catchment.
         * @throws std::runtime_error If the catchment's realization is missing the variable and the variable has no
         *         placeholder.
         */
        std::vector<double> get_values(const CatchmentAggrDataSelector& selector, ReSampleMethod m) override;

      private:
        const HYFeaturesVariable& variable(const std::string& name) const;

        /**
         * The data provider for @p variable's source data on the selector's catchment, or null if the catchment's
         * realization is missing it.
         *
         * @throws std::invalid_argument If the selector names an unknown catchment.
         */
        GenericDataProvider* source(const CatchmentAggrDataSelector& selector, const HYFeaturesVariable& variable) const;

        //! The selector to pass to the source: @p selector with the variable's source name.
        static CatchmentAggrDataSelector source_selector(const CatchmentAggrDataSelector& selector,
                                                         const HYFeaturesVariable& variable);

        [[noreturn]] static void throw_missing(const CatchmentAggrDataSelector& selector,
                                               const HYFeaturesVariable& variable);

        const hy_features::HY_Features* features;
        std::vector<HYFeaturesVariable> variables;
        std::vector<std::string> names;
        std::unordered_map<std::string, size_t> index_by_name;
    };
}

#endif // NGEN_HYFEATURESDATAPROVIDER_HPP
