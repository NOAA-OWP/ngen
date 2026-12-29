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
Cases for the tree a configuration and its loaded models describe.

Asked of `build` alone: a `MultiModule` and one `ModuleMetaData` per module go
in, and a `ModuleTree` or a set of faults comes out. Built with no model loaded
and no library on disk -- what each module turned out to have is handed in,
which is the one thing a configuration cannot say for itself. See ModelMetaData.
*/

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "realizations/config/module_tree.hpp"
#include "Fixtures.hpp"

using geojson::JSONProperty;
using geojson::PropertyMap;
using realization::config::multi::ModelMetaData;
using realization::config::multi::ModuleMetaData;
using realization::config::multi::build;
using realization::config::multi::parse;

namespace {

/** One entry of `modules`, as a configuration writes it. */
JSONProperty a_module(const std::string &kind, const std::string &model_type,
                      const std::string &instance = "") {
    PropertyMap params;
    params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, model_type));
    if (!instance.empty())
        params.emplace(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME,
                       JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME, instance));

    PropertyMap entry;
    entry.emplace("name", JSONProperty("name", kind));
    entry.emplace("params", JSONProperty("params", params));
    return JSONProperty("", entry);
}

/** @p properties, with the deprecated `default_output_values` naming @p name as @p value. */
PropertyMap standing_in_with(PropertyMap properties, const std::string &name, double value) {
    PropertyMap entry;
    entry.emplace("name", JSONProperty("name", name));
    entry.emplace("value", JSONProperty("value", value));
    properties.emplace(BMI_REALIZATION_CFG_PARAM_OPT__DEFAULT_OUT_VALS,
                       JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__DEFAULT_OUT_VALS,
                                    std::vector<JSONProperty>{JSONProperty("", entry)}));
    return properties;
}

}  // namespace

using realization::config::multi::ModuleTree;
using realization::config::multi::VariableKind;
using realization::config::multi::LeafVariable;
using realization::config::multi::detail::NameKind;

/** Each module becomes a node under the root, named and pathed as this level calls it. */
TEST(ModuleTree_Test, EachModuleIsANodeBeneathTheRoot) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model", "first"),
                                           a_module("bmi_c", "b_model", "second")}));
    ASSERT_TRUE(read.has_value());

    const std::vector<ModuleMetaData> loaded{{ModelMetaData{{"IN_A"}, {"OUT_A"}}},
                                             {ModelMetaData{{"IN_B"}, {"OUT_B"}}}};
    const auto tree = build(*read, loaded);

    ASSERT_TRUE(tree.has_value());
    ASSERT_EQ(tree->root().children.size(), 2u);
    EXPECT_EQ(tree->root().path, "") << "the root is what paths are written against";
    EXPECT_EQ(tree->root().children[0].name, "first");
    EXPECT_EQ(tree->root().children[0].path, "first");
    EXPECT_EQ(tree->root().children[1].path, "second");
}

/** A module is a leaf, and its variables come from the loaded model, not the configuration. */
TEST(ModuleTree_Test, AModulesVariablesComeFromTheLoadedModel) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model", "only")}));
    ASSERT_TRUE(read.has_value());

    const auto tree = build(*read, {{ModelMetaData{{"IN_1", "IN_2"}, {"OUT_1"}}}});

    ASSERT_TRUE(tree.has_value());
    const auto *module = tree->at("only");
    ASSERT_NE(module, nullptr) << "a module was not reachable at the path this level gives it";
    EXPECT_TRUE(module->is_leaf());
    EXPECT_EQ(module->model.inputs, (std::vector<std::string>{"IN_1", "IN_2"}));
    EXPECT_EQ(module->model.outputs, (std::vector<std::string>{"OUT_1"}));
    EXPECT_FALSE(tree->root().is_leaf())
            << "the root holds modules rather than running a model of its own";
}

/**
 * A model variable whose name carries an identity separator is refused.
 *
 * An identity is assembled out of those characters, so a name carrying one reads back as
 * naming some other module's variable, and no path addresses it.
 */
TEST(ModuleTree_Test, AVariableNameCarryingASeparatorIsRefused) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model", "only")}));
    ASSERT_TRUE(read.has_value());

    const auto tree = build(*read, {{ModelMetaData{{"IN_1"}, {"OUT/1"}}}});

    ASSERT_FALSE(tree.has_value());
    EXPECT_EQ(tree.error().first().tokens,
              (std::vector<std::string>{"/", "OUT/1", "only", "model"}));
}

/**
 * An unqualified name is matched under @ref NameKind, and a path is matched under neither.
 *
 * The two halves of `find` answer different questions: a PATH reaches a variable by
 * either of its names, while an unqualified one reaches only what @p kind allows. A bare
 * name must not leak through the path half, which would make the kind mean nothing.
 */
TEST(ModuleTree_Test, AnUnqualifiedNameIsMatchedOnlyUnderItsKind) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].outputs = {{"OUT_1", "RUNOFF"}};

    const auto tree = build(configured, {{ModelMetaData{{}, {"OUT_1"}}}});
    ASSERT_TRUE(tree.has_value());
    const std::vector<LeafVariable> offered = tree->output_variables();
    ASSERT_EQ(offered.size(), 1u);
    ASSERT_EQ(offered[0].identifier, "RUNOFF");
    ASSERT_EQ(offered[0].model_name, "OUT_1");

    namespace detail = realization::config::multi::detail;
    EXPECT_EQ(detail::find(offered, "", "RUNOFF", NameKind::the_identifier).size(), 1u)
            << "the published identifier did not answer an unqualified name";
    EXPECT_TRUE(detail::find(offered, "", "OUT_1", NameKind::the_identifier).empty())
            << "the model's own name answered an unqualified name asking for the identifier";
    EXPECT_EQ(detail::find(offered, "", "OUT_1", NameKind::either_name).size(), 1u)
            << "the model's own name did not answer when the kind allowed it";
    EXPECT_EQ(detail::find(offered, "", "one/OUT_1", NameKind::the_identifier).size(), 1u)
            << "a path did not reach the variable by the model's own name";
}

/**
 * A written path may name a composition ABOVE the producer, not only the producer itself.
 *
 * This is why the path halves are compared by containment rather than equality: a composition
 * offers what is beneath it, so naming one is how a configuration picks that branch without
 * knowing how deep the producer sits.
 */
TEST(ModuleTree_Test, APathMayNameACompositionAboveTheProducer) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "outer";
    configured.modules[0].as_composition =
            std::make_shared<realization::config::multi::MultiModule>();
    configured.modules[0].as_composition->modules.resize(1);
    configured.modules[0].as_composition->modules[0].level_name = "inner";

    ModuleMetaData inner;
    inner.model = ModelMetaData{{}, {"OUT_1"}};
    ModuleMetaData outer;
    outer.holds.push_back(inner);

    const auto tree = build(configured, {outer});
    ASSERT_TRUE(tree.has_value());
    const std::vector<LeafVariable> offered = tree->output_variables();
    ASSERT_EQ(offered.size(), 1u);
    ASSERT_EQ(offered[0].producer, "outer/inner");

    namespace detail = realization::config::multi::detail;
    EXPECT_EQ(detail::find(offered, "", "outer/inner/OUT_1", NameKind::the_identifier).size(),
              1u)
            << "the exact path to the producer did not reach it";
    EXPECT_EQ(detail::find(offered, "", "outer/OUT_1", NameKind::the_identifier).size(), 1u)
            << "a path naming the composition above the producer did not reach it";
    EXPECT_TRUE(detail::find(offered, "", "elsewhere/OUT_1", NameKind::the_identifier).empty())
            << "an unrelated path reached it";
}

/**
 * An unqualified name answers only from beneath the scope it is asked from.
 *
 * The whole tree's variables are handed in at once, so this bound is the only thing making an
 * unqualified name mean "here" rather than "anywhere in the run".
 */
TEST(ModuleTree_Test, AnUnqualifiedNameAnswersOnlyFromBeneathTheScopeAsked) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(2);
    configured.modules[0].level_name = "outer";
    configured.modules[0].as_composition =
            std::make_shared<realization::config::multi::MultiModule>();
    configured.modules[0].as_composition->modules.resize(1);
    configured.modules[0].as_composition->modules[0].level_name = "inner";
    configured.modules[1].level_name = "other";

    ModuleMetaData inner;
    inner.model = ModelMetaData{{}, {"OUT_1"}};
    ModuleMetaData outer;
    outer.holds.push_back(inner);
    ModuleMetaData other;
    other.model = ModelMetaData{{}, {"OUT_2"}};

    const auto tree = build(configured, {outer, other});
    ASSERT_TRUE(tree.has_value());
    const std::vector<LeafVariable> offered = tree->output_variables();
    ASSERT_EQ(offered.size(), 2u);

    namespace detail = realization::config::multi::detail;
    EXPECT_EQ(detail::find(offered, "", "OUT_1", NameKind::either_name).size(), 1u)
            << "the root holds everything, so it should answer";
    EXPECT_EQ(detail::find(offered, "outer", "OUT_1", NameKind::either_name).size(), 1u)
            << "the branch that holds it should answer, at any depth beneath it";
    EXPECT_TRUE(detail::find(offered, "other", "OUT_1", NameKind::either_name).empty())
            << "a sibling branch answered for a variable it does not hold";
}

/** A path that names nothing reaches nothing, rather than reaching the nearest thing. */
TEST(ModuleTree_Test, APathThatNamesNothingReachesNothing) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model", "only")}));
    ASSERT_TRUE(read.has_value());
    const auto tree = build(*read, {{ModelMetaData{{}, {"OUT_1"}}}});

    ASSERT_TRUE(tree.has_value());
    EXPECT_EQ(tree->at("absent"), nullptr);
    EXPECT_EQ(tree->at("only/deeper"), nullptr);
}

/**
 * A level's `inputs` naming a slot nothing beneath it has is refused.
 *
 * Written bare, the entry was offered to every module beneath and none reads under that name,
 * so no path could have reached one either. The last token is empty, saying so.
 */
TEST(ModuleTree_Test, AnInputsEntryNamingASlotNothingBeneathHasIsRefused) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.inputs["IN_1"].from = "SOMEWHERE";

    const auto tree = build(configured, {{ModelMetaData{{"OTHER"}, {}}}});

    ASSERT_FALSE(tree.has_value());
    EXPECT_EQ(tree.error().first().kind,
              realization::config::Fault::nothing_beneath_has_the_slot);
    EXPECT_EQ(tree.error().first().tokens,
              (std::vector<std::string>{"IN_1", "IN_1", "", ""}));
}

/**
 * The same refusal carries the path, where one was written and nothing under it has the slot.
 *
 * Another module DOES read `IN_1`, so here the path is the cause rather than the name. The
 * two are told apart by the last token, and only this one can be answered by changing a path.
 */
TEST(ModuleTree_Test, AnInputsPathReachingNoSlotIsRefusedAgainstThePath) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(2);
    configured.modules[0].level_name = "has_it";
    configured.modules[1].level_name = "deep";
    configured.inputs["deep/IN_1"].from = "SOMEWHERE";

    const auto tree = build(configured, {{ModelMetaData{{"IN_1"}, {}}},
                                         {ModelMetaData{{"OTHER"}, {}}}});

    ASSERT_FALSE(tree.has_value());
    EXPECT_EQ(tree.error().first().kind,
              realization::config::Fault::nothing_beneath_has_the_slot);
    EXPECT_EQ(tree.error().first().tokens,
              (std::vector<std::string>{"IN_1", "deep/IN_1", "", "deep"}))
            << "the refusal blamed the slot name, though 'has_it' declares it";
}

/**
 * Every output variable is found, each with the path of the module that produces it.
 *
 * In configured order at every level, so what a walk returns is a fact about the tree and not
 * about how any of it happens to be stored.
 */
TEST(ModuleTree_Test, EveryOutputVariableIsFoundWithWhoProducesIt) {
    const auto read = parse(a_composition({a_module("bmi_c++", "a_model", "first"),
                                           a_module("bmi_c", "b_model", "second")}));
    ASSERT_TRUE(read.has_value());

    const std::vector<ModuleMetaData> loaded{{ModelMetaData{{}, {"SHARED", "ONLY_A"}}},
                                             {ModelMetaData{{}, {"SHARED"}}}};
    const auto tree = build(*read, loaded);

    ASSERT_TRUE(tree.has_value());
    const auto variables = tree->output_variables();
    ASSERT_EQ(variables.size(), 3u);
    EXPECT_EQ(variables[0].producer, "first");
    EXPECT_EQ(variables[0].identifier, "SHARED");
    EXPECT_EQ(variables[1].identifier, "ONLY_A");
    // The same name offered twice is two variables, which is what makes it contested rather
    // than one thing seen twice. Nothing here decides what that means; a later phase does.
    EXPECT_EQ(variables[2].producer, "second");
    EXPECT_EQ(variables[2].identifier, "SHARED");
    // Each leaf also carries what the MODEL calls it. Nothing is renamed here, so the two
    // names coincide; @see ALeafCarriesBothNamesWhenOneIsRenamed for when they do not.
    EXPECT_EQ(variables[0].model_name, "SHARED");
}

/**
 * A renamed output answers to both names, and a leaf variable says which is which.
 *
 * The published name is what an unqualified request finds; the model's own name is what a PATH
 * may also use, and the one that survives this level renaming the value.
 */
TEST(ModuleTree_Test, ALeafCarriesBothNamesWhenOneIsRenamed) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].outputs = {{"OUT_1", "RUNOFF"}};

    const auto tree = build(configured, {{ModelMetaData{{}, {"OUT_1"}}}});

    ASSERT_TRUE(tree.has_value());
    const auto variables = tree->output_variables();
    ASSERT_EQ(variables.size(), 1u);
    EXPECT_EQ(variables[0].identifier, "RUNOFF");
    EXPECT_EQ(variables[0].model_name, "OUT_1");
}

/**
 * A module publishing one variable under the name of another of its own is refused.
 *
 * The one collision a path cannot scope away. A path names a module's variable by either
 * spelling, so `one/OUT_1` would reach both the model's actual OUT_1 and its OUT_2 published
 * as that name, with nothing to say which. Checkable against one module's own two lists --
 * no tree walk, no ordering, no other module involved.
 */
TEST(ModuleTree_Test, PublishingOneVariableUnderAnothersOwnNameIsRefused) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].outputs = {{"OUT_2", "OUT_1"}};

    const auto tree = build(configured, {{ModelMetaData{{}, {"OUT_1", "OUT_2"}}}});

    ASSERT_FALSE(tree.has_value());
    EXPECT_EQ(tree.error().first().kind,
              realization::config::Fault::a_name_published_over_another_variable);
    EXPECT_EQ(tree.error().first().tokens,
              (std::vector<std::string>{"OUT_1", "OUT_2", "one"}));
}

/** Naming an output after itself says nothing and is not a collision with itself. */
TEST(ModuleTree_Test, PublishingAVariableUnderItsOwnNameIsAccepted) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].outputs = {{"OUT_1", "OUT_1"}};

    EXPECT_TRUE(build(configured, {{ModelMetaData{{}, {"OUT_1"}}}}).has_value());
}

/**
 * Publishing one of the model's INPUTS is refused.
 *
 * `outputs` says which half it is, so an entry of it is an output by construction. An
 * input published under a name offers whatever last fed it, not a result the model computed --
 * so the input reaches the output file as though it were an answer, and anything reading the
 * name is handed the model's own input back.
 */
TEST(ModuleTree_Test, PublishingAnInputIsRefused) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].outputs = {{"IN_1", "LOOKS_LIKE_A_RESULT"}};

    const auto tree = build(configured, {{ModelMetaData{{"IN_1"}, {"OUT_1"}}}});

    ASSERT_FALSE(tree.has_value()) << "an input was published as though it were a result";
    EXPECT_EQ(tree.error().first().kind,
              realization::config::Fault::a_name_published_from_an_input);
    EXPECT_EQ(tree.error().first().tokens,
              (std::vector<std::string>{"LOOKS_LIKE_A_RESULT", "IN_1", "one"}));
}

/** Publishing a name the model declares nothing by is refused: it renames nothing. */
TEST(ModuleTree_Test, PublishingSomethingTheModelDoesNotDeclareIsRefused) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].outputs = {{"NOT_A_VARIABLE", "RENAMED"}};

    const auto tree = build(configured, {{ModelMetaData{{"IN_1"}, {"OUT_1"}}}});

    ASSERT_FALSE(tree.has_value());
    EXPECT_EQ(tree.error().first().kind,
              realization::config::Fault::a_name_published_for_nothing);
    EXPECT_EQ(tree.error().first().tokens,
              (std::vector<std::string>{"RENAMED", "NOT_A_VARIABLE", "one"}));
}

/**
 * A published alias carrying a separator is refused whichever key wrote it.
 *
 * `outputs` is held to this when the configuration is read. The undirected
 * `variables_names_map` reaches the same `publishes` entry, but which of its entries are
 * publications is not visible until a model says the name is one of its outputs -- so this
 * half is refused here instead.
 */
TEST(ModuleTree_Test, APublishedAliasCarryingASeparatorIsRefusedByEitherSpelling) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].names = {{"OUT_1", "RUN/OFF"}};

    const auto tree = build(configured, {{ModelMetaData{{"IN_1"}, {"OUT_1"}}}});

    ASSERT_FALSE(tree.has_value());
    EXPECT_EQ(tree.error().first().kind,
              realization::config::Fault::a_variable_name_has_a_separator);
    EXPECT_EQ(tree.error().first().tokens,
              (std::vector<std::string>{"/", "RUN/OFF", "OUT_1", "published"}));
}

/**
 * The read half of the same key may name a path, which is an address rather than a name.
 *
 * The undirected spelling says nothing about direction, so the rule above has to apply to
 * the publication half alone: `cfe/Q` filling an input is how a read reaches across levels.
 */
TEST(ModuleTree_Test, AnUndirectedEntryFillingAnInputMayNameAPath) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].names = {{"IN_1", "other/Q"}};

    const auto tree = build(configured, {{ModelMetaData{{"IN_1"}, {"OUT_1"}}}});

    if (!tree.has_value()) {
        EXPECT_NE(tree.error().first().kind,
                  realization::config::Fault::a_variable_name_has_a_separator)
            << "a read was held to the rule only a publication answers to";
    }
}

/**
 * A composition has no variables of its own, so nothing is asked of what it publishes.
 *
 * Built straight from MultiModule, because the parse refuses an `outputs` key on a
 * `bmi_multi` outright. @see Fault::an_outputs_key_on_a_composition
 */
TEST(ModuleTree_Test, WhatACompositionPublishesIsNotCheckedAgainstAModel) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "holder";
    configured.modules[0].outputs = {{"ANYTHING", "RENAMED"}};
    configured.modules[0].as_composition =
            std::make_shared<realization::config::multi::MultiModule>();
    configured.modules[0].as_composition->modules.resize(1);
    configured.modules[0].as_composition->modules[0].level_name = "deep";

    const auto tree = build(
            configured, {ModuleMetaData{{}, {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}}}});

    EXPECT_TRUE(tree.has_value())
            << "a composition was held to slots it does not have: " << tree.error().rendered();
}

// ---------------------------------------------------------------------------
// Compatibility with the retired keys, deleted with them
//
// `names` and `default_output_values`. Each covers something `apply_deprecated_keys` does and
// nothing else does, so this whole block goes when that function does -- along with the
// `standing_in_with` helper above, which only these use.
// ---------------------------------------------------------------------------

/**
 * The deprecated one-map spelling is split by asking the model which slots it names.
 *
 * That is the question the configuration cannot answer -- one map for inputs and outputs
 * alike does not say which an entry means -- and it is why the key was replaced by two. An
 * entry naming a slot the model neither takes nor gives does nothing, as it always has.
 */
TEST(ModuleTree_Test, TheUndirectedSpellingIsSplitByWhatTheModelDeclares) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].names = {{"IN_1", "RAIN"}, {"OUT_1", "RUNOFF"}, {"NEITHER", "NOTHING"}};

    const auto tree = build(configured, {{ModelMetaData{{"IN_1"}, {"OUT_1"}}}});

    ASSERT_TRUE(tree.has_value());
    const auto *module = tree->at("one");
    ASSERT_NE(module, nullptr);
    EXPECT_EQ(module->identifier_for("IN_1", VariableKind::an_input), "RAIN");
    EXPECT_EQ(module->identifier_for("OUT_1", VariableKind::an_output), "RUNOFF");
    EXPECT_EQ(module->identifier_for("NEITHER", VariableKind::an_output), "NEITHER")
            << "an entry naming nothing the model has was carried anyway";
}

/**
 * A parameter answers to the model's own name, whatever an alias of the same spelling says.
 *
 * `outputs` and the deprecated map are about what a module offers UPWARD, and a parameter is
 * not offered -- it is set into the model. So a `model_params` entry names the model's own
 * name for it, and a module may alias an OUTPUT of the same spelling without that reaching
 * the parameter. Asserted on a module where `SHARED` is both, which is the only shape that
 * can tell the two apart.
 */
TEST(ModuleTree_Test, AParameterAnswersToTheModelsOwnNameDespiteAnAliasOfThatSpelling) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].outputs = {{"SHARED", "RENAMED"}};

    const auto tree = build(configured, {{ModelMetaData{{}, {"SHARED"}, {"SHARED"}}}});

    ASSERT_TRUE(tree.has_value());
    const auto *module = tree->at("one");
    ASSERT_NE(module, nullptr);
    EXPECT_EQ(module->identifier_for("SHARED", VariableKind::an_output), "RENAMED")
            << "the output did not take the alias it was published under";
    EXPECT_EQ(module->identifier_for("SHARED", VariableKind::a_parameter), "SHARED")
            << "a parameter took an output's alias, so `model_params` naming the model's own "
               "name would no longer reach it";
}

/** What the directed keys said stands; the deprecated map does not overrule it. */
TEST(ModuleTree_Test, ADirectedKeyIsNotOverruledByTheDeprecatedMap) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].inputs["IN_1"].from = "FROM_THE_NEW_KEY";
    configured.modules[0].names = {{"IN_1", "FROM_THE_OLD_KEY"}};

    const auto tree = build(configured, {{ModelMetaData{{"IN_1"}, {}}}});

    ASSERT_TRUE(tree.has_value());
    const auto *module = tree->at("one");
    ASSERT_NE(module, nullptr);
    EXPECT_EQ(module->identifier_for("IN_1", VariableKind::an_input), "FROM_THE_NEW_KEY");
}

/**
 * The directed key also wins the PUBLISHED name, which is a separate map from the read.
 *
 * Both spellings reach the holder's `publishes` under one key, and the directed one wins only
 * by being written there first. Nothing else observes which arrived, so reordering the two
 * would hand the name to the deprecated map in silence.
 */
TEST(ModuleTree_Test, ADirectedPublicationIsNotOverruledByTheDeprecatedMap) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].outputs = {{"OUT_1", "FROM_THE_NEW_KEY"}};
    configured.modules[0].names = {{"OUT_1", "FROM_THE_OLD_KEY"}};

    const auto tree = build(configured, {{ModelMetaData{{}, {"OUT_1"}}}});

    ASSERT_TRUE(tree.has_value());
    const auto &offered = tree->root().offers;
    ASSERT_EQ(offered.size(), 1u);
    EXPECT_EQ(offered[0].variable.identifier, "FROM_THE_NEW_KEY");
}

/**
 * The deprecated default reaches a slot the configuration never named.
 *
 * `default_output_values` names an identifier at a level, not a slot, and a slot reading under
 * its own name has no entry in the configuration for the translation to land on. Only the
 * loaded model says that slot exists, which is why this is read here rather than at parse.
 */
TEST(ModuleTree_Test, ADeprecatedDefaultReachesASlotTheConfigNeverNamed) {
    const auto configured = parse(standing_in_with(
            a_composition({a_module("bmi_c++", "producer_model", "producer"),
                           a_module("bmi_c++", "reader_model", "reader")}),
            "OUT_1", 42.0));
    ASSERT_TRUE(configured.has_value());

    // The reader's slot is called OUT_1 by the model itself, and the configuration says nothing
    // about it at all.
    const auto tree = build(*configured, {{ModelMetaData{{}, {"OUT_1"}}},
                                         {ModelMetaData{{"OUT_1"}, {}}}});
    ASSERT_TRUE(tree.has_value());

    const realization::config::multi::ModuleNode *const reader = tree->at("reader");
    ASSERT_NE(reader, nullptr);
    EXPECT_EQ(reader->timing_for("OUT_1"), realization::config::multi::WithStep::last_step)
            << "the deprecated default did not make the read one that takes the start of the step";
    ASSERT_EQ(reader->filled_by.count("OUT_1"), 1u);
    EXPECT_EQ(reader->filled_by.at("OUT_1").initialize, std::vector<double>{42.0})
            << "the value the level stood in with did not become the slot's first step";
}

/**
 * A deprecated default finds a slot under the name the deprecated map gave it.
 *
 * Two halves of one retired spelling, and the value lands only because the rename is applied
 * first: the key is matched against the slot's identifier, not against the slot.
 */
TEST(ModuleTree_Test, ADeprecatedDefaultReachesASlotTheDeprecatedMapRenamed) {
    realization::config::multi::MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "one";
    configured.modules[0].names = {{"IN_1", "RAIN"}};
    configured.default_output_values = {{"RAIN", 7.0}};

    const auto tree = build(configured, {{ModelMetaData{{"IN_1"}, {}}}});

    ASSERT_TRUE(tree.has_value());
    const auto *module = tree->at("one");
    ASSERT_NE(module, nullptr);
    ASSERT_EQ(module->filled_by.count("IN_1"), 1u);
    EXPECT_EQ(module->filled_by.at("IN_1").initialize, std::vector<double>{7.0})
            << "the default was matched against the slot, not the name the map gave it";
}

