#ifndef NGEN_BMI_CPP_FORMULATION_TEST_CPP
#define NGEN_BMI_CPP_FORMULATION_TEST_CPP

#ifdef NGEN_BMI_CPP_LIB_TESTS_ACTIVE

#ifndef BMI_TEST_CPP_LOCAL_LIB_NAME
#ifdef __APPLE__
    #define BMI_TEST_CPP_LOCAL_LIB_NAME "libtestbmicppmodel.dylib"
#else
#ifdef __GNUC__
    #define BMI_TEST_CPP_LOCAL_LIB_NAME "libtestbmicppmodel.so"
    #endif // __GNUC__
#endif // __APPLE__
#endif // BMI_TEST_CPP_LOCAL_LIB_NAME

#include "Bmi_Module_Formulation.hpp"
#include "Bmi_Cpp_Formulation.hpp"
#include "gtest/gtest.h"
#include "gmock/gmock.h"
#include <iostream>
#include <vector>
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>
#include "FileChecker.h"
#include "Formulation_Manager.hpp"
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <forcing/CsvPerFeatureForcingProvider.hpp>

using namespace realization;

class Bmi_Cpp_Formulation_Test : public ::testing::Test {
protected:

    static std::string find_file(std::vector<std::string> dir_opts, const std::string& basename) {
        std::vector<std::string> file_opts(dir_opts.size());
        for (int i = 0; i < dir_opts.size(); ++i)
            file_opts[i] = dir_opts[i] + basename;
        return utils::FileChecker::find_first_readable(file_opts);
    }

    static void call_friend_determine_model_time_offset(Bmi_Cpp_Formulation& formulation) {
        formulation.determine_model_time_offset();
    }

    static std::string get_friend_bmi_init_config(const Bmi_Cpp_Formulation& formulation) {
        return formulation.get_bmi_init_config();
    }
    static std::string get_friend_bmi_main_output_var(const Bmi_Cpp_Formulation& formulation) {
        return formulation.get_bmi_main_output_var();
    }

    static std::shared_ptr<models::bmi::Bmi_Cpp_Adapter> get_friend_bmi_model(Bmi_Cpp_Formulation& formulation) {
        return std::dynamic_pointer_cast<models::bmi::Bmi_Cpp_Adapter>(formulation.get_bmi_model());
    }

    static time_t get_friend_bmi_model_start_time_forcing_offset_s(Bmi_Cpp_Formulation& formulation) {
        return formulation.get_bmi_model_start_time_forcing_offset_s();
    }

    static time_t get_friend_forcing_start_time(Bmi_Cpp_Formulation& formulation) {
        return formulation.forcing->get_data_start_time();
    }

    static std::string get_friend_model_type_name(Bmi_Cpp_Formulation& formulation) {
        return formulation.get_model_type_name();
    }

    static double get_friend_var_value_as_double(Bmi_Cpp_Formulation& formulation, const std::string& var_name) {
        return models::bmi::GetValue<double>(*formulation.get_bmi_model(), var_name, 0);
    }

    static time_t parse_forcing_time(const std::string& date_time_str) {
        std::tm tm{};
        std::istringstream is(date_time_str);
        is >> std::get_time(&tm, "%Y-%m-%d %H:%M:%S");

        using namespace std::chrono;
        const sys_days date = year{tm.tm_year + 1900} / (tm.tm_mon + 1) / tm.tm_mday;
        const sys_seconds t = date + hours{tm.tm_hour} + minutes{tm.tm_min} + seconds{tm.tm_sec};
        return t.time_since_epoch().count();
    }

    void SetUp() override;

    void TearDown() override;

    double parse_from_delimited_string(const std::string& str_val, const std::string& delimiter, unsigned int index) {
        std::stringstream str_stream(str_val);

        unsigned int i = 0;
        while (str_stream.good()) {
            std::string substring;
            std::getline(str_stream, substring, delimiter.c_str()[0]);
            if (i++ == index)
                return std::stod(substring);
        }

        throw std::runtime_error("Cannot parse " + std::to_string(index) +
                                 "-th substring that exceeds number of substrings in string [" + str_val + "] (" +
                                 std::to_string(i) + ").");
    }

    std::vector<std::string> forcing_dir_opts;
    std::vector<std::string> bmi_init_cfg_dir_opts;
    std::vector<std::string> lib_dir_opts;

    std::vector<std::string> config_json;
    std::vector<std::string> catchment_ids;
    std::vector<std::string> model_type_name;
    std::vector<std::string> forcing_file;
    std::vector<std::string> lib_file;
    std::vector<std::string> init_config;
    std::vector<std::string> main_output_variable;
    std::vector<std::string> create_functions;
    std::vector<std::string> destroy_functions;
    std::vector<bool> uses_forcing_file;
    std::vector<std::shared_ptr<forcing_params>> forcing_params_examples;
    std::vector<geojson::GeoJSON> config_properties;
    std::vector<boost::property_tree::ptree> config_prop_ptree;

};

void Bmi_Cpp_Formulation_Test::SetUp() {
    testing::Test::SetUp();

#define EX_COUNT 2

    forcing_dir_opts = {"./data/forcing/", "../data/forcing/", "../../data/forcing/"};
    bmi_init_cfg_dir_opts = {
            "./test/data/bmi/test_bmi_c/",
            "../test/data/bmi/test_bmi_c/",
            "../../test/data/bmi/test_bmi_c/"
    };
    lib_dir_opts = {
            "./test-libs/test_bmi_cpp/",
            "../test-libs/test_bmi_cpp/",
            "../../test-libs/test_bmi_cpp/"
    };

    config_json = std::vector<std::string>(EX_COUNT);
    catchment_ids = std::vector<std::string>(EX_COUNT);
    model_type_name = std::vector<std::string>(EX_COUNT);
    forcing_file = std::vector<std::string>(EX_COUNT);
    lib_file = std::vector<std::string>(EX_COUNT);
    init_config = std::vector<std::string>(EX_COUNT);
    main_output_variable  = std::vector<std::string>(EX_COUNT);
    uses_forcing_file = std::vector<bool>(EX_COUNT);
    forcing_params_examples = std::vector<std::shared_ptr<forcing_params>>(EX_COUNT);
    config_properties = std::vector<geojson::GeoJSON>(EX_COUNT);
    config_prop_ptree = std::vector<boost::property_tree::ptree>(EX_COUNT);

    /* Set up the basic/explicit example index details in the arrays */
    catchment_ids[0] = "cat-27";
    model_type_name[0] = "test_bmi_cpp";
    forcing_file[0] = find_file(forcing_dir_opts, "cat-27_2015-12-01 00_00_00_2015-12-30 23_00_00.csv");
    lib_file[0] = find_file(lib_dir_opts, BMI_TEST_CPP_LOCAL_LIB_NAME);
    init_config[0] = find_file(bmi_init_cfg_dir_opts, "test_bmi_c_config_0.txt");
    main_output_variable[0] = "OUTPUT_VAR_1";
    uses_forcing_file[0] = false;

    catchment_ids[1] = "cat-27";
    model_type_name[1] = "test_bmi_cpp";
    forcing_file[1] = find_file(forcing_dir_opts, "cat-27_2015-12-01 00_00_00_2015-12-30 23_00_00.csv");
    lib_file[1] = find_file(lib_dir_opts, BMI_TEST_CPP_LOCAL_LIB_NAME);
    init_config[1] = find_file(bmi_init_cfg_dir_opts, "test_bmi_c_config_1.txt");
    main_output_variable[1] = "OUTPUT_VAR_1";
    uses_forcing_file[1] = false;

    std::string variables_with_rain_rate = "                \"output_variables\": [\"OUTPUT_VAR_2\",\n"
                                           "                    \"OUTPUT_VAR_1\"],\n";
    std::string function_names_explicit =  "                \"create_function\": \"bmi_model_create\",\n"
                                           "                \"destroy_function\": \"bmi_model_destroy\",\n";

    /* Set up the derived example details */
    for (int i = 0; i < EX_COUNT; i++) {
        std::shared_ptr<forcing_params> params = std::make_shared<forcing_params>(
                forcing_params(forcing_file[i], "legacy", "2015-12-01 00:00:00", "2015-12-30 23:00:00"));
        std::string variables_line = (i == 1) ? variables_with_rain_rate : "";
        std::string function_names_lines = (i == 1) ? function_names_explicit : "";
        forcing_params_examples[i] = params;
        config_json[i] = "{"
                         "    \"global\": {},"
                         "    \"catchments\": {"
                         "        \"" + catchment_ids[i] + "\": {"
                         "            \"bmi_c++\": {"
                         "                \"model_type_name\": \"" + model_type_name[i] + "\","
                         "                \"library_file\": \"" + lib_file[i] + "\","
                         "                \"init_config\": \"" + init_config[i] + "\","
                         "                \"main_output_variable\": \"" + main_output_variable[i] + "\","
                         "                \"" + BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES + "\": { "
                         "                      \"INPUT_VAR_2\": \"" + AORC_FIELD_NAME_TEMP_2M_AG  + "\","
                         "                      \"INPUT_VAR_1\": \"" + AORC_FIELD_NAME_PRECIP_RATE + "\""
                         "                },"
                         + variables_line + function_names_lines +
                         "                \"uses_forcing_file\": " + (uses_forcing_file[i] ? "true" : "false") + ""
                         "            },"
                         "            \"forcing\": { \"path\": \"" + forcing_file[i] + "\", \"provider\": \"CsvPerFeature\"}"
                         "        }"
                         "    }"
                         "}";

        std::stringstream stream;
        stream << config_json[i];

        boost::property_tree::ptree loaded_tree;
        boost::property_tree::json_parser::read_json(stream, loaded_tree);
        config_prop_ptree[i] = loaded_tree.get_child("catchments").get_child(catchment_ids[i]).get_child("bmi_c++");
    }
}

void Bmi_Cpp_Formulation_Test::TearDown() {
    Test::TearDown();
}

/** Simple test to make sure the model initializes. */
TEST_F(Bmi_Cpp_Formulation_Test, Initialize_0_a) {
    int ex_index = 0;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);

    ASSERT_EQ(get_friend_model_type_name(formulation), model_type_name[ex_index]);
    ASSERT_EQ(get_friend_bmi_init_config(formulation), init_config[ex_index]);
    ASSERT_EQ(get_friend_bmi_main_output_var(formulation), main_output_variable[ex_index]);
}

/** Test to make sure we can initialize multiple model instances with dynamic loading. */
TEST_F(Bmi_Cpp_Formulation_Test, Initialize_1_a) {
    Bmi_Cpp_Formulation form_1(catchment_ids[0], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[0]));
    form_1.create_formulation(config_prop_ptree[0]);

    Bmi_Cpp_Formulation form_2(catchment_ids[1], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[1]));
    form_2.create_formulation(config_prop_ptree[1]);

    std::vector<std::string> header_1, header_2;
    for (const auto& f : form_1.get_output_fields()) header_1.push_back(f.output_name);
    for (const auto& f : form_2.get_output_fields()) header_2.push_back(f.output_name);

    EXPECT_THAT(header_1, ::testing::ElementsAre("OUTPUT_VAR_1", "OUTPUT_VAR_2"));
    EXPECT_THAT(header_2, ::testing::ElementsAre("OUTPUT_VAR_2", "OUTPUT_VAR_1"));
}

/** When output_header_fields is set, the header must use those labels, not the output variable names. */
TEST_F(Bmi_Cpp_Formulation_Test, Initialize_output_header_fields) {
    const std::string config =
        "{ \"bmi_c++\": {"
        "    \"model_type_name\": \"" + model_type_name[0] + "\","
        "    \"library_file\": \"" + lib_file[0] + "\","
        "    \"init_config\": \"" + init_config[0] + "\","
        "    \"main_output_variable\": \"" + main_output_variable[0] + "\","
        "    \"output_variables\": [\"OUTPUT_VAR_1\", \"OUTPUT_VAR_2\"],"
        "    \"output_header_fields\": [\"custom_1\", \"custom_2\"],"
        "    \"uses_forcing_file\": false"
        "} }";
    std::stringstream stream;
    stream << config;
    boost::property_tree::ptree tree;
    boost::property_tree::json_parser::read_json(stream, tree);

    Bmi_Cpp_Formulation form(catchment_ids[0], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[0]));
    form.create_formulation(tree.get_child("bmi_c++"));

    // Each field maps a source variable to its configured output (header) name; units come from the
    // model (OUTPUT_VAR_1 -> "mm/s", OUTPUT_VAR_2 -> "m/s"), positionally aligned with the values.
    const std::vector<utils::OutputField> fields = form.get_output_fields();
    ASSERT_EQ(fields.size(), 2u);
    EXPECT_EQ(fields[0].source_name, "OUTPUT_VAR_1");
    EXPECT_EQ(fields[0].output_name, "custom_1");
    ASSERT_TRUE(fields[0].units.has_value());
    EXPECT_EQ(*fields[0].units, "mm/s");
    EXPECT_EQ(fields[1].source_name, "OUTPUT_VAR_2");
    EXPECT_EQ(fields[1].output_name, "custom_2");
    ASSERT_TRUE(fields[1].units.has_value());
    EXPECT_EQ(*fields[1].units, "m/s");
}

/** Simple test of get response. */
TEST_F(Bmi_Cpp_Formulation_Test, GetResponse_0_a) {
    int ex_index = 0;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);

    double response = formulation.get_response(0, 3600).primary();
    ASSERT_EQ(response, 00);
}

/** Test of get response after several iterations. */
TEST_F(Bmi_Cpp_Formulation_Test, GetResponse_0_b) {
    int ex_index = 0;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);

    double response;
    for (int i = 0; i < 39; i++) {
        response = formulation.get_response(i, 3600).primary();
    }
    double expected = 2.7809780039160068e-08;
    ASSERT_EQ(expected, response);
}

/** Test to make sure we can execute multiple model instances with dynamic loading. */
TEST_F(Bmi_Cpp_Formulation_Test, GetResponse_1_a) {
    Bmi_Cpp_Formulation form_1(catchment_ids[0], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[0]));
    form_1.create_formulation(config_prop_ptree[0]);

    Bmi_Cpp_Formulation form_2(catchment_ids[1], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[1]));
    form_2.create_formulation(config_prop_ptree[1]);

    double response_1, response_2;
    ASSERT_NE(&response_1, &response_2);
    for (size_t i = 0; i < 720; ++i) {
        response_1 = form_1.get_response(0, 3600).primary();
        response_2 = form_2.get_response(0, 3600).primary();
        ASSERT_EQ(response_1, response_2);
    }
}

/** Simple test of output. */
TEST_F(Bmi_Cpp_Formulation_Test, GetOutputLineForTimestep_0_a) {
    int ex_index = 0;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);

    formulation.get_response(0, 3600).primary();
    std::vector<double> output = formulation.get_output_values_for_timestep(0);
    EXPECT_THAT(output, ::testing::Pointwise(::testing::DoubleNear(1e-15), std::vector<double>{0.0, 571.60003662109375}));
}

/** Simple test of output with modified variables. */
TEST_F(Bmi_Cpp_Formulation_Test, GetOutputLineForTimestep_1_a) {
    int ex_index = 1;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);

    // ex_index=1 configures output_variables as [OUTPUT_VAR_2, OUTPUT_VAR_1], so the values come out in
    // that order (OUTPUT_VAR_2's value first) — the same order asserted for header_2 in Initialize_1_a.

    formulation.get_response(0, 3600).primary();
    std::vector<double> output = formulation.get_output_values_for_timestep(0);
    EXPECT_THAT(output, ::testing::Pointwise(::testing::DoubleNear(1e-15), std::vector<double>{571.60003662109375, 0.0}));
}

/** Simple test of output with modified variables, picking time step when there was non-zero rain rate. */
TEST_F(Bmi_Cpp_Formulation_Test, GetOutputLineForTimestep_1_b) {
    int ex_index = 1;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);

    int i = 0;
    while (i < 542)
        formulation.get_response(i++, 3600).primary();
    formulation.get_response(i, 3600).primary();
    std::vector<double> output = formulation.get_output_values_for_timestep(i);
    EXPECT_THAT(output, ::testing::Pointwise(::testing::DoubleNear(1e-15), std::vector<double>{580.79998779296875, 1.1124674593096233e-06}));
}

TEST_F(Bmi_Cpp_Formulation_Test, determine_model_time_offset_0_a) {
    int ex_index = 0;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);
    std::shared_ptr<models::bmi::Bmi_Cpp_Adapter> model_adapter = get_friend_bmi_model(formulation);

    double model_start = model_adapter->GetStartTime();
    ASSERT_EQ(model_start, 0.0);
}

TEST_F(Bmi_Cpp_Formulation_Test, determine_model_time_offset_0_b) {
    int ex_index = 0;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);
    std::shared_ptr<models::bmi::Bmi_Cpp_Adapter> model_adapter = get_friend_bmi_model(formulation);
    time_t forcing_start = get_friend_forcing_start_time(formulation);

    ASSERT_EQ(forcing_start,  parse_forcing_time("2015-12-01 00:00:00"));
}

TEST_F(Bmi_Cpp_Formulation_Test, determine_model_time_offset_0_c) {
    int ex_index = 0;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);
    std::shared_ptr<models::bmi::Bmi_Cpp_Adapter> model_adapter = get_friend_bmi_model(formulation);

    call_friend_determine_model_time_offset(formulation);

    // Note that this depends on the particular value for forcing time implied by determine_model_time_offset_0_b above
    // it also assumes the model time starts at 0
    auto expected_offset = (time_t) 1448928000;

    ASSERT_EQ(get_friend_bmi_model_start_time_forcing_offset_s(formulation), expected_offset);
}

/**
 * A module reports the units a value it answers for comes back in.
 *
 * The information was never missing: `get_value` resolves the name to the model's spelling and
 * asks `GetVarUnits` for the units it converts from, on the same call, for every read. Only the
 * query went unanswered, so a caller holding a formulation had to guess -- and the guess
 * available is the model's native units, right only until a configuration renames an output or
 * a composition nests one, which are the cases the resolution exists for.
 */
TEST_F(Bmi_Cpp_Formulation_Test, units_of_answers_from_the_model) {
    int ex_index = 0;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);

    // What the model declares for the variable this example's config publishes as OUTPUT_VAR_1.
    std::shared_ptr<models::bmi::Bmi_Cpp_Adapter> model_adapter = get_friend_bmi_model(formulation);
    const std::string declared = model_adapter->GetVarUnits("OUTPUT_VAR_1");
    ASSERT_FALSE(declared.empty())
        << "the model reports no units for OUTPUT_VAR_1, so this test cannot tell an answer "
           "from the absence of one";

    EXPECT_EQ(formulation.units_of("OUTPUT_VAR_1"), std::optional<std::string>{declared});
}

/** A name a module does not answer to has no units to report, which is nullopt. */
TEST_F(Bmi_Cpp_Formulation_Test, units_of_is_nothing_for_a_name_it_does_not_answer) {
    int ex_index = 0;

    Bmi_Cpp_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]));
    formulation.create_formulation(config_prop_ptree[ex_index]);

    EXPECT_EQ(formulation.units_of("NOTHING_ANSWERS_THIS"), std::nullopt);
}

/* ------------------------------------------------------------------------------------------
 * Semantics every BMI formulation shares
 *
 * What follows exercises `Bmi_Module_Formulation`, which every backend inherits, rather than
 * anything particular to C++. It lives in this suite for two reasons: the C++ test model is
 * the one that can pose the cases -- a multi-item input, declared units to convert between --
 * and the C++ backend is always built, where Fortran and Python are optional. A guard proved
 * here is proved in every build; one proved only under an optional backend is not.
 *
 * Given a suite of its own so a failure reads as the shared behaviour it is about, and not as
 * the C++ backend misbehaving.
 * --------------------------------------------------------------------------------------- */
class Bmi_Formulation_Semantics_Test : public Bmi_Cpp_Formulation_Test {};

/**
 * A provider that answers for one variable with however many values it was told to, so a
 * module can be handed a count its model did not declare.
 */
class WrongCountProvider : public data_access::GenericDataProvider {
public:
    WrongCountProvider(std::string variable, std::size_t count)
        : names{std::move(variable)}, count(count) {}

    std::span<const std::string> get_available_variable_names() const override { return names; }
    long get_data_start_time() const override { return std::numeric_limits<long>::min(); }
    long get_data_stop_time() const override { return std::numeric_limits<long>::max(); }
    long record_duration() const override { return 1; }
    size_t get_ts_index_for_time(const time_t &epoch_time) const override { return 0; }
    bool is_property_sum_over_time_step(const std::string &name) const override { return true; }

    double get_value(const CatchmentAggrDataSelector &selector,
                     data_access::ReSampleMethod m) override {
        return 1.0;
    }

    // Answered in whatever the asking selector named, so a conversion never fails here and
    // the count is the only thing the module can object to.
    std::vector<double> get_values(const CatchmentAggrDataSelector &selector,
                                   data_access::ReSampleMethod m) override {
        return std::vector<double>(count, 1.0);
    }

private:
    std::vector<std::string> names;
    std::size_t count;
};

/**
 * An input the module could not fill stops the run under the default parameter policy.
 *
 * INPUT_VAR_3 holds three values and the provider answers with two. The model is updated
 * against its inputs, so one that was not filled would be read as whatever it held before.
 */
TEST_F(Bmi_Formulation_Semantics_Test, AnInputTheModuleCouldNotFillStopsTheRun) {
    const std::vector<std::string> cpp_cfg_dir_opts = {
            "./test/data/bmi/test_bmi_cpp/",
            "../test/data/bmi/test_bmi_cpp/",
            "../../test/data/bmi/test_bmi_cpp/"
    };
    const std::string array_init_config = find_file(cpp_cfg_dir_opts, "test_bmi_cpp_config_1.txt");

    const std::string config =
        "{ \"bmi_c++\": {"
        "    \"model_type_name\": \"" + model_type_name[0] + "\","
        "    \"library_file\": \"" + lib_file[0] + "\","
        "    \"init_config\": \"" + array_init_config + "\","
        "    \"main_output_variable\": \"" + main_output_variable[0] + "\","
        "    \"variables_names_map\": {"
        "          \"INPUT_VAR_2\": \"" + AORC_FIELD_NAME_TEMP_2M_AG + "\","
        "          \"INPUT_VAR_1\": \"" + AORC_FIELD_NAME_PRECIP_RATE + "\""
        "    },"
        "    \"uses_forcing_file\": false"
        "} }";
    std::stringstream stream;
    stream << config;
    boost::property_tree::ptree tree;
    boost::property_tree::json_parser::read_json(stream, tree);

    Bmi_Cpp_Formulation formulation(
            catchment_ids[0], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[0]));
    formulation.create_formulation(tree.get_child("bmi_c++"));

    ASSERT_TRUE(formulation.is_bmi_input_variable("INPUT_VAR_3"))
            << "this init config was expected to give the model its array input, and without "
               "it there is no slot to under-fill";

    formulation.set_input_provider("INPUT_VAR_3",
                                   std::make_shared<WrongCountProvider>("INPUT_VAR_3", 2));

    // Nothing here states a parameter policy, so the run takes the default: 'relaxed', which
    // says a parameter it could not set and carries on. An input is not a parameter.
    EXPECT_THROW(formulation.get_response(0, 3600), ConfigurationException);
}

/**
 * A field selected by its configured alias carries the units the value is in.
 *
 * An output may be selected under a name the configuration gave it, and the model has never
 * heard of that name. Asking the adapter for it fails, and a failed units lookup is reported
 * as "this has no units" -- so the field was written bare while the number in it was in
 * mm/s. The alias has to be resolved to the model's own spelling first, which is what the
 * value lookup already does; the label and the number come from one answer or they disagree.
 */
TEST_F(Bmi_Formulation_Semantics_Test, AColumnSelectedByItsAliasCarriesTheUnitsTheValueIsIn) {
    const std::string config =
        "{ \"bmi_c++\": {"
        "    \"model_type_name\": \"" + model_type_name[0] + "\","
        "    \"library_file\": \"" + lib_file[0] + "\","
        "    \"init_config\": \"" + init_config[0] + "\","
        "    \"main_output_variable\": \"" + main_output_variable[0] + "\","
        "    \"variables_names_map\": { \"OUTPUT_VAR_1\": \"Q\" },"
        "    \"output_variables\": [\"Q\"],"
        "    \"uses_forcing_file\": false"
        "} }";
    std::stringstream stream;
    stream << config;
    boost::property_tree::ptree tree;
    boost::property_tree::json_parser::read_json(stream, tree);

    Bmi_Cpp_Formulation form(catchment_ids[0], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[0]));
    form.create_formulation(tree.get_child("bmi_c++"));

    const std::vector<utils::OutputField> fields = form.get_output_fields();
    ASSERT_EQ(fields.size(), 1u);
    EXPECT_EQ(fields[0].source_name, "Q");
    ASSERT_TRUE(fields[0].units.has_value())
            << "the field was written with no units while its value is in mm/s, because the "
               "model was asked for a name only the configuration uses";
    EXPECT_EQ(*fields[0].units, "mm/s");
}

/**
 * An input the model reports no storage for stops the run.
 *
 * GRID_VAR_1 sits on a grid, and a variable on a grid holds as many values as the grid has --
 * none, until something sets `grid_1_shape`. Nothing sizes it here, so the model declares an
 * input it has nowhere to put. Upstream sized a zero-length buffer and carried on, leaving
 * the model to update against a slot nothing ever wrote; this is the one place this branch
 * deliberately does NOT restore what upstream did.
 *
 * Posed through the C++ model rather than the Fortran one, which can also pose it, because
 * this backend is built in every configuration -- a guard proved only under an optional
 * backend is not proved at all for a build without it.
 */
TEST_F(Bmi_Formulation_Semantics_Test, AnInputTheModelHasNoStorageForStopsTheRun) {
    const std::vector<std::string> cpp_cfg_dir_opts = {
            "./test/data/bmi/test_bmi_cpp/",
            "../test/data/bmi/test_bmi_cpp/",
            "../../test/data/bmi/test_bmi_cpp/"
    };
    const std::string grid_init_config = find_file(cpp_cfg_dir_opts, "test_bmi_cpp_config_grid.txt");

    const std::string config =
        "{ \"bmi_c++\": {"
        "    \"model_type_name\": \"" + model_type_name[0] + "\","
        "    \"library_file\": \"" + lib_file[0] + "\","
        "    \"init_config\": \"" + grid_init_config + "\","
        "    \"main_output_variable\": \"" + main_output_variable[0] + "\","
        "    \"variables_names_map\": {"
        "          \"INPUT_VAR_2\": \"" + AORC_FIELD_NAME_TEMP_2M_AG + "\","
        "          \"INPUT_VAR_1\": \"" + AORC_FIELD_NAME_PRECIP_RATE + "\","
        "          \"GRID_VAR_1\": \"" + AORC_FIELD_NAME_PRECIP_RATE + "\""
        "    },"
        "    \"uses_forcing_file\": false"
        "} }";
    std::stringstream stream;
    stream << config;
    boost::property_tree::ptree tree;
    boost::property_tree::json_parser::read_json(stream, tree);

    Bmi_Cpp_Formulation formulation(
            catchment_ids[0], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[0]));
    formulation.create_formulation(tree.get_child("bmi_c++"));

    ASSERT_TRUE(formulation.is_bmi_input_variable("GRID_VAR_1"))
            << "this init config was expected to give the model its grid input, and without "
               "it there is no slot with no storage to refuse";

    // Re-size grid 1 to no extent, which leaves GRID_VAR_1 with nowhere to put a value. Done
    // here rather than in the init config because the model's own default shape gives the
    // grid storage, and this case is about a slot that has none. The item count is read from
    // the model on every fill, so a shape set now is the shape the first step sees.
    std::vector<int> no_extent = {0, 0};
    get_friend_bmi_model(formulation)->SetValue("grid_1_shape", no_extent.data());

    try {
        formulation.get_response(0, 3600);
        FAIL() << "a model was updated against an input it reports no storage for, so it read "
                  "a slot nothing wrote";
    } catch (const realization::ConfigurationException &refused) {
        const std::string said = refused.what();
        EXPECT_NE(said.find("no storage"), std::string::npos)
                << "the run stopped, but not for the reason this poses -- the shape check\n"
                   "downstream refuses the same slot, so a message is what tells them apart:\n  "
                << said;
    }
}

/**
 * A single value written for a parameter of several items broadcasts to all of them.
 *
 * The same thing one value means for an input slot: `perform_set` fills the whole slot. Every
 * item is read back, because the first alone cannot tell a filled slot from one where only
 * that item landed.
 */
TEST_F(Bmi_Formulation_Semantics_Test, OneValueFillsAParameterOfSeveral) {
    const double STATED = 5.0;

    const std::string config =
        "{ \"bmi_c++\": {"
        "    \"model_type_name\": \"" + model_type_name[0] + "\","
        "    \"library_file\": \"" + lib_file[0] + "\","
        "    \"init_config\": \"" + init_config[0] + "\","
        "    \"main_output_variable\": \"" + main_output_variable[0] + "\","
        "    \"variables_names_map\": {"
        "          \"INPUT_VAR_2\": \"" + AORC_FIELD_NAME_TEMP_2M_AG + "\","
        "          \"INPUT_VAR_1\": \"" + AORC_FIELD_NAME_PRECIP_RATE + "\""
        "    },"
        "    \"uses_forcing_file\": false,"
        "    \"model_params\": { \"PARAM_ARRAY\": 5.0 }"
        "} }";
    std::stringstream stream;
    stream << config;
    boost::property_tree::ptree tree;
    boost::property_tree::json_parser::read_json(stream, tree);

    Bmi_Cpp_Formulation formulation(
            catchment_ids[0], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[0]));
    ASSERT_NO_THROW(formulation.create_formulation(tree.get_child("bmi_c++")))
            << "a parameter that could not be set stopped a run that did not ask it to";

    const std::vector<double> held = models::bmi::GetValue<double>(
            *get_friend_bmi_model(formulation), "PARAM_ARRAY");
    ASSERT_GT(held.size(), 1u)
            << "PARAM_ARRAY holds one item here, so there is nothing to broadcast across";
    EXPECT_EQ(held, std::vector<double>(held.size(), STATED))
            << "the one value did not reach every item";
}

#endif  // NGEN_BMI_CPP_LIB_TESTS_ACTIVE

#endif // NGEN_BMI_CPP_FORMULATION_TEST_CPP
