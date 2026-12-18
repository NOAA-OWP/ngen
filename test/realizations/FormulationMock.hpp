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
Builds the configuration of a formulation, as a realization declares one.

A formulation config is a `name` saying which formulation to construct and a
`params` block the formulation reads itself, so that is all this builds.

A formulation that composes others takes them as `modules`, so nesting is
with_module() rather than a second type, and nests to any depth for the same
reason.

The params the engine names get a setter apiece, so a fixture says what it is
configuring rather than which key carries it, and each key is written in exactly
one place. with_param() and the shape-specific with_map()/with_list()/with_block()
remain for everything else, including params this set does not cover.

The ptree is built directly rather than parsed from a string: no escaping and no
parse step, and a value of the wrong type is a compile error rather than
something found when the config is read.
*/

#ifndef NGEN_TEST_FORMULATION_MOCK_HPP
#define NGEN_TEST_FORMULATION_MOCK_HPP

#include <boost/property_tree/ptree.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "JSONProperty.hpp"
#include "realizations/catchment/Bmi_Formulation.hpp"
#include "realizations/config/global_config.hpp"
#include "realizations/catchment/Bmi_Multi_Formulation.hpp"

namespace ngen {
namespace test {

class FormulationMock {
  public:
    /**
     * @param name The formulation to construct, as the `name` field names it.
     *
     * Starts with allow_exceed_end_time set, which the engine leaves false: a fixture
     * usually drives a model past the end of its forcing and would otherwise have to say
     * so every time. allowing_exceed_end_time(false) restores the engine's default.
     */
    explicit FormulationMock(const std::string& name) {
        node.put("name", name);
        node.add_child("params", boost::property_tree::ptree{});
        allowing_exceed_end_time();
    }

    /** Set a param. Overloaded for the types a config actually carries. */
    /** Set `unit_conversion` to a whole-run answer: `"strict"` or `"relaxed"`. */
    FormulationMock& with_unit_conversion(const std::string& policy) {
        params_mutable().put(
            realization::config::to_key_string(
                realization::config::GlobalConfigKey::UNIT_CONVERSION),
            policy);
        return *this;
    }

    /** Set `unit_conversion` to strict apart from the named conversions. */
    FormulationMock& with_relaxed_conversions(
            const std::vector<std::pair<std::string, std::string>>& pairs) {
        boost::property_tree::ptree relax;
        for (const auto& pair : pairs) {
            boost::property_tree::ptree one;
            one.put("from", pair.first);
            one.put("to", pair.second);
            relax.push_back(std::make_pair("", one));
        }
        boost::property_tree::ptree block;
        block.put_child("relax", relax);
        params_mutable().put_child(
            realization::config::to_key_string(
                realization::config::GlobalConfigKey::UNIT_CONVERSION),
            block);
        return *this;
    }

    FormulationMock& with_param(const std::string& key, const std::string& value) {
        params_mutable().put(key, value);
        return *this;
    }
    FormulationMock& with_param(const std::string& key, const char* value) {
        return with_param(key, std::string(value));
    }
    FormulationMock& with_param(const std::string& key, bool value) {
        params_mutable().put(key, value);
        return *this;
    }
    FormulationMock& with_param(const std::string& key, int value) {
        params_mutable().put(key, value);
        return *this;
    }

    /** @name The params the engine names, each setting the key it reads. */
    ///@{
    FormulationMock& with_model_type(const std::string& type) {
        return with_param(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, type);
    }
    FormulationMock& with_init_config(const std::string& path) {
        return with_param(BMI_REALIZATION_CFG_PARAM_REQ__INIT_CONFIG, path);
    }
    /**
     * Set `model_params`: values the formulation pushes into the model with `SetValue`
     * once it is built.
     *
     * Each key is handed to the model as the BMI variable name it is, with no renaming on
     * the way -- `variables_names_map` has no part in this path. So a case needing to tell
     * one instance from another can set something here and trust that what it reads back
     * does not depend on the naming rules the case may itself be checking.
     */
    FormulationMock& with_model_params(const std::map<std::string, double>& values) {
        boost::property_tree::ptree block;
        for (const auto& [name, value] : values) {
            boost::property_tree::ptree one;
            one.put_value(value);
            named(block, name, one);
        }
        params_mutable().add_child("model_params", block);
        return *this;
    }

    /**
     * Set a `model_params` entry sourced from another module's variable, rather than a literal.
     *
     * Merges into whatever `model_params` is already there, so a module can take one
     * parameter from a value and another from a module.
     */
    FormulationMock& with_model_param_from_module(const std::string& name,
                                                  const std::string& from) {
        boost::property_tree::ptree entry;
        entry.put("source", "module");
        entry.put("from", from);
        auto existing = params_mutable().get_child_optional("model_params");
        boost::property_tree::ptree block = existing ? *existing : boost::property_tree::ptree{};
        named(block, name, entry);
        params_mutable().put_child("model_params", block);
        return *this;
    }

    /**
     * Set a `model_params` entry whose value is an array of numbers.
     *
     * What a calibration writes for a parameter a model declares with more than one item, and
     * the shape a hydrofabric attribute of several values arrives in. Merges into whatever
     * `model_params` is already there, as the module-sourced form does.
     */
    FormulationMock& with_model_param_values(const std::string& name,
                                             const std::vector<double>& values) {
        boost::property_tree::ptree list;
        for (double value : values) {
            boost::property_tree::ptree one;
            one.put_value(value);
            // A property tree spells a JSON array as children with no key of their own.
            list.push_back({"", one});
        }
        auto existing = params_mutable().get_child_optional("model_params");
        boost::property_tree::ptree block = existing ? *existing : boost::property_tree::ptree{};
        named(block, name, list);
        params_mutable().put_child("model_params", block);
        return *this;
    }

    /**
     * Give @p into a child called exactly @p name, whatever separators the name carries.
     *
     * A property tree reads `/` in a key as a path INTO the tree, so `put("first/TAG", 6)`
     * makes a `first` holding a `TAG`. That is not what a configuration addressing a module by
     * path says, and not what reading one from a file produces: a JSON key is one name however
     * it is spelled, and arrives as one child. Writing a config by hand has to say so too, or
     * a case about paths would be testing a shape no configuration can state.
     */
    static void named(boost::property_tree::ptree& into, const std::string& name,
                      const boost::property_tree::ptree& value) {
        into.erase(name);
        into.push_back({name, value});
    }

    FormulationMock& with_main_output(const std::string& variable) {
        return with_param(BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR, variable);
    }
    FormulationMock& with_library(const std::string& path) {
        return with_param(BMI_REALIZATION_CFG_PARAM_OPT__LIB_FILE, path);
    }
    /** Set `create_function`: what the C++ formulation calls to make its model. */
    FormulationMock& with_create_function(const std::string& name) {
        return with_param(BMI_REALIZATION_CFG_PARAM_OPT__CPP_CREATE_FUNC, name);
    }
    /** What the composing formulation calls this one, in place of its position. */
    FormulationMock& with_instance_name(const std::string& name) {
        return with_param(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME, name);
    }
    FormulationMock& allowing_exceed_end_time(bool allow = true) {
        return with_param(BMI_REALIZATION_CFG_PARAM_OPT__ALLOW_EXCEED_END, allow);
    }
    FormulationMock& with_variable_map(const std::map<std::string, std::string>& aliases) {
        return with_map(BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES, aliases);
    }
    /**
     * Set `inputs`: what each input slot reads, as a bare identifier.
     *
     * The row form's short case. A slot needing more said about it -- which value of the
     * step fills it, what answers its first step -- is @see with_lagged_input.
     */
    FormulationMock& with_inputs(const std::map<std::string, std::string>& sources) {
        boost::property_tree::ptree block = params_mutable().get_child_optional("inputs")
                                                    ? params_mutable().get_child("inputs")
                                                    : boost::property_tree::ptree{};
        for (const auto& entry : sources) block.put(entry.first, entry.second);
        params_mutable().put_child("inputs", block);
        return *this;
    }

    /** Set one `inputs` entry that takes the value its producer held at the start of the step. */
    FormulationMock& with_lagged_input(const std::string& slot, const std::string& from,
                                       std::optional<double> initialize = std::nullopt) {
        return initialize ? with_lagged_input(slot, from, std::vector<double>{*initialize})
                          : with_lagged_input(slot, from, std::vector<double>{});
    }

    /**
     * As above, with @p initialize naming one value per value the variable carries.
     *
     * Written as a list, which is how a configuration says it for a variable carrying several.
     * An empty list is a slot that names none.
     */
    FormulationMock& with_lagged_input(const std::string& slot, const std::string& from,
                                       const std::vector<double>& initialize) {
        boost::property_tree::ptree block = params_mutable().get_child_optional("inputs")
                                                    ? params_mutable().get_child("inputs")
                                                    : boost::property_tree::ptree{};
        boost::property_tree::ptree entry;
        entry.put("from", from);
        entry.put("with", "last_step");
        if (initialize.size() == 1) {
            entry.put("initialize", initialize.front());
        } else if (!initialize.empty()) {
            boost::property_tree::ptree values;
            for (const double one : initialize) {
                boost::property_tree::ptree element;
                element.put("", one);
                values.push_back(std::make_pair("", element));
            }
            entry.put_child("initialize", values);
        }
        block.put_child(slot, entry);
        params_mutable().put_child("inputs", block);
        return *this;
    }

    /** Set one `inputs` entry that states its timing outright, whichever timing that is. */
    FormulationMock& with_input_timing(const std::string& slot, const std::string& from,
                                       const std::string& with) {
        boost::property_tree::ptree block = params_mutable().get_child_optional("inputs")
                                                    ? params_mutable().get_child("inputs")
                                                    : boost::property_tree::ptree{};
        boost::property_tree::ptree entry;
        entry.put("from", from);
        entry.put("with", with);
        block.put_child(slot, entry);
        params_mutable().put_child("inputs", block);
        return *this;
    }

    /** Set `outputs`: what each output slot is published as. */
    FormulationMock& with_outputs(const std::map<std::string, std::string>& names) {
        boost::property_tree::ptree block;
        for (const auto& entry : names) block.put(entry.first, entry.second);
        params_mutable().put_child("outputs", block);
        return *this;
    }

    /**
     * Set the deprecated `default_output_values`: what a level stands in with for an identifier.
     *
     * Configured as a list of `{name, value}` rather than a plain object, which is why this does
     * not go through with_map.
     */
    FormulationMock& with_default_output_values(const std::map<std::string, double>& defaults) {
        boost::property_tree::ptree array;
        for (const auto& entry : defaults) {
            boost::property_tree::ptree element;
            element.put("name", entry.first);
            element.put("value", entry.second);
            array.push_back(std::make_pair("", element));
        }
        params_mutable().put_child(BMI_REALIZATION_CFG_PARAM_OPT__DEFAULT_OUT_VALS, array);
        return *this;
    }

    FormulationMock& with_output_variables(const std::vector<std::string>& variables) {
        return with_list(BMI_REALIZATION_CFG_PARAM_OPT__OUT_VARS, variables);
    }

    /** Set `output_header_fields`: what heads each field that is written. */
    FormulationMock& with_output_header_fields(const std::vector<std::string>& headings) {
        return with_list(BMI_REALIZATION_CFG_PARAM_OPT__OUT_HEADER_FIELDS, headings);
    }

    /** What this level routes to a nexus, each entry a depth in m routed on its own. */
    FormulationMock& with_runoff_depth_variables(const std::vector<std::string>& variables) {
        return with_list(BMI_REALIZATION_CFG_PARAM_OPT__RUNOFF_DEPTH_VARS, variables);
    }
    ///@}

    /** Set a param that is an object, such as `variables_names_map`. */
    FormulationMock& with_map(const std::string& key,
                              const std::map<std::string, std::string>& entries) {
        boost::property_tree::ptree object;
        for (const auto& entry : entries) {
            object.put(entry.first, entry.second);
        }
        params_mutable().put_child(key, object);
        return *this;
    }

    /** Set a param that is an array of strings, such as `output_variables`. */
    FormulationMock& with_list(const std::string& key, const std::vector<std::string>& values) {
        boost::property_tree::ptree array;
        for (const auto& value : values) {
            boost::property_tree::ptree element;
            element.put("", value);
            array.push_back(std::make_pair("", element));
        }
        params_mutable().put_child(key, array);
        return *this;
    }

    /** Attach a param block built elsewhere, such as a SerializationMock's. */
    FormulationMock& with_block(const std::string& key,
                                const boost::property_tree::ptree& block) {
        params_mutable().put_child(key, block);
        return *this;
    }

    /**
     * Nest @p module, appending it to the `modules` param, and so to any depth.
     *
     * realization::config::Formulation only reads `params.modules` for a formulation whose
     * name is `bmi_multi`, so nesting under any other name builds a config the engine will
     * not descend into.
     */
    FormulationMock& with_module(const FormulationMock& module) {
        const char* const modules_key = BMI_REALIZATION_CFG_PARAM_REQ__MODULES;
        auto existing = params_mutable().get_child_optional(modules_key);
        boost::property_tree::ptree array = existing ? *existing : boost::property_tree::ptree{};
        array.push_back(std::make_pair("", module.get()));
        params_mutable().put_child(modules_key, array);
        return *this;
    }

    /** The whole config: `name` and `params`. What a composing formulation nests. */
    const boost::property_tree::ptree& get() const { return node; }

    /** The params alone. What create_formulation() is given. */
    const boost::property_tree::ptree& params() const { return node.get_child("params"); }

    /** The params as the property map a formulation reads. */
    geojson::PropertyMap as_json_property() const {
        return geojson::JSONProperty("params", params()).get_values();
    }

  private:
    boost::property_tree::ptree& params_mutable() { return node.get_child("params"); }

    boost::property_tree::ptree node;
};

} // namespace test
} // namespace ngen

#endif // NGEN_TEST_FORMULATION_MOCK_HPP
