#ifndef NGEN_BMI_FORTRAN_FORMULATION_TEST_CPP
#define NGEN_BMI_FORTRAN_FORMULATION_TEST_CPP

#ifdef NGEN_BMI_FORTRAN_LIB_TESTS_ACTIVE

#ifndef BMI_TEST_FORTRAN_LOCAL_LIB_NAME
#ifdef __APPLE__
    #define BMI_TEST_FORTRAN_LOCAL_LIB_NAME "libtestbmifortranmodel.dylib"
#else
#ifdef __GNUC__
    #define BMI_TEST_FORTRAN_LOCAL_LIB_NAME "libtestbmifortranmodel.so"
    #endif // __GNUC__
#endif // __APPLE__
#endif // BMI_TEST_FORTRAN_LOCAL_LIB_NAME

#include "Bmi_Module_Formulation.hpp"
#include "Bmi_Fortran_Formulation.hpp"
#include "Bmi_Fortran_Adapter.hpp"
#include "CsvPerFeatureForcingProvider.hpp"
#include "gtest/gtest.h"
#include <chrono>
#include "Simulation_Time.hpp"
#include "gmock/gmock.h"
#include <iomanip>
#include <iostream>
#include <vector>
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>
#include "FileChecker.h"
#include "Formulation_Manager.hpp"
#include <ctime>
#include <iomanip>
#include <sstream>

using namespace realization;
using namespace std::chrono_literals;

class Bmi_Fortran_Formulation_Test : public ::testing::Test {
protected:

    /// The period covered by the forcing files
    static inline const Simulation_Time forcing_period{
        std::chrono::sys_days{2015y/12/1}, std::chrono::sys_days{2015y/12/30} + 23h, 1h};

    static std::string find_file(std::vector<std::string> dir_opts, const std::string& basename) {
        std::vector<std::string> file_opts(dir_opts.size());
        for (int i = 0; i < dir_opts.size(); ++i)
            file_opts[i] = dir_opts[i] + basename;
        return utils::FileChecker::find_first_readable(file_opts);
    }

    static void call_friend_determine_model_time_offset(Bmi_Fortran_Formulation& formulation) {
        formulation.determine_model_time_offset();
    }

    static std::string get_friend_bmi_init_config(const Bmi_Fortran_Formulation& formulation) {
        return formulation.get_bmi_init_config();
    }
    static std::string get_friend_bmi_main_output_var(const Bmi_Fortran_Formulation& formulation) {
        return formulation.get_bmi_main_output_var();
    }

    static std::shared_ptr<models::bmi::Bmi_Fortran_Adapter> get_friend_bmi_model(Bmi_Fortran_Formulation& formulation) {
        return std::dynamic_pointer_cast<models::bmi::Bmi_Fortran_Adapter>(formulation.get_bmi_model());
    }

    static time_t get_friend_bmi_model_start_time_forcing_offset_s(Bmi_Fortran_Formulation& formulation) {
        return formulation.get_bmi_model_start_time_forcing_offset_s();
    }

    static std::string get_friend_model_type_name(Bmi_Fortran_Formulation& formulation) {
        return formulation.get_model_type_name();
    }

    static double get_friend_var_value_as_double(Bmi_Fortran_Formulation& formulation, const std::string& var_name) {
        return models::bmi::GetValue<double>(*formulation.get_bmi_model(), var_name, 0);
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
    std::vector<std::string> registration_functions;
    std::vector<bool> uses_forcing_file;
    std::vector<std::shared_ptr<forcing_params>> forcing_params_examples;
    std::vector<geojson::GeoJSON> config_properties;
    std::vector<boost::property_tree::ptree> config_prop_ptree;

};

void Bmi_Fortran_Formulation_Test::SetUp() {
    testing::Test::SetUp();

#define EX_COUNT 2

    forcing_dir_opts = {"./data/forcing/", "../data/forcing/", "../../data/forcing/"};
    bmi_init_cfg_dir_opts = {
            "./test/data/bmi/test_bmi_fortran/",
            "../test/data/bmi/test_bmi_fortran/",
            "../../test/data/bmi/test_bmi_fortran/"
    };
    lib_dir_opts = {
            "./test-libs/test_bmi_fortran/",
            "../test-libs/test_bmi_fortran/",
            "../../test-libs/test_bmi_fortran/"
    };

    config_json = std::vector<std::string>(EX_COUNT);
    catchment_ids = std::vector<std::string>(EX_COUNT);
    model_type_name = std::vector<std::string>(EX_COUNT);
    forcing_file = std::vector<std::string>(EX_COUNT);
    lib_file = std::vector<std::string>(EX_COUNT);
    init_config = std::vector<std::string>(EX_COUNT);
    main_output_variable  = std::vector<std::string>(EX_COUNT);
    registration_functions  = std::vector<std::string>(EX_COUNT);
    uses_forcing_file = std::vector<bool>(EX_COUNT);
    forcing_params_examples = std::vector<std::shared_ptr<forcing_params>>(EX_COUNT);
    config_properties = std::vector<geojson::GeoJSON>(EX_COUNT);
    config_prop_ptree = std::vector<boost::property_tree::ptree>(EX_COUNT);

    /* Set up the basic/explicit example index details in the arrays */
    catchment_ids[0] = "cat-27";
    model_type_name[0] = "test_bmi_fortran";
    forcing_file[0] = find_file(forcing_dir_opts, "cat-27_2015-12-01 00_00_00_2015-12-30 23_00_00.csv");
    lib_file[0] = find_file(lib_dir_opts, BMI_TEST_FORTRAN_LOCAL_LIB_NAME);
    init_config[0] = find_file(bmi_init_cfg_dir_opts, "test_bmi_fortran_config_0.txt");
    main_output_variable[0] = "OUTPUT_VAR_1";
    registration_functions[0] = "register_bmi";
    uses_forcing_file[0] = false;

    catchment_ids[1] = "cat-27";
    model_type_name[1] = "test_bmi_fortran";
    forcing_file[1] = find_file(forcing_dir_opts, "cat-27_2015-12-01 00_00_00_2015-12-30 23_00_00.csv");
    lib_file[1] = find_file(lib_dir_opts, BMI_TEST_FORTRAN_LOCAL_LIB_NAME);
    init_config[1] = find_file(bmi_init_cfg_dir_opts, "test_bmi_fortran_config_1.txt");
    main_output_variable[1] = "OUTPUT_VAR_1";
    registration_functions[1] = "register_bmi";
    uses_forcing_file[1] = false;

    std::cerr<<"lib_file[0]: "<<lib_file[0]<<std::endl;
    std::cerr<<"lib_file[1]: "<<lib_file[1]<<std::endl;

    std::string variables_with_rain_rate = "                \"output_variables\": [\"OUTPUT_VAR_2\",\n"
                                           "                    \"OUTPUT_VAR_1\",\n"
                                           "                    \"OUTPUT_VAR_3\"],\n";

    /* Set up the derived example details */
    for (int i = 0; i < EX_COUNT; i++) {
        std::shared_ptr<forcing_params> params = std::make_shared<forcing_params>(
                forcing_params(forcing_file[i], "CsvPerFeature", forcing_period.get_start_epoch_time(), forcing_period.get_end_epoch_time()));
        std::string variables_line = (i == 1) ? variables_with_rain_rate : "";
        forcing_params_examples[i] = params;
        config_json[i] = "{"
                         "    \"global\": {},"
                         "    \"catchments\": {"
                         "        \"" + catchment_ids[i] + "\": {"
                         "            \"bmi_fortran\": {"
                         "                \"model_type_name\": \"" + model_type_name[i] + "\","
                         "                \"library_file\": \"" + lib_file[i] + "\","
                         "                \"init_config\": \"" + init_config[i] + "\","
                         "                \"main_output_variable\": \"" + main_output_variable[i] + "\","
                         "                \"" + BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES + "\": { "
                         "                      \"INPUT_VAR_3\": \"" + AORC_FIELD_NAME_PRESSURE_SURFACE + "\","
                         "                      \"INPUT_VAR_2\": \"" + AORC_FIELD_NAME_SPEC_HUMID_2M_AG + "\","
                         "                      \"INPUT_VAR_1\": \"" + AORC_FIELD_NAME_PRECIP_RATE + "\","
                         "                      \"GRID_VAR_1\": \""  + AORC_FIELD_NAME_PRECIP_RATE +"\"\n"
                         "                },"
                         "                \"registration_function\": \"" + registration_functions[i] + "\","
                         + variables_line +
                         "                \"uses_forcing_file\": " + (uses_forcing_file[i] ? "true" : "false") + ""
                         "            },"
                         "            \"forcing\": { \"path\": \"" + forcing_file[i] + "\"}"
                         "        }"
                         "    }"
                         "}";

        std::stringstream stream;
        stream << config_json[i];

        boost::property_tree::ptree loaded_tree;
        boost::property_tree::json_parser::read_json(stream, loaded_tree);
        config_prop_ptree[i] = loaded_tree.get_child("catchments").get_child(catchment_ids[i]).get_child("bmi_fortran");
    }
}

void Bmi_Fortran_Formulation_Test::TearDown() {
    Test::TearDown();
}

/** Simple test to make sure the model initializes. */
TEST_F(Bmi_Fortran_Formulation_Test, Initialize_0_a) {
    int ex_index = 0;

    auto fp = std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]);

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::move(fp),
                                        forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);

    ASSERT_EQ(get_friend_model_type_name(formulation), model_type_name[ex_index]);
    ASSERT_EQ(get_friend_bmi_init_config(formulation), init_config[ex_index]);
    ASSERT_EQ(get_friend_bmi_main_output_var(formulation), main_output_variable[ex_index]);
}

/** Test to make sure we can initialize multiple model instances with dynamic loading. */
TEST_F(Bmi_Fortran_Formulation_Test, Initialize_1_a) {
    Bmi_Fortran_Formulation form_1(catchment_ids[0], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[0]), forcing_params_examples[0]->simulation_start_t);
    form_1.create_formulation(config_prop_ptree[0]);

    Bmi_Fortran_Formulation form_2(catchment_ids[1], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[1]), forcing_params_examples[1]->simulation_start_t);
    form_2.create_formulation(config_prop_ptree[1]);

    std::vector<std::string> header_1, header_2;
    for (const auto& f : form_1.get_output_fields()) header_1.push_back(f.output_name);
    for (const auto& f : form_2.get_output_fields()) header_2.push_back(f.output_name);

    EXPECT_THAT(header_1, ::testing::ElementsAre("OUTPUT_VAR_1", "OUTPUT_VAR_2", "OUTPUT_VAR_3", "GRID_VAR_2", "GRID_VAR_3", "GRID_VAR_4"));
    EXPECT_THAT(header_2, ::testing::ElementsAre("OUTPUT_VAR_2", "OUTPUT_VAR_1", "OUTPUT_VAR_3"));
}

/** Simple test of get response. */
TEST_F(Bmi_Fortran_Formulation_Test, GetResponse_0_a) {
    int ex_index = 0;

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]), forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);

    double response = formulation.get_response(0, 3600);
    ASSERT_EQ(response, 0.0);
}

/** Test of get response after several iterations. */
TEST_F(Bmi_Fortran_Formulation_Test, GetResponse_0_b) {
    int ex_index = 0;

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]), forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);

    double response;
    for (int i = 0; i < 39; i++) {
        response = formulation.get_response(i, 3600);
    }
    double expected = 2.7809780039160068e-08;
    ASSERT_EQ(expected, response);
}

/** Test to make sure we can execute multiple model instances with dynamic loading. */
TEST_F(Bmi_Fortran_Formulation_Test, GetResponse_1_a) {
    Bmi_Fortran_Formulation form_1(catchment_ids[0], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[0]), forcing_params_examples[0]->simulation_start_t);
    form_1.create_formulation(config_prop_ptree[0]);

    Bmi_Fortran_Formulation form_2(catchment_ids[1], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[0]), forcing_params_examples[0]->simulation_start_t);
    form_2.create_formulation(config_prop_ptree[1]);

    double response_1, response_2;
    ASSERT_NE(&response_1, &response_2);
    for (size_t i = 0; i < 720; ++i) {
        response_1 = form_1.get_response(0, 3600);
        response_2 = form_2.get_response(0, 3600);
        ASSERT_EQ(response_1, response_2);
    }
}

/** Simple test of output. */
TEST_F(Bmi_Fortran_Formulation_Test, GetOutputLineForTimestep_0_a) {
    int ex_index = 0;

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]), forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);
    //Init the test grids
    std::shared_ptr<models::bmi::Bmi_Fortran_Adapter> model_adapter = get_friend_bmi_model(formulation);
    std::vector<int> shape = {2,3};
    model_adapter->SetValue("grid_1_shape", shape.data());
    shape = {2,2,3};
    model_adapter->SetValue("grid_2_shape", shape.data());
    double response = formulation.get_response(0, 3600);
    std::vector<double> output = formulation.get_output_values_for_timestep(0);
    //NOTE these answers are dependent on the INPUT vars selected and the data in the forcing file
    //Also, for grid vars, just gets the first value in the returned flattened array...
    EXPECT_THAT(output, ::testing::Pointwise(::testing::DoubleNear(1e-15), std::vector<double>{0.0, 0.018600000068545341, 0.0, 2.0, 10.0, 10.0}));
}

/** Elements of a multidimensional output are requested by their index in the model's flattened array. */
TEST_F(Bmi_Fortran_Formulation_Test, GetValueOfArrayElement_0_a) {
    int ex_index = 0;

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]), forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);
    std::shared_ptr<models::bmi::Bmi_Fortran_Adapter> model_adapter = get_friend_bmi_model(formulation);
    std::vector<int> shape = {2,3};
    model_adapter->SetValue("grid_1_shape", shape.data());
    shape = {2,2,3};
    model_adapter->SetValue("grid_2_shape", shape.data());
    formulation.get_response(0, 3600);

    CatchmentAggrDataSelector all(catchment_ids[ex_index], "GRID_VAR_3", 0, 3600, "");
    const std::vector<double> values = formulation.get_values(all, data_access::MEAN);
    ASSERT_EQ(values.size(), 12u);
    ASSERT_NE(values.front(), values.back());
    for (int i = 0; i < values.size(); ++i) {
        CatchmentAggrDataSelector element(catchment_ids[ex_index], "GRID_VAR_3", 0, 3600, "", i);
        EXPECT_EQ(formulation.get_value(element, data_access::MEAN), values[i]) << i;
    }
    CatchmentAggrDataSelector beyond(catchment_ids[ex_index], "GRID_VAR_3", 0, 3600, "", 12);
    EXPECT_THROW(formulation.get_value(beyond, data_access::MEAN), std::out_of_range);
}

/** Test that a 'real' the module reports as 8 bytes wide is read as a double at full width, not through a float. */
TEST_F(Bmi_Fortran_Formulation_Test, get_var_value_as_double_widened_real_0_a) {
    int ex_index = 0;

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]), forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);
    std::shared_ptr<models::bmi::Bmi_Fortran_Adapter> model_adapter = get_friend_bmi_model(formulation);

    const std::string name = "test::real_kind8";
    ASSERT_EQ(model_adapter->GetVarType(name), "real");
    ASSERT_EQ(model_adapter->GetVarItemsize(name), 8);

    // Not representable as a float, so reading through one would change it.
    double value = 1.000000000001;
    ASSERT_NE(static_cast<double>(static_cast<float>(value)), value);
    model_adapter->SetValue(name, &value);

    const double read = get_friend_var_value_as_double(formulation, name);
    EXPECT_EQ(read, value) << std::setprecision(17) << "read back " << read << ", set " << value;
}

/** Simple test of output with modified variables. */
TEST_F(Bmi_Fortran_Formulation_Test, GetOutputLineForTimestep_1_a) {
    int ex_index = 1;

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]), forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);

    double response = formulation.get_response(0, 3600);
    std::vector<double> output = formulation.get_output_values_for_timestep(0);
    //NOTE these answers are dependent on the INPUT vars selected and the data in the forcing file
    EXPECT_THAT(output, ::testing::Pointwise(::testing::DoubleNear(1e-15), std::vector<double>{0.018600000068545341, 0.0, 0.0}));
}

/** Simple test of output with modified variables, picking time step when there was non-zero rain rate. */
TEST_F(Bmi_Fortran_Formulation_Test, GetOutputLineForTimestep_1_b) {
    int ex_index = 1;

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]), forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);

    int i = 0;
    while (i < 542)
        formulation.get_response(i++, 3600);
    double response = formulation.get_response(i, 3600);
    std::vector<double> output = formulation.get_output_values_for_timestep(i);
    //NOTE these answers are dependent on the INPUT vars selected and the data in the forcing file
    EXPECT_THAT(output, ::testing::Pointwise(::testing::DoubleNear(1e-15), std::vector<double>{0.025399999693036079, 1.1124674593096233e-06, 0.0}));
}

TEST_F(Bmi_Fortran_Formulation_Test, determine_model_time_offset_0_a) {
    int ex_index = 0;

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]), forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);
    std::shared_ptr<models::bmi::Bmi_Fortran_Adapter> model_adapter = get_friend_bmi_model(formulation);

    double model_start = model_adapter->GetStartTime();
    ASSERT_EQ(model_start, 0.0);
}

TEST_F(Bmi_Fortran_Formulation_Test, determine_model_time_offset_0_b) {
    int ex_index = 0;

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]), forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);
    std::shared_ptr<models::bmi::Bmi_Fortran_Adapter> model_adapter = get_friend_bmi_model(formulation);
    time_t sim_start = formulation.get_simulation_start_time();

    ASSERT_EQ(sim_start, forcing_period.get_start_epoch_time());
}

TEST_F(Bmi_Fortran_Formulation_Test, determine_model_time_offset_0_c) {
    int ex_index = 0;

    Bmi_Fortran_Formulation formulation(catchment_ids[ex_index], std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_examples[ex_index]), forcing_params_examples[ex_index]->simulation_start_t);
    formulation.create_formulation(config_prop_ptree[ex_index]);
    std::shared_ptr<models::bmi::Bmi_Fortran_Adapter> model_adapter = get_friend_bmi_model(formulation);

    call_friend_determine_model_time_offset(formulation);

    // Note that this depends on the particular value for forcing time implied by determine_model_time_offset_0_b above
    // it also assumes the model time starts at 0
    auto expected_offset = (time_t) 1448928000;

    ASSERT_EQ(get_friend_bmi_model_start_time_forcing_offset_s(formulation), expected_offset);
}

#endif  // NGEN_BMI_FORTRAN_LIB_TESTS_ACTIVE

#endif // NGEN_BMI_FORTRAN_FORMULATION_TEST_CPP
