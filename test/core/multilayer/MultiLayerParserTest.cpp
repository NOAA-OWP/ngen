
#include "gtest/gtest.h"
#include "FileChecker.h"
#include <Formulation_Manager.hpp>

#include "utilities/JSON_Reader.hpp"

class MultiLayerParserTest : public ::testing::Test {

    static std::string find_file(std::vector<std::string> dir_opts, const std::string& basename) {
        std::vector<std::string> file_opts(dir_opts.size());
        for (int i = 0; i < dir_opts.size(); ++i)
            file_opts[i] = dir_opts[i] + basename;
        return utils::FileChecker::find_first_readable(file_opts);
    }
    protected:

        std::vector<std::string> path_options = {
            "",
            "../",
            "../../",
            "./test/",
            "../test/",
            "../../test/"
        };

        MultiLayerParserTest()
        {
            nexus_data_path = find_file(path_options, "./data/nexus_data.geojson");
            catchment_data_path = find_file(path_options, "./data/catchment_data_multilayer.geojson");
            realization_config_path = find_file(path_options, "./data/example_multilayer_realization_config.json");
        }

        ~MultiLayerParserTest() override {

        }

        void SetUp() override {
            nexus_collection = geojson::read(nexus_data_path.c_str());
            std::cout << "Building Catchment collection" << std::endl;

            catchment_collection = geojson::read(catchment_data_path.c_str());
            
            // add the catchments to the nexus collection
            for(auto& feature: *catchment_collection)
            {
                nexus_collection->add_feature(feature);
            }
        }

        void TearDown() override {

        }

    geojson::GeoJSON nexus_collection;
    geojson::GeoJSON catchment_collection;
    std::shared_ptr<realization::Formulation_Manager> manager;

    std::string nexus_data_path;
    std::string catchment_data_path;
    std::string realization_config_path;


};

/// Replacing a layer, as configuring one with the default surface layer's id does, doesn't make another one to run
TEST(LayerDataStorage_Test, ReplacedLayerIsListedOnce)
{
    ngen::LayerDataStorage layers;
    layers.put_layer({"default", "s", 0, 3600.0}, 0);
    layers.put_layer({"upper", "s", 20, 3600.0}, 20);
    layers.put_layer({"configured", "s", 0, 1800.0}, 0);

    EXPECT_EQ(std::vector<int>({0, 20}), layers.get_keys());
    EXPECT_EQ("configured", layers.get_layer(0).name);
}

TEST_F(MultiLayerParserTest, TestInit0)
{
    manager = std::make_shared<realization::Formulation_Manager>(ptree_from_json_file(realization_config_path));

    ASSERT_TRUE(true);
}

TEST_F(MultiLayerParserTest, TestRead0)
{
    boost::property_tree::ptree realization_config = ptree_from_json_file(realization_config_path);

    auto possible_simulation_time = realization_config.get_child_optional("time");
    if (!possible_simulation_time) {
        throw std::runtime_error("ERROR: No simulation time period defined.");
    }

    Simulation_Time sim_time(realization::config::Time(*possible_simulation_time).make_params());

    manager = std::make_shared<realization::Formulation_Manager>(realization_config);
    manager->read(sim_time, catchment_collection);

    ASSERT_TRUE(true);
}
