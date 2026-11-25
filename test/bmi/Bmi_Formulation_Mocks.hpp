/*
Author: Nels Frazier
Copyright (C) 2026 Lynker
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
FormulationMock factories wired to the standard BMI test modules and init configs.

FormulationMock itself knows the shape of a formulation config and nothing about where
the test data lives, so the paths come from here instead. There is a factory per backend
so a fixture names the module it wants and then writes only what its case is about.

Any default a case disagrees with is overridden by setting that param again -- a factory
returns the mock itself, so a later call wins.
*/

#ifndef NGEN_BMI_FORMULATION_MOCKS_HPP
#define NGEN_BMI_FORMULATION_MOCKS_HPP

#include <string>

#include "Bmi_Testing_Util.hpp"
#include "FormulationMock.hpp"

namespace ngen {
namespace test {

namespace detail {

/** One util for the factories, since detecting the project root is all it is wanted for. */
inline Bmi_Testing_Util& test_util() {
    static Bmi_Testing_Util instance;
    return instance;
}

/** What the test model of @p bmi_type calls itself where a fixture has no reason to choose. */
inline const std::string& default_model_type(const std::string& bmi_type) {
    return test_util().bmiFormulationConfigNames.at(bmi_type);
}

/** The parts every backend's test module shares: what it is, its init config, its output. */
inline FormulationMock test_module(const std::string& bmi_type,
                                   const std::string& model_type_name,
                                   int init_config_example) {
    return FormulationMock(bmi_type)
        .with_model_type(model_type_name)
        .with_init_config(test_util().getBmiInitConfigFilePath(bmi_type, init_config_example))
        .with_main_output("OUTPUT_VAR_1");
}

/**
 * As test_module, for a backend loaded from a shared library.
 *
 * Every such test model takes its registration or creation entry point at the name the
 * formulation already defaults to, so none is named here.
 */
inline FormulationMock library_module(const std::string& bmi_type,
                                      const std::string& model_type_name,
                                      int init_config_example) {
    return test_module(bmi_type, model_type_name, init_config_example)
        .with_library(test_util().getModuleFilePath(bmi_type));
}

} // namespace detail

/**
 * The configured C++ test module.
 *
 * Called with no model type name it builds the module that backend's test data describes; a
 * fixture names one only when the name is what the case is about. The other backends have no
 * factory here because no case here builds one -- `detail::library_module` and
 * `detail::test_module` take the BMI type, so one is a few lines when a case wants it.
 *
 * @param model_type_name What the formulation calls itself.
 * @param init_config_example Which of the type's numbered init configs to use.
 */
struct TestCpp {
    static FormulationMock module(const std::string& model_type_name,
                                  int init_config_example = 0) {
        return detail::library_module(BMI_CPP_TYPE, model_type_name, init_config_example);
    }
    static FormulationMock module(int init_config_example = 0) {
        return module(detail::default_model_type(BMI_CPP_TYPE), init_config_example);
    }
};

/**
 * A bmi_multi composing nothing yet. Add what it composes with with_module().
 *
 * Both arguments are the fixture's to choose: there is no test model behind a multi to
 * take a name from, and its main output has to name something the modules it is given
 * offer. init_config is set empty because a multi has no init config of its own, and
 * required because the config layer rejects a formulation missing one either way.
 */
struct TestMulti {
    /**
     * A composition states what it calls itself and what it holds, and nothing else.
     *
     * @p main_output is ignored and kept only so that callers read as they did. A composition
     * has no main output of its own: it answers a nexus with its last module's, or with what
     * `runoff_depth_variables` routes. Naming one here is now refused.
     */
    static FormulationMock formulation(const std::string& model_type_name,
                                       const std::string& main_output) {
        (void)main_output;
        return FormulationMock(BMI_MULTI_TYPE).with_model_type(model_type_name);
    }
};

} // namespace test
} // namespace ngen

#endif // NGEN_BMI_FORMULATION_MOCKS_HPP
