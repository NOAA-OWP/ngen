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
The grammar a compound identity is written in, as the string functions that write and read
one.

Two kinds of case, deliberately:

  - One pins the spelling against a literal. That spelling is a compatibility surface --
    state saved by an earlier run is found again by matching it -- so a case has to fail if
    it changes, which a round trip through the same pair of functions cannot do.

  - The rest build an identity with the calls a composer uses and read it back. Those run at
    several depths from one description.
*/

#ifndef NGEN_BMI_FORMULATION_IDENTITY_TEST_CPP
#define NGEN_BMI_FORMULATION_IDENTITY_TEST_CPP

#include "gtest/gtest.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "realizations/catchment/Bmi_Formulation.hpp"

using realization::Bmi_Formulation;

namespace {

/** One formulation to name: what the instance is called, and what runs there. */
using Named = std::pair<std::string, std::string>;

/** @p levels on @p feature, rooted and then appended to exactly as a composer does it. */
std::string built(const std::string &feature, const std::vector<Named> &levels) {
    std::string id = Bmi_Formulation::encode_compound_id(feature, levels.front().first,
                                                         levels.front().second);
    for (std::size_t i = 1; i < levels.size(); ++i) {
        id = Bmi_Formulation::nest_compound_id(id, levels[i].first, levels[i].second);
    }
    return id;
}

/** A root formulation plus @p nested below it, each named so a mix-up would show. */
std::vector<Named> levels_for(std::size_t nested) {
    std::vector<Named> levels{{"root-instance", "root_multi"}};
    for (std::size_t i = 1; i <= nested; ++i) {
        levels.emplace_back("instance-" + std::to_string(i), "model_" + std::to_string(i));
    }
    return levels;
}

} // namespace

/**
 * Test that an identifier composes and decomposes correctly.
 */
TEST(IdentityGrammar, TheSpellingAnIdentityIsWrittenIn) {
    const std::string literal = "cat-27@ensemble:outer_multi/1:inner_multi/0:deep_a";

    EXPECT_EQ(built("cat-27", {{"ensemble", "outer_multi"},
                               {"1", "inner_multi"},
                               {"0", "deep_a"}}), literal);

    const auto decoded = Bmi_Formulation::decode_compound_id(literal);
    EXPECT_EQ(decoded.feature, "cat-27");
    ASSERT_EQ(decoded.formulations.size(), 3u);
    EXPECT_EQ(decoded.formulations[0].name, "ensemble");
    EXPECT_EQ(decoded.formulations[0].model_type, "outer_multi");
    EXPECT_EQ(decoded.formulations[1].name, "1");
    EXPECT_EQ(decoded.formulations[1].model_type, "inner_multi");
    EXPECT_EQ(decoded.formulations[2].name, "0");
    EXPECT_EQ(decoded.formulations[2].model_type, "deep_a");
}

/** The same grammar at every depth, from one formulation to several. */
class IdentityGrammarAtDepth : public ::testing::TestWithParam<std::size_t> {};

/**
 * Test that an encoded identity decodes correctly at different levels of nesting.
 */
TEST_P(IdentityGrammarAtDepth, AnIdentityDecodesIntoThePathThatBuiltIt) {
    const std::vector<Named> levels = levels_for(GetParam());

    const auto decoded = Bmi_Formulation::decode_compound_id(built("cat-27", levels));

    EXPECT_EQ(decoded.feature, "cat-27");
    ASSERT_EQ(decoded.formulations.size(), levels.size());
    for (std::size_t i = 0; i < levels.size(); ++i) {
        EXPECT_EQ(decoded.formulations[i].name, levels[i].first) << "at position " << i;
        EXPECT_EQ(decoded.formulations[i].model_type, levels[i].second) << "at position " << i;
    }
}

INSTANTIATE_TEST_SUITE_P(NestedLevels, IdentityGrammarAtDepth,
                         ::testing::Values(0u, 1u, 2u, 3u));

/**
 * A segment carrying no type separator is a model type naming itself: `cfe` reads as `cfe:cfe`.
 *
 * A model type is always given; an instance name may be left out, and a module without one is
 * called by its model type.
 */
TEST(IdentityGrammar, ASegmentWithNoTypeSeparatorIsTheModelTypeNamingItself) {
    const auto decoded = Bmi_Formulation::decode_compound_id("cat-27@ensemble:outer/middle/0:leaf");

    ASSERT_EQ(decoded.formulations.size(), 3u);
    EXPECT_EQ(decoded.formulations[1].model_type, "middle")
        << "the half always present is the model type";
    EXPECT_EQ(decoded.formulations[1].name, "middle")
        << "with no instance name of its own, a module is called by its model type";
    EXPECT_EQ(decoded.formulations[2].name, "0") << "the one after it kept its position";
    EXPECT_EQ(decoded.formulations[2].model_type, "leaf");
}

/** With no feature separator the whole string reads as a formulation path. */
TEST(IdentityGrammar, AStringWithNoFeatureIsReadAsAllFormulation) {
    const auto decoded = Bmi_Formulation::decode_compound_id("ensemble:outer/0:leaf");

    EXPECT_EQ(decoded.feature, "");
    ASSERT_EQ(decoded.formulations.size(), 2u);
    EXPECT_EQ(decoded.formulations[0].name, "ensemble");
    EXPECT_EQ(decoded.formulations[1].name, "0");
}

/**
 * Each half of the grammar refuses the input that means the other was wanted.
 *
 * Rooting an identity on one that already exists would bury a feature inside a path, and
 * appending to something that is not an identity would leave a level hanging off nothing.
 * Neither is visible in the argument types, so each is refused where it is composed.
 */
TEST(IdentityGrammar, RootingAndAppendingRefuseEachOthersInput) {
    const std::string rooted = Bmi_Formulation::encode_compound_id("cat-27", "baseline", "cfe");

    EXPECT_THROW(Bmi_Formulation::encode_compound_id(rooted, "cfe-A", "cfe"), std::runtime_error)
        << "an identity was accepted where a feature belongs";
    EXPECT_THROW(Bmi_Formulation::nest_compound_id("cat-27", "cfe-A", "cfe"), std::runtime_error)
        << "a bare feature was accepted as something to append to";

    EXPECT_NO_THROW(Bmi_Formulation::nest_compound_id(rooted, "cfe-A", "cfe"));
    EXPECT_NO_THROW(Bmi_Formulation::encode_compound_id("cat-27", "baseline", "cfe"));
}

/**
 * A feature id is held only to the feature separator.
 *
 * The feature is everything before the first `@`, so a `/` or `:` inside one is carried
 * through untouched. An `@` is not: the feature would come back as the part before it, with
 * the rest read as levels of a path.
 */
TEST(IdentityGrammar, AFeatureIdIsHeldOnlyToTheFeatureSeparator) {
    EXPECT_THROW(Bmi_Formulation::encode_compound_id("cat@27", "baseline", "cfe"),
                 std::runtime_error)
        << "a feature id carrying the feature separator was accepted";

    const std::string features[] = {"cat-27", "cat-27/x", "cat-27:x"};
    for (const std::string &feature : features) {
        const std::string id = Bmi_Formulation::encode_compound_id(feature, "baseline", "cfe");
        EXPECT_EQ(Bmi_Formulation::decode_compound_id(id).feature, feature)
            << "a feature id did not survive the round trip: " << feature;
    }
}

/**
 * A path within a feature is joined and taken apart again by one pair of calls.
 *
 * unqualified takes off the whole scope rather than one level of it, which is what lets a
 * module be asked for a variable by the name it knows however deep the request came from.
 */
TEST(IdentityGrammar, QualifyingAPathAndTakingItApartAgain) {
    EXPECT_EQ(Bmi_Formulation::qualified("", "Q"), "Q") << "no scope leaves the name alone";
    EXPECT_EQ(Bmi_Formulation::qualified("ens", "Q"), "ens/Q");
    EXPECT_EQ(Bmi_Formulation::qualified("ens/cfe-A", "Q"), "ens/cfe-A/Q");

    EXPECT_EQ(Bmi_Formulation::unqualified("Q"), "Q") << "nothing to take off";
    EXPECT_EQ(Bmi_Formulation::unqualified("ens/Q"), "Q");
    EXPECT_EQ(Bmi_Formulation::unqualified("ens/cfe-A/Q"), "Q")
        << "the whole scope comes off, not just the first level of it";
}

#endif // NGEN_BMI_FORMULATION_IDENTITY_TEST_CPP
