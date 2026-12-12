#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include "HydrofabricReaderFactory.hpp"
#include "utilities/FileChecker.h"

// The original hydrofabric format: divides and nexuses in two separate GeoJSON files, or both in
// one, carrying "id" and "toid" directly, with no schema version to detect and nothing to translate.
class GeoJSONHydrofabricReader_Test : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        this->catchment_path = utils::FileChecker::find_first_readable({
            "data/catchment_data.geojson",
            "../data/catchment_data.geojson",
            "../../data/catchment_data.geojson"
        });

        if (this->catchment_path.empty()) {
            FAIL() << "can't find data/catchment_data.geojson";
        }

        this->nexus_path = utils::FileChecker::find_first_readable({
            "data/nexus_data.geojson",
            "../data/nexus_data.geojson",
            "../../data/nexus_data.geojson"
        });

        if (this->nexus_path.empty()) {
            FAIL() << "can't find data/nexus_data.geojson";
        }
    }

    void TearDown() override
    {
        for (const auto& path : this->written) {
            std::filesystem::remove(path);
        }
    }

    /**
     * Write a GeoJSON file holding the features of both data files, followed by any @p extra ones,
     * to a temporary file named for the running test and @p suffix.
     */
    std::string write_geojson(const std::string& suffix, const std::vector<std::string>& extra = {},
                              bool with_divides = true)
    {
        namespace pt = boost::property_tree;
        pt::ptree nexuses;
        pt::read_json(this->nexus_path, nexuses);
        pt::ptree& features = nexuses.get_child("features");
        if (with_divides) {
            pt::ptree divides;
            pt::read_json(this->catchment_path, divides);
            for (const auto& feature : divides.get_child("features")) {
                features.push_back(feature);
            }
        }
        for (const auto& json : extra) {
            std::stringstream stream(json);
            pt::ptree feature;
            pt::read_json(stream, feature);
            features.push_back(std::make_pair("", feature));
        }

        const auto* test = ::testing::UnitTest::GetInstance()->current_test_info();
        const std::filesystem::path path = std::filesystem::temp_directory_path() /
            (std::string("ngen_") + test->test_suite_name() + "_" + test->name() + "_" + suffix + ".geojson");
        pt::write_json(path.string(), nexuses);
        this->written.push_back(path);
        return path.string();
    }

    //! A point feature with id @p id, flowing to cat-27
    static std::string point_feature(const std::string& id)
    {
        return R"({"type": "Feature", "id": ")" + id +
               R"(", "properties": {"toid": "cat-27"}, "geometry": {"type": "Point", "coordinates": [0, 0]}})";
    }

    std::string catchment_path;
    std::string nexus_path;
    std::vector<std::filesystem::path> written;
};

// Each role must come from its own file, with ids and toids untouched.
TEST_F(GeoJSONHydrofabricReader_Test, geojson_hydrofabric_reads_both_roles)
{
    const std::unique_ptr<ngen::hydrofabric::HydrofabricReader> hydrofabric =
        ngen::hydrofabric::make_hydrofabric_reader(this->catchment_path, this->nexus_path);

    const geojson::GeoJSON divides = hydrofabric->read_divides({});
    ASSERT_EQ(divides->get_size(), 3);
    const int cat = divides->find("cat-67");
    ASSERT_NE(cat, -1);
    EXPECT_EQ(divides->get_feature(cat)->get_property("toid").as_string(), "nex-68");

    const geojson::GeoJSON nexus = hydrofabric->read_nexus({});
    ASSERT_EQ(nexus->get_size(), 3);
    const int nex = nexus->find("nex-26");
    ASSERT_NE(nex, -1);
    EXPECT_EQ(nexus->get_feature(nex)->get_property("toid").as_string(), "cat-26");
}

// An id subset must narrow the result to the intersection of the file and the subset, rather than
// erroring on the ids the file does not have.
TEST_F(GeoJSONHydrofabricReader_Test, geojson_hydrofabric_honors_id_subsets)
{
    const std::unique_ptr<ngen::hydrofabric::HydrofabricReader> hydrofabric =
        ngen::hydrofabric::make_hydrofabric_reader(this->catchment_path, this->nexus_path);

    const geojson::GeoJSON divides = hydrofabric->read_divides({"cat-67", "cat-NOT-PRESENT"});
    ASSERT_EQ(divides->get_size(), 1);
    EXPECT_NE(divides->find("cat-67"), -1);
}

// One file holding both roles must give each role only its own features, told apart by the type
// before the separator in each id, with ids and toids untouched.
TEST_F(GeoJSONHydrofabricReader_Test, one_geojson_file_reads_each_role)
{
    const std::string both = this->write_geojson("both");
    const std::unique_ptr<ngen::hydrofabric::HydrofabricReader> hydrofabric =
        ngen::hydrofabric::make_hydrofabric_reader(both);

    const geojson::GeoJSON divides = hydrofabric->read_divides({});
    ASSERT_EQ(divides->get_size(), 3);
    EXPECT_EQ(divides->find("nex-26"), -1);
    const int cat = divides->find("cat-67");
    ASSERT_NE(cat, -1);
    EXPECT_EQ(divides->get_feature(cat)->get_property("toid").as_string(), "nex-68");

    const geojson::GeoJSON nexus = hydrofabric->read_nexus({});
    ASSERT_EQ(nexus->get_size(), 3);
    EXPECT_EQ(nexus->find("cat-67"), -1);
    const int nex = nexus->find("nex-26");
    ASSERT_NE(nex, -1);
    EXPECT_EQ(nexus->get_feature(nex)->get_property("toid").as_string(), "cat-26");
}

// The same file reached by two spellings of its path is still one file holding both roles.
TEST_F(GeoJSONHydrofabricReader_Test, one_geojson_file_named_two_ways)
{
    const std::filesystem::path both = this->write_geojson("both");
    const std::string other_spelling = (both.parent_path() / "." / both.filename()).string();
    ASSERT_NE(other_spelling, both.string());

    const std::unique_ptr<ngen::hydrofabric::HydrofabricReader> hydrofabric =
        ngen::hydrofabric::make_hydrofabric_reader(both.string(), other_spelling);
    EXPECT_EQ(hydrofabric->read_divides({})->get_size(), 3);
    EXPECT_EQ(hydrofabric->read_nexus({})->get_size(), 3);
}

// An id subset naming features of both roles must still give each role only its own.
TEST_F(GeoJSONHydrofabricReader_Test, one_geojson_file_honors_id_subsets)
{
    const std::unique_ptr<ngen::hydrofabric::HydrofabricReader> hydrofabric =
        ngen::hydrofabric::make_hydrofabric_reader(this->write_geojson("both"));

    const geojson::GeoJSON divides = hydrofabric->read_divides({"cat-67", "nex-26"});
    ASSERT_EQ(divides->get_size(), 1);
    EXPECT_NE(divides->find("cat-67"), -1);

    const geojson::GeoJSON nexus = hydrofabric->read_nexus({"cat-67", "nex-26"});
    ASSERT_EQ(nexus->get_size(), 1);
    EXPECT_NE(nexus->find("nex-26"), -1);
}

// A feature of one file holding both roles, whose id has no type or a type of neither role, can't be
// given a role, so reading either role refuses it, rather than dropping it.
TEST_F(GeoJSONHydrofabricReader_Test, one_geojson_file_refuses_features_of_no_role)
{
    for (const std::string id : {"26", "gage-1", "-1"}) {
        const std::unique_ptr<ngen::hydrofabric::HydrofabricReader> hydrofabric =
            ngen::hydrofabric::make_hydrofabric_reader(this->write_geojson(id, {point_feature(id)}));
        EXPECT_ANY_THROW(hydrofabric->read_divides({})) << id;
        EXPECT_ANY_THROW(hydrofabric->read_nexus({})) << id;
    }
}

// A pair of files is read as it stands: the nexus file's features aren't sorted by type, so one of
// no known type still comes through, as it always has.
TEST_F(GeoJSONHydrofabricReader_Test, geojson_file_pair_is_read_as_it_stands)
{
    const std::string nexuses = this->write_geojson("nexuses", {point_feature("gage-1")}, false);
    const std::unique_ptr<ngen::hydrofabric::HydrofabricReader> hydrofabric =
        ngen::hydrofabric::make_hydrofabric_reader(this->catchment_path, nexuses);

    const geojson::GeoJSON nexus = hydrofabric->read_nexus({});
    EXPECT_EQ(nexus->get_size(), 4);
    EXPECT_NE(nexus->find("gage-1"), -1);
}

// Without SQLite there is no GeoPackage implementation to dispatch to, and this is the only build
// in which that refusal is reachable -- so it is the only build that can cover it.
//
// It needs a real GeoPackage, because the format is now read from the file rather than its name,
// and this build cannot write one: the fixture builders are not compiled here. A committed
// GeoPackage serves, since recognizing one only means reading its first bytes.
#if !NGEN_WITH_SQLITE3
TEST(HydrofabricReaderFactory_NoSqlite_Test, factory_refuses_geopackage_paths)
{
    const std::string geopackage_path = utils::FileChecker::find_first_readable({
        "test/data/geopackage/example.gpkg",
        "../test/data/geopackage/example.gpkg",
        "../../test/data/geopackage/example.gpkg"
    });
    ASSERT_FALSE(geopackage_path.empty()) << "can't find test/data/geopackage/example.gpkg";

    try {
        ngen::hydrofabric::make_hydrofabric_reader(geopackage_path);
        FAIL() << "expected std::runtime_error without SQLite support";
    } catch (const std::runtime_error& e) {
        EXPECT_NE(std::string(e.what()).find("SQLite3 support required"), std::string::npos)
            << "exception message: " << e.what();
    }
}
#endif
