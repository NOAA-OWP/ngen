#ifndef NGEN_TEST_CORE_HY_FEATURES_TEST_HELPERS_HPP
#define NGEN_TEST_CORE_HY_FEATURES_TEST_HELPERS_HPP

#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "FeatureBuilder.hpp"
#include "Formulation.hpp"
#include "Formulation_Manager.hpp"
#include "GenericDataProvider.hpp"
#include "HY_Features.hpp"

namespace hy_features_test {

/** A formulation without data to provide. Everything here is the interface, not the subject. */
class Plain_Formulation : public realization::Formulation {
  public:
    explicit Plain_Formulation(const std::string& id) : realization::Formulation(id) {}

    std::string get_formulation_type() const override { return "plain_stub"; }
    void create_formulation(boost::property_tree::ptree&, geojson::PropertyMap*) override {}
    void create_formulation(geojson::PropertyMap) override {}
    void update(time_step_t, time_step_t) override {}
    double get_response(time_step_t, time_step_t) override { ++responses; return 0.0; }
    std::vector<utils::OutputField> get_output_fields() const override { return {}; }
    std::vector<double> get_output_values_for_timestep(int) override { return {}; }

    //! How many times get_response has been called.
    int responses = 0;

  protected:
    const std::vector<std::string>& get_required_parameters() const override {
        static const std::vector<std::string> none;
        return none;
    }
};

/** A formulation providing fixed values for the named variables, recording the last selector it was given. */
class Providing_Formulation : public Plain_Formulation, public data_access::GenericDataProvider {
  public:
    Providing_Formulation(const std::string& id, std::vector<std::string> names, double value)
        : Plain_Formulation(id), names(std::move(names)), value(value) {}

    std::span<const std::string> get_available_variable_names() const override { return names; }

    double get_value(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod) override {
        last_selector = selector;
        return value;
    }

    std::vector<double> get_values(const CatchmentAggrDataSelector& selector, data_access::ReSampleMethod) override {
        last_selector = selector;
        return {value, value};
    }

    std::optional<CatchmentAggrDataSelector> last_selector;

  private:
    std::vector<std::string> names;
    double value;
};


/**
 * A HY_Features collection of the given catchments, each flowing to nex-1 and covering 1 km^2, realized by the
 * given formulations (whose ids are the catchment ids).
 */
inline std::unique_ptr<hy_features::HY_Features> make_features(
        const std::vector<std::shared_ptr<realization::Formulation>>& formulations)
{
    std::stringstream data;
    data << R"({"type": "FeatureCollection", "features": [)";
    for (const auto& formulation : formulations) {
        data << R"({"type": "Feature", "id": ")" << formulation->get_id()
             << R"(", "properties": {"toid": "nex-1", "areasqkm": 1.0},)"
             << R"( "geometry": {"type": "Point", "coordinates": [0.0, 0.0]}},)";
    }
    data << R"({"type": "Feature", "id": "nex-1", "properties": {},)"
         << R"( "geometry": {"type": "Point", "coordinates": [0.0, 0.0]}}]})";
    geojson::GeoJSON fabric = geojson::read(data);
    std::string link_key = "toid";
    fabric->link_features_from_property(nullptr, &link_key);

    auto manager = std::make_shared<realization::Formulation_Manager>(boost::property_tree::ptree());
    for (const auto& formulation : formulations) {
        manager->add_formulation(formulation);
    }
    return std::make_unique<hy_features::HY_Features>(fabric, manager);
}

} // namespace hy_features_test

#endif // NGEN_TEST_CORE_HY_FEATURES_TEST_HELPERS_HPP
