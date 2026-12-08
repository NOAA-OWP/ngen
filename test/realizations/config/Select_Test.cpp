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

Test the output and routing variable selection of a multi-bmi composition.
*/

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "realizations/config/select.hpp"

using realization::config::Fault;
using realization::config::multi::build;
using realization::config::multi::Field;
using realization::config::multi::Member;
using realization::config::multi::ModelMetaData;
using realization::config::multi::ModuleMetaData;
using realization::config::multi::ModuleNode;
using realization::config::multi::ModuleTree;
using realization::config::multi::MultiModule;
using realization::config::multi::Oracle;
using realization::config::multi::Routed;
using realization::config::multi::select_routed_outputs;
using realization::config::multi::select_outputs;

namespace {

/** A level holding @p offering, each module offering the identifiers listed against it. */
ModuleTree a_level(const std::vector<std::pair<std::string, std::vector<std::string>>> &offering) {
    ModuleNode root;
    for (const auto &module : offering) {
        ModuleNode beneath;
        beneath.name = module.first;
        beneath.path = module.first;
        for (const std::string &offered : module.second) {
            beneath.model.outputs.push_back(offered);
        }
        root.children.push_back(std::move(beneath));
    }
    realization::config::multi::detail::set_namespace(root);
    return ModuleTree{std::move(root)};
}

/** A level holding one composition @p nesting, which holds @p offering. */
ModuleTree a_nesting(const std::string &nesting,
                 const std::vector<std::pair<std::string, std::vector<std::string>>> &offering) {
    ModuleNode root;
    ModuleNode holder;
    holder.name = nesting;
    holder.path = nesting;
    for (const auto &module : offering) {
        ModuleNode beneath;
        beneath.name = module.first;
        beneath.path = nesting + "/" + module.first;
        for (const std::string &offered : module.second)
            beneath.model.outputs.push_back(offered);
        holder.children.push_back(std::move(beneath));
    }
    realization::config::multi::detail::set_namespace(holder);
    root.children.push_back(std::move(holder));
    realization::config::multi::detail::set_namespace(root);
    return ModuleTree{std::move(root)};
}

/** A level stating what it writes, and what heads it. @see MultiModule */
MultiModule writing(std::vector<std::string> wanted, std::vector<std::string> labels = {},
                    bool labels_stated = false) {
    MultiModule configured;
    configured.writes = std::move(wanted);
    configured.writes_stated = true;
    configured.labels = std::move(labels);
    configured.labels_stated = labels_stated;
    return configured;
}

}  // namespace

// -------------------------------------------------------------------------
// Choosing what a formulation writes
// -------------------------------------------------------------------------

/** A selection is written in the order it was named, under the name it was named by. */
TEST(Select_Test, ASelectionIsWrittenInTheOrderItWasNamed) {
    const auto fields = select_outputs(
            a_level({{"first", {"OUT_1", "OUT_2"}}, {"second", {"OUT_3"}}}), Oracle{},
            writing({"OUT_3", "OUT_1"}));

    ASSERT_TRUE(fields.has_value());
    ASSERT_EQ(fields->size(), 2u);
    EXPECT_EQ((*fields)[0].offered, "OUT_3");
    EXPECT_EQ((*fields)[0].producer, "second");
    EXPECT_EQ((*fields)[0].label, "OUT_3");
    EXPECT_EQ((*fields)[1].offered, "OUT_1");
}

/** A selection naming nothing beneath this level is refused. */
TEST(Select_Test, ASelectionOfSomethingNoModuleOffersIsRefused) {
    const auto fields = select_outputs(a_level({{"first", {"OUT_1"}}}),
                                       Oracle{},
                                       writing({"ABSENT"}));

    ASSERT_FALSE(fields.has_value());
    EXPECT_EQ(fields.error().first().kind, Fault::nothing_beneath_offers_the_name);
    EXPECT_EQ(fields.error().first().tokens, (std::vector<std::string>{"ABSENT", ""}))
            << fields.error().rendered();
}

/** A bare name two modules offer is written once for each, labeled by what reaches it. */
TEST(Select_Test, ABareNameTwoModulesOfferIsWrittenForEach) {
    const auto fields = select_outputs(a_level({{"first", {"SHARED"}}, {"second", {"SHARED"}}}),
                                       Oracle{},
                                       writing({"SHARED"}));

    ASSERT_TRUE(fields.has_value()) << "a selection two modules answer was refused rather "
                                        "than written for both";
    ASSERT_EQ(fields->size(), 2u);
    EXPECT_EQ((*fields)[0].label, "first/SHARED");
    EXPECT_EQ((*fields)[1].label, "second/SHARED");
}

/** A forcing can reach the output. */
TEST(Select_Test, AForcingMayBeSelectedOnItsOwn) {
    Oracle forcing;
    forcing.offers = {"RAIN"};
    const auto fields = select_outputs(a_level({{"producer", {"OUT_1"}}}),
                                       forcing,
                                       writing({"RAIN"}));

    ASSERT_TRUE(fields.has_value()) << "a selection of the driving data was refused";
    ASSERT_EQ(fields->size(), 1u);
    EXPECT_TRUE((*fields)[0].producer.empty()) << "the forcing was attributed to a module";
    EXPECT_EQ((*fields)[0].label, "RAIN");
}

/** A name both a module and the forcing answer is refused. */
TEST(Select_Test, ANameBothAModuleAndTheForcingAnswerIsRefused) {
    Oracle forcing;
    forcing.offers = {"SHARED"};
    const auto fields = select_outputs(a_level({{"producer", {"SHARED"}}}),
                                       forcing,
                                       writing({"SHARED"}));

    ASSERT_FALSE(fields.has_value())
            << "a name the forcing and a module both answer was written without a word";
    EXPECT_EQ(fields.error().first().kind, Fault::a_module_and_the_oracle_both_offer_it);
    EXPECT_EQ(fields.error().first().tokens,
              (std::vector<std::string>{"SHARED", "producer", "", "producer/SHARED"}))
            << "the refusal did not name the module it could have meant: "
            << fields.error().rendered();
}

/** One value two levels selected under DIFFERENT names is labeled by its identity. */
TEST(Select_Test, OneValueSelectedUnderTwoNamesIslabeledByItsIdentity) {
    MultiModule configured = writing({"holder/OUT_1"});
    configured.modules.resize(1);
    configured.modules[0].level_name = "holder";
    configured.modules[0].as_composition = std::make_shared<MultiModule>();
    configured.modules[0].as_composition->writes = {"OUT_1"};
    configured.modules[0].as_composition->writes_stated = true;

    const auto fields = select_outputs(a_nesting("holder", {{"producer", {"OUT_1"}}}),
                                       Oracle{},
                                       configured);

    ASSERT_TRUE(fields.has_value())
            << "two levels naming one value differently was refused rather than labeled by its "
               "identity: "
            << (fields.has_value() ? std::string{} : fields.error().rendered());
    ASSERT_EQ(fields->size(), 1u) << "the same value selected twice was written as two fields";
    EXPECT_EQ((*fields)[0].producer, "holder/producer");
    EXPECT_EQ((*fields)[0].label, "holder/producer/OUT_1")
            << "neither written name can be preferred, so the field is labeled by the "
               "producing path and the model's own name";
    ASSERT_EQ((*fields)[0].others.size(), 1u)
            << "the second level's selection was not recorded against the field";
    EXPECT_EQ((*fields)[0].others[0].label, "OUT_1");
    EXPECT_EQ((*fields)[0].others[0].selected_at, "holder")
            << "the warning cannot point at the configuration without the level that wrote it";
}

/** Naming one producer by path writes that one, under the name as written. */
TEST(Select_Test, APathSelectsOneProducer) {
    const auto fields = select_outputs(a_level({{"first", {"SHARED"}}, {"second", {"SHARED"}}}),
                                       Oracle{},
                                       writing({"second/SHARED"}));

    ASSERT_TRUE(fields.has_value());
    ASSERT_EQ(fields->size(), 1u);
    EXPECT_EQ((*fields)[0].producer, "second");
    EXPECT_EQ((*fields)[0].label, "second/SHARED");
}

/** A stated label replaces the one a field would otherwise be written under. */
TEST(Select_Test, AStatedLabelReplacesTheDerivedOne) {
    const auto fields = select_outputs(a_level({{"first", {"OUT_1", "OUT_2"}}}),
                                       Oracle{},
                                       writing({"OUT_1", "OUT_2"}, {"rain", "runoff"}, true));

    ASSERT_TRUE(fields.has_value());
    EXPECT_EQ((*fields)[0].label, "rain");
    EXPECT_EQ((*fields)[1].label, "runoff");
}

/** Naming some of the fields and not others is refused. */
TEST(Select_Test, LabelsForSomeFieldsAreRefused) {
    const auto fields = select_outputs(a_level({{"first", {"OUT_1", "OUT_2"}}}),
                                       Oracle{},
                                       writing({"OUT_1", "OUT_2"}, {"rain"}, true));

    ASSERT_FALSE(fields.has_value());
    EXPECT_EQ(fields.error().first().kind, Fault::a_label_for_every_field_or_none);
    // Both counts AND both lists: two numbers alone leave a reader counting to find which
    // field went unlabeled, where naming the lists lets it be read off.
    EXPECT_EQ(fields.error().first().tokens,
              (std::vector<std::string>{"1", "2", "'rain'", "'OUT_1', 'OUT_2'", ""}))
            << fields.error().rendered();
}

/** Refuse duplicate output under different names */
TEST(Select_Test, OneValueSelectedTwiceIsRefused) {
    const auto fields = select_outputs(a_level({{"first", {"OUT_1"}}}),
                                       Oracle{},
                                       writing({"OUT_1", "first/OUT_1"}));

    ASSERT_FALSE(fields.has_value());
    EXPECT_EQ(fields.error().first().kind, Fault::one_value_would_be_written_more_than_once);
}

/** Two different values labeled the same cannot be told apart, and are refused. */
TEST(Select_Test, TwoValuesUnderOneLabelAreRefused) {
    const auto fields = select_outputs(a_level({{"first", {"OUT_1", "OUT_2"}}}),
                                       Oracle{},
                                       writing({"OUT_1", "OUT_2"}, {"same", "same"}, true));

    ASSERT_FALSE(fields.has_value());
    EXPECT_EQ(fields.error().first().kind, Fault::two_values_would_share_a_label);
    EXPECT_EQ(fields.error().first().tokens, (std::vector<std::string>{"same"}))
            << fields.error().rendered();
}

/** Outputs are selectable by path. */
TEST(Select_Test, APathMayNameACompositionAndReachWhatIsBeneathIt) {
    const auto fields = select_outputs(a_nesting("holder", {{"producer", {"OUT_1"}}}),
                                       Oracle{},
                                       writing({"holder/OUT_1"}));

    ASSERT_TRUE(fields.has_value())
            << "a path naming a composition was refused, where a read of it resolves";
    ASSERT_EQ(fields->size(), 1u);
    EXPECT_EQ((*fields)[0].producer, "holder/producer")
            << "the composition was named as the producer rather than the module beneath it";
    EXPECT_EQ((*fields)[0].offered, "OUT_1");
}

/** Basic module globbing writes all matching member outputs path qualified */
TEST(Select_Test, APathNamingACompositionWritesEachProducerBeneathIt) {
    const auto fields = select_outputs(
            a_nesting("holder", {{"first", {"OUT_1"}}, {"second", {"OUT_1"}}}), Oracle{},
            writing({"holder/OUT_1"}));

    ASSERT_TRUE(fields.has_value());
    ASSERT_EQ(fields->size(), 2u)
            << "a name two members of the nesting produce was written once";
    EXPECT_EQ((*fields)[0].label, "holder/first/OUT_1");
    EXPECT_EQ((*fields)[1].label, "holder/second/OUT_1");
}


// -------------------------------------------------------------------------
// Choosing what a formulation contributes to a nexus
//
// The same rule as the selection above, read at the level that stated it and carried up.
// What differs is what the answer is for, which is why the two refuse different things.
// -------------------------------------------------------------------------

namespace {

/** One module of a routing case: a model offering names, or a composition holding more. */
struct Held {
    std::string name;
    std::vector<std::string> offers;  //!< what the model here offers, where one runs
    std::vector<Held> holds;          //!< what it holds, where it is a composition

    /** `runoff_depth_variables` as stated by the level this one holds. */
    std::vector<std::string> routed_variables;
    bool routed_variables_stated = false;
};

/** @p one, stating @p named as what the level it holds routes. */
Held routing(Held one, std::vector<std::string> named) {
    one.routed_variables = std::move(named);
    one.routed_variables_stated = true;
    return one;
}

void describe(const std::vector<Held> &held, MultiModule &configured,
              std::vector<ModuleMetaData> &loaded) {
    for (const Held &one : held) {
        Member module;
        module.level_name = one.name;
        ModuleMetaData has;
        if (!one.holds.empty()) {
            module.as_composition = std::make_shared<MultiModule>();
            module.as_composition->model_type = one.name;
            module.as_composition->routed_variables = one.routed_variables;
            module.as_composition->routed_variables_stated = one.routed_variables_stated;
            describe(one.holds, *module.as_composition, has.holds);
        } else {
            has.model = ModelMetaData{{}, one.offers};
        }
        configured.modules.push_back(std::move(module));
        loaded.push_back(std::move(has));
    }
}

/** The declaration and the tree for a composition holding @p held and routing @p routes. */
std::pair<MultiModule, ModuleTree> a_composition(const std::vector<Held> &held,
                                          std::vector<std::string> routed_variables = {},
                                          bool routed_variables_stated = false) {
    MultiModule configured;
    configured.model_type = "the composition";
    configured.routed_variables = std::move(routed_variables);
    configured.routed_variables_stated = routed_variables_stated;
    std::vector<ModuleMetaData> loaded;
    describe(held, configured, loaded);
    auto tree = build(configured, loaded);
    EXPECT_TRUE(tree.has_value()) << "the case's own tree was refused";
    return {std::move(configured), *tree};
}

}  // namespace

/** A routed runoff reaches a nexus named for the module producing it and the variable. */
TEST(Select_Test, ARoutedRunoffIsNamedForItsProducerAndItsVariable) {
    const auto [configured, tree] = a_composition({{"first", {"OUT_1"}}, {"second", {"OUT_1"}}},
                                            {"first/OUT_1"}, true);

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_TRUE(routing_settled.has_value());
    ASSERT_EQ(routing_settled->size(), 1u);
    EXPECT_EQ((*routing_settled)[0].producer, "first");
    EXPECT_EQ((*routing_settled)[0].offered, "OUT_1");
    EXPECT_EQ((*routing_settled)[0].routed_as, "first/OUT_1")
            << "two instances of one model would reach the nexus as the same contribution";
}

/**
 * A `main_output_variable` naming nothing beneath the level is refused.
 *
 * Read where routing is settled: with nothing routed by name, the main output is the one
 * runoff a composition contributes, so it is looked up there rather than with what it writes.
 */
TEST(Select_Test, AMainOutputOfSomethingNoModuleOffersIsRefused) {
    auto [configured, tree] = a_composition({{"first", {"OUT_1"}}});
    configured.main_output_variable = "ABSENT";
    configured.main_output_stated = true;

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_FALSE(routing_settled.has_value())
            << "a main output nothing beneath offers was settled anyway";
    EXPECT_EQ(routing_settled.error().first().kind,
              Fault::nothing_beneath_offers_the_main_output);
    EXPECT_EQ(routing_settled.error().first().tokens,
              (std::vector<std::string>{"ABSENT", ""}));
}

/** A composition routing nothing, holding nothing that routes, routes nothing. */
TEST(Select_Test, ACompositionThatNamesNoneRoutesNothing) {
    const auto [configured, tree] = a_composition({{"producer", {"OUT_1"}}});

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_TRUE(routing_settled.has_value());
    EXPECT_TRUE(routing_settled->empty())
            << "a configuration that asked for no routing was given some anyway";
}

/**
 * A nesting says once what it routes, and every level above answers for it.
 *
 * The one key that carries UP. A name stated inside a nesting is read against that nesting,
 * so `producer/OUT_1` there reaches `holder/producer` from outside without `holder` knowing
 * what holds it.
 */
TEST(Select_Test, WhatANestingRoutesIsCarriedUp) {
    const auto [configured, tree] = a_composition(
            {routing({"holder", {}, {{"producer", {"OUT_1"}}}}, {"producer/OUT_1"})});

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_TRUE(routing_settled.has_value());
    ASSERT_EQ(routing_settled->size(), 1u) << "the nesting's routing was not answered for above";
    EXPECT_EQ((*routing_settled)[0].routed_as, "holder/producer/OUT_1")
            << "a name stated inside a nesting was not read against that nesting";
}

/**
 * A declaration two levels down still reaches the nexus, through a level stating none.
 *
 * `WhatANestingRoutesIsCarriedUp` shows one hop. This is the induction: `holder` states
 * nothing and defers to `inner`, which states what it contributes, and the root defers to
 * `holder`. The contribution still carries the path that reaches the producer.
 */
TEST(Select_Test, WhatANestingRoutesIsCarriedUpThroughEveryLevelAboveIt) {
    const auto [configured, tree] = a_composition(
            {{"holder", {},
              {routing({"inner", {}, {{"producer", {"OUT_1"}}}}, {"producer/OUT_1"})}}});

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_TRUE(routing_settled.has_value())
            << "a declaration two levels down was refused: "
            << (routing_settled.has_value() ? std::string{}
                                            : routing_settled.error().rendered());
    ASSERT_EQ(routing_settled->size(), 1u)
            << "a declaration two levels down did not reach the nexus through the levels "
               "above it, which state nothing of their own";
    EXPECT_EQ((*routing_settled)[0].producer, "holder/inner/producer");
    EXPECT_EQ((*routing_settled)[0].routed_as, "holder/inner/producer/OUT_1")
            << "the contribution did not carry the path that reaches its producer";
}

/** Two nestings each routing their own compose into both, told apart by their paths. */
TEST(Select_Test, TwoNestingsEachRoutingTheirOwnComposeIntoBoth) {
    const auto [configured, tree] = a_composition(
            {routing({"holder", {}, {{"producer", {"OUT_1"}}}}, {"OUT_1"}),
             routing({"other", {}, {{"producer", {"OUT_1"}}}}, {"OUT_1"})});

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_TRUE(routing_settled.has_value())
            << "two members routing the same variable name were taken for one contribution";
    ASSERT_EQ(routing_settled->size(), 2u);
    EXPECT_EQ((*routing_settled)[0].routed_as, "holder/producer/OUT_1");
    EXPECT_EQ((*routing_settled)[1].routed_as, "other/producer/OUT_1");
}

/**
 * Naming any at a level wins outright over what the levels beneath it name.
 *
 * How a composition routes part of what it holds and leaves the rest out, which is what an
 * upstream module shared between features depends on: `holder` is held like any other member
 * and contributes nothing.
 */
TEST(Select_Test, RoutingStatedAtALevelWinsOverWhatItHolds) {
    const auto [configured, tree] = a_composition(
            {routing({"holder", {}, {{"producer", {"OUT_1"}}}}, {"producer/OUT_1"}),
             {"beside", {"RUNOFF"}}},
            {"beside/RUNOFF"}, true);

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_TRUE(routing_settled.has_value())
            << "a level routing part of what it holds was refused: "
            << (routing_settled.has_value() ? std::string{}
                                            : routing_settled.error().rendered());
    ASSERT_EQ(routing_settled->size(), 1u)
            << "the root stated `runoff_depth_variables`, so what 'holder' routes should have "
               "contributed nothing, and it contributed as well";
    EXPECT_EQ((*routing_settled)[0].routed_as, "beside/RUNOFF")
            << "the level's own statement did not win over what it holds";
}

/** A routed name no module beneath that level offers is refused. */
TEST(Select_Test, ARoutedNameNothingOffersIsRefused) {
    const auto [configured, tree] = a_composition({{"producer", {"OUT_1"}}}, {"ABSENT"}, true);

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_FALSE(routing_settled.has_value());
    EXPECT_EQ(routing_settled.error().first().kind, Fault::nothing_beneath_offers_the_routed_name);
    EXPECT_EQ(routing_settled.error().first().tokens,
              (std::vector<std::string>{"ABSENT", "the composition"}))
            << routing_settled.error().rendered();
}

/** A name the forcing answers is refused: a forcing is not runoff produced here. */
TEST(Select_Test, ARoutedNameTheForcingAnswersIsRefused) {
    const auto [configured, tree] = a_composition({{"producer", {"OUT_1"}}}, {"RAIN"}, true);

    const auto routing_settled = select_routed_outputs(tree, Oracle{{"RAIN"}}, configured);

    ASSERT_FALSE(routing_settled.has_value());
    EXPECT_EQ(routing_settled.error().first().kind, Fault::a_runoff_routed_from_the_forcing);
    EXPECT_EQ(routing_settled.error().first().tokens,
              (std::vector<std::string>{"RAIN", "the composition"}))
            << routing_settled.error().rendered();
}

/** One value routed under two spellings would be added to itself, and is refused. */
TEST(Select_Test, OneValueRoutedTwiceIsRefused) {
    const auto [configured, tree] =
            a_composition({{"producer", {"OUT_1"}}}, {"OUT_1", "producer/OUT_1"}, true);

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_FALSE(routing_settled.has_value())
            << "one runoff was routed twice, so it would be added to itself at the nexus";
    EXPECT_EQ(routing_settled.error().first().kind,
              Fault::one_runoff_would_be_routed_more_than_once);
    EXPECT_EQ(routing_settled.error().first().tokens,
              (std::vector<std::string>{"OUT_1", "producer"}))
            << routing_settled.error().rendered();
}

/**
 * One formulation routing several of its own variables is not refused.
 *
 * Each is its own answer, which is why a contribution is keyed by the producer and the
 * variable rather than by the producer alone.
 */
TEST(Select_Test, OneModuleMayRouteSeveralOfItsOwnVariables) {
    const auto [configured, tree] =
            a_composition({{"producer", {"OUT_1", "OUT_2"}}}, {"OUT_1", "OUT_2"}, true);

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_TRUE(routing_settled.has_value())
            << "'producer' routes two DIFFERENT variables, which were refused as one value routed "
               "more than once: "
            << (routing_settled.has_value() ? std::string{} : routing_settled.error().rendered());
    ASSERT_EQ(routing_settled->size(), 2u)
            << "two variables of one module were contributed as fewer than two";
    EXPECT_EQ((*routing_settled)[0].routed_as, "producer/OUT_1");
    EXPECT_EQ((*routing_settled)[1].routed_as, "producer/OUT_2");
}

/** A bare name two modules offer routes each of them, as a selection writes each. */
TEST(Select_Test, ABareNameTwoModulesOfferRoutesEach) {
    const auto [configured, tree] =
            a_composition({{"first", {"OUT_1"}}, {"second", {"OUT_1"}}}, {"OUT_1"}, true);

    const auto routing_settled = select_routed_outputs(tree, Oracle{}, configured);

    ASSERT_TRUE(routing_settled.has_value());
    ASSERT_EQ(routing_settled->size(), 2u)
            << "a bare name two modules answer routed only one of them";
    EXPECT_EQ((*routing_settled)[0].routed_as, "first/OUT_1");
    EXPECT_EQ((*routing_settled)[1].routed_as, "second/OUT_1");
}

