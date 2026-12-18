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

Test the arbitration rules of a composition's configuration and name resolution.
*/

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "realizations/config/bind.hpp"

using realization::config::Fault;
using realization::config::multi::bind;
using realization::config::multi::Bound;
using realization::config::multi::Candidate;
using realization::config::multi::Request;

namespace {

/** One slot, with the providers a collector would have found for it. */
Request asking(const std::string &needed_by, const std::string &slot, const std::string &from,
               std::vector<Candidate> providers) {
    Request request;
    request.needed_by = needed_by;
    request.slot = slot;
    request.from = from;
    request.providers = std::move(providers);
    return request;
}

/** The same, for a slot whose identifier named a path instead of a bare name. */
Request naming(const std::string &needed_by, const std::string &slot, const std::string &path,
               std::vector<Candidate> providers) {
    Request request = asking(needed_by, slot, path, std::move(providers));
    request.by_path = true;
    return request;
}

}  // namespace

// ---------------------------------------------------------------------------
// Settling what fills each slot
//
// The arbiter is asked directly, with providers written out rather than collected from a
// tree. Every rule about which of them wins is a rule about this list, so stating the list
// is stating the case -- and a rule can be asked about a shape no configuration here has to
// be built to produce.
// ---------------------------------------------------------------------------

/**
 * A module publishing a forcing's name answers in its place, the nearer offer winning.
 *
 * The oracle sits further out than every level, so a module of the consumer's own level is
 * nearer
 * and takes the name. What makes an oracle answer a refusal -- the same name published where
 * this read cannot reach it -- is stated here and does not apply, because a module answered.
 */
TEST(Bind_Test, AModulePublishingAForcingsNameAnswersInItsPlace) {
    Request request = asking("consumer", "IN_1", "RAIN", {{"producer", 0}, {"", 1}});
    request.published_out_of_reach = {"holder/producer"};

    const auto settled = bind({request});

    ASSERT_TRUE(settled.has_value())
            << "a module offering a forcing's name was refused: "
            << (settled.has_value() ? std::string{} : settled.error().rendered());
    ASSERT_EQ(settled->bindings.size(), 1u);
    EXPECT_EQ(settled->bindings[0].producer, "producer")
            << "the forcing filled the slot where a module of `consumer`'s own level offers "
               "the name";
}

/** The nearest offer answers, which is what lets a name be used without saying where from. */
TEST(Bind_Test, TheNearestOfferAnswers) {
    const auto settled = bind({asking("consumer", "IN_1", "SHARED",
                                      {{"near", 0}, {"far", 1}})});

    ASSERT_TRUE(settled.has_value())
            << "the nearest provider did not simply fill the slot: "
            << (settled.has_value() ? std::string{} : settled.error().rendered());
    ASSERT_EQ(settled->bindings.size(), 1u);
    EXPECT_EQ(settled->bindings[0].producer, "near");
}

/** A slot nothing offers is refused, naming the module, the name and the slot. */
TEST(Bind_Test, AReadNothingOffersIsRefused) {
    const auto settled = bind({asking("consumer", "IN_1", "ABSENT", {})});

    ASSERT_FALSE(settled.has_value());
    EXPECT_EQ(settled.error().first().kind, Fault::nothing_offers_the_name);
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"ABSENT", "consumer", "IN_1"}));
}

/**
 * A path reaching two things where it points is refused, not answered from further out.
 *
 * The same path spelled against an outer level may reach something else entirely. A read that
 * said where to look and was ambiguous there has to be told so, or it binds somewhere it never
 * named and runs.
 */
TEST(Bind_Test, APathThatReachesTwoThingsWhereItPointsIsRefused) {
    const auto settled = bind(
            {naming("consumer", "IN_1", "member/OUT_1",
                    {{"member/a", 0}, {"member/b", 0},
                     {"elsewhere/member/c", 1}})});

    ASSERT_FALSE(settled.has_value())
            << "a path reaching two modules bound to one of them without saying which";
    EXPECT_EQ(settled.error().first().kind, Fault::the_nearest_offer_of_the_name_is_contested);
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"member/OUT_1", "consumer", "IN_1",
                                        "'member/a', 'member/b'"}))
            << "the refusal did not name the two the path reached, or named the one further "
               "out as well: "
            << settled.error().rendered();
}

/** A path is read against the nearest level it resolves against, as a bare name is. */
TEST(Bind_Test, APathIsAnsweredByTheNearestLevelItResolvesAgainst) {
    const auto settled = bind(
            {naming("consumer", "IN_1", "member/OUT_1",
                    {{"member/near", 0}, {"elsewhere/member/far", 1}})});

    ASSERT_TRUE(settled.has_value())
            << "a path resolving at two levels was not settled by the nearer one: "
            << (settled.has_value() ? std::string{} : settled.error().rendered());
    ASSERT_EQ(settled->bindings.size(), 1u);
    EXPECT_EQ(settled->bindings[0].producer, "member/near");
}

/**
 * A name offered twice at the nearest level that offers it is refused, whatever lies further out.
 *
 * The alternative -- passing over the contest and letting the next level out answer -- binds
 * the read to something it did not name. Worse, it makes the answer depend on what else is
 * configured beside it: a level offering the name once fills with it, and the moment
 * a second module there publishes the same name, every read of that name starts taking an
 * OUTER value instead. The numbers move and nothing refuses.
 *
 * So the outer offer is stated here and does not rescue it. This is the same rule a path is
 * answered by, and the same rule a parameter's source is answered by.
 */
TEST(Bind_Test, ANameContestedAtTheNearestLevelIsRefusedThoughSomethingFurtherOutOffersIt) {
    const auto settled = bind({asking("consumer", "IN_1", "SHARED",
                                      {{"a", 0}, {"b", 0},
                                       {"further", 1}})});

    ASSERT_FALSE(settled.has_value())
            << "a name offered twice at the nearest level bound to one of the two, and the "
               "offer further out does not make that choice any more stated";
    EXPECT_EQ(settled.error().first().kind, Fault::the_nearest_offer_of_the_name_is_contested);
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"SHARED", "consumer", "IN_1", "'a', 'b'"}))
            << "the refusal did not name what contested it: " << settled.error().rendered();
}

/** Contested further out as well changes nothing: the nearest contest is what is reported. */
TEST(Bind_Test, ANameContestedEverywhereIsRefused) {
    const auto settled = bind({asking("consumer", "IN_1", "SHARED",
                                      {{"a", 0}, {"b", 0},
                                       {"c", 1}, {"d", 1}})});

    ASSERT_FALSE(settled.has_value());
    EXPECT_EQ(settled.error().first().kind, Fault::the_nearest_offer_of_the_name_is_contested);
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"SHARED", "consumer", "IN_1", "'a', 'b'"}))
            << "the refusal named what contested it further out, not nearest: "
            << settled.error().rendered();
}

/**
 * A contest OUTSIDE the nearest level is not a contest, and the nearest offer still fills.
 *
 * Nothing further out is consulted once the nearest level answers, so two modules sharing a
 * name out there is the ordinary case of one name meaning different things at different
 * levels. Only a contest at the distance that actually answers can refuse.
 */
TEST(Bind_Test, ANameContestedOnlyFurtherOutIsNotRefused) {
    const auto settled = bind({asking("consumer", "IN_1", "SHARED",
                                      {{"near", 0}, {"a", 1}, {"b", 1}})});

    ASSERT_TRUE(settled.has_value())
            << "a contest at a level nothing consults refused the configuration: "
            << (settled.has_value() ? std::string{} : settled.error().rendered());
    ASSERT_EQ(settled->bindings.size(), 1u);
    EXPECT_EQ(settled->bindings[0].producer, "near");
}

/**
 * A contest at the nearest level is refused though the forcing offers the name outside it.
 *
 * The forcing is a provider further out like any other, so it does not rescue a contested
 * level. The fault raised says so: it names the two modules that contested, not the forcing.
 */
TEST(Bind_Test, AContestedLevelIsNotLeftToTheOracle) {
    const auto settled = bind({asking("consumer", "IN_1", "RAIN",
                                      {{"a", 0}, {"b", 0}, {"", 1}})});

    ASSERT_FALSE(settled.has_value())
            << "the forcing outside a contested level was allowed to settle it";
    EXPECT_EQ(settled.error().first().kind, Fault::the_nearest_offer_of_the_name_is_contested)
            << "the contest was reported as something about the forcing: "
            << settled.error().rendered();
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"RAIN", "consumer", "IN_1", "'a', 'b'"}))
            << settled.error().rendered();
}

/** The oracle answers an uncontested read without comment, being a provider like any other. */
TEST(Bind_Test, TheOracleAnswersAnUncontestedReadPlainly) {
    const auto settled = bind({asking("consumer", "IN_1", "RAIN", {{"", 1}})});

    ASSERT_TRUE(settled.has_value())
            << "the oracle answering alone was treated as something to refuse: "
            << (settled.has_value() ? std::string{} : settled.error().rendered());
    ASSERT_EQ(settled->bindings.size(), 1u);
    EXPECT_TRUE(settled->bindings[0].from_the_oracle())
            << "something other than the forcing filled a slot only the forcing offers";
}

/**
 * The oracle answering a name a module publishes out of reach is refused.
 *
 * The read gets driving data while a model elsewhere computes something under that very name.
 * Nothing in the configuration says which was meant, so the substitution happens silently --
 * the one thing a resolution must not do.
 */
TEST(Bind_Test, TheOracleAnsweringAPublishedNameIsRefused) {
    Request request = asking("consumer", "IN_1", "RAIN", {{"", 1}});
    request.published_out_of_reach = {"holder/producer"};

    const auto settled = bind({request});

    ASSERT_FALSE(settled.has_value());
    EXPECT_EQ(settled.error().first().kind,
              Fault::the_oracle_answers_a_name_a_module_publishes);
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"RAIN", "consumer", "IN_1", "'holder/producer'"}))
            << "the refusal did not carry what publishes the name out of reach: "
            << settled.error().rendered();
}

