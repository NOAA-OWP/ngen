#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "gtest/gtest.h"

#include <boost/property_tree/ptree.hpp>

#include "FeatureBuilder.hpp"
#include "Formulation.hpp"
#include "Formulation_Manager.hpp"
#include "HY_Features.hpp"

namespace {

/** A formulation standing in for a catchment's model; only its identity matters here. */
class Stub_Formulation : public realization::Formulation {
  public:
    explicit Stub_Formulation(const std::string& id) : realization::Formulation(id) {}

    std::string get_formulation_type() const override { return "stub"; }
    void create_formulation(boost::property_tree::ptree&, geojson::PropertyMap*) override {}
    void create_formulation(geojson::PropertyMap) override {}
    void check_mass_balance(const int&, const int&, const std::string&) const override {}
    void checkpoint_state(const int&, const int&, const std::string&) const override {}
    void update(time_step_t, time_step_t) override {}
    double get_response(time_step_t, time_step_t) override { return 0.0; }
    std::vector<utils::OutputField> get_output_fields() const override { return {}; }
    std::vector<double> get_output_values_for_timestep(int) override { return {}; }

  protected:
    const std::vector<std::string>& get_required_parameters() const override {
        static const std::vector<std::string> none;
        return none;
    }
};

} // namespace

/** A catchment's layer is read from its hydrofabric properties, as the network reads it. */
TEST(HY_Features_Test, CatchmentLayerIsReadFromItsProperties)
{
    std::stringstream data(R"({"type": "FeatureCollection", "features": [
        {"type": "Feature", "id": "cat-1", "properties": {"toid": "nex-1", "layer": 5, "areasqkm": 1.0},
         "geometry": {"type": "Point", "coordinates": [0.0, 0.0]}},
        {"type": "Feature", "id": "nex-1", "properties": {},
         "geometry": {"type": "Point", "coordinates": [0.0, 0.0]}}
    ]})");
    geojson::GeoJSON fabric = geojson::read(data);
    std::string toid = "toid";
    fabric->link_features_from_property(nullptr, &toid);

    auto manager = std::make_shared<realization::Formulation_Manager>(boost::property_tree::ptree{});
    manager->add_formulation(std::make_shared<Stub_Formulation>("cat-1"));

    hy_features::HY_Features features(fabric, manager);

    EXPECT_EQ(features.layers(), (std::set<long>{5}));
}
