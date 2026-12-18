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

Test the handling of parameter synchronization between modules.
*/

#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "realizations/config/parameter_order.hpp"

using realization::config::Fault;
using realization::config::multi::Member;
using realization::config::multi::ModelMetaData;
using realization::config::multi::ModuleMetaData;
using realization::config::multi::MultiModule;
using realization::config::multi::Oracle;
using realization::config::multi::order_parameters;
using realization::config::multi::ParameterTransfer;

namespace {

/** A module offering @p offers, taking the parameters listed against it. */
Member a_module(const std::string &name,
                        const std::map<std::string, std::string> &takes = {},
                        const std::map<std::string, std::string> &publishes = {}) {
    Member one;
    one.level_name = name;
    one.outputs = publishes;
    for (const auto &entry : takes) one.parameters[entry.first].from = entry.second;
    return one;
}

/** What one module's model declares, as the tree is told it. */
ModuleMetaData a_model(const std::vector<std::string> &offers,
                       const std::vector<std::string> &parameters = {},
                       const std::vector<std::string> &inputs = {}) {
    ModuleMetaData has;
    has.model = ModelMetaData{inputs, offers, parameters};
    return has;
}

/** The same for a composition, which declares nothing of its own and holds @p held. */
ModuleMetaData a_composition_of(std::vector<ModuleMetaData> held) {
    ModuleMetaData has;
    has.holds = std::move(held);
    return has;
}

/** A value a configuration wrote outright, as a level carries one. */
std::shared_ptr<const geojson::JSONProperty> a_value(double number) {
    return std::make_shared<const geojson::JSONProperty>("", number);
}

/** The same for an array of numbers, which a model takes as readily as a scalar. */
std::shared_ptr<const geojson::JSONProperty> a_value(const std::vector<double> &numbers) {
    std::vector<geojson::JSONProperty> each;
    for (double number : numbers) each.emplace_back("", number);
    return std::make_shared<const geojson::JSONProperty>("", each);
}

/** What a level configures to do about a parameter it could not set, as that level carries it. */
void a_fan_out_policy(geojson::PropertyMap &params, const std::string &spelled) {
    params.emplace("parameter_policy", geojson::JSONProperty("parameter_policy", spelled));
}

}  // namespace

// ---------------------------------------------------------------------------
// The order parameters are taken in
//
// A second ordering, over transfer operations rather than module updates. Nothing here
// states anything about the order the modules RUN in, which is the point: a parameter is
// read once, before any of them has.
// ---------------------------------------------------------------------------

/** A chain is ordered so that each is read after the thing it depends on is set. */
TEST(Parameter_Order_Test, AChainIsOrderedSoEachReadsWhatIsAlreadySet) {
    MultiModule configured;
    configured.modules = {a_module("a", {}, {{"OUT_1", "A_OUT"}}),
                          a_module("b", {{"PARAM_1", "A_OUT"}}, {{"OUT_1", "B_OUT"}}),
                          a_module("c", {{"PARAM_2", "B_OUT"}})};

    const auto tree = realization::config::multi::build(
            configured, {a_model({"OUT_1"}), a_model({"OUT_1"}), a_model({})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_TRUE(taking.has_value()) << "a chain of parameter transfers was refused";
    ASSERT_EQ(taking->size(), 2u);
    EXPECT_EQ((*taking)[0].into, "b")
            << "the transfer that SETS what the other reads was ordered second";
    EXPECT_EQ((*taking)[1].into, "c");
}

/** A chain through a RENAMED variable is still a chain. */
TEST(Parameter_Order_Test, AChainThroughARenamedVariableIsOrdered) {
    MultiModule configured;
    configured.modules = {a_module("a", {}, {{"OUT_1", "A_OUT"}}),
                          // takes A_OUT into PARAM_1, and publishes its own output under a
                          // name entirely unlike the model's
                          a_module("b", {{"PARAM_1", "A_OUT"}}, {{"OUT_1", "RENAMED"}}),
                          a_module("c", {{"PARAM_2", "RENAMED"}})};

    const auto tree = realization::config::multi::build(
            configured, {a_model({"OUT_1"}), a_model({"OUT_1"}), a_model({})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_TRUE(taking.has_value());
    ASSERT_EQ(taking->size(), 2u);
    EXPECT_EQ((*taking)[0].into, "b")
            << "the edge was keyed by one spelling of the value and not the other, so a "
               "transfer was ordered before the thing it depends on";
}

/** Parameters taken from each other in a loop are refused, naming the loop. */
TEST(Parameter_Order_Test, ParametersTakenInALoopAreRefused) {
    MultiModule configured;
    configured.modules = {a_module("a", {{"PARAM_1", "B_OUT"}}, {{"OUT_1", "A_OUT"}}),
                    a_module("b", {{"PARAM_2", "A_OUT"}}, {{"OUT_1", "B_OUT"}})};
    // each reads what the other's transfer sets
    configured.modules[0].outputs = {{"PARAM_1", "A_OUT"}};
    configured.modules[1].outputs = {{"PARAM_2", "B_OUT"}};

    const auto tree =
            realization::config::multi::build(configured,
                                              {a_model({"PARAM_1"}), a_model({"PARAM_2"})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_FALSE(taking.has_value()) << "a loop among parameter transfers was accepted";
    EXPECT_EQ(taking.error().first().kind, Fault::parameters_sourced_in_a_loop);
    EXPECT_EQ(taking.error().first().tokens,
              (std::vector<std::string>{"'a' taking 'PARAM_1', 'b' taking 'PARAM_2'"}))
            << taking.error().rendered();
}

/**
 * Every transfer that waits on the others is named, not the first pair a walk closes.
 *
 * `b` sets `PARAM_2` and `PARAM_4`, so the loop through `a` and the loop through `c` both
 * run through it and all four transfers are mutually reachable. The token is asserted in full:
 * naming one pair would leave the other.
 */
TEST(Parameter_Order_Test, EveryTransferThatWaitsOnTheOthersIsNamed) {
    MultiModule configured;
    configured.modules = {a_module("a", {{"PARAM_1", "B_OUT"}}, {{"PARAM_1", "A_OUT"}}),
                    a_module("b", {{"PARAM_2", "A_OUT"}, {"PARAM_4", "C_OUT"}},
                             {{"PARAM_2", "B_OUT"}, {"PARAM_4", "B2_OUT"}}),
                    a_module("c", {{"PARAM_3", "B_OUT"}}, {{"PARAM_3", "C_OUT"}})};
    // Setting 'S' moves 'B_OUT' as well, which is what puts both loops through 'b'.

    const auto tree = realization::config::multi::build(
            configured,
            {a_model({"PARAM_1"}), a_model({"PARAM_2", "PARAM_4"}), a_model({"PARAM_3"})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_FALSE(taking.has_value());
    EXPECT_EQ(taking.error().first().kind, Fault::parameters_sourced_in_a_loop);
    EXPECT_EQ(taking.error().first().tokens,
              (std::vector<std::string>{
                      "'a' taking 'PARAM_1', 'b' taking 'PARAM_2', 'b' taking 'PARAM_4', "
                      "'c' taking 'PARAM_3'"}))
            << "a transfer in the loop went unnamed: " << taking.error().rendered();
}

/** A parameter taken from the framework forcing is refused. */
TEST(Parameter_Order_Test, AParameterTakenFromTheForcingIsRefused) {
    MultiModule configured;
    configured.modules = {a_module("alone", {{"PARAM_1", "RAIN"}})};

    const auto tree = realization::config::multi::build(configured, {a_model({})});
    ASSERT_TRUE(tree.has_value());

    const auto taking =
            order_parameters(*tree, configured, Oracle{{"RAIN"}});

    ASSERT_FALSE(taking.has_value());
    EXPECT_EQ(taking.error().first().kind, Fault::a_parameter_sourced_from_the_forcing);
    EXPECT_EQ(taking.error().first().tokens, (std::vector<std::string>{"RAIN", "alone", "PARAM_1"}))
            << taking.error().rendered();
}

/**
 * `MultiModule::parameters` is applied only for the outermost level.
 *
 * `holder` is a composition the outermost level holds, with a value set on its own
 * `MultiModule::parameters` -- a field the parse never fills for a held composition, so it is
 * set by hand. Nothing is applied: a held composition's `model_params` arrives on the `Member`
 * holding it instead.
 */
TEST(Parameter_Order_Test, AHeldCompositionsOwnParametersAreNotApplied) {
    MultiModule configured;
    Member holder = a_module("holder");
    holder.as_composition = std::make_shared<MultiModule>();
    holder.as_composition->modules = {a_module("producer")};
    holder.as_composition->parameters["PARAM_1"].value = a_value(4.25);
    configured.modules = {holder};

    const auto tree = realization::config::multi::build(
            configured, {a_composition_of({a_model({}, {"PARAM_1"})})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_TRUE(taking.has_value())
            << "a value set on a held composition's own parameters was refused";
    EXPECT_TRUE(taking->empty())
            << "a value set on a held composition's own parameters was applied from the level "
               "holding it, which would set it twice";
}

/**
 * A fan-out taken from the framework forcing is refused as a forcing, not as a missing name.
 *
 * `holder` names `RAIN` as the source for every `PARAM_1` beneath it, and `RAIN` is a forcing.
 * Two refusals fit: nothing in the composition produces `RAIN` either, so
 * `a_parameter_source_produces_nothing` would also be true. The test pins which one is raised,
 * since only one of them tells the author that no module was ever going to answer.
 */
TEST(Parameter_Order_Test, AFanOutTakenFromTheForcingIsRefusedAsAForcing) {
    MultiModule configured;
    Member holder = a_module("holder");
    holder.parameters["PARAM_1"].from = "RAIN";
    holder.as_composition = std::make_shared<MultiModule>();
    holder.as_composition->modules = {a_module("producer")};
    configured.modules = {holder};

    const auto tree = realization::config::multi::build(
            configured, {a_composition_of({a_model({}, {"PARAM_1"})})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{{"RAIN"}});

    ASSERT_FALSE(taking.has_value()) << "a fan-out named a forcing and was not refused";
    EXPECT_EQ(taking.error().first().kind, Fault::a_parameter_sourced_from_the_forcing)
            << "refused, but not as a forcing: " << taking.error().rendered();
    EXPECT_EQ(taking.error().first().tokens,
              (std::vector<std::string>{"RAIN", "holder", "PARAM_1"}))
            << taking.error().rendered();
}

/**
 * A parameter taken from a name two modules produce is refused, naming both.
 *
 * Which of them was meant is a question only the configuration can answer, and the refusal
 * carries the paths so the one wanted can be named by the path that reaches it.
 */
TEST(Parameter_Order_Test, AParameterTakenFromAContestedNameIsRefused) {
    MultiModule configured;
    configured.modules = {a_module("a", {}, {{"OUT_1", "SHARED"}}),
                          a_module("b", {}, {{"OUT_1", "SHARED"}}),
                          a_module("c", {{"PARAM_1", "SHARED"}})};

    const auto tree = realization::config::multi::build(
            configured, {a_model({"OUT_1"}), a_model({"OUT_1"}), a_model({})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_FALSE(taking.has_value()) << "a parameter two modules offer was settled anyway";
    EXPECT_EQ(taking.error().first().kind, Fault::a_parameter_source_is_contested);
    EXPECT_EQ(taking.error().first().tokens,
              (std::vector<std::string>{"SHARED", "c", "PARAM_1", "'a' and 'b'"}));
}

/** A parameter taken from something nothing produces is refused. */
TEST(Parameter_Order_Test, AParameterTakenFromNothingIsRefused) {
    MultiModule configured;
    configured.modules = {a_module("alone", {{"PARAM_1", "ABSENT"}})};

    const auto tree = realization::config::multi::build(configured, {a_model({})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_FALSE(taking.has_value());
    EXPECT_EQ(taking.error().first().kind, Fault::a_parameter_source_produces_nothing);
}

/**
 * A `model_params` entry on a composition feeds every module beneath it that has that parameter.
 *
 * `holder` states `PARAM_1` from `OUT_1`. Two of the three modules it holds declare
 * `PARAM_1`; `beside` does not. Asserted as a set, because two independent transfers have no
 * order between them -- what is checked is which modules were reached, and that each took the
 * one source named.
 */
TEST(Parameter_Order_Test, AnEntryOnACompositionFeedsEveryModuleBeneathItThatHasThatParameter) {
    MultiModule configured;
    Member holder = a_module("holder");
    holder.parameters["PARAM_1"].from = "OUT_1";
    holder.as_composition = std::make_shared<MultiModule>();
    holder.as_composition->modules = {a_module("first"), a_module("second"), a_module("beside")};
    configured.modules = {a_module("producer", {}, {{"OUT_1", "OUT_1"}}), holder};

    // Two of the three beneath hold a parameter called PARAM_1; the third does not.
    const auto tree = realization::config::multi::build(
            configured,
            {a_model({"OUT_1"}),
             a_composition_of({a_model({}, {"PARAM_1"}), a_model({}, {"PARAM_1"}), a_model({})})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_TRUE(taking.has_value()) << "a fan-out written on a composition was refused";
    ASSERT_EQ(taking->size(), 2u) << "the fan-out did not reach both modules that have PARAM_1";
    // Which of two independent transfers is applied first says nothing, so this asks only
    // that both were reached and that the module without the parameter was not.
    std::set<std::string> reached;
    for (const ParameterTransfer &one : *taking) {
        reached.insert(one.into);
        EXPECT_EQ(one.slot, "PARAM_1");
        EXPECT_EQ(one.producer, "producer")
                << "the fan-out did not take its value from the one source it named";
    }
    EXPECT_EQ(reached, (std::set<std::string>{"holder/first", "holder/second"}))
            << "the fan-out reached a module with no PARAM_1 of its own, or missed one";
}

/**
 * A number written on a composition is set on every module beneath it that has that parameter.
 *
 * The same arrangement with a value given outright rather than a source. It reaches the same
 * two modules, each transfer carries the number, and `producer` is empty since nothing is read
 * for it.
 */
TEST(Parameter_Order_Test, ANumberOnACompositionIsSetOnEveryModuleBeneathItThatHasIt) {
    MultiModule configured;
    Member holder = a_module("holder");
    holder.parameters["PARAM_1"].value = a_value(4.25);
    holder.as_composition = std::make_shared<MultiModule>();
    holder.as_composition->modules = {a_module("first"), a_module("second"), a_module("beside")};
    configured.modules = {holder};

    const auto tree = realization::config::multi::build(
            configured,
            {a_composition_of({a_model({}, {"PARAM_1"}), a_model({}, {"PARAM_1"}), a_model({})})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_TRUE(taking.has_value()) << "a number written on a composition was refused";
    ASSERT_EQ(taking->size(), 2u) << "it did not reach both modules that have PARAM_1";
    std::set<std::string> reached;
    for (const ParameterTransfer &one : *taking) {
        reached.insert(one.into);
        EXPECT_EQ(one.slot, "PARAM_1");
        ASSERT_NE(one.value, nullptr) << "the number did not travel with the setting";
        EXPECT_DOUBLE_EQ(one.value->as_real_number(), 4.25);
        EXPECT_TRUE(one.producer.empty())
                << "a number given outright named a module to read it from";
    }
    EXPECT_EQ(reached, (std::set<std::string>{"holder/first", "holder/second"}));
}

/**
 * Two statements at one distance reaching one parameter are refused, naming both keys.
 *
 * The outermost level states `PARAM_1` twice, once bare and once by the path to the module
 * that has it. Both reach `alone`'s `PARAM_1`, and both are stated at the same level, so
 * neither is the more particular and nothing chooses between them.
 *
 * Both are values given outright, so neither names a producer. The tokens are asserted in
 * full because the level alone does not say which entries to edit: only the two keys do.
 */
TEST(Parameter_Order_Test, TwoStatementsAtOneDistanceOnOneParameterAreRefused) {
    MultiModule configured;
    configured.parameters["PARAM_1"].value = a_value(6.0);
    configured.parameters["alone/PARAM_1"].value = a_value(7.0);
    configured.modules = {a_module("alone")};

    const auto tree = realization::config::multi::build(configured, {a_model({}, {"PARAM_1"})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_FALSE(taking.has_value())
            << "two statements about one parameter settled silently instead of being refused";
    EXPECT_EQ(taking.error().first().kind, Fault::a_parameter_is_given_two_sources)
            << "refused, but not as two statements about one parameter";
    EXPECT_EQ(taking.error().first().tokens,
              (std::vector<std::string>{"PARAM_1", "alone", "",
                                        "'PARAM_1' and 'alone/PARAM_1'"}))
            << "the refusal did not name both keys, which is what an author edits: "
            << taking.error().rendered();
}

/**
 * A parameter addressed by a path is set on what that path reaches, and on nothing else.
 *
 * The outermost level states `holder/first/PARAM_1` and `holder/second/PARAM_1`, each with
 * its own value. Both modules declare `PARAM_1`, so a bare name would have reached both with
 * one value; the two paths give them different ones. The slot is checked as well, since the
 * path must not be carried into the name the model is set by.
 */
TEST(Parameter_Order_Test, ANumberAddressedByPathIsSetOnlyOnTheModuleItNames) {
    MultiModule configured;
    configured.parameters["holder/first/PARAM_1"].value = a_value(4.25);
    configured.parameters["holder/second/PARAM_1"].value = a_value(8.5);
    Member holder = a_module("holder");
    holder.as_composition = std::make_shared<MultiModule>();
    holder.as_composition->modules = {a_module("first"), a_module("second")};
    configured.modules = {holder};

    const auto tree = realization::config::multi::build(
            configured, {a_composition_of({a_model({}, {"PARAM_1"}), a_model({}, {"PARAM_1"})})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_TRUE(taking.has_value()) << "a parameter addressed by path was refused";
    ASSERT_EQ(taking->size(), 2u) << "a path reached more or fewer modules than it names";
    std::map<std::string, double> set_to;
    for (const ParameterTransfer &one : *taking) {
        EXPECT_EQ(one.slot, "PARAM_1") << "the path was carried into the name the model is set by";
        ASSERT_NE(one.value, nullptr);
        set_to[one.into] = one.value->as_real_number();
    }
    EXPECT_EQ(set_to, (std::map<std::string, double>{{"holder/first", 4.25},
                                                     {"holder/second", 8.5}}))
            << "the two modules did not each take the value written against its own path";
}

/**
 * A fan-out reaches a module at any depth beneath the level that stated it, not its children.
 *
 * `holder` states `PARAM_1`, `holder` holds `inner`, and `inner` holds the `producer` that
 * declares it. The target is two levels down, so a search bounded to the direct members would
 * reach nothing and the entry would be reported as reaching no module.
 */
TEST(Parameter_Order_Test, AFanOutReachesAModuleAtAnyDepthBeneathIt) {
    MultiModule configured;
    Member inner = a_module("inner");
    inner.as_composition = std::make_shared<MultiModule>();
    inner.as_composition->modules = {a_module("producer")};

    Member holder = a_module("holder");
    holder.parameters["PARAM_1"].value = a_value(4.25);
    holder.as_composition = std::make_shared<MultiModule>();
    holder.as_composition->modules = {inner};
    configured.modules = {holder};

    const auto tree = realization::config::multi::build(
            configured, {a_composition_of({a_composition_of({a_model({}, {"PARAM_1"})})})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_TRUE(taking.has_value())
            << "a fan-out two levels above the module holding the parameter was refused";
    ASSERT_EQ(taking->size(), 1u)
            << "the fan-out stopped at `holder`'s direct members instead of reaching beneath "
               "them";
    EXPECT_EQ(taking->front().into, "holder/inner/producer");
    EXPECT_EQ(taking->front().stated_at, "holder")
            << "the statement was credited to a level other than the one that wrote it";
}

/**
 * A number on a HELD composition reaches the modules beneath that one, and stops there.
 *
 * `holder` states `PARAM_1`, and `beside` sits next to `holder` rather than beneath it.
 * Both declare `PARAM_1`, so the size assertion is what catches a reach past the holding
 * level.
 */
TEST(Parameter_Order_Test, ANumberOnAHeldCompositionStopsAtWhatThatCompositionHolds) {
    MultiModule configured;
    Member holder = a_module("holder");
    holder.parameters["PARAM_1"].value = a_value(4.25);
    holder.as_composition = std::make_shared<MultiModule>();
    holder.as_composition->modules = {a_module("producer")};
    configured.modules = {holder, a_module("beside")};

    const auto tree = realization::config::multi::build(
            configured,
            {a_composition_of({a_model({}, {"PARAM_1"})}), a_model({}, {"PARAM_1"})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_TRUE(taking.has_value()) << "a number on a held composition was refused";
    ASSERT_EQ(taking->size(), 1u) << "it reached a module the composition does not hold";
    EXPECT_EQ(taking->front().into, "holder/producer");
    ASSERT_NE(taking->front().value, nullptr);
    EXPECT_DOUBLE_EQ(taking->front().value->as_real_number(), 4.25);
}

/**
 * An array travels exactly as a scalar does, and arrives as the array it was written as.
 *
 * The value is a two-item list. The type is asserted as well as the contents, since a phase
 * that read a number out of it would turn every array into one value or a refusal.
 */
TEST(Parameter_Order_Test, AnArrayOnACompositionTravelsAsTheArrayItWasWritten) {
    MultiModule configured;
    configured.parameters["PARAM_1"].value = a_value({4.0, 2.0});
    configured.modules = {a_module("first")};

    const auto tree = realization::config::multi::build(configured, {a_model({}, {"PARAM_1"})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_TRUE(taking.has_value()) << "an array written on a composition was refused";
    ASSERT_EQ(taking->size(), 1u);
    ASSERT_NE(taking->front().value, nullptr) << "the array did not travel with the setting";
    EXPECT_EQ(taking->front().value->get_type(), geojson::PropertyType::List)
            << "the array arrived as something other than a list";
    std::vector<double> carried;
    taking->front().value->as_vector(carried);
    EXPECT_EQ(carried, (std::vector<double>{4.0, 2.0}));
}

/**
 * A fan-out that reaches no module is reported rather than refused, unless the run asks
 * otherwise.
 *
 * `holder` states `ABSENT`, which no module beneath it declares. Under the default policy the
 * run carries on and the warning is checked; under `strict` the same case is refused.
 */
TEST(Parameter_Order_Test, AFanOutThatReachesNoModuleIsReportedAndThenRefusedWhenStrict) {
    MultiModule configured;
    Member holder = a_module("holder");
    holder.parameters["ABSENT"].from = "OUT_1";
    holder.as_composition = std::make_shared<MultiModule>();
    holder.as_composition->modules = {a_module("deep")};
    configured.modules = {a_module("producer", {}, {{"OUT_1", "OUT_1"}}), holder};

    const auto tree = realization::config::multi::build(
            configured, {a_model({"OUT_1"}), a_composition_of({a_model({})})});
    ASSERT_TRUE(tree.has_value());

    testing::internal::CaptureStderr();
    const auto reported = order_parameters(*tree, configured, Oracle{});
    const std::string warned = testing::internal::GetCapturedStderr();

    EXPECT_TRUE(reported.has_value())
            << "a fan-out reaching nobody stopped a run under the default policy";
    // The warning carries no tokens to assert, so what is pinned is that it fired and named
    // the key -- an entry nothing acts on, passed over in silence, is the failure here.
    // The report goes through logging::warning, which a quiet build compiles away.
    #if !NGEN_QUIET
        EXPECT_NE(warned.find("ABSENT"), std::string::npos)
                << "nothing told the author the entry does nothing: " << warned;
    #else
        EXPECT_EQ(warned.find("ABSENT"), std::string::npos)
                << "a quiet build still reported: " << warned;
    #endif

    realization::config::ParameterPolicy strict;
    strict.refuses = true;
    const auto refused =
            order_parameters(*tree, configured, Oracle{}, strict);
    ASSERT_FALSE(refused.has_value()) << "'strict' did not refuse a fan-out reaching nobody";
    EXPECT_EQ(refused.error().first().kind, Fault::a_fan_out_reaches_no_module);
    EXPECT_EQ(refused.error().first().tokens,
              (std::vector<std::string>{"ABSENT", "holder", "OUT_1"}))
            << refused.error().rendered();
}

/**
 * A composition's own `parameter_policy` governs what it states, not the outermost one.
 *
 * `parameter_policy` is a realization-level block, and those inherit child-wins: a level that
 * configures nothing takes what the level above decided, and a level that configures one has
 * overruled it for itself. A fan-out is written at a level, so that level's policy applies.
 *
 * Three cases below: an inner `relaxed` under an outer `strict`, an inner `strict` under no
 * outer policy, and an inner level stating nothing.
 */
TEST(Parameter_Order_Test, ACompositionsOwnParameterPolicyGovernsWhatItStates) {
    const auto with_a_fan_out_reaching_nobody = [](const std::string &spelled) {
        MultiModule configured;
        Member holder = a_module("holder");
        holder.parameters["ABSENT"].from = "OUT_1";
        holder.as_composition = std::make_shared<MultiModule>();
        holder.as_composition->modules = {a_module("deep")};
        if (!spelled.empty()) a_fan_out_policy(holder.params, spelled);
        configured.modules = {a_module("producer", {}, {{"OUT_1", "OUT_1"}}), holder};
        return configured;
    };
    const auto offering_a_value = a_model({"OUT_1"});
    realization::config::ParameterPolicy strict;
    strict.refuses = true;

    // The inner level asking to carry on, inside a run that asked to be told.
    {
        const MultiModule configured = with_a_fan_out_reaching_nobody("relaxed");
        const auto tree = realization::config::multi::build(
                configured, {offering_a_value, a_composition_of({a_model({})})});
        ASSERT_TRUE(tree.has_value());
        EXPECT_TRUE(order_parameters(*tree, configured, Oracle{}, strict)
                            .has_value())
                << "a composition that asked to carry on was refused by the run around it";
    }
    // The inner level asking to be told, inside a run that did not.
    {
        const MultiModule configured = with_a_fan_out_reaching_nobody("strict");
        const auto tree = realization::config::multi::build(
                configured, {offering_a_value, a_composition_of({a_model({})})});
        ASSERT_TRUE(tree.has_value());
        const auto refused = order_parameters(*tree, configured, Oracle{});
        ASSERT_FALSE(refused.has_value())
                << "a composition that asked to be told was not, because the run around it "
                   "had not asked";
        EXPECT_EQ(refused.error().first().kind, Fault::a_fan_out_reaches_no_module);
    }
    // Saying nothing takes what the level above decided, which is what inheritance means.
    {
        const MultiModule configured = with_a_fan_out_reaching_nobody("");
        const auto tree = realization::config::multi::build(
                configured, {offering_a_value, a_composition_of({a_model({})})});
        ASSERT_TRUE(tree.has_value());
        EXPECT_FALSE(order_parameters(*tree, configured, Oracle{}, strict)
                             .has_value())
                << "a composition that configured nothing did not take the run's say";
    }
}


/**
 * A transfer taken from the module it is set into is named for that, even inside a loop.
 *
 * `PARAM_3` reads 'a' and is set into 'a'. The loop through 'b' is a separate mistake with a
 * separate repair: breaking it leaves `PARAM_3` reading a model whose parameters have not
 * landed. All three transfers are mutually reachable, so the self-read sits inside a group of
 * three rather than standing alone.
 */
TEST(Parameter_Order_Test, ATransferTakenFromItsOwnModuleIsNamedEvenInsideALoop) {
    MultiModule configured;
    configured.modules = {
            a_module("a", {{"PARAM_1", "B_OUT"}, {"PARAM_3", "A_OUT"}}, {{"OUT_1", "A_OUT"}}),
            a_module("b", {{"PARAM_2", "A_OUT"}}, {{"OUT_1", "B_OUT"}})};

    const auto tree = realization::config::multi::build(
            configured,
            {a_model({"OUT_1"}, {"PARAM_1", "PARAM_3"}), a_model({"OUT_1"}, {"PARAM_2"})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_FALSE(taking.has_value());
    bool named_itself = false, named_the_loop = false;
    for (const realization::config::Refusal &one : taking.error().all()) {
        if (one.kind == Fault::a_parameter_sourced_from_its_own_module) named_itself = true;
        if (one.kind == Fault::parameters_sourced_in_a_loop) named_the_loop = true;
    }
    EXPECT_TRUE(named_itself) << "the self-read was folded into the loop and never named: "
                              << taking.error().rendered();
    EXPECT_TRUE(named_the_loop) << "the loop went unreported: " << taking.error().rendered();
}

/**
 * A parameter taken from a value the module it is set into produces is refused.
 *
 * `a` takes `PARAM_1` from `RENAMED`, which is `a`'s own output published under that name.
 * Reachable because a source is looked for at the level holding the asking module, and that
 * level holds the asking module too.
 */
TEST(Parameter_Order_Test, AParameterTakenFromTheModuleItIsSetIntoIsRefused) {
    MultiModule configured;
    configured.modules = {a_module("a", {{"PARAM_1", "RENAMED"}}, {{"OUT", "RENAMED"}})};

    const auto tree =
            realization::config::multi::build(configured, {a_model({"OUT"}, {"PARAM_1"})});
    ASSERT_TRUE(tree.has_value());

    const auto taking = order_parameters(*tree, configured, Oracle{});

    ASSERT_FALSE(taking.has_value())
            << "a parameter was taken from a value produced by the very module it is set into";
    EXPECT_EQ(taking.error().first().kind, Fault::a_parameter_sourced_from_its_own_module);
    EXPECT_EQ(taking.error().first().tokens,
              (std::vector<std::string>{"PARAM_1", "a", "RENAMED"}))
            << taking.error().rendered();
}

/**
 * A parameter naming one of the model's BMI inputs is configured, and refused where the run asked.
 *
 * `alone` takes a parameter into `IN_1`, which its model declares as an input. Under the
 * default policy the transfer is still made -- it is useless, not unsettable, so the size and
 * slot are asserted -- and the warning is checked. Under `strict` the same case is refused.
 */
TEST(Parameter_Order_Test, AParameterNamingAnInputIsReportedAndThenRefusedWhenStrict) {
    MultiModule configured;
    configured.modules = {a_module("producer", {}, {{"OUT_1", "OUT_1"}}),
                    a_module("alone", {{"IN_1", "OUT_1"}})};

    const auto tree = realization::config::multi::build(
            configured, {a_model({"OUT_1"}), a_model({}, {}, {"IN_1"})});
    ASSERT_TRUE(tree.has_value());

    testing::internal::CaptureStderr();
    const auto reported = order_parameters(*tree, configured, Oracle{});
    const std::string warned = testing::internal::GetCapturedStderr();

    ASSERT_TRUE(reported.has_value())
            << "a parameter naming an input stopped a run that did not ask it to";
    // No tokens on a warning, so what is pinned is that it fired and named the slot.
    // The report goes through logging::warning, which a quiet build compiles away.
    #if !NGEN_QUIET
        EXPECT_NE(warned.find("IN_1"), std::string::npos)
                << "nothing told the author the parameter does nothing after the first step: "
                << warned;
    #else
        EXPECT_EQ(warned.find("IN_1"), std::string::npos)
                << "a quiet build still reported: " << warned;
    #endif
    ASSERT_EQ(reported->size(), 1u)
            << "the parameter was passed over rather than set, which is not what was configured "
               "about it: it is useless, not unsettable";
    EXPECT_EQ((*reported)[0].slot, "IN_1");

    realization::config::ParameterPolicy strict;
    strict.refuses = true;
    const auto refused =
            order_parameters(*tree, configured, Oracle{}, strict);
    ASSERT_FALSE(refused.has_value())
            << "'strict' did not refuse a parameter set into a slot that is refilled before "
               "every update";
    EXPECT_EQ(refused.error().first().kind, Fault::a_parameter_naming_an_input);
    EXPECT_EQ(refused.error().first().tokens, (std::vector<std::string>{"IN_1", "alone"}))
            << refused.error().rendered();
}
