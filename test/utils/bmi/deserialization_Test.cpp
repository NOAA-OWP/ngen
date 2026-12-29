/*
Author: Nels Frazier
Copyright (C) 2025 Lynker
------------------------------------------------------------------------
Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
------------------------------------------------------------------------
Restore-side unit tests. The happy-path tests prepare a checkpoint file by
hand (using the record helpers directly), then run the deserialization
protocol and assert that SetValue(ngen::serialization_state, ...) flowed.
This keeps the restore tests independent of the save protocol.

One integration test at the end runs save -> restore end-to-end on the
same path to cover the full feedback loop.
*/
#ifdef NGEN_BMI_CPP_LIB_TESTS_ACTIVE

#include "Bmi_Cpp_Adapter.hpp"
#include "FileChecker.h"
#include "MockConfig.hpp"
#include "protocols.hpp"
#include "serialization_record.hpp"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "test_temp_paths.hpp"

#include <cstdio>
#include <fstream>
#include <sys/stat.h>
#include <vector>

using models::bmi::protocols::NgenBmiProtocols;
using models::bmi::protocols::Protocol;
using models::bmi::protocols::RunStatus;
using models::bmi::protocols::ProtocolError;
using models::bmi::protocols::SerializationRecord;
using models::bmi::protocols::write_record;
using nonstd::expected_lite::expected;
using ::testing::MatchesRegex;

#ifndef BMI_TEST_CPP_LOCAL_LIB_NAME
#ifdef __APPLE__
#define BMI_TEST_CPP_LOCAL_LIB_NAME "libtestbmicppmodel.dylib"
#else
#ifdef __GNUC__
#define BMI_TEST_CPP_LOCAL_LIB_NAME "libtestbmicppmodel.so"
#endif
#endif
#endif

#define CREATOR_FUNC   "bmi_model_create"
#define DESTROYER_FUNC "bmi_model_destroy"

using namespace models::bmi;

namespace {
bool file_exists(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// Helper: produce a payload that the test_bmi_cpp model will accept via
// SetValue(ngen::serialization_state, ...). The model's on-disk layout is:
//     [current_model_time: double][input_var_1: double][input_var_2: double]
//     [output_var_1: double][output_var_2: double]
// All packed, native-endian, 40 bytes total. This mirrors the create
// routine in extern/test_bmi_cpp/include/test_bmi_cpp.hpp.
std::vector<char> make_payload(double t, double i1, double i2, double o1, double o2) {
    std::vector<char> buf(5 * sizeof(double));
    char* p = buf.data();
    std::memcpy(p, &t, sizeof(double));
    std::memcpy(p + 1 * sizeof(double), &i1, sizeof(double));
    std::memcpy(p + 2 * sizeof(double), &i2, sizeof(double));
    std::memcpy(p + 3 * sizeof(double), &o1, sizeof(double));
    std::memcpy(p + 4 * sizeof(double), &o2, sizeof(double));
    return buf;
}

// Append a pre-built record to the checkpoint file at @p path.
void append_record(const std::string& path, const SerializationRecord& rec) {
    std::ofstream out(path, std::ios::binary | std::ios::app);
    ASSERT_TRUE(out.good());
    ASSERT_TRUE(write_record(out, rec).has_value());
}
} // namespace

class Bmi_Cpp_Test_Adapter_For_Deserialization : public ::testing::Test {
  protected:
    void SetUp() override;
    void TearDown() override;
    std::string file_search(const std::vector<std::string>& dirs, const std::string& basename);

    std::string config_file_name_0;
    std::string lib_file_name_0;
    std::string bmi_module_type_name_0;
    std::unique_ptr<Bmi_Cpp_Adapter> adapter;
};

void Bmi_Cpp_Test_Adapter_For_Deserialization::SetUp() {
    std::vector<std::string> cfg_paths = {
        "test/data/bmi/test_bmi_c/",
        "./test/data/bmi/test_bmi_c/",
        "../test/data/bmi/test_bmi_c/",
        "../../test/data/bmi/test_bmi_c/",
    };
    config_file_name_0 = file_search(cfg_paths, "test_bmi_c_config_0.txt");

    std::vector<std::string> lib_dirs = {
        "./test-libs/test_bmi_cpp/",
        "../test-libs/test_bmi_cpp/",
        "../../test-libs/test_bmi_cpp/"
    };
    lib_file_name_0        = file_search(lib_dirs, BMI_TEST_CPP_LOCAL_LIB_NAME);
    bmi_module_type_name_0 = "test_bmi_cpp";
    adapter                = std::make_unique<Bmi_Cpp_Adapter>(
        bmi_module_type_name_0,
        lib_file_name_0,
        config_file_name_0,
        true,
        CREATOR_FUNC,
        DESTROYER_FUNC
    );
}

void Bmi_Cpp_Test_Adapter_For_Deserialization::TearDown() {
}

std::string Bmi_Cpp_Test_Adapter_For_Deserialization::file_search(
    const std::vector<std::string>& dirs,
    const std::string& basename
) {
    std::vector<std::string> combos;
    for (auto& d : dirs) combos.push_back(d + basename);
    return utils::FileChecker::find_first_readable(combos);
}

class Bmi_Deserialization_Test : public Bmi_Cpp_Test_Adapter_For_Deserialization {
  protected:
    void SetUp() override {
        Bmi_Cpp_Test_Adapter_For_Deserialization::SetUp();
        model      = std::shared_ptr<models::bmi::Bmi_Adapter>(adapter.release());
        model_name = model->GetComponentName();

        path = ngen::test::test_temp_path("checkpoint.ckpt").string();
    }

    // Read the model's five serialized scalars via BMI so tests can assert
    // on model state after restore.
    void snapshot(double& t, double& i1, double& i2, double& o1, double& o2) {
        t = model->GetCurrentTime();
        model->GetValue("INPUT_VAR_1", &i1);
        model->GetValue("INPUT_VAR_2", &i2);
        model->GetValue("OUTPUT_VAR_1", &o1);
        model->GetValue("OUTPUT_VAR_2", &o2);
    }

    std::string model_name;
    std::shared_ptr<models::bmi::Bmi_Adapter> model;
    std::string path;
};

// ---------------------------------------------------------------------
// Configuration-level parity tests.
// ---------------------------------------------------------------------

TEST_F(Bmi_Deserialization_Test, bad_model) {
    model           = nullptr;
    auto properties = DeserializationMock(path).as_json_property();
    testing::internal::CaptureStderr();
    auto protocols = NgenBmiProtocols(model, properties);
    auto result    = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error().error_code(), models::bmi::protocols::Error::UNITIALIZED_MODEL);
    (void)testing::internal::GetCapturedStderr(); // drain to avoid cross-test bleed
}

TEST_F(Bmi_Deserialization_Test, default_construct) {
    auto protocols = NgenBmiProtocols();
    testing::internal::CaptureStderr();
    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error().error_code(), models::bmi::protocols::Error::UNITIALIZED_MODEL);
    (void)testing::internal::GetCapturedStderr();
}

TEST_F(Bmi_Deserialization_Test, unconfigured) {
    auto properties = noneConfig;
    testing::internal::CaptureStderr();
    auto protocols = NgenBmiProtocols(model, properties);
    // No config -> protocol is silently disabled regardless of file state.
    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, RunStatus::disabled)
        << "an unconfigured protocol reported that it ran";
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
}

TEST_F(Bmi_Deserialization_Test, disabled) {
    // restore sub-block present but check=false must be a no-op even when
    // records exist for this id.
    append_record(
        path,
        SerializationRecord{model_name, 0, int64_t{0}, make_payload(0, 1, 2, 3, 4)}
    );
    boost::property_tree::ptree ptree;
    boost::property_tree::ptree top;
    top.put("path", path);
    boost::property_tree::ptree restore;
    restore.put("check", false);
    top.add_child("restore", restore);
    ptree.add_child("serialization", top);
    auto props = geojson::JSONProperty("serialization", ptree).get_values();

    auto protocols = NgenBmiProtocols(model, props);
    double t_before, i1, i2, o1, o2;
    snapshot(t_before, i1, i2, o1, o2);
    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, RunStatus::disabled)
        << "a protocol turned off by its own configuration reported that it ran";

    // Disabled protocol must not have touched the model.
    double t_after;
    snapshot(t_after, i1, i2, o1, o2);
    EXPECT_EQ(t_after, t_before);
}

TEST_F(Bmi_Deserialization_Test, missing_path) {
    // restore block without top-level path -> warn and disable.
    boost::property_tree::ptree ptree;
    boost::property_tree::ptree top;
    boost::property_tree::ptree restore;
    restore.put("check", true);
    top.add_child("restore", restore);
    ptree.add_child("serialization", top);
    auto props = geojson::JSONProperty("serialization", ptree).get_values();

    testing::internal::CaptureStderr();
    auto protocols     = NgenBmiProtocols(model, props);
    std::string output = testing::internal::GetCapturedStderr();
    EXPECT_THAT(
        output,
        testing::HasSubstr("Warning(Protocol)::deserialization: 'path' not specified")
    );
}

// A `path` inside the `restore` sub-block overrides the top-level `path`.
// The restore side reads from the sub-block path; the top-level path is
// ignored even if it also exists on disk.
TEST_F(Bmi_Deserialization_Test, restore_sub_block_path_overrides_top_level) {
    const std::string top_path = path + ".top";
    const std::string sub_path = path + ".sub";

    // Prime each file with a *different* payload so we can tell which
    // file the restore actually read from.
    append_record(
        top_path,
        SerializationRecord{model_name, 0, int64_t{0}, make_payload(111.0, 1.0, 1.0, 1.0, 1.0)}
    );
    append_record(
        sub_path,
        SerializationRecord{model_name, 0, int64_t{0}, make_payload(222.0, 2.0, 2.0, 2.0, 2.0)}
    );

    auto properties =
        DeserializationMock(top_path, /*step*/ "0").with_restore_path(sub_path).as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);
    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    ASSERT_TRUE(result.has_value());

    // The sub-block path's payload (222.0) must win, not the top-level (111.0).
    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, 222.0);
    EXPECT_EQ(i1, 2.0);
}

// A `path` under `restore` alone (no top-level `path`) is sufficient to
// enable the restore protocol.
TEST_F(Bmi_Deserialization_Test, restore_sub_block_path_only) {
    append_record(
        path,
        SerializationRecord{model_name, 0, int64_t{0}, make_payload(9.0, 1.5, 2.5, 3.5, 4.5)}
    );

    auto properties = DeserializationMock::without_path(/*step*/ "0").with_restore_path(path).as_json_property();
    testing::internal::CaptureStderr();
    auto protocols = NgenBmiProtocols(model, properties);
    // No "'path' not specified" warning must fire — the sub-block path satisfies it.
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "");

    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    ASSERT_TRUE(result.has_value());

    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, 9.0);
    EXPECT_EQ(i1, 1.5);
}

// ---------------------------------------------------------------------
// Restore semantics.
// ---------------------------------------------------------------------

TEST_F(Bmi_Deserialization_Test, restore_fixed_step) {
    // Pre-populate the file with two records for this id at different steps,
    // plus a distractor record for a different id.
    append_record(
        path,
        SerializationRecord{model_name, 0, int64_t{0}, make_payload(0.0, 1.0, 2.0, 3.0, 4.0)}
    );
    append_record(
        path,
        SerializationRecord{"other", 0, int64_t{0}, make_payload(999.0, 9.0, 9.0, 9.0, 9.0)}
    );
    append_record(
        path,
        SerializationRecord{model_name, 5, int64_t{300}, make_payload(500.0, 5.0, 6.0, 7.0, 8.0)}
    );

    // Ask for step=0. The distractor must be ignored; the step=5 record must not win.
    auto properties = DeserializationMock(path, /*step*/ "0").as_json_property();
    auto protocols  = NgenBmiProtocols(model, properties);
    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    ASSERT_TRUE(result.has_value());

    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, 0.0);
    EXPECT_EQ(i1, 1.0);
    EXPECT_EQ(i2, 2.0);
    EXPECT_EQ(o1, 3.0);
    EXPECT_EQ(o2, 4.0);
}

TEST_F(Bmi_Deserialization_Test, restore_latest_step) {
    // Two records for this id at different steps -> "latest" must pick the
    // higher time_step (not order of appearance).
    append_record(
        path,
        SerializationRecord{model_name, 5, int64_t{300}, make_payload(500.0, 5.0, 6.0, 7.0, 8.0)}
    );
    append_record(
        path,
        SerializationRecord{model_name, 0, int64_t{0}, make_payload(0.0, 1.0, 2.0, 3.0, 4.0)}
    );

    auto properties = DeserializationMock(path, /*step*/ "latest").as_json_property();
    auto protocols  = NgenBmiProtocols(model, properties);
    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    ASSERT_TRUE(result.has_value());

    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, 500.0);
    EXPECT_EQ(i1, 5.0);
}

/** With no separators declared, a subset entry matches a whole id exactly. */
TEST_F(Bmi_Deserialization_Test, id_subset_without_separators_matches_whole_ids) {
    const std::string record_id = "cat-1:" + model_name;
    append_record(
        path,
        SerializationRecord{record_id, 0, int64_t{0}, make_payload(7.5, 1.0, 2.0, 3.0, 4.0)}
    );

    // The entry is the whole id, and no separators are declared.
    auto properties =
        DeserializationMock(path, /*step*/ "latest").with_id_subset({record_id}).as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);

    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", record_id));
    ASSERT_TRUE(result.has_value());

    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, 7.5);
}

/** And a leading segment alone matches nothing, scoping the index to nothing. */
TEST_F(Bmi_Deserialization_Test, id_subset_without_separators_does_not_match_a_prefix) {
    const std::string record_id = "cat-1:" + model_name;
    append_record(
        path,
        SerializationRecord{record_id, 0, int64_t{0}, make_payload(7.5, 1.0, 2.0, 3.0, 4.0)}
    );

    auto properties = DeserializationMock(path, /*step*/ "latest", /*fatal*/ false)
                          .with_id_subset({"cat-1"})
                          .as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);

    testing::internal::CaptureStderr();
    EXPECT_FALSE(protocols.run(Protocol::DESERIALIZATION,
                               make_context(0, 2, "t0", record_id)).has_value());
    (void)testing::internal::GetCapturedStderr();
}

TEST_F(Bmi_Deserialization_Test, id_subset_matches_compound_prefix) {
    // Subset entries name just the primary identity ("cat-1"), while
    // record ids may carry one or more qualifiers separated by `:`
    // ("cat-1:<some-qualifier>"). The index filter must normalize to
    // the primary-identity prefix on both sides; comparing the full
    // record id against a primary-only subset entry would filter the
    // record out.
    const std::string record_id = "cat-1:" + model_name;
    append_record(
        path,
        SerializationRecord{record_id, 0, int64_t{0}, make_payload(7.5, 1.0, 2.0, 3.0, 4.0)}
    );

    // Subset entry is the primary identity only.
    auto properties =
        DeserializationMock(path, /*step*/ "latest").with_id_subset({"cat-1"}).with_id_separators(":.").as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);

    // Lookup still uses the full record id (`by_id_` is keyed by the
    // full string; only the build-time subset filter normalizes).
    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", record_id));
    ASSERT_TRUE(result.has_value());

    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, 7.5);
    EXPECT_EQ(i1, 1.0);
    EXPECT_EQ(i2, 2.0);
}

TEST_F(Bmi_Deserialization_Test, id_subset_matches_multi_submodule_prefix) {
    // Record ids can also use `.` as a sub-index delimiter:
    // "primary.<sub>:<qualifier>...". Verify the prefix split treats
    // `.` and `:` symmetrically as primary-identity terminators.
    const std::string record_id = "cat-1.2:" + model_name + ":multi_owner";
    append_record(
        path,
        SerializationRecord{record_id, 0, int64_t{0}, make_payload(11.0, 1.0, 2.0, 3.0, 4.0)}
    );

    auto properties =
        DeserializationMock(path, /*step*/ "latest").with_id_subset({"cat-1"}).with_id_separators(":.").as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);

    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", record_id));
    ASSERT_TRUE(result.has_value());

    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, 11.0);
}

TEST_F(Bmi_Deserialization_Test, id_subset_does_not_match_unrelated_prefix) {
    // Whole-token prefix comparison: "cat-1" must not match a record
    // whose primary-identity prefix is "cat-10" (no accidental
    // string-prefix overlap). The split happens at the first delimiter,
    // not at the subset entry's length, so prefixes are compared as
    // whole tokens.
    const std::string record_id = "cat-10:" + model_name;
    append_record(path, SerializationRecord{record_id, 0, int64_t{0}, make_payload(0, 1, 2, 3, 4)});

    auto properties = DeserializationMock(path, /*step*/ "latest", /*fatal*/ false)
                          .with_id_subset({"cat-1"}).with_id_separators(":.")
                          .as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);
    testing::internal::CaptureStderr();
    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", record_id));
    EXPECT_FALSE(result.has_value());
    (void)testing::internal::GetCapturedStderr();
}

TEST_F(Bmi_Deserialization_Test, missing_id_warns) {
    // File exists but nothing matches this id.
    append_record(
        path,
        SerializationRecord{"some-other-id", 0, int64_t{0}, make_payload(0, 1, 2, 3, 4)}
    );

    auto properties =
        DeserializationMock(path, /*step*/ "latest", /*fatal*/ false).as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);
    auto result    = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(
        result.error().to_string(),
        testing::HasSubstr("Warning(Protocol)::deserialization:")
    );
    EXPECT_THAT(result.error().to_string(), testing::HasSubstr("no matching record"));
}

TEST_F(Bmi_Deserialization_Test, missing_id_throws) {
    append_record(
        path,
        SerializationRecord{"some-other-id", 0, int64_t{0}, make_payload(0, 1, 2, 3, 4)}
    );

    auto properties =
        DeserializationMock(path, /*step*/ "latest", /*fatal*/ true).as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);
    ASSERT_THROW(
        (void)protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name)),
        ProtocolError
    );
}

TEST_F(Bmi_Deserialization_Test, missing_step_warns) {
    // Id matches, but not at the requested step.
    append_record(
        path,
        SerializationRecord{model_name, 0, int64_t{0}, make_payload(0, 1, 2, 3, 4)}
    );

    auto properties = DeserializationMock(path, /*step*/ "5", /*fatal*/ false).as_json_property();
    auto protocols  = NgenBmiProtocols(model, properties);
    auto result = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(
        result.error().to_string(),
        testing::HasSubstr("no matching record for id '" + model_name + "' at step 5")
    );
}

TEST_F(Bmi_Deserialization_Test, missing_file_warns) {
    // File doesn't exist at all.
    ASSERT_FALSE(file_exists(path));
    auto properties =
        DeserializationMock(path, /*step*/ "latest", /*fatal*/ false).as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);
    auto result    = protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error().to_string(), testing::HasSubstr("no matching record"));
}

// ---------------------------------------------------------------------
// Timestamp-based restore (v2 format).
// ---------------------------------------------------------------------

TEST_F(Bmi_Deserialization_Test, restore_by_timestamp) {
    // Three records for this id at distinct timestamps. Config picks one by
    // exact timestamp match (int64 seconds-since-epoch-style), independent
    // of time_step.
    append_record(
        path,
        SerializationRecord{
            model_name,
            0,
            int64_t{1448928000},
            make_payload(0.0, 1.0, 2.0, 3.0, 4.0)
        }
    );
    append_record(
        path,
        SerializationRecord{
            model_name,
            1,
            int64_t{1448931600},
            make_payload(100.0, 11., 12., 13., 14.)
        }
    );
    append_record(
        path,
        SerializationRecord{
            model_name,
            2,
            int64_t{1448935200},
            make_payload(200.0, 21., 22., 23., 24.)
        }
    );

    auto properties = DeserializationMock::by_timestamp(path, "1448931600").as_json_property();
    auto protocols  = NgenBmiProtocols(model, properties);
    auto result =
        protocols.run(Protocol::DESERIALIZATION, make_context(0, 0, "unused", model_name));
    ASSERT_TRUE(result.has_value());

    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, 100.0);
    EXPECT_EQ(i1, 11.0);
}

TEST_F(Bmi_Deserialization_Test, restore_timestamp_wins_over_step) {
    // Two records at different (step, timestamp) pairs. Config specifies both,
    // timestamp wins — we must land on the timestamp-matched record, not the
    // step-matched one.
    append_record(
        path,
        SerializationRecord{model_name, 5, int64_t{300}, make_payload(500.0, 5.0, 6.0, 7.0, 8.0)}
    );
    append_record(
        path,
        SerializationRecord{model_name, 0, int64_t{0}, make_payload(0.0, 1.0, 2.0, 3.0, 4.0)}
    );

    // Asking for step=5 AND timestamp=0; the timestamp's record (step 0) must win.
    auto properties =
        DeserializationMock::both(path, /*step*/ "5", /*timestamp*/ "0").as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);
    auto result =
        protocols.run(Protocol::DESERIALIZATION, make_context(0, 0, "unused", model_name));
    ASSERT_TRUE(result.has_value());

    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, 0.0);
    EXPECT_EQ(i1, 1.0);
}

TEST_F(Bmi_Deserialization_Test, missing_timestamp_warns) {
    // Id matches but no record has the requested timestamp.
    append_record(
        path,
        SerializationRecord{model_name, 0, int64_t{1448928000}, make_payload(0, 1, 2, 3, 4)}
    );

    auto properties =
        DeserializationMock::by_timestamp(path, "1577836800", /*fatal*/ false).as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);
    auto result =
        protocols.run(Protocol::DESERIALIZATION, make_context(0, 0, "unused", model_name));
    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error().to_string(), testing::HasSubstr("at timestamp '1577836800'"));
}

// A `restore.timestamp` config value that doesn't parse as a numeric
// epoch and doesn't match TIMESTAMP_STRPTIME_FORMAT is a configuration
// error. With `fatal: false` the restore is disabled with a logged
// PROTOCOL_WARNING; with `fatal: true` the protocol's `initialize`
// throws out of construction.
TEST_F(Bmi_Deserialization_Test, unparseable_timestamp_warns_when_non_fatal) {
    auto properties = DeserializationMock::by_timestamp(
                          path, /*timestamp=*/"definitely-not-an-epoch", /*fatal*/ false
    )
                          .as_json_property();

    testing::internal::CaptureStderr();
    auto              protocols = NgenBmiProtocols(model, properties);
    const std::string captured  = testing::internal::GetCapturedStderr();

    // The warning surfaced via stderr, named the protocol, the
    // offending input, and pointed at the parser doc.
    EXPECT_THAT(captured, testing::HasSubstr("Warning(Protocol)::deserialization:"));
    EXPECT_THAT(captured, testing::HasSubstr("'definitely-not-an-epoch'"));
    EXPECT_THAT(captured, testing::HasSubstr("is not parseable"));
    EXPECT_THAT(captured, testing::HasSubstr("record.hpp::parse_timestamp"));

    // Restore is disabled — subsequent run() is a no-op (no throw,
    // no record lookup), returns the success arm.
    auto result =
        protocols.run(Protocol::DESERIALIZATION, make_context(0, 0, "unused", model_name));
    EXPECT_TRUE(result.has_value());
}

TEST_F(Bmi_Deserialization_Test, unparseable_timestamp_throws_when_fatal) {
    auto properties = DeserializationMock::by_timestamp(
                          path, /*timestamp=*/"definitely-not-an-epoch", /*fatal*/ true
    )
                          .as_json_property();

    // The throw lands inside `NgenDeserializationProtocol::initialize`,
    // which is called from the protocol's constructor — so the
    // NgenBmiProtocols container construction itself propagates.
    EXPECT_THROW({ (void)NgenBmiProtocols(model, properties); }, ProtocolError);
}

// ---------------------------------------------------------------------
// Integration: save -> restore round trip, one configuration, one file.
// ---------------------------------------------------------------------

TEST_F(Bmi_Deserialization_Test, save_restore_roundtrip) {
    // Single config drives both save and restore; both sub-blocks share the path.
    auto properties =
        DeserializationMock(path, /*step*/ "latest").with_save(/*frequency*/ 1).as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);

    // Prime model with distinct scalars, step once, then capture the state.
    double input1 = 7.5, input2 = 3.25;
    model->SetValue("INPUT_VAR_1", &input1);
    model->SetValue("INPUT_VAR_2", &input2);
    model->Update();

    double t_ref, i1_ref, i2_ref, o1_ref, o2_ref;
    snapshot(t_ref, i1_ref, i2_ref, o1_ref, o2_ref);

    // Save at step 1.
    auto save_r = protocols.run(Protocol::SERIALIZATION, make_context(1, 3, "3600", model_name));
    ASSERT_TRUE(save_r.has_value());
    ASSERT_TRUE(file_exists(path));

    // Advance the model so its state diverges.
    model->Update();
    model->Update();
    ASSERT_NE(model->GetCurrentTime(), t_ref);

    // Restore (step=latest finds the only record we wrote: step 1).
    auto restore_r =
        protocols.run(Protocol::DESERIALIZATION, make_context(0, 0, "restore", model_name));
    ASSERT_TRUE(restore_r.has_value());

    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, t_ref);
    EXPECT_EQ(i1, i1_ref);
    EXPECT_EQ(i2, i2_ref);
    EXPECT_EQ(o1, o1_ref);
    EXPECT_EQ(o2, o2_ref);
}

// Same integration as above but restore is keyed by timestamp — verifies
// the save protocol actually persisted ctx.timestamp and the restore side
// found the record via that field rather than a step match. Uses a
// numeric timestamp string so the string->int64 parse on both sides
// yields a matching on-disk value.
TEST_F(Bmi_Deserialization_Test, save_restore_roundtrip_by_timestamp) {
    const std::string save_timestamp = "1448931600"; // 2015-12-01 01:00:00 UTC
    auto properties                  = DeserializationMock::by_timestamp(path, save_timestamp)
                          .with_save(/*frequency*/ 1)
                          .as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);

    double input1 = 4.0, input2 = 2.0;
    model->SetValue("INPUT_VAR_1", &input1);
    model->SetValue("INPUT_VAR_2", &input2);
    model->Update();

    double t_ref, i1_ref, i2_ref, o1_ref, o2_ref;
    snapshot(t_ref, i1_ref, i2_ref, o1_ref, o2_ref);

    // Save with the timestamp we'll later restore by.
    auto save_r =
        protocols.run(Protocol::SERIALIZATION, make_context(1, 3, save_timestamp, model_name));
    ASSERT_TRUE(save_r.has_value());

    // Advance, then restore — the record was keyed by timestamp, not step.
    model->Update();
    model->Update();
    ASSERT_NE(model->GetCurrentTime(), t_ref);

    auto restore_r =
        protocols.run(Protocol::DESERIALIZATION, make_context(0, 0, "unused", model_name));
    ASSERT_TRUE(restore_r.has_value());

    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, t_ref);
    EXPECT_EQ(i1, i1_ref);
    EXPECT_EQ(i2, i2_ref);
}

// Integration: restore from one file, save to a different file. This
// is the write-forward pattern — the run is seeded from a prior
// checkpoint and its own outputs go somewhere new. Verifies the two
// sub-block paths resolve to distinct FileBackend instances.
TEST_F(Bmi_Deserialization_Test, save_restore_roundtrip_split_paths) {
    const std::string restore_path = path + ".restore_from";
    const std::string save_path    = path + ".save_to";

    // Pre-populate the restore file only; the save file starts empty.
    append_record(
        restore_path,
        SerializationRecord{model_name, 0, int64_t{0}, make_payload(9.0, 1.5, 2.5, 3.5, 4.5)}
    );

    // No top-level `path` — both directions carry their own.
    auto properties = DeserializationMock::without_path(/*step*/ "0")
                          .with_restore_path(restore_path)
                          .with_save(/*frequency*/ 1)
                          .with_save_path(save_path)
                          .as_json_property();
    auto protocols = NgenBmiProtocols(model, properties);

    // Restore from restore_path.
    auto restore_r =
        protocols.run(Protocol::DESERIALIZATION, make_context(0, 2, "t0", model_name));
    ASSERT_TRUE(restore_r.has_value());
    double t, i1, i2, o1, o2;
    snapshot(t, i1, i2, o1, o2);
    EXPECT_EQ(t, 9.0);
    EXPECT_EQ(i1, 1.5);

    // Step and save — the save must land in save_path, not restore_path.
    model->Update();
    auto save_r = protocols.run(Protocol::SERIALIZATION, make_context(1, 2, "3600", model_name));
    ASSERT_TRUE(save_r.has_value());
    EXPECT_TRUE(file_exists(save_path));

    // restore_path must not have been appended to.
    std::ifstream restore_in(restore_path, std::ios::binary | std::ios::ate);
    ASSERT_TRUE(restore_in.good());
    const std::streamsize restore_size = restore_in.tellg();
    // A single test_bmi_cpp SerializationRecord serializes to a known
    // fixed length (prefix + id + 40-byte payload). Two records would be
    // exactly double the single-record size. We assert the file did not
    // grow: whatever size it had after the seed append, that's what it
    // has now.
    restore_in.seekg(0);
    SerializationRecord scratch;
    auto r = models::bmi::protocols::read_next_record(restore_in, scratch);
    ASSERT_TRUE(r.has_value());
    ASSERT_EQ(r.value(), models::bmi::protocols::Status::Ok);
    // Next read must be EOF — only the seeded record is present.
    r = models::bmi::protocols::read_next_record(restore_in, scratch);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r.value(), models::bmi::protocols::Status::Eof);
    (void)restore_size;
}

#endif // NGEN_BMI_CPP_LIB_TESTS_ACTIVE
