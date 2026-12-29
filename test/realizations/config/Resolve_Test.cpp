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
Cases for collecting everything that could complete a connection.

ModuleMetaData constructions emulate the "read from an external source"
e.g. a BMI model loaded and queried.
*/

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "realizations/config/resolve.hpp"
#include "Fixtures.hpp"

using geojson::JSONProperty;
using geojson::PropertyMap;
using realization::config::multi::Candidate;
using realization::config::multi::ModelMetaData;
using realization::config::multi::ModuleMetaData;
using realization::config::multi::MultiModule;
using realization::config::multi::Oracle;
using realization::config::multi::Request;
using realization::config::multi::VariableKind;
using realization::config::multi::build;
using realization::config::multi::parse;

namespace {

/** One entry of `modules`, optionally renaming some of its slots. */
JSONProperty a_module(const std::string &instance,
                      const std::map<std::string, std::string> &called = {}) {
    PropertyMap params;
    params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, "a_model"));
    params.emplace(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME, instance));
    if (!called.empty()) {
        PropertyMap names;
        for (const auto &entry : called)
            names.emplace(entry.first, JSONProperty(entry.first, entry.second));
        params.emplace(BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES,
                       JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__VAR_STD_NAMES, names));
    }

    PropertyMap entry;
    entry.emplace("name", JSONProperty("name", "bmi_c++"));
    entry.emplace("params", JSONProperty("params", params));
    return JSONProperty("", entry);
}

/** A `bmi_multi` entry of `modules`, holding modules of its own. */
JSONProperty a_nesting(const std::string &instance, std::vector<JSONProperty> modules) {
    PropertyMap params;
    params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODEL_TYPE, "a_nesting"));
    params.emplace(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_OPT__INSTANCE_NAME, instance));
    params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MAIN_OUT_VAR, "OUT"));
    params.emplace(BMI_REALIZATION_CFG_PARAM_REQ__MODULES,
                   JSONProperty(BMI_REALIZATION_CFG_PARAM_REQ__MODULES, std::move(modules)));

    PropertyMap entry;
    entry.emplace("name", JSONProperty("name", "bmi_multi"));
    entry.emplace("params", JSONProperty("params", params));
    return JSONProperty("", entry);
}

/** The request `resolve_slots` collected for @p slot of the module at @p needed_by. */
const Request &request_for(const std::vector<Request> &requests, const std::string &needed_by,
                           const std::string &slot) {
    for (const Request &one : requests) {
        if (one.needed_by == needed_by && one.slot == slot) return one;
    }
    ADD_FAILURE() << "nothing was collected for '" << slot << "' of '" << needed_by << "'";
    static const Request none;
    return none;
}

}  // namespace

// ---------------------------------------------------------------------------
// Collecting what could complete a connection
//
// `resolve_slots` decides nothing, so every case here asks what it FOUND rather than what it
// concluded. A slot with two providers and a slot with none are both ordinary results, and
// which of those is a problem is settled in a later phase.
// ---------------------------------------------------------------------------

/** What a module renames is read into the model, which everything below depends on. */
TEST(Resolve_Test, ARenamedSlotIsReadIntoTheModel) {
    const auto configured = parse(a_composition({a_module("consumer", {{"IN_1", "RAIN"}})}));
    ASSERT_TRUE(configured.has_value());
    ASSERT_EQ(configured->modules.size(), 1u);
    EXPECT_EQ(configured->modules[0].names.size(), 1u) << "variables_names_map was not read";
    EXPECT_EQ(configured->modules[0].names.count("IN_1"), 1u);
    if (configured->modules[0].names.count("IN_1")) {
        EXPECT_EQ(configured->modules[0].names.at("IN_1"), "RAIN");
    }

    const auto tree = build(*configured, {ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}});
    ASSERT_TRUE(tree.has_value());
    const auto *module = tree->at("consumer");
    ASSERT_NE(module, nullptr);
    EXPECT_EQ(module->identifier_for("IN_1", VariableKind::an_input), "RAIN")
        << "the tree did not carry the renaming";
}

/** A slot filled from a name a sibling offers finds it, at the level they share. */
TEST(Resolve_Test, AReadFindsWhatASiblingOffers) {
    // The consumer's IN_1 is not renamed, so it asks for the slot's own name. The producer
    // publishes its OUT_1 under that name, which is what there is to find.
    const auto configured = parse(a_composition(
            {a_module("producer", {{"OUT_1", "IN_1"}}), a_module("consumer")}));
    ASSERT_TRUE(configured.has_value());
    const auto tree = build(
        *configured,
        {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}, ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}}
    );
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "consumer", "IN_1");
    EXPECT_EQ(request.from, "IN_1") << "a slot nothing renamed asked for something else";
    ASSERT_EQ(request.providers.size(), 1u);
    EXPECT_EQ(request.providers[0].producer, "producer");
    EXPECT_EQ(request.providers[0].distance, 0u)
            << "`producer` is a sibling, and was not found at the level the two of them share";
    EXPECT_FALSE(request.providers[0].from_the_oracle());
}

/** A name two modules of one level offer is collected twice, not once and not refused. */
TEST(Resolve_Test, ANameTwoModulesOfferIsCollectedTwice) {
    const auto configured = parse(a_composition({a_module("first", {{"OUT_1", "SHARED"}}),
                                           a_module("second", {{"OUT_1", "SHARED"}}),
                                           a_module("consumer", {{"IN_1", "SHARED"}})}));
    ASSERT_TRUE(configured.has_value());
    const auto tree = build(
        *configured,
        {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}},
         ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}},
         ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}}
    );
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "consumer", "IN_1");

    ASSERT_EQ(request.providers.size(), 2u)
            << "a contested name did not come back as two candidates, and dropping one of "
               "them here would be deciding";
    EXPECT_EQ(request.providers[0].producer, "first");
    EXPECT_EQ(request.providers[1].producer, "second");
    EXPECT_EQ(request.providers[0].distance, request.providers[1].distance)
            << "`first` and `second` sit at one level, so unequal distances would let the "
               "arbiter prefer one of them and never see the contest";
}

/** The oracle answers, and is further out than any level rather than a fallback. */
TEST(Resolve_Test, TheOracleIsCollectedFurtherOutThanAnyLevel) {
    const auto configured = parse(a_composition({a_module("consumer", {{"IN_1", "RAIN"}})}));
    ASSERT_TRUE(configured.has_value());
    const auto tree = build(*configured, {ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}});
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{{"RAIN"}});
    const Request &request = request_for(requests, "consumer", "IN_1");

    ASSERT_EQ(request.providers.size(), 1u) << "the oracle did not answer for `RAIN`";
    EXPECT_TRUE(request.providers[0].from_the_oracle());
    EXPECT_GT(request.providers[0].distance, 0u)
            << "the oracle was collected as though it sat at the asking level";
}

/** A module offering a name the oracle also answers leaves both collected, and in order. */
TEST(Resolve_Test, AModuleAndTheOracleAreBothCollectedForOneName) {
    const auto configured = parse(a_composition({a_module("producer", {{"OUT_1", "RAIN"}}),
                                           a_module("consumer", {{"IN_1", "RAIN"}})}));
    ASSERT_TRUE(configured.has_value());
    const auto tree = build(
        *configured,
        {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}, ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}}
    );
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{{"RAIN"}});
    const Request &request = request_for(requests, "consumer", "IN_1");

    // Which of them answers, and whether the module silently taking the oracle's name is a
    // problem, is exactly what the arbiter is for. Both have to reach it to be weighed.
    ASSERT_EQ(request.providers.size(), 2u)
            << "a module and the oracle offering one name did not both reach the arbiter";
    EXPECT_EQ(request.providers[0].producer, "producer");
    EXPECT_TRUE(request.providers[1].from_the_oracle());
    EXPECT_LT(request.providers[0].distance, request.providers[1].distance);
}

/** A slot nothing can fill comes back with nothing, rather than as a failure. */
TEST(Resolve_Test, AReadNothingAnswersIsCollectedEmpty) {
    const auto configured = parse(a_composition({a_module("consumer", {{"IN_1", "ABSENT"}})}));
    ASSERT_TRUE(configured.has_value());
    const auto tree = build(*configured, {ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}});
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "consumer", "IN_1");

    EXPECT_TRUE(request.providers.empty())
            << "something was collected for a name nothing offers";
}

/** A path is looked up rather than searched, and says so. */
TEST(Resolve_Test, APathIsLookedUpAndNotSearched) {
    const auto configured = parse(a_composition({a_module("first", {{"OUT_1", "SHARED"}}),
                                           a_module("second", {{"OUT_1", "SHARED"}}),
                                           a_module("consumer", {{"IN_1", "second/SHARED"}})}));
    ASSERT_TRUE(configured.has_value());
    const auto tree = build(
        *configured,
        {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}},
         ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}},
         ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}}
    );
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "consumer", "IN_1");

    EXPECT_TRUE(request.by_path);
    ASSERT_EQ(request.providers.size(), 1u)
            << "a path naming `second` collected more than it named, as though `SHARED` had "
               "been searched for";
    EXPECT_EQ(request.providers[0].producer, "second");
}

/** A module reading what it produces itself is collected like any other candidate. */
TEST(Resolve_Test, AModuleReadingItsOwnOutputIsCollected) {
    const auto configured = parse(a_composition(
            {a_module("alone", {{"OUT_1", "LOOPED"}, {"IN_1", "LOOPED"}})}));
    ASSERT_TRUE(configured.has_value());
    const auto tree = build(*configured, {ModuleMetaData{ModelMetaData{{"IN_1"}, {"OUT_1"}}}});
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "alone", "IN_1");

    ASSERT_EQ(request.providers.size(), 1u);
    EXPECT_EQ(request.providers[0].producer, "alone")
            << "`alone` reading what it produces was dropped at collection, before the "
               "ordering phase that decides whether it may";
}

// ---------------------------------------------------------------------------
// Compositions holding compositions
// ---------------------------------------------------------------------------

/** A nesting is read to whatever depth it goes, and its paths compose. */
TEST(Resolve_Test, ANestingIsReadToWhateverDepthItGoes) {
    const auto configured = parse(a_composition(
            {a_module("beside"),
             a_nesting("holder", {a_module("deep"),
                                  a_nesting("inner", {a_module("deepest")})})}));

    ASSERT_TRUE(configured.has_value());
    ASSERT_EQ(configured->modules.size(), 2u);
    ASSERT_NE(configured->modules[1].as_composition, nullptr)
        << "a composition was parsed as though it ran a model";
    EXPECT_EQ(configured->modules[1].as_composition->modules.size(), 2u);

    const auto tree = build(
        *configured,
        {
            ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}},
            ModuleMetaData{
                           {},
                           {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}},
                 ModuleMetaData{{}, {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}}}}
            }
    }
    );

    ASSERT_TRUE(tree.has_value());
    EXPECT_NE(tree->at("holder"), nullptr);
    EXPECT_NE(tree->at("holder/deep"), nullptr);
    EXPECT_NE(tree->at("holder/inner/deepest"), nullptr)
            << "a path three levels down did not reach the module it names";
    EXPECT_FALSE(tree->at("holder")->is_leaf())
            << "the tree took a composition for a module that runs a model";
    EXPECT_TRUE(tree->at("holder/inner/deepest")->is_leaf());
}

/**
 * A module inside a nesting reaches a name offered outside it, and knows how far it went.
 *
 * Outward is the one direction resolution travels, and a level is never searched from the
 * outside in. The distance says how far: a sibling is nearer than an uncle, which is what the
 * arbiter needs to prefer the near one and to notice when a nearer level went quiet.
 */
TEST(Resolve_Test, AModuleInsideANestingReachesOutward) {
    const auto configured = parse(a_composition(
            {a_module("producer", {{"OUT_1", "SHARED"}}),
             a_nesting("holder", {a_module("consumer", {{"IN_1", "SHARED"}})})}));
    ASSERT_TRUE(configured.has_value());

    const auto tree = build(
        *configured,
        {
            ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}},
            ModuleMetaData{{}, {ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}}}
    }
    );
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "holder/consumer", "IN_1");

    ASSERT_EQ(request.providers.size(), 1u) << "a slot inside a nesting did not reach outside it";
    EXPECT_EQ(request.providers[0].producer, "producer");
    EXPECT_EQ(request.providers[0].distance, 1u)
            << "a name found one level out was reported as though it sat beside the consumer";
}

/**
 * The distance counts every level crossed, not merely that the name came from outside.
 *
 * `consumer` sits two nestings in and `producer` is offered at the root. One level out and two are
 * different answers, and the number is the only thing that says which.
 * @see AModuleInsideANestingReachesOutward, the same arrangement one level shallower
 */
TEST(Resolve_Test, ADistanceCountsEveryLevelCrossed) {
    const auto configured = parse(a_composition(
            {a_module("producer", {{"OUT_1", "SHARED"}}),
             a_nesting("holder",
                       {a_nesting("inner", {a_module("consumer", {{"IN_1", "SHARED"}})})})}));
    ASSERT_TRUE(configured.has_value());

    const auto tree = build(
            *configured,
            {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}},
             ModuleMetaData{
                     {},
                     {ModuleMetaData{{},
                                     {ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}}}}}});
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "holder/inner/consumer", "IN_1");

    ASSERT_EQ(request.providers.size(), 1u) << "a slot two nestings in did not reach the root";
    EXPECT_EQ(request.providers[0].producer, "producer");
    EXPECT_EQ(request.providers[0].distance, 2u)
            << "a name two levels out was not counted as two";
}

/**
 * A name produced inside a nesting is reachable from the level above it.
 *
 * A composition offers upward whatever it reaches, so a module several levels in can be asked
 * for by its bare name from outside without the asker knowing where it sits. That is not the
 * tree being searched from the outside in -- the search still only goes outward from the level
 * asking -- it is that a level offers more than its own modules.
 */
TEST(Resolve_Test, ANameInsideANestingIsReachableFromAbove) {
    const auto configured = parse(a_composition(
            {a_nesting("holder", {a_module("producer", {{"OUT_1", "DEEP"}})}),
             a_module("consumer", {{"IN_1", "DEEP"}})}));
    ASSERT_TRUE(configured.has_value());

    const auto tree = build(
        *configured,
        {
            ModuleMetaData{{}, {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}}},
            ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}
    }
    );
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "consumer", "IN_1");

    ASSERT_EQ(request.providers.size(), 1u) << "a name a nesting carries upward was not reachable";
    EXPECT_EQ(request.providers[0].producer, "holder/producer")
            << "the candidate named the composition that carried the name rather than the "
               "module that offers it, which is what a path and an order have to reach";
}

/**
 * A path is read against the level asking, and outward from there.
 *
 * Not from the outermost composition. Rooting it there would make a module name its own
 * neighbour by a path spelling out where the whole nesting sits, so a composition could not be
 * written -- or moved -- without knowing what holds it.
 *
 *     root
 *       holder/
 *         consumer  `from`: `beside/OUT_1`
 *         beside    <- this one, because `holder` is asked before the root
 *       beside      <- not this one, though the root resolves the path too
 *
 * Both levels hold a `beside`, so the two readings differ and the answer says which was
 * taken. It names a SIBLING LEAF, which crosses no container; reaching into a container
 * beside its own is refused. @see APathDoesNotReachIntoAContainerBesideTheConsumer
 */
TEST(Resolve_Test, APathIsReadAgainstTheLevelAsking) {
    const auto configured = parse(a_composition(
            {a_nesting("holder", {a_module("consumer", {{"IN_1", "beside/OUT_1"}}),
                                  a_module("beside", {})}),
             a_module("beside", {})}));
    ASSERT_TRUE(configured.has_value());

    const auto tree = build(
        *configured,
        {
            ModuleMetaData{
                           {},
                           {ModuleMetaData{ModelMetaData{{"IN_1"}, {}}},
                 ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}}
            },
            ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}
    }
    );
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "holder/consumer", "IN_1");

    EXPECT_TRUE(request.by_path);
    // Both are collected -- this phase decides nothing, and the outer level resolves the path
    // too -- so what says the path was read from the level that wrote it is which comes
    // FIRST. Nearest wins is the arbiter's rule, over this list.
    ASSERT_FALSE(request.providers.empty())
            << "the path reached no `beside` at all, so nothing says which level it read from";
    EXPECT_EQ(request.providers.front().producer, "holder/beside")
            << "`beside` was read from the root instead of from `holder`, the level that "
               "wrote the path";
    EXPECT_EQ(request.providers.front().distance, 0u);
}

/**
 * A container ON THE WAY makes a path sideways, even where the path ends at a leaf.
 *
 *     root
 *       holder/
 *         consumer  `from`: `other/producer/OUT_1` -- the author, and a leaf
 *       other/      a container the author does not hold: refused HERE, on the way
 *         producer  where the path ends -- a leaf, reachable by itself
 *
 * Only asking about `other` makes this a cross-container reference; the end of the path would
 * have allowed it. Every node a path steps through is asked, not only the one it ends at.
 */
TEST(Resolve_Test, APathIsRefusedForAContainerOnTheWayNotOnlyAtItsEnd) {
    MultiModule configured;
    configured.modules.resize(2);
    configured.modules[0].level_name = "holder";
    configured.modules[0].as_composition = std::make_shared<MultiModule>();
    configured.modules[0].as_composition->modules.resize(1);
    configured.modules[0].as_composition->modules[0].level_name = "consumer";
    configured.modules[0].as_composition->modules[0].inputs["IN_1"].from =
            "other/producer/OUT_1";
    configured.modules[1].level_name = "other";
    configured.modules[1].as_composition = std::make_shared<MultiModule>();
    configured.modules[1].as_composition->modules.resize(1);
    configured.modules[1].as_composition->modules[0].level_name = "producer";

    const auto tree = build(configured,
                            {ModuleMetaData{{}, {ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}}},
                             ModuleMetaData{{}, {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}}}});
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "holder/consumer", "IN_1");

    EXPECT_TRUE(request.by_path);
    EXPECT_TRUE(request.providers.empty())
            << "`other/producer` was reached, though the path crosses `other` on the way "
               "and `holder/consumer` holds nothing";
}

/**
 * A path MAY step through a container, where the level that wrote it holds that container.
 *
 *     root          `from`: `other/producer/OUT_1` written HERE, in the level's own `inputs`
 *       holder/
 *         consumer  the slot the entry fans out to
 *       other/      crossed on the way -- and the ROOT holds it, so: allowed
 *         producer  where the path ends
 *
 * The same tree and the same `from` as the test above, moved off `holder/consumer`'s own entry
 * onto the root's. That one line is the whole difference: a leaf inside `holder` holds nothing,
 * while the root holds `other`. Between them they say which way the containment test runs.
 */
TEST(Resolve_Test, APathStepsThroughAContainerTheStatingLevelHolds) {
    MultiModule configured;
    configured.modules.resize(2);
    configured.modules[0].level_name = "holder";
    configured.modules[0].as_composition = std::make_shared<MultiModule>();
    configured.modules[0].as_composition->modules.resize(1);
    configured.modules[0].as_composition->modules[0].level_name = "consumer";
    configured.modules[1].level_name = "other";
    configured.modules[1].as_composition = std::make_shared<MultiModule>();
    configured.modules[1].as_composition->modules.resize(1);
    configured.modules[1].as_composition->modules[0].level_name = "producer";
    // The ONLY difference from the test above: written HERE, not on `holder/consumer`.
    configured.inputs["IN_1"].from = "other/producer/OUT_1";

    const auto tree = build(configured,
                            {ModuleMetaData{{}, {ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}}},
                             ModuleMetaData{{}, {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}}}});
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "holder/consumer", "IN_1");

    EXPECT_TRUE(request.by_path);
    ASSERT_EQ(request.providers.size(), 1u)
            << "a path the root wrote through `other` did not reach `other/producer`, "
               "though the root holds `other`";
    EXPECT_EQ(request.providers[0].producer, "other/producer");
}

/**
 * Ending at the author does not grant passage through what the path crossed to get there.
 *
 *     root            the path resolves HERE, and nowhere further in
 *       holder/       crossed; `holder`'s own `inputs` block WOULD allow this same `from`
 *         inner/      crossed
 *           consumer  the author, and a leaf: holds neither of them, so no
 *
 * The author is who must hold what the path crossed, and a leaf holds nothing. That the path
 * ends at the author itself changes none of it.
 * @see AModuleReadingItsOwnOutputIsCollected, which reaches it by the unqualified name
 */
TEST(Resolve_Test, APathEndingAtTheAuthorIsStillRefusedForWhatItCrossed) {
    MultiModule configured;
    configured.modules.resize(1);
    configured.modules[0].level_name = "holder";
    configured.modules[0].as_composition = std::make_shared<MultiModule>();
    configured.modules[0].as_composition->modules.resize(1);
    configured.modules[0].as_composition->modules[0].level_name = "inner";
    configured.modules[0].as_composition->modules[0].as_composition =
            std::make_shared<MultiModule>();
    auto &inner = *configured.modules[0].as_composition->modules[0].as_composition;
    inner.modules.resize(1);
    inner.modules[0].level_name = "consumer";
    inner.modules[0].inputs["IN_1"].from = "holder/inner/consumer/OUT_1";

    const auto tree = build(
            configured,
            {ModuleMetaData{
                    {},
                    {ModuleMetaData{{},
                                    {ModuleMetaData{ModelMetaData{{"IN_1"}, {"OUT_1"}}}}}}}});
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "holder/inner/consumer", "IN_1");

    EXPECT_TRUE(request.by_path);
    EXPECT_TRUE(request.providers.empty())
            << "a path landing on `consumer` itself was allowed through `holder` and "
               "`inner`, which it crossed to get there";
}

/**
 * A module may not reach into a container beside its own, however it spells the path.
 *
 *     root
 *       holder/
 *         consumer  `from`: `inner/DEEP` -- the author, and a leaf
 *         inner/    a CONTAINER beside the author, not inside it: refused
 *           producer publishes `DEEP`
 *
 * A statement descends only within the subtree of the level that made it, and `consumer` sits
 * beside `inner` rather than above it -- so `inner/DEEP` is a sideways reference.
 *
 * Nothing is lost. `DEEP` is published by `inner` and relays to the level holding both, so
 * `consumer` reads it by the bare name; what is refused is only the spelling that would let a
 * cross-container link hide inside a subtree, where whoever reads the common ancestor would
 * never see it.
 */
TEST(Resolve_Test, APathDoesNotReachIntoAContainerBesideTheConsumer) {
    const auto configured = parse(a_composition(
            {a_nesting("holder",
                       {a_module("consumer", {{"IN_1", "inner/DEEP"}}),
                        a_nesting("inner", {a_module("producer", {{"OUT_1", "DEEP"}})})})}));
    ASSERT_TRUE(configured.has_value());

    const auto tree = build(
        *configured,
        {
            ModuleMetaData{
                           {},
                           {ModuleMetaData{ModelMetaData{{"IN_1"}, {}}},
                 ModuleMetaData{{}, {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}}}}
            }
    }
    );
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "holder/consumer", "IN_1");

    EXPECT_TRUE(request.providers.empty())
            << "`consumer` reached into `inner`, a container beside it rather than above it";
}

/**
 * A name the oracle answers is not carried up out of a nesting, and what publishes it inside
 * is recorded as out of reach.
 *
 *     root
 *       holder/
 *         producer  produces a value it calls `RAIN`
 *       consumer    reads `RAIN`, and gets the FORCING, not `holder/producer`
 *
 * Outside the nesting that name means the framework's driving data. A module inside taking it
 * for its own result cannot quietly change what it means for everyone above -- the nesting
 * would be substituting a computed value for a forcing, invisibly. So the read outside is
 * answered by the oracle, and what the consumer could not see is collected rather than
 * concluded from.
 */
TEST(Resolve_Test, AForcingsNameIsNotCarriedUpOutOfANesting) {
    const auto configured = parse(a_composition(
            {a_nesting("holder", {a_module("producer", {{"OUT_1", "RAIN"}})}),
             a_module("consumer", {{"IN_1", "RAIN"}})}));
    ASSERT_TRUE(configured.has_value());

    const auto tree = build(
        *configured,
        {
            ModuleMetaData{{}, {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}}},
            ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}
    }
    );
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{{"RAIN"}});
    const Request &request = request_for(requests, "consumer", "IN_1");

    ASSERT_EQ(request.providers.size(), 1u) << "`RAIN` came back with more than the forcing";
    EXPECT_TRUE(request.providers[0].from_the_oracle())
            << "`consumer` got `holder/producer` rather than the forcing, so `RAIN` was "
               "carried up out of the nesting";
    ASSERT_EQ(request.published_out_of_reach.size(), 1u)
            << "`holder/producer` publishes `RAIN` out of `consumer`'s reach, and was not "
               "collected as such";
    EXPECT_EQ(request.published_out_of_reach[0], "holder/producer");
}

/**
 * A path may name the value by the model's own name, after this level has renamed it.
 *
 * A bare request finds only what the configuration published; a path is already scoped to one
 * module, so the model's own name under it cannot collide with anything outside that module
 * -- and it is the name that survives the quantity being renamed.
 */
TEST(Resolve_Test, APathMayUseTheModelsOwnName) {
    const auto configured = parse(a_composition(
            {a_module("producer", {{"OUT_1", "RUNOFF"}}),
             a_module("by_own_name", {{"IN_1", "producer/OUT_1"}}),
             a_module("by_published", {{"IN_1", "producer/RUNOFF"}})}));
    ASSERT_TRUE(configured.has_value());

    const auto tree = build(
        *configured,
        {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}},
         ModuleMetaData{ModelMetaData{{"IN_1"}, {}}},
         ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}}
    );
    ASSERT_TRUE(tree.has_value());
    const auto requests = resolve_slots(*tree, Oracle{});

    const Request &own = request_for(requests, "by_own_name", "IN_1");
    ASSERT_EQ(own.providers.size(), 1u)
            << "a path naming the model's own name did not reach it after a rename";
    EXPECT_EQ(own.providers[0].producer, "producer");

    const Request &published = request_for(requests, "by_published", "IN_1");
    ASSERT_EQ(published.providers.size(), 1u);
    EXPECT_EQ(published.providers[0].producer, "producer");
}

/** A BARE request finds only what the configuration published, which keeps that namespace its own.
 */
TEST(Resolve_Test, AnUnqualifiedNameDoesNotFindTheModelsOwnName) {
    const auto configured = parse(a_composition(
            {a_module("producer", {{"OUT_1", "RUNOFF"}}),
             a_module("consumer", {{"IN_1", "OUT_1"}})}));
    ASSERT_TRUE(configured.has_value());

    const auto tree = build(
        *configured,
        {ModuleMetaData{ModelMetaData{{}, {"OUT_1"}}}, ModuleMetaData{ModelMetaData{{"IN_1"}, {}}}}
    );
    ASSERT_TRUE(tree.has_value());

    const auto requests = resolve_slots(*tree, Oracle{});
    const Request &request = request_for(requests, "consumer", "IN_1");

    EXPECT_TRUE(request.providers.empty())
            << "a model's own name leaked into the namespace the configuration controls, "
               "where it could contest a published identifier nobody connected it to";
}

