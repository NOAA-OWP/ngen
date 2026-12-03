#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <string>

#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include "FeatureBuilder.hpp"
#include "JSONProperty.hpp"
#include "realizations/config/formulation.hpp"

namespace {
    realization::config::Formulation formulation_from(const std::string& json)
    {
        std::stringstream stream(json);
        boost::property_tree::ptree tree;
        boost::property_tree::json_parser::read_json(stream, tree);
        return realization::config::Formulation(tree);
    }

    geojson::Feature catchment_with_area(double area)
    {
        geojson::PropertyMap properties;
        properties.emplace("areasqkm", geojson::JSONProperty("areasqkm", area));
        return std::make_shared<geojson::PointFeature>(
            geojson::PointFeature(geojson::coordinate_t(0.0, 0.0), "cat-1", properties));
    }
}

// A module's hydrofabric model_params are linked however deeply it is nested in bmi_multi
// formulations, including under a bmi_multi that has no model_params of its own.
TEST(Formulation_Test, LinkExternalReachesModulesNestedInANestedMulti)
{
    realization::config::Formulation formulation = formulation_from(R"({
        "name": "bmi_multi",
        "params": {
            "modules": [{
                "name": "bmi_multi",
                "params": {
                    "modules": [{
                        "name": "bmi_c",
                        "params": {
                            "model_params": {
                                "area": {"source": "hydrofabric", "from": "areasqkm"}
                            }
                        }
                    }]
                }
            }]
        }
    })");

    formulation.link_external(catchment_with_area(12.5));

    const realization::config::Formulation& inner = formulation.nested.at(0).nested.at(0);
    const geojson::JSONProperty area = inner.parameters.at("model_params").get_values().at("area");
    ASSERT_EQ(area.get_type(), geojson::PropertyType::Real);
    EXPECT_DOUBLE_EQ(area.as_real_number(), 12.5);
}
