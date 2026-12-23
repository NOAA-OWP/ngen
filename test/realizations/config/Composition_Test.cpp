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
Cases for reading a `bmi_multi` configuration into its model.

Asked of `parse` alone: a configuration goes in, a `MultiModule` or a set of
faults comes out, and nothing is built or resolved. Covers the current
spellings, the deprecated ones that read as the same statements, and each way
a configuration is refused.
*/

#include <gtest/gtest.h>

#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "realizations/config/composition.hpp"
#include "Fixtures.hpp"

using geojson::JSONProperty;
using geojson::PropertyMap;
using realization::config::multi::MultiModule;
using realization::config::Fault;
using realization::config::Refusal;
using realization::config::multi::parse;
using realization::config::multi::collect_model_parameter_names;

// ===== Builders ============================================================================

class a_module {
  public:
    /** The common case: a module run by @p kind, of model @p model_type. */
    a_module(const std::string &kind, const std::string &model_type) : a_module(kind) {
        with(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, model_type);
    }

    /** Whatever @p params a test needs written, including keys this does not name. */
    a_module(const std::string &kind, PropertyMap params) : a_module(kind) {
        params_ = std::move(params);
    }

    /** `instance_name`: what the level holding it calls this module. */
    a_module &with_instance_name(const std::string &instance) {
        return with(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME, instance);
    }

    /** `inputs`. An empty block is not written at all, which is what declaring none means. */
    a_module &with_inputs(const PropertyMap &inputs) { return block("inputs", inputs); }

    /** `outputs`, as a block of entries. */
    a_module &with_outputs(const PropertyMap &outputs) { return block("outputs", outputs); }

    /** `outputs`, written in whatever shape a test needs, well formed or not. */
    a_module &with_outputs(const JSONProperty &outputs) {
        params_.emplace("outputs", outputs);
        return *this;
    }

    /** The deprecated undirected `variables_names_map`. */
    a_module &with_variables_names_map(const PropertyMap &undirected) {
        return block(BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES, undirected);
    }

    operator JSONProperty() const {
        // Copied because JSONProperty takes its map by non-const reference.
        PropertyMap params = params_;
        PropertyMap entry;
        entry.emplace("name", JSONProperty("name", kind_));
        entry.emplace("params", JSONProperty("params", params));
        return JSONProperty("", entry);
    }

  private:
    explicit a_module(std::string kind) : kind_(std::move(kind)) {}

    a_module &with(const std::string &key, const std::string &value) {
        params_.emplace(key, JSONProperty(key, value));
        return *this;
    }

    a_module &block(const std::string &key, const PropertyMap &entries) {
        if (!entries.empty()) {
            PropertyMap copy = entries;
            params_.emplace(key, JSONProperty(key, copy));
        }
        return *this;
    }

    std::string kind_;
    PropertyMap params_;
};

/** An `inputs` entry saying more than where the slot reads. */
JSONProperty a_lagged_read(const std::string &from, const std::string &with,
                           bool initialize) {
    PropertyMap stated;
    stated.emplace("from", JSONProperty("from", from));
    stated.emplace("with", JSONProperty("with", with));
    if (initialize) {
        stated.emplace("initialize", JSONProperty("initialize", 1.25));
    }
    return JSONProperty("entry", stated);
}

/** @p params with a `model_params` block holding @p entries. */
void stating(PropertyMap &params, PropertyMap entries) {
    params.emplace(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS, entries));
}

// ===== Reading a composition's configuration ===============================================
// Nothing is refused here: what a well-formed configuration turns into. Every test in this
// file asks `parse` alone -- nothing is built, and no model is loaded.

/** What a configuration says is read into the model, including what it did not say. */
TEST(Composition_Test, AConfigurationIsReadIntoTheModel) {
    const PropertyMap properties =
            a_composition({a_module("bmi_c++", "first_model").with_instance_name("first"),
                           a_module("bmi_c", "second_model").with_instance_name("second")});

    const auto read = parse(properties);

    ASSERT_TRUE(read.has_value()) << "a configuration with nothing wrong with it was refused";
    EXPECT_EQ(read->model_type, "a_composition");
    ASSERT_EQ(read->modules.size(), 2u);
    EXPECT_EQ(read->modules[0].type, "bmi_c++");
    EXPECT_EQ(read->modules[0].level_name, "first");
    EXPECT_EQ(read->modules[1].level_name, "second");
    // The keys were not stated in the configuration
    EXPECT_FALSE(read->writes_stated);
    EXPECT_FALSE(read->labels_stated);
}

/**
 * A module that names no instance is called by what it runs.
 *
 * When both are set, instance_name correctly overrides.
 */
TEST(Composition_Test, AnUnnamedModuleIsCalledByItsModelType) {
    const auto read = parse(a_composition({a_module("bmi_c++", "first_model"),
                                           a_module("bmi_c", "second_model")
                                                   .with_instance_name("named")}));

    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read->modules[0].level_name, "first_model");
    EXPECT_EQ(read->modules[1].level_name, "named") 
            << "instance_name not applied to level_name";
    EXPECT_NE(read->modules[0].level_name, "second_model")
            << "level_name was incorrectly set to the model name when "
            << "instance_name was provided.";
}

/** Reordering the modules does not change what an unnamed one is called. */
TEST(Composition_Test, ReorderingDoesNotRenameAModule) {
    const auto one_way = parse(a_composition({a_module("bmi_c++", "first_model"),
                                              a_module("bmi_c", "second_model")}));
    const auto other_way = parse(a_composition({a_module("bmi_c", "second_model"),
                                                a_module("bmi_c++", "first_model")}));

    ASSERT_TRUE(one_way.has_value());
    ASSERT_TRUE(other_way.has_value());
    EXPECT_EQ(one_way->modules[0].level_name, other_way->modules[1].level_name)
            << "a module name changed with its position in the list";
    EXPECT_EQ(one_way->modules[1].level_name, other_way->modules[0].level_name);
}

/**
 * A module keeps the model it runs, whatever this level calls it.
 *
 * The two are different facts: one says WHAT the module is, the other WHICH of them it is.
 * An identity is composed from both, so naming a module cannot cost it the first.
 */
TEST(Composition_Test, AnInstanceNameDoesNotHideTheModelType) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("named"),
                                           a_module("bmi_c", "other_model")}));

    ASSERT_TRUE(read.has_value()) << read.error().rendered();
    EXPECT_EQ(read->modules[0].model_type, "a_model");
    EXPECT_EQ(read->modules[0].level_name, "named")
            << "the instance name is what this level calls it";
    EXPECT_EQ(read->modules[1].model_type, "other_model");
    EXPECT_EQ(read->modules[1].level_name, "other_model")
            << "with no instance name, a module is called what it runs";
}

// ===== What a module and a `bmi_multi` are called ==========================================

/** `model_type_name` is required, and the refusal tells where it isn't set */
TEST(Composition_Test, AModuleWithNoModelTypeIsRefused) {
    const auto read = parse(a_composition({a_module("bmi_c++", "fine").with_instance_name("first"),
                                           a_module("bmi_c", PropertyMap{})}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::nothing_states_the_model_type);
    EXPECT_EQ(read.error().first().tokens,
              (std::vector<std::string>{"", "1", "bmi_c", "a_composition"}))
            << "the refusal doesn't know where the error is";
}

/**
 * Where this level named the module, the refusal calls it that rather than by its position.
 *
 * realization::config::Refusal::at should provide an actionalble/findable token for the reader.
 */
TEST(Composition_Test, AModuleWithNoModelTypeIsNamedByItsInstance) {
    PropertyMap params;
    params.emplace(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME, "named"));

    const auto read = parse(a_composition({a_module("bmi_c++", params)}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::nothing_states_the_model_type);
    EXPECT_EQ(read.error().first().tokens,
              (std::vector<std::string>{"named", "0", "bmi_c++", "a_composition"}));
    EXPECT_EQ(read.error().first().at(), "named")
            << "the actionable token was not provided";
}

/** A composition stating no `model_type_name` is refused as the composition it is. */
TEST(Composition_Test, TheRootMultiWithNoModelTypeIsRefused) {
    PropertyMap properties = a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("only")});
    properties.erase(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE);

    const auto read = parse(properties);

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::nothing_states_the_model_type);
    EXPECT_TRUE(read.error().first().tokens.empty())
            << "the root was located as though something held it";
    EXPECT_NE(read.error().rendered().find("outermost"), std::string::npos)
            << "nothing said which `bmi_multi` it was: " << read.error().rendered();
}
TEST(Composition_Test, AModelTypeCarryingASeparatorIsRefused) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a:model")}));

    ASSERT_FALSE(read.has_value()) << "model_type_name accepted with a separator";
    EXPECT_EQ(read.error().first().kind, Fault::model_type_has_a_separator);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"a:model", "@/:"}));
}
TEST(Composition_Test, AnInstanceNameCarryingASeparatorIsRefused) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("outer/inner")}));

    ASSERT_FALSE(read.has_value()) << "instance_name accepted with a separator";
    ASSERT_EQ(read.error().size(), 1u);
    EXPECT_EQ(read.error().first().kind, Fault::instance_name_has_a_separator);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"outer/inner", "@/:"}));
}

/**
 * Two modules a `bmi_multi` calls one thing are refused, though their identities differ.
 *
 * An identity is composed from both halves, so `same:a_model` and `same:b_model` are already
 * distinct. A PATH is not: it addresses a module by the name its level calls it and nothing
 * else, so `same/OUT_1` would reach two of them.
 */
TEST(Composition_Test, TwoModulesGivenOneInstanceNameAreRefused) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("same"),
                                           a_module("bmi_c", "b_model")
                                                   .with_instance_name("same")}));

    ASSERT_FALSE(read.has_value()) << "identical instance names were accepted by a single level";
    EXPECT_EQ(read.error().first().kind, Fault::modules_are_known_by_one_name);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"same", "0", "1"}));
}

/** Two modules running one model are called the same thing, which is the same collision. */
TEST(Composition_Test, TwoUnnamedModulesOfOneTypeAreRefused) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model"),
                                           a_module("bmi_c++", "a_model")}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::modules_are_known_by_one_name);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"a_model", "0", "1"}));
}

/** An instance_name collides with an unnamed module run's identity. */
TEST(Composition_Test, AnInstanceNameMatchingAModelTypeIsRefused) {
    // The second module is unnamed and so answers to 'b_model', which the first was named.
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("b_model"),
                                           a_module("bmi_c", "b_model")}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::modules_are_known_by_one_name);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"b_model", "0", "1"}));
}

/**
 * However many modules share one name, the collision is reported once, naming all of them.
 *
 * It is one mistake: the repair is to tell them apart, which is the same work for three as
 * for two. Reported per PAIR, three modules of one name would be refused three times over.
 */
TEST(Composition_Test, ModulesSharingOneNameAreRefusedOnce) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("same"),
                                           a_module("bmi_c", "b_model").with_instance_name("same"),
                                           a_module("bmi_c++", "c_model")
                                                   .with_instance_name("same")}));

    ASSERT_FALSE(read.has_value());
    ASSERT_EQ(read.error().size(), 1u) << "one collision was reported per pair sharing the name";
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"same", "0", "1", "2"}))
            << "the collision did not list every module sharing the name";
}

/**
 * Every level missing `model_type_name` is refused, however deep and however alike.
 *
 * A module is located by where it sits, so two of one shape at one position of different
 * levels are two refusals. Located by position alone they would render identically and be
 * deduplicated into one, and a reader would repair what they were shown only to be told
 * about the rest on the next run.
 */
TEST(Composition_Test, EveryLevelMissingAModelTypeIsLocated) {
    const auto only_modules = [](std::vector<JSONProperty> held) {
        PropertyMap params;
        params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODULES,
                       JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODULES, std::move(held)));
        return params;
    };
    // Nothing anywhere names a model type, and every module sits at position 0 of its level.
    const PropertyMap inner = only_modules({a_module("bmi_c++", PropertyMap{})});
    const PropertyMap middle = only_modules({a_module("bmi_multi", inner)});

    const auto read = parse(only_modules({a_module("bmi_multi", middle)}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().size(), 4u)
            << "Not enough faults to enumerate the missing model type names:\n"
            << read.error().rendered();

    std::set<std::string> located;
    for (const Refusal &one : read.error().all()) {
        if (one.tokens.size() > 1) {
            located.insert(one.tokens[1]);
        }
    }
    EXPECT_EQ(located, (std::set<std::string>{"0", "0/0", "0/0/0"}))
            << "a module was not located by the path that reaches it";
}

// ===== What a module reads: the `inputs` key ===============================================

/** A slot needing nothing stated beyond where it reads stays a bare string. */
TEST(Composition_Test, ASlotNamingOnlyItsSourceIsABareString) {
    PropertyMap inputs;
    inputs.emplace("IN_1", JSONProperty("IN_1", "RAIN"));
    PropertyMap outputs;
    outputs.emplace("OUT_1", JSONProperty("OUT_1", "RUNOFF"));

    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("one")
            .with_inputs(inputs)
            .with_outputs(outputs)}));

    ASSERT_TRUE(read.has_value());
    ASSERT_EQ(read->modules[0].inputs.count("IN_1"), 1u);
    EXPECT_EQ(read->modules[0].inputs.at("IN_1").from, "RAIN");
    EXPECT_EQ(read->modules[0].inputs.at("IN_1").with,
              realization::config::multi::WithStep::current_step)
            << "this step's value is what a slot takes unless the configuration says otherwise";
    EXPECT_TRUE(read->modules[0].inputs.at("IN_1").initialize.empty());
    EXPECT_EQ(read->modules[0].outputs.at("OUT_1"), "RUNOFF");
}

/** A slot needing more stated about it becomes an entry; the rest of the config is unchanged. */
TEST(Composition_Test, ASlotTakingTheLastStepSaysSoItself) {
    PropertyMap inputs;
    inputs.emplace("IN_1", JSONProperty("IN_1", "RAIN"));
    inputs.emplace("IN_2", a_lagged_read("SOIL", "last_step", true));

    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("one")
            .with_inputs(inputs)}));

    ASSERT_TRUE(read.has_value());
    const auto &lagged = read->modules[0].inputs.at("IN_2");
    EXPECT_EQ(lagged.from, "SOIL");
    EXPECT_EQ(lagged.with, realization::config::multi::WithStep::last_step);
    // A number, which is how a configuration names a first step for a variable carrying one.
    ASSERT_EQ(lagged.initialize.size(), 1u);
    EXPECT_DOUBLE_EQ(lagged.initialize.front(), 1.25);
    // The slot beside it stated nothing extra and paid nothing for this one.
    EXPECT_EQ(read->modules[0].inputs.at("IN_1").with,
              realization::config::multi::WithStep::current_step);
}

/** A first-step value may name one value per value a variable carries, written as a list. */
TEST(Composition_Test, AnInitializeMayBeAListOfValues) {
    PropertyMap entry;
    entry.emplace("from", JSONProperty("from", "SOIL"));
    entry.emplace("with", JSONProperty("with", "last_step"));
    entry.emplace("initialize", JSONProperty("initialize",
                                             std::vector<JSONProperty>{
                                                     JSONProperty("", 1.0),
                                                     JSONProperty("", 2.0),
                                                     JSONProperty("", 3.0)}));
    PropertyMap inputs;
    inputs.emplace("IN_1", JSONProperty("IN_1", entry));

    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("one")
            .with_inputs(inputs)}));

    ASSERT_TRUE(read.has_value()) << read.error().rendered();
    const auto &lagged = read->modules[0].inputs.at("IN_1");
    EXPECT_EQ(lagged.initialize, (std::vector<double>{1.0, 2.0, 3.0}))
            << "a list of first-step values was not read";
}

/** A fill timing that names no value of the step is refused. */
TEST(Composition_Test, AnUnknownFillTimingIsRefused) {
    PropertyMap inputs;
    inputs.emplace("IN_1", a_lagged_read("SOIL", "eventually", false));

    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("one")
            .with_inputs(inputs)}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::a_fill_timing_is_not_known);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"IN_1", "eventually"}));
}

/** A first-step value on a slot that takes this step's value is refused. */
TEST(Composition_Test, AnInitializeWithNoFirstStepIsRefused) {
    PropertyMap inputs;
    inputs.emplace("IN_1", a_lagged_read("SOIL", "current_step", true));

    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("one")
            .with_inputs(inputs)}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::an_initialize_without_a_lag);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"IN_1"}));
}

/**
 * A slot named as a path on a direct module is refused, and the refusal names where a path
 * belongs.
 *
 * A direct module's slots are its own and it reaches them directly, so a path names nothing
 * it has.
 */
TEST(Composition_Test, APathInputOnADirectModuleIsRefused) {
    PropertyMap inputs;
    inputs.emplace("leaf/IN_1", JSONProperty("leaf/IN_1", "RAIN"));
    PropertyMap params;
    params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, "a_model"));
    params.emplace("inputs", JSONProperty("inputs", inputs));

    const auto read = parse(a_composition({a_module("bmi_c++", params)}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::an_input_names_a_path);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"leaf/IN_1", "@/:"}));
}

/**
 * The same key written on a composition is the fan-out form, and is read as one.
 *
 * A composition addresses what it holds, so the path is what the key is for. The entry lands
 * both on the member and on the nested level, which is what reads it as a fan-out.
 */
TEST(Composition_Test, APathInputOnAContainedMultiIsRead) {
    PropertyMap held = a_composition({a_module("bmi_c++", "a_model").with_instance_name("leaf")});
    PropertyMap inputs;
    inputs.emplace("leaf/IN_1", JSONProperty("leaf/IN_1", "RAIN"));
    held.emplace("inputs", JSONProperty("inputs", inputs));

    const auto read = parse(a_composition({a_module("bmi_multi", held)}));

    ASSERT_TRUE(read.has_value())
            << "the fan-out form was refused on a composition: " << read.error().rendered();
    EXPECT_EQ(read->modules[0].inputs.count("leaf/IN_1"), 1u);
    ASSERT_NE(read->modules[0].as_composition, nullptr);
    EXPECT_EQ(read->modules[0].as_composition->inputs.count("leaf/IN_1"), 1u)
            << "the nested level did not read the key that fans out over what it holds";
}

/** A level's own `inputs` addresses what it holds, so a path there is read as written. */
TEST(Composition_Test, APathInputOnTheRootMultiIsRead) {
    PropertyMap properties = a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("leaf")});
    PropertyMap inputs;
    inputs.emplace("leaf/IN_1", JSONProperty("leaf/IN_1", "RAIN"));
    properties.emplace("inputs", JSONProperty("inputs", inputs));

    const auto read = parse(properties);

    ASSERT_TRUE(read.has_value())
            << "the fan-out form was refused on a level: " << read.error().rendered();
    EXPECT_EQ(read->inputs.count("leaf/IN_1"), 1u);
}

// ===== What a module publishes: the `outputs` key ==========================================

/** A module's `outputs` is read as the publication it states. */
TEST(Composition_Test, AnOutputOnADirectModuleIsReadAsWritten) {
    PropertyMap offers;
    offers.emplace("OUT_1", JSONProperty("OUT_1", "RUNOFF"));

    const auto read =
            parse(a_composition({a_module("bmi_c++", "a_model").with_outputs(offers)}));

    ASSERT_TRUE(read.has_value()) << read.error().rendered();
    EXPECT_EQ(read->modules[0].outputs.at("OUT_1"), "RUNOFF");
}

/**
 * A published name carrying an identity separator is refused, as a declared one is.
 *
 * The parse can see this one without any model, since the name is the configuration's own.
 * @see Fault::a_variable_name_has_a_separator, which the tree raises for the half a model
 * declares.
 */
TEST(Composition_Test, APublishedNameCarryingASeparatorIsRefused) {
    PropertyMap offers;
    offers.emplace("OUT_1", JSONProperty("OUT_1", "RUN/OFF"));

    const auto read =
            parse(a_composition({a_module("bmi_c++", "a_model").with_outputs(offers)}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().tokens,
              (std::vector<std::string>{"/", "RUN/OFF", "OUT_1", "published"}));
}

/**
 * An `outputs` key naming a path is refused, and the refusal names the key that takes one.
 *
 * A direct module publishes variables of its own and reaches them without a path, so a key
 * written as a path is the `bmi_multi` form of the relationship, written where the direct
 * module form belongs.
 */
TEST(Composition_Test, AnOutputKeyNamingAPathIsRefused) {
    PropertyMap offers;
    offers.emplace("member_a/OUT_1", JSONProperty("member_a/OUT_1", "RUNOFF"));

    const auto read =
            parse(a_composition({a_module("bmi_c++", "a_model").with_outputs(offers)}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::an_output_names_a_path);
    EXPECT_NE(read.error().rendered().find("`publishes`"), std::string::npos)
            << "the refusal did not name the key that takes a path: " << read.error().rendered();
}

/**
 * An `outputs` value written as an object is refused as a fault rather than thrown out of.
 *
 * `inputs` takes an object to spell out a slot, so an object here is a plausible thing to
 * write. Read as a name it leaves `parse` as a property-tree conversion error, carrying
 * neither the configuration's vocabulary nor anything else the build had found.
 */
TEST(Composition_Test, AnOutputPublishedAsAnObjectIsRefused) {
    PropertyMap stated;
    stated.emplace("from", JSONProperty("from", "RUNOFF"));
    PropertyMap offers;
    offers.emplace("OUT_1", JSONProperty("OUT_1", stated));

    // if the parser tries to read the value of "OUT_1" -- the object { "from": "RUNOFF" } --
    // as a name, the test fails from an uncaught exception
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model").with_outputs(offers)}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::a_publication_is_not_a_name);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"OUT_1"}));
}

/** A variable published under an empty name is refused. */
TEST(Composition_Test, AnOutputPublishedUnderAnEmptyNameIsRefused) {
    PropertyMap offers;
    offers.emplace("OUT_1", JSONProperty("OUT_1", ""));

    const auto read =
            parse(a_composition({a_module("bmi_c++", "a_model").with_outputs(offers)}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::a_publication_has_no_name);
}

/**
 * `outputs` written on a composition is refused, and the refusal names the key that says it.
 *
 * A composition offers upward with `publishes`. Its own `outputs` reaches no formulation, so
 * an entry there states a rename that never happens.
 */
TEST(Composition_Test, AnOutputsKeyOnAMultiIsRefused) {
    PropertyMap held = a_composition({a_module("bmi_c++", "a_model").with_instance_name("leaf")});
    PropertyMap offers;
    offers.emplace("OUT_1", JSONProperty("OUT_1", "RUNOFF"));
    held.emplace("outputs", JSONProperty("outputs", offers));

    const auto read = parse(a_composition({a_module("bmi_multi", held)}));

    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().first().kind, Fault::an_outputs_key_on_a_composition);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"RUNOFF", "OUT_1"}))
            << "the refusal did not state the variable";
    EXPECT_NE(read.error().rendered().find("`publishes`"), std::string::npos)
            << read.error().rendered();
}

/**
 * `variables_names_map` is read as it always was, undirected, onto @ref Member::names.
 *
 * The directed keys are the spelling to use, but a configuration written before they existed
 * means what it always meant.
 */
TEST(Composition_Test, TheUndirectedNamesMapIsStillRead) {
    PropertyMap named;
    named.emplace("OUTPUT_VAR_1", JSONProperty("OUTPUT_VAR_1", "RUNOFF"));

    const auto read =
            parse(a_composition({a_module("bmi_c++", "a_model").with_variables_names_map(named)}));

    ASSERT_TRUE(read.has_value()) << read.error().rendered();
    EXPECT_EQ(read->modules[0].names.at("OUTPUT_VAR_1"), "RUNOFF");
    EXPECT_TRUE(read->modules[0].inputs.empty()) << "an undirected entry was given a direction";
    EXPECT_TRUE(read->modules[0].outputs.empty()) << "an undirected entry was given a direction";
}

/**
 * The deprecation is told once, however many modules and features carry the key.
 *
 * A global formulation is copied to every feature of a run, so one told per occurrence would
 * be told hundreds of thousands of times.
 *
 * Only the second parse is asserted on: the flag is per-process, so whether the first says
 * anything depends on what ran before it in this binary. The second must be silent either way.
 */
TEST(Composition_Test, TheUndirectedNamesMapIsDeprecatedOnlyOnce) {
    PropertyMap named;
    named.emplace("OUTPUT_VAR_1", JSONProperty("OUTPUT_VAR_1", "RUNOFF"));
    const auto naming_undirected = [&named] {
        return a_composition({a_module("bmi_c++", "a_model").with_variables_names_map(named)});
    };

    testing::internal::CaptureStderr();
    const auto first_read = parse(naming_undirected());
    const std::string first = testing::internal::GetCapturedStderr();

    testing::internal::CaptureStderr();
    const auto second_read = parse(naming_undirected());
    const std::string second = testing::internal::GetCapturedStderr();

    ASSERT_TRUE(first_read.has_value());
    ASSERT_TRUE(second_read.has_value());
    EXPECT_TRUE(second.empty()) << "the deprecation warning fired twice " << second;
    if (!first.empty()) {
        EXPECT_NE(first.find("\"inputs\""), std::string::npos)
                << "the migration did not name the key for what a module reads: " << first;
        EXPECT_NE(first.find("\"outputs\""), std::string::npos)
                << "the migration did not name the key for what a module publishes: " << first;
    }
}

// ===== A number written where a parameter goes =============================================
// `"maxsmc": 0.439` is how every calibrated run states a parameter, and the only thing it
// depends on is where it was written. On a module it is that model's, and is handed to it
// untouched. On a composition there is no model to hand it to, so it is one every module
// beneath takes -- a different statement read out of identical text, and the reason each of
// these asks where the value ended up rather than that it survived.

/**
 * A number on a direct module is collected as a statement about it, and left where the module
 * is built from.
 *
 * The long-standing calibration spelling. What is guaranteed here is BOTH halves: the value is
 * collected onto the member, so anything reasoning about parameters has it as a statement, and
 * it stays in `model_params`, so the module is still handed it as it is built. Collecting it
 * alone would make a configuration unbuildable; leaving it alone would make the statement
 * invisible.
 *
 * Only a contained module comes through here. A formulation configured on its own is never
 * parsed this way and keeps its `model_params` to set itself, exactly as it always has.
 *
 * A value is COPIED. An entry naming another module's variable is MOVED instead, since there
 * is no value to hand over yet, and an object this cannot read is LEFT untouched.
 */
TEST(Composition_Test, ANumberOnADirectModuleIsCopiedNotMoved) {
    PropertyMap params;
    params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, "a_model"));
    PropertyMap entries;
    entries.emplace("maxsmc", JSONProperty("maxsmc", 0.439));
    entries.emplace("nsubsteps", JSONProperty("nsubsteps", 3));
    stating(params, entries);

    const auto read = parse(a_composition({a_module("bmi_c++", params)}));

    ASSERT_TRUE(read.has_value())
            << "a module stating its own parameters was refused: "
            << read.error().rendered();
    ASSERT_EQ(read->modules.size(), 1u);

    const auto &taken = read->modules[0].parameters;
    ASSERT_EQ(taken.count("maxsmc"), 1u) << "the module's own number was not copied onto the "
                                            "member";
    ASSERT_NE(taken.at("maxsmc").value, nullptr);
    EXPECT_DOUBLE_EQ(taken.at("maxsmc").value->as_real_number(), 0.439);
    ASSERT_EQ(taken.count("nsubsteps"), 1u) << "a whole number was dropped";
    ASSERT_NE(taken.at("nsubsteps").value, nullptr);
    EXPECT_DOUBLE_EQ(taken.at("nsubsteps").value->as_real_number(), 3.0);

    // And still THERE for the direct module, so it is given them as it is built.
    //
    // A model may declare its variables through the values it is given -- SLoTH supplies
    // constants under names like `sloth_smp(1,double,1,node)` and has none until they land --
    // so a direct module built without them reports an empty variable list, and every read of
    // those names is answered by nothing. Moving the value rather than copying it would make
    // such a configuration unbuildable, which is why both halves are asserted here.
    const auto left = read->modules[0].params.find(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS);
    ASSERT_NE(left, read->modules[0].params.end())
            << "the module was not left the values it has to be built with";
    const auto still_there = left->second.get_values();
    EXPECT_EQ(still_there.count("maxsmc"), 1u);
    EXPECT_EQ(still_there.count("nsubsteps"), 1u);
}

/** A number on the outermost composition is one every module beneath it takes. */
TEST(Composition_Test, ANumberOnTheRootMultiIsHeldByTheRoot) {
    PropertyMap properties = a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("first")});
    PropertyMap entries;
    entries.emplace("maxsmc", JSONProperty("maxsmc", 0.439));
    stating(properties, entries);

    const auto read = parse(properties);

    ASSERT_TRUE(read.has_value())
            << "a number written on a composition was refused: " << read.error().rendered();
    ASSERT_EQ(read->parameters.count("maxsmc"), 1u)
            << "the root's own number was not collected onto the root";
    ASSERT_NE(read->parameters.at("maxsmc").value, nullptr);
    EXPECT_DOUBLE_EQ(read->parameters.at("maxsmc").value->as_real_number(), 0.439);
}

/**
 * A number on a HELD composition is read the same way, and read once.
 *
 * A composition is a composition whatever holds it, so one reading covers every `bmi_multi`
 * alike: the entry is collected where the module exists, and the level beneath then sees what
 * is left of the block, which is none of it. One statement is held once, under one owner.
 */
TEST(Composition_Test, ANumberOnAContainedMultiIsHeldByItsMember) {
    PropertyMap inner = a_composition({a_module("bmi_c++", "a_model").with_instance_name("first")});
    PropertyMap entries;
    entries.emplace("maxsmc", JSONProperty("maxsmc", 0.439));
    stating(inner, entries);

    const auto read = parse(a_composition({a_module("bmi_multi", inner)}));

    ASSERT_TRUE(read.has_value())
            << "a number written on a held composition was refused: "
            << read.error().rendered();
    ASSERT_EQ(read->modules.size(), 1u);
    ASSERT_NE(read->modules[0].as_composition, nullptr);

    ASSERT_EQ(read->modules[0].parameters.count("maxsmc"), 1u)
            << "a number on a contained multi was not collected onto the member holding it";
    ASSERT_NE(read->modules[0].parameters.at("maxsmc").value, nullptr);
    EXPECT_DOUBLE_EQ(read->modules[0].parameters.at("maxsmc").value->as_real_number(), 0.439);
    EXPECT_TRUE(read->modules[0].as_composition->parameters.empty())
            << "the same statement was claimed twice, so it would be set twice";
}

/**
 * A module source with no `from` reads the variable of the same name.
 *
 * `from` is optional in both source forms and means the same in each: the hydrofabric link
 * falls back to the parameter's own name, and so does this. Left empty instead, the parameter
 * would carry a blank where a variable name belongs -- nothing to look up, and nothing a
 * reader could correct.
 */
TEST(Composition_Test, AModuleSourceWithNoFromUsesItsOwnName) {
    PropertyMap configured;
    configured.emplace("source", JSONProperty("source", "module"));
    PropertyMap entries;
    entries.emplace("maxsmc", JSONProperty("maxsmc", configured));

    PropertyMap params;
    params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, "a_model"));
    stating(params, entries);

    const auto read = parse(a_composition({a_module("bmi_c++", params)}));

    ASSERT_TRUE(read.has_value())
            << "a module source with no 'from' was refused: " << read.error().rendered();
    ASSERT_EQ(read->modules.size(), 1u);
    ASSERT_EQ(read->modules[0].parameters.count("maxsmc"), 1u);
    EXPECT_EQ(read->modules[0].parameters.at("maxsmc").from, "maxsmc")
            << "an omitted 'from' left the source nameless";
    EXPECT_EQ(read->modules[0].parameters.at("maxsmc").value, nullptr)
            << "a module source was read as a value given outright";
}

/**
 * An object entry naming no source stays with a direct module, and is noticed where it is on
 * a `bmi_multi`.
 *
 * `{"source": "hydrofabric", "from": "..."}` is resolved to a number before `parse` runs --
 * by @ref realization::config::Formulation::link_external -- unless the feature had no such
 * attribute, when it arrives still an object. Neither case is refused here.
 *
 * A direct module is LEFT holding it, because its model is handed `model_params` and is the
 * one that can object to a value it cannot take. A `bmi_multi` has no model to hand it to and
 * nothing beneath reads its block, so the entry is dropped and the reader is told about it in
 * a warning instead -- there is nobody left to object.
 *
 * Both halves ask where the entry ended up, because the two differ only in that.
 */
TEST(Composition_Test, AnUnreadableObjectIsLeftOnlyWhereAModelWillSeeIt) {
    const auto naming_no_source = []() {
        PropertyMap configured;
        configured.emplace("source", JSONProperty("source", "hydrofabric"));
        configured.emplace("from", JSONProperty("from", "an_attribute_the_feature_has_not_got"));
        PropertyMap entries;
        entries.emplace("UNLINKED", JSONProperty("UNLINKED", configured));
        return entries;
    };

    // On a direct module: left in `model_params`, which is where the model is handed it.
    {
        PropertyMap params;
        params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                       JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, "a_model"));
        stating(params, naming_no_source());

        testing::internal::CaptureStderr();
        const auto read = parse(a_composition({a_module("bmi_c++", params)}));
        const std::string said = testing::internal::GetCapturedStderr();

        ASSERT_TRUE(read.has_value())
                << read.error().rendered();
        ASSERT_EQ(read->modules.size(), 1u);
        EXPECT_EQ(read->modules[0].parameters.count("UNLINKED"), 0u)
                << "an entry naming no source was taken onto the member as though it named one";
        EXPECT_TRUE(said.empty())
                << "a module was warned about an entry its own model is handed: " << said;
        const auto left =
                read->modules[0].params.find(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS);
        ASSERT_NE(left, read->modules[0].params.end())
                << "the module was not left the entry it is the one to object to";
        EXPECT_EQ(left->second.get_values().count("UNLINKED"), 1u);
    }
    // On a composition: not left anywhere, there being nothing that would read it.
    {
        PropertyMap held = a_composition({a_module("bmi_c++", "a_model")
                .with_instance_name("beneath")});
        stating(held, naming_no_source());

        testing::internal::CaptureStderr();
        const auto read = parse(a_composition({a_module("bmi_multi", held)}));
        const std::string said = testing::internal::GetCapturedStderr();

        ASSERT_TRUE(read.has_value())
                << read.error().rendered();
        ASSERT_EQ(read->modules.size(), 1u);
        EXPECT_EQ(read->modules[0].parameters.count("UNLINKED"), 0u)
                << "an entry naming no source was taken onto the member as though it named one";
        // Dropped rather than refused, so the warning is the only word the reader gets --
        // except in a quiet build, which compiles logging::warning away.
        #if !NGEN_QUIET
            EXPECT_NE(said.find("UNLINKED"), std::string::npos)
                    << "an entry nothing will read was dropped without a word: " << said;
        #else
            EXPECT_EQ(said.find("UNLINKED"), std::string::npos)
                    << "a quiet build still reported: " << said;
        #endif
        const auto left =
                read->modules[0].params.find(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS);
        EXPECT_TRUE(left == read->modules[0].params.end()
                    || left->second.get_values().count("UNLINKED") == 0u)
                << "a composition was left holding an entry nothing beneath it will read";
    }
}

/**
 * The model is asked about the leaf of a path, which is the only name it knows.
 *
 * A parameter cannot be listed by BMI, so every model is asked by name whether it has one --
 * and a `bmi_multi` addresses what it reaches, so what it wrote may be a path. The direct
 * module at the end of that path has never heard of the path, so asking it verbatim is asking
 * a question it always answers no to, and no module would be found to have the parameter.
 */
TEST(Composition_Test, APathParameterIsAskedOfTheModelByItsLeaf) {
    PropertyMap properties = a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("first")});
    PropertyMap entries;
    entries.emplace("first/maxsmc", JSONProperty("first/maxsmc", 0.439));
    stating(properties, entries);

    const auto read = parse(properties);
    ASSERT_TRUE(read.has_value())
            << "a parameter addressed by path was refused: " << read.error().rendered();

    std::set<std::string> asked;
    collect_model_parameter_names(*read, asked);
    EXPECT_EQ(asked.count("maxsmc"), 1u)
            << "no model would be asked about maxsmc, so the path would reach nothing";
}

/**
 * A value is collected in the shape it was written, whatever shape that is.
 *
 * Nothing here reads a number out of an entry. What a model can be given is settled where the
 * value is handed over, and judging it early would refuse every array before a model saw one
 * -- `"PARAM_VAR_3": [4, 2]` is an ordinary thing for a calibration to write, and the C test
 * model declares that parameter as two doubles. A string is the same case further along:
 * not currently passable as a BMI parameter, and still carried as written, so the refusal
 * comes from the model that knows rather than from here, where none has been loaded.
 */
TEST(Composition_Test, AValueIsCollectedInTheShapeItWasWritten) {
    PropertyMap properties = a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("first")});
    PropertyMap entries;
    entries.emplace("PARAM_VAR_3",
                    JSONProperty("PARAM_VAR_3", std::vector<JSONProperty>{
                                                        JSONProperty("", 4), JSONProperty("", 2)}));
    entries.emplace("soil_type", JSONProperty("soil_type", std::string{"sand"}));
    stating(properties, entries);

    const auto read = parse(properties);

    ASSERT_TRUE(read.has_value())
            << "an array written on a composition was refused: " << read.error().rendered();
    ASSERT_EQ(read->parameters.count("PARAM_VAR_3"), 1u)
            << "an array written where a parameter goes was not collected";
    ASSERT_NE(read->parameters.at("PARAM_VAR_3").value, nullptr);
    ASSERT_EQ(read->parameters.at("PARAM_VAR_3").value->get_type(), geojson::PropertyType::List)
            << "the array type was lost";
    std::vector<double> carried;
    read->parameters.at("PARAM_VAR_3").value->as_vector(carried);
    EXPECT_EQ(carried, (std::vector<double>{4.0, 2.0}));

    ASSERT_EQ(read->parameters.count("soil_type"), 1u) << "a string was not collected";
    ASSERT_NE(read->parameters.at("soil_type").value, nullptr);
    EXPECT_EQ(read->parameters.at("soil_type").value->get_type(), geojson::PropertyType::String)
            << "the value was read as something other than what was written";
}

// ===== A key written empty, and what that states ===========================================
// A property tree cannot tell `{}` or `[]` from `""`, so each arrives as a string. What the
// configuration stated is that it declares none, which is not the same as a value of another
// shape -- and for a few keys, not the same as leaving the key out.

/** An empty `inputs` or `outputs` on a module declares no slots, and is not refused. */
TEST(Composition_Test, AnEmptyInputsOrOutputsBlockSaysNothing) {
    PropertyMap params;
    params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, "a_model"));
    params.emplace("inputs", JSONProperty("inputs", ""));
    params.emplace("outputs", JSONProperty("outputs", ""));
    PropertyMap entry;
    entry.emplace("name", JSONProperty("name", "bmi_c++"));
    entry.emplace("params", JSONProperty("params", params));

    const auto read = parse(a_composition({JSONProperty("", entry)}));

    ASSERT_TRUE(read.has_value())
            << "a module declaring no slots was refused: " << read.error().rendered();
    EXPECT_TRUE(read->modules[0].inputs.empty());
    EXPECT_TRUE(read->modules[0].outputs.empty());
}

/** The same of the keys a `bmi_multi` writes for itself, rather than a module's. */
TEST(Composition_Test, TheRootMultisOwnEmptyBlocksSayNothing) {
    PropertyMap properties = a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("only")});
    properties.emplace("inputs", JSONProperty("inputs", ""));
    properties.emplace("publishes", JSONProperty("publishes", ""));
    properties.emplace(BMI_REALIZATION_CFG_PARAM_OPT__DEFAULT_OUT_VALS,
                       JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__DEFAULT_OUT_VALS, ""));

    const auto read = parse(properties);

    ASSERT_TRUE(read.has_value())
            << "a level declaring nothing was refused: " << read.error().rendered();
    EXPECT_TRUE(read->inputs.empty());
    EXPECT_TRUE(read->publishes.empty());
    EXPECT_TRUE(read->default_output_values.empty());
}

/** An empty `model_params` states no parameters to set, and is not refused. */
TEST(Composition_Test, AnEmptyModelParamsBlockSaysNothing) {
    PropertyMap params;
    params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, "a_model"));
    params.emplace(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__MODEL_PARAMS, ""));
    PropertyMap entry;
    entry.emplace("name", JSONProperty("name", "bmi_c++"));
    entry.emplace("params", JSONProperty("params", params));

    const auto read = parse(a_composition({JSONProperty("", entry)}));

    ASSERT_TRUE(read.has_value())
            << "a module saying it has no parameters was refused: "
            << read.error().rendered();
    ASSERT_EQ(read->modules.size(), 1u);
    EXPECT_TRUE(read->modules[0].parameters.empty());
}

/**
 * An empty list names nothing, and is not one name that is empty.
 *
 * The key is still STATED, which these keys keep apart from naming nothing.
 */
TEST(Composition_Test, AnEmptyListNamesNothing) {
    PropertyMap properties = a_composition({a_module("bmi_c++", "one").with_instance_name("only")});
    // How a property tree delivers `[]`, for every key that takes a list.
    for (const char *key : {BMI_REALIZATION_CFG_PARAM_OPT__OUT_VARS,
                            BMI_REALIZATION_CFG_PARAM_OPT__OUT_HEADER_FIELDS,
                            BMI_REALIZATION_CFG_PARAM_OPT__RUNOFF_DEPTH_VARS}) {
        properties.emplace(key, JSONProperty(key, ""));
    }

    const auto read = parse(properties);

    ASSERT_TRUE(read.has_value()) << read.error().rendered();
    EXPECT_TRUE(read->writes.empty()) << "an empty output_variables named one nameless field";
    EXPECT_TRUE(read->labels.empty())
            << "an empty output_header_fields named one nameless label, which the selection "
               "would then be refused for not matching";
    EXPECT_TRUE(read->routed_variables.empty())
            << "an empty runoff_depth_variables routed one nameless value";
    // Stated, which is not the same as naming something: a `bmi_multi` that states none routes
    // nothing, where one that says nothing defers to what it holds.
    EXPECT_TRUE(read->writes_stated);
    EXPECT_TRUE(read->labels_stated);
    EXPECT_TRUE(read->routed_variables_stated);
}

/** A name written beside an empty one is still asked for; the empty one is not. */
TEST(Composition_Test, AnEmptyNameAmongNamesIsDropped) {
    PropertyMap properties = a_composition({a_module("bmi_c++", "one").with_instance_name("only")});
    properties.emplace(BMI_REALIZATION_CFG_PARAM_OPT__OUT_VARS,
                       JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__OUT_VARS,
                                    std::vector<JSONProperty>{JSONProperty("", "A"),
                                                              JSONProperty("", ""),
                                                              JSONProperty("", "B")}));

    const auto read = parse(properties);

    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read->writes, (std::vector<std::string>{"A", "B"}));
}

/**
 * A composition holding nothing is refused, whichever way the empty list arrives.
 *
 * `[]` reaches a formulation as two different properties: an empty list where the config layer
 * rebuilt it while linking to a feature, and an empty STRING from a property tree, which cannot
 * tell `[]` from `""`. Both are routes the engine takes. A `modules` absent altogether is the
 * same configuration written a third way, and one written as an object holds no modules
 * either -- read as a list it is a type error rather than a configuration the reader is told
 * about.
 */
TEST(Composition_Test, AMultiHoldingNoModulesIsRefused) {
    // The root, minus its `modules`: what @ref a_composition builds
    const auto test_root = [] {
        PropertyMap properties;
        properties.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR,
                           JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR, "OUT"));
        properties.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                           JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                                        "holds_nothing"));
        return properties;
    };
    constexpr const char *MODULES = BMI_REALIZATION_CFG_PARAM_REQ__MODULES;

    PropertyMap an_empty_list = test_root();
    an_empty_list.emplace(MODULES, JSONProperty(MODULES, std::vector<JSONProperty>{}));

    PropertyMap an_empty_string = test_root();
    an_empty_string.emplace(MODULES, JSONProperty(MODULES, ""));

    const PropertyMap no_key_at_all = test_root();

    PropertyMap held;
    held.emplace("a_module", JSONProperty("a_module", "bmi_c++"));
    PropertyMap an_object = test_root();
    an_object.emplace(MODULES, JSONProperty(MODULES, held));

    const std::vector<std::pair<const char *, PropertyMap>> written = {
            {"an empty list", an_empty_list},
            {"an empty string", an_empty_string},
            {"no key at all", no_key_at_all},
            {"an object", an_object},
    };

    for (const auto &[shape, properties] : written) {
        const auto read = parse(properties);

        ASSERT_FALSE(read.has_value())
                << "a `bmi_multi` holding nothing was accepted, written as " << shape;
        EXPECT_EQ(read.error().first().kind, Fault::a_composition_holds_no_modules) << shape;
        EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"holds_nothing"}))
                << "the refusal did not name the `bmi_multi`, written as " << shape;
    }
}

/** A nesting holding nothing is refused by the level holding it, naming the nesting. */
TEST(Composition_Test, AContainedMultiHoldingNoModulesIsRefused) {
    PropertyMap empty_level;
    empty_level.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR,
                        JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR, "OUT"));
    empty_level.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                        JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, "inner_nothing"));
    empty_level.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODULES,
                        JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODULES,
                                     std::vector<JSONProperty>{}));
    PropertyMap entry;
    entry.emplace("name", JSONProperty("name", "bmi_multi"));
    entry.emplace("params", JSONProperty("params", empty_level));

    const auto read = parse(a_composition({JSONProperty("", entry)}));

    ASSERT_FALSE(read.has_value()) << "a nesting holding nothing was accepted";
    EXPECT_EQ(read.error().first().kind, Fault::a_composition_holds_no_modules);
    EXPECT_EQ(read.error().first().tokens, (std::vector<std::string>{"inner_nothing"}))
            << "the refusal named a level other than the empty one";
}

// ===== How a report of several faults is built =============================================
// About the report itself rather than any one fault: what it keeps, what it drops, and how it
// reads back. The wording of a refusal is not pinned anywhere -- only the fault and its tokens.

/**
 * Reading does not stop at the first mistake: a configuration with two is refused for both.
 *
 * One build rather than one per mistake. WHICH is reported first is not asserted here -- that
 * would pin the order `parse` happens to walk in, and the order a report keeps is a property
 * of @ref realization::config::Diagnostics, pinned where the faults are added.
 */
TEST(Composition_Test, EveryFaultIsReportedNotJustTheFirst) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model")
            .with_instance_name("has/separator"),
                                           a_module("bmi_c", "b:model")
                                                   .with_instance_name("fine")}));

    ASSERT_FALSE(read.has_value());
    ASSERT_EQ(read.error().size(), 2u) << "a second, independent fault was not reported";

    std::set<Fault> reported;
    for (const auto &fault : read.error().all()) {
        reported.insert(fault.kind);
    }
    EXPECT_EQ(reported, (std::set<Fault>{Fault::instance_name_has_a_separator,
                                         Fault::model_type_has_a_separator}))
            << "the faults reported were not the two the configuration has";
}

/** One fault found twice is reported once, and the order is perserved */
TEST(Composition_Test, OneFaultFoundTwiceIsReportedOnce) {
    realization::config::Diagnostics found;
    found.add(Fault::instance_name_has_a_separator, {"a/b", "@/:"});
    found.add(Fault::instance_name_has_a_separator, {"a/b", "@/:"});
    found.add(Fault::instance_name_has_a_separator, {"c/d", "@/:"});

    EXPECT_EQ(found.size(), 2u) << "the same fault about the same thing was counted twice";
    EXPECT_EQ(found.first().at(), "a/b") << "the order faults were found in was not kept";
}

/** Asked for a fault where none was found, a report refuses rather than inventing one. */
TEST(Composition_Test, AReportWithNoFaultHasNoFirstOne) {
    const realization::config::Diagnostics found;

    ASSERT_TRUE(found.empty());
    EXPECT_THROW((void) found.first(), std::out_of_range);
}

/**
 * Asked for a width, each refusal wraps with its continuation under its own marker.
 *
 * A refusal runs to a few hundred characters. Left unbroken every entry reaches the margin,
 * so the `- ` that opens one is lost among the lines the one before it wrapped onto, and a
 * report of several reads as a single block. Nothing but the report knows the marker, so
 * nothing else can line the two up.
 */
TEST(Composition_Test, AReportWrapsEachRefusalUnderItsMarker) {
    PropertyMap stated;
    stated.emplace("from", JSONProperty("from", "RUNOFF"));
    PropertyMap offers;
    offers.emplace("OUT_1", JSONProperty("OUT_1", stated));

    const auto read = parse(a_composition({a_module("bmi_c", "b:model").with_instance_name("fine"),
                                           a_module("bmi_c++", "a_model").with_outputs(offers)}));

    ASSERT_FALSE(read.has_value());
    ASSERT_EQ(read.error().size(), 2u) << read.error().rendered();

    const std::size_t width = 60;
    const std::string report = read.error().rendered(width);

    std::vector<std::string> lines;
    for (std::size_t at = 0; at <= report.size();) {
        const std::size_t end = report.find('\n', at);
        lines.push_back(
                report.substr(at, end == std::string::npos ? std::string::npos : end - at));
        if (end == std::string::npos) break;
        at = end + 1;
    }

    for (const std::string &line : lines) {
        EXPECT_LE(line.size(), width) << "a line ran past the width: " << line;
    }

    // What follows a listed refusal starts where that refusal's own text starts, so the list
    // reads as a list. Both columns are read out of the report rather than assumed, so the
    // marker is free to change width.
    bool aligned_under_its_marker = false;
    for (std::size_t i = 0; i + 1 < lines.size(); ++i) {
        const std::size_t marker = lines[i].find_first_not_of(' ');
        if (marker == std::string::npos || lines[i][marker] != '-') {
            continue;  // not the line that opens a refusal
        }
        const std::size_t text = lines[i].find_first_not_of(' ', marker + 1);
        if (lines[i + 1].find_first_not_of(' ') == text) {
            aligned_under_its_marker = true;
        }
    }
    EXPECT_TRUE(aligned_under_its_marker)
            << "no refusal wrapped under its marker:\n" << report;
    // Count the line breaks for comparison
    const auto breaks = [](const std::string &text) {
        std::size_t n = 0;
        for (char c : text) n += (c == '\n');
        return n;
    };
    // A bare report has less line breaks, weak test that it doesn't
    // wrap every line, just breaks on the faults themselves.
    EXPECT_LT(breaks(read.error().rendered()), breaks(report))
            << "the unbroken form wrapped anyway";
}

