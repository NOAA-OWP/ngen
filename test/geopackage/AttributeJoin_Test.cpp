#include <gtest/gtest.h>

#include <algorithm>

#include <NGenConfig.h>

#include "attribute_join.hpp"
#include "features/Features.hpp"
#include "GeoPackageReader.hpp"
#include "FileChecker.h"
#include "aux_fixture_builders.hpp"

//! Ends a gtest stderr capture however the enclosing scope exits, since a capture leaked by a
//! throw aborts the next test that starts one.
class CapturedStderr
{
  public:
    CapturedStderr() { testing::internal::CaptureStderr(); }
    CapturedStderr(const CapturedStderr&) = delete;
    CapturedStderr& operator=(const CapturedStderr&) = delete;
    ~CapturedStderr() { if (this->open) testing::internal::GetCapturedStderr(); }

    //! Ends the capture, returning everything written to stderr while it was open.
    std::string str() { this->open = false; return testing::internal::GetCapturedStderr(); }

  private:
    bool open = true;
};

// Joins run against the fixture written by write_example_aux(), whose four attribute tables and
// their deliberate gaps are described there.
class AttributeJoin_Test : public ::testing::Test
{
  protected:
    //! Built once for the suite; each test joins onto its own freshly read collection.
    static void SetUpTestSuite()
    {
        path = ngen::geopackage::fixtures::write_example_aux();
    }

    //! The fixture's feature layer.
    std::shared_ptr<geojson::FeatureCollection> features()
    {
        return ngen::geopackage::make_reader(this->path).read("test");
    }

    //! The fixture's feature layer, subset to the given feature IDs.
    std::shared_ptr<geojson::FeatureCollection> features(const std::vector<std::string>& ids)
    {
        return ngen::geopackage::make_reader(this->path).read("test", ids);
    }

    //! A spec naming @p table, keyed on @p key_column, publishing columns under @p prefix.
    static ngen::geopackage::AttributeJoinSpec spec(const std::string& table,
                                                    const std::string& key_column,
                                                    const std::string& prefix,
                                                    bool required = false)
    {
        ngen::geopackage::AttributeJoinSpec declared;
        declared.table = table;
        declared.alias = prefix;
        declared.key_column = key_column;
        declared.required = required;
        return declared;
    }

    //! Join without the warnings the fixture's coverage gap provokes, for the cases not about them.
    void join_quietly(geojson::FeatureCollection& collection, const std::string& table,
                      const std::string& key_column, const std::string& prefix)
    {
        CapturedStderr capture;
        ngen::geopackage::join_attributes(collection, this->path, spec(table, key_column, prefix));
    }

    static std::string path;
};

std::string AttributeJoin_Test::path;

TEST_F(AttributeJoin_Test, join_prefixes_with_table_name)
{
    auto collection = this->features();
    join_quietly(*collection, "aux_params_one", "divide_id", "aux_params_one");

    const auto& first = collection->get_feature("First");
    ASSERT_TRUE(first != nullptr);
    EXPECT_TRUE(first->has_property("aux_params_one.int_value"));
    EXPECT_EQ(first->get_property("aux_params_one.int_value").as_natural_number(), 42);
}

TEST_F(AttributeJoin_Test, join_prefixes_with_alias)
{
    auto collection = this->features();
    join_quietly(*collection, "aux_params_one", "divide_id", "one");

    const auto& first = collection->get_feature("First");
    EXPECT_TRUE(first->has_property("one.int_value"));
    EXPECT_FALSE(first->has_property("aux_params_one.int_value"));
    EXPECT_FALSE(first->has_property("int_value"));
}

TEST_F(AttributeJoin_Test, join_maps_column_types_to_property_types)
{
    auto collection = this->features();
    join_quietly(*collection, "aux_params_one", "divide_id", "one");

    const auto& first = collection->get_feature("First");
    EXPECT_EQ(first->get_property("one.int_value").get_type(), geojson::PropertyType::Natural);
    EXPECT_EQ(first->get_property("one.int_value").as_natural_number(), 42);
    EXPECT_EQ(first->get_property("one.real_value").get_type(), geojson::PropertyType::Real);
    EXPECT_DOUBLE_EQ(first->get_property("one.real_value").as_real_number(), 3.5);
    EXPECT_EQ(first->get_property("one.text_value").get_type(), geojson::PropertyType::String);
    EXPECT_EQ(first->get_property("one.text_value").as_string(), "alpha");
}

// A NULL cell means the table carries no value for that divide, which is not the same as a value
// that happens to be null; it must not reach a model as a parameter at all.
TEST_F(AttributeJoin_Test, join_omits_null_cells)
{
    auto collection = this->features();
    join_quietly(*collection, "aux_params_one", "divide_id", "one");

    EXPECT_FALSE(collection->get_feature("First")->has_property("one.sparse_value"));
}

TEST_F(AttributeJoin_Test, join_warns_for_feature_without_row)
{
    auto collection = this->features();

    CapturedStderr capture;
    ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_one", "divide_id", "one"));
    const std::string captured = capture.str();

    // the warning goes through logging::warning, which a quiet build compiles away
    #if !NGEN_QUIET
        EXPECT_NE(captured.find("Second"), std::string::npos);
        EXPECT_NE(captured.find("aux_params_one"), std::string::npos);
        EXPECT_EQ(captured.find("First"), std::string::npos);
    #else
        EXPECT_EQ(captured, "");
    #endif

    // the warned-about feature is left alone, not given empty properties
    const auto& second = collection->get_feature("Second");
    EXPECT_FALSE(second->has_property("one.int_value"));
    EXPECT_FALSE(second->has_property("one.text_value"));
}

TEST_F(AttributeJoin_Test, join_errors_for_feature_without_row_when_required)
{
    auto collection = this->features();
    EXPECT_THROW(
        ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_one", "divide_id", "one", true)),
        std::runtime_error
    );
}

TEST_F(AttributeJoin_Test, join_succeeds_when_required_and_fully_covered)
{
    auto collection = this->features();
    ASSERT_NO_THROW(
        ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_two", "catchment_id", "two", true))
    );

    EXPECT_EQ(collection->get_feature("First")->get_property("two.donor_id").as_string(), "gauge-01");
    EXPECT_EQ(collection->get_feature("Second")->get_property("two.donor_id").as_string(), "gauge-02");
}

TEST_F(AttributeJoin_Test, join_errors_on_absent_table)
{
    auto collection = this->features();
    EXPECT_THROW(
        ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_three", "divide_id", "three")),
        std::runtime_error
    );
}

TEST_F(AttributeJoin_Test, join_errors_on_absent_key_column)
{
    auto collection = this->features();
    // aux_params_two is keyed on catchment_id, so the default key column is not present
    EXPECT_THROW(
        ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_two", "divide_id", "two")),
        std::runtime_error
    );
}

// Under partitioning a rank holds a subset of the divides, so most of a table's rows belong to
// other ranks and must pass without comment.
TEST_F(AttributeJoin_Test, join_ignores_rows_without_a_feature)
{
    auto collection = this->features({ "First" });
    ASSERT_EQ(collection->get_size(), 1);

    CapturedStderr capture;
    ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_one", "divide_id", "one"));
    const std::string captured = capture.str();

    EXPECT_EQ(collection->get_size(), 1);
    EXPECT_EQ(captured, "");
    EXPECT_EQ(collection->get_feature("First")->get_property("one.text_value").as_string(), "alpha");
}

TEST_F(AttributeJoin_Test, join_of_two_tables_keeps_shared_column_names_distinct)
{
    auto collection = this->features();

    join_quietly(*collection, "aux_params_one", "divide_id", "one");
    ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_two", "catchment_id", "two"));

    const auto& first = collection->get_feature("First");
    EXPECT_DOUBLE_EQ(first->get_property("one.real_value").as_real_number(), 3.5);
    EXPECT_DOUBLE_EQ(first->get_property("two.real_value").as_real_number(), 1.5);
    EXPECT_EQ(first->get_property("one.text_value").as_string(), "alpha");
    EXPECT_EQ(first->get_property("two.text_value").as_string(), "beta");

    // the feature table one has no row for still gets everything table two offers
    const auto& second = collection->get_feature("Second");
    EXPECT_FALSE(second->has_property("one.text_value"));
    EXPECT_EQ(second->get_property("two.text_value").as_string(), "delta");
}

// join_all is what the driver actually calls: it resolves each entry's source, applies the entries
// in order, and names the entry that failed. Below are the cases only it can fail. Each joins over
// a subset of one feature that every table covers, so none of them provokes a coverage warning.

TEST_F(AttributeJoin_Test, join_all_applies_every_entry_in_order)
{
    auto collection = this->features({ "First" });
    ngen::geopackage::join_all(
        *collection,
        { spec("aux_params_one", "divide_id", "one"), spec("aux_params_two", "catchment_id", "two") },
        this->path,
        true,
        "auxiliary_hydrofabric_attributes"
    );

    const auto& first = collection->get_feature("First");
    EXPECT_EQ(first->get_property("one.text_value").as_string(), "alpha");
    EXPECT_EQ(first->get_property("two.text_value").as_string(), "beta");
}

// An entry naming no file is read from the default source the driver supplies.
TEST_F(AttributeJoin_Test, join_all_reads_an_entry_without_a_file_from_the_default_source)
{
    auto collection = this->features({ "First" });
    ngen::geopackage::join_all(
        *collection, { spec("aux_params_one", "divide_id", "one") }, this->path, true,
        "auxiliary_hydrofabric_attributes"
    );

    EXPECT_EQ(collection->get_feature("First")->get_property("one.text_value").as_string(), "alpha");
}

// Relying on a default source that is not a GeoPackage is refused here, rather than surfacing as
// an unreadable database further down.
TEST_F(AttributeJoin_Test, join_all_refuses_a_default_source_that_is_not_a_geopackage)
{
    auto collection = this->features({ "First" });
    try {
        ngen::geopackage::join_all(
            *collection, { spec("aux_params_one", "divide_id", "one") },
            "catchments.geojson", false, "auxiliary_hydrofabric_attributes"
        );
        FAIL() << "an entry with no 'file' over a non-GeoPackage default should throw";
    } catch (const std::runtime_error& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("auxiliary_hydrofabric_attributes[0]"), std::string::npos);
        EXPECT_NE(message.find("catchments.geojson"), std::string::npos);
        EXPECT_NE(message.find("is not a GeoPackage"), std::string::npos);
    }
}

// An entry that does name a file is unaffected by the default's format, so attributes can be
// pulled from a GeoPackage beside a fabric in some other format.
TEST_F(AttributeJoin_Test, join_all_allows_a_declared_file_over_a_non_geopackage_default)
{
    auto collection = this->features({ "First" });
    ngen::geopackage::AttributeJoinSpec declared = spec("aux_params_one", "divide_id", "one");
    declared.file = this->path;

    ASSERT_NO_THROW(
        ngen::geopackage::join_all(
            *collection, { declared }, "catchments.geojson", false, "auxiliary_hydrofabric_attributes"
        )
    );
    EXPECT_EQ(collection->get_feature("First")->get_property("one.text_value").as_string(), "alpha");
}

// The joiner names the table it failed on, so the entry context must not say it a second time: a
// real regionalization table name runs to 60-odd characters, and twice is what buries the reason.
TEST_F(AttributeJoin_Test, join_all_names_the_failing_entry_without_repeating_the_table)
{
    auto collection = this->features({ "First" });
    try {
        ngen::geopackage::join_all(
            *collection,
            { spec("aux_params_one", "divide_id", "one"), spec("aux_params_absent", "divide_id", "gone") },
            this->path,
            true,
            "auxiliary_hydrofabric_attributes"
        );
        FAIL() << "an entry naming a table that does not exist should throw";
    } catch (const std::runtime_error& error) {
        const std::string message = error.what();

        // the second entry is the one that failed, and it is identified by position
        EXPECT_NE(message.find("auxiliary_hydrofabric_attributes[1]"), std::string::npos);
        EXPECT_EQ(message.find("auxiliary_hydrofabric_attributes[0]"), std::string::npos);

        std::size_t occurrences = 0;
        for (std::size_t at = message.find("aux_params_absent"); at != std::string::npos;
             at = message.find("aux_params_absent", at + 1)) {
            occurrences++;
        }
        EXPECT_EQ(occurrences, 1u) << "table named " << occurrences << " times in: " << message;
    }
}

// join_all indexes the collection once for all of its entries, but which features an entry covered
// is still that entry's own business: a feature one table covers is not thereby covered by the next.
TEST_F(AttributeJoin_Test, join_all_checks_each_entry_coverage_on_its_own)
{
    // aux_params_two covers both features and aux_params_one only "First", so only the latter warns
    auto collection = this->features();
    {
        CapturedStderr capture;
        ASSERT_NO_THROW(ngen::geopackage::join_all(
            *collection,
            { spec("aux_params_one", "divide_id", "one"), spec("aux_params_two", "catchment_id", "two", true) },
            this->path,
            true,
            "auxiliary_hydrofabric_attributes"
        ));
        const std::string captured = capture.str();

        #if !NGEN_QUIET
            EXPECT_NE(captured.find("aux_params_one"), std::string::npos);
            EXPECT_EQ(captured.find("aux_params_two"), std::string::npos);
        #else
            EXPECT_EQ(captured, "");
        #endif
    }
    EXPECT_TRUE(collection->get_feature("First")->has_property("one.text_value"));
    EXPECT_TRUE(collection->get_feature("First")->has_property("two.text_value"));
    EXPECT_FALSE(collection->get_feature("Second")->has_property("one.text_value"));
    EXPECT_TRUE(collection->get_feature("Second")->has_property("two.text_value"));

    // with the fully covering table first, the gap in the one after it must still be found
    auto reordered = this->features();
    try {
        ngen::geopackage::join_all(
            *reordered,
            { spec("aux_params_two", "catchment_id", "two", true), spec("aux_params_one", "divide_id", "one", true) },
            this->path,
            true,
            "auxiliary_hydrofabric_attributes"
        );
        FAIL() << "a required entry not covering every feature should throw";
    } catch (const std::runtime_error& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("auxiliary_hydrofabric_attributes[1]"), std::string::npos) << message;
        EXPECT_NE(message.find("Second"), std::string::npos) << message;
    }
}

// Every feature sharing an id gets each entry's columns when join_all applies several entries.
TEST_F(AttributeJoin_Test, join_all_reaches_every_feature_sharing_an_id)
{
    auto collection = this->features({ "First" });
    collection->add_feature(this->features({ "First" })->get_feature("First"));
    ASSERT_EQ(collection->get_size(), 2);

    ngen::geopackage::join_all(
        *collection,
        { spec("aux_params_one", "divide_id", "one", true), spec("aux_params_two", "catchment_id", "two", true) },
        this->path,
        true,
        "auxiliary_hydrofabric_attributes"
    );

    for (int i = 0; i < 2; i++) {
        EXPECT_EQ(collection->get_feature(i)->get_property("one.text_value").as_string(), "alpha") << i;
        EXPECT_EQ(collection->get_feature(i)->get_property("two.text_value").as_string(), "beta") << i;
    }
}

// The joiner takes its own GeoPackage path, so an attribute table can live in a different file
// than the fabric was read from, e.g. a base hydrofabric beside a regionalization overlay.
TEST_F(AttributeJoin_Test, join_reads_the_table_from_a_separate_geopackage)
{
    const std::string base_path = utils::FileChecker::find_first_readable({
        "test/data/geopackage/example.gpkg",
        "../test/data/geopackage/example.gpkg",
        "../../test/data/geopackage/example.gpkg"
    });
    ASSERT_FALSE(base_path.empty()) << "can't find test/data/geopackage/example.gpkg";

    std::shared_ptr<geojson::FeatureCollection> collection =
        ngen::geopackage::make_reader(base_path).read("test", {});

    CapturedStderr capture;  // "Second" has no aux_params_one row
    ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_one", "divide_id", "one"));

    const auto& first = collection->get_feature("First");
    ASSERT_TRUE(first != nullptr);
    EXPECT_DOUBLE_EQ(first->get_property("one.real_value").as_real_number(), 3.5);
    EXPECT_EQ(first->get_property("one.text_value").as_string(), "alpha");
    EXPECT_FALSE(collection->get_feature("Second")->has_property("one.real_value"));
}

// A composed name already on the feature belongs to the fabric layer or to an earlier entry, and
// keeping it would hand the model that other value under this table's name.
TEST_F(AttributeJoin_Test, join_errors_on_property_name_already_present)
{
    auto collection = this->features({ "First" });
    join_quietly(*collection, "aux_params_one", "divide_id", "one");

    EXPECT_THROW(
        ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_one", "divide_id", "one")),
        std::runtime_error
    );
    EXPECT_EQ(collection->get_feature("First")->get_property("one.text_value").as_string(), "alpha");
}

// Prefixes are unique across config entries, but two entries can still compose the same property
// name, e.g. alias "one" over a column "shared.x" and alias "one.shared" over a column "x".
TEST_F(AttributeJoin_Test, join_errors_on_property_name_from_another_table)
{
    auto collection = this->features({ "First" });
    join_quietly(*collection, "aux_params_one", "divide_id", "shared");

    EXPECT_THROW(
        ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_two", "catchment_id", "shared")),
        std::runtime_error
    );
}

// Which of two rows keyed the same a scan reaches first can change when a GeoPackage is rebuilt,
// so taking one silently would make model output depend on the file's layout.
TEST_F(AttributeJoin_Test, join_errors_on_duplicate_keyed_rows)
{
    auto collection = this->features();
    EXPECT_THROW(
        ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_dupe", "divide_id", "dupe")),
        std::runtime_error
    );
}

// Only rows for divides this run holds are joined, so a duplicate elsewhere in a whole-hydrofabric
// table is another rank's problem, not this one's.
TEST_F(AttributeJoin_Test, join_ignores_duplicate_rows_for_absent_features)
{
    auto collection = this->features({ "Second" });
    ASSERT_NO_THROW(
        ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_dupe", "divide_id", "dupe", true))
    );

    EXPECT_DOUBLE_EQ(collection->get_feature("Second")->get_property("dupe.dupe_value").as_real_number(), 3.5);
}

// A cell of a type no property can hold is skipped like a NULL, rather than becoming a property
// holding some stand-in value.
TEST_F(AttributeJoin_Test, join_omits_cells_of_unconvertible_type)
{
    auto collection = this->features();
    ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_blob", "divide_id", "blob", true));

    const auto& first = collection->get_feature("First");
    EXPECT_FALSE(first->has_property("blob.blob_value"));
    EXPECT_EQ(first->get_property("blob.int_value").as_natural_number(), 11);
}

// Nothing keeps a collection to one feature per id, and a feature sharing an id is as much the
// subject of that id's row as the one indexed under it.
TEST_F(AttributeJoin_Test, join_reaches_every_feature_sharing_an_id)
{
    auto collection = this->features({ "First" });
    collection->add_feature(this->features({ "First" })->get_feature("First"));
    ASSERT_EQ(collection->get_size(), 2);

    ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_one", "divide_id", "one", true));

    EXPECT_EQ(collection->get_feature(0)->get_property("one.text_value").as_string(), "alpha");
    EXPECT_EQ(collection->get_feature(1)->get_property("one.text_value").as_string(), "alpha");
}

// The gap is one id with no row, so it is reported once however many features carry that id, and
// is still a gap when the entry is required.
TEST_F(AttributeJoin_Test, join_reports_a_missing_row_once_for_a_shared_id)
{
    auto collection = this->features({ "Second" });
    collection->add_feature(this->features({ "Second" })->get_feature("Second"));
    ASSERT_EQ(collection->get_size(), 2);

    CapturedStderr capture;
    ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_one", "divide_id", "one"));
    const std::string captured = capture.str();

    #if !NGEN_QUIET
        EXPECT_NE(captured.find("Second"), std::string::npos);
        EXPECT_EQ(std::count(captured.begin(), captured.end(), '\n'), 1);
    #else
        EXPECT_EQ(captured, "");
    #endif

    EXPECT_THROW(
        ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_one", "divide_id", "one", true)),
        std::runtime_error
    );
}

// A coverage report names unmatched features in the order the collection holds them, each id once,
// so the same collection always yields the same message.
TEST_F(AttributeJoin_Test, join_reports_missing_rows_in_collection_order)
{
    auto collection = this->features({ "Second" });
    for (const std::string id : { "Zulu", "Alpha", "Zulu" }) {
        collection->add_feature(std::make_shared<geojson::PointFeature>(
            geojson::PointFeature(geojson::coordinate_t(1.0, 2.0), id)
        ));
    }
    ASSERT_EQ(collection->get_size(), 4);

    try {
        ngen::geopackage::join_attributes(*collection, this->path, spec("aux_params_one", "divide_id", "one", true));
        FAIL() << "a required table covering none of the features should throw";
    } catch (const std::runtime_error& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("3 features have no row"), std::string::npos) << message;
        EXPECT_NE(message.find(": Second, Zulu, Alpha"), std::string::npos) << message;
    }
}

// The read path has always refused SQLite's internal tables; the join path shares that check.
TEST_F(AttributeJoin_Test, join_errors_on_sqlite_internal_table)
{
    auto collection = this->features();
    EXPECT_THROW(
        ngen::geopackage::join_attributes(*collection, this->path, spec("sqlite_master", "divide_id", "master")),
        std::runtime_error
    );
}

// A bare SQLite result code leaves the operator guessing which declaration named the file.
TEST_F(AttributeJoin_Test, join_names_the_table_when_the_geopackage_cannot_be_opened)
{
    auto collection = this->features();

    try {
        ngen::geopackage::join_attributes(
            *collection, "test/data/geopackage/no_such_file.gpkg", spec("aux_params_one", "divide_id", "one")
        );
        FAIL() << "joining from a GeoPackage that cannot be opened should throw";
    } catch (const std::runtime_error& error) {
        const std::string message = error.what();
        EXPECT_NE(message.find("aux_params_one"), std::string::npos);
        EXPECT_NE(message.find("no_such_file.gpkg"), std::string::npos);
    }
}
