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

Tests of the module configuration order checks and dependency resolution
semantics.
*/

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "realizations/config/order.hpp"

using realization::config::Fault;
using realization::config::multi::Binding;
using realization::config::multi::ModuleNode;
using realization::config::multi::ModuleTree;
using realization::config::multi::order;
using realization::config::multi::WithStep;

namespace {

/** A level holding @p names, in configured order, each running a model. */
ModuleTree holding(const std::vector<std::string> &names) {
    ModuleNode root;
    for (const std::string &name : names) {
        ModuleNode beneath;
        beneath.name = name;
        beneath.path = name;
        beneath.model.outputs = {"OUT"};
        root.children.push_back(std::move(beneath));
    }
    return ModuleTree{std::move(root)};
}

/** @p needed_by takes @p about from @p producer. */
Binding reads(const std::string &needed_by, const std::string &about,
              const std::string &producer) {
    return Binding{needed_by, "IN_1", about, producer};
}

/** @p tree, with @p needed_by's slot declared as taking the value from the start of the step. */
ModuleTree declaring(const ModuleTree &tree, const std::string &needed_by) {
    ModuleNode root = tree.root();
    for (ModuleNode &beneath : root.children)
        if (beneath.path == needed_by)
            beneath.filled_by["IN_1"].with = WithStep::last_step;
    return ModuleTree{std::move(root)};
}

}  // namespace

// ---------------------------------------------------------------------------
// Settling the order the modules run in
//
// The order is never chosen for a configuration. What these ask is which configurations are
// refused, and whether what the refusal says is something a reader can act on.
// ---------------------------------------------------------------------------

/** An order that satisfies every read stands, and nothing is asked of the configuration. */
TEST(Order_Test, AnOrderThatSatisfiesEveryReadStands) {
    const auto settled = order(
            holding({"producer", "consumer"}),
            {reads("consumer", "OUT", "producer")});

    ASSERT_TRUE(settled.has_value())
            << "an order that answers every read was refused: "
            << (settled.has_value() ? std::string{} : settled.error().rendered());
    EXPECT_EQ(settled->running, (std::vector<std::string>{"", "producer", "consumer"}))
            << "the run order was not the configuration's own, the root ahead of what it holds";
    EXPECT_TRUE(settled->lagged.empty())
            << "a read nothing declared was recorded as excused from the order";
}

/** A read of a module configured after it is refused, with both ways out named. */
TEST(Order_Test, AReadOfALaterModuleIsRefused) {
    const auto settled = order(
            holding({"consumer", "producer"}),
            {reads("consumer", "OUT", "producer")});

    ASSERT_FALSE(settled.has_value())
            << "a read of a module configured after it was accepted";
    EXPECT_EQ(settled.error().first().kind, Fault::a_read_runs_backwards);
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"consumer", "OUT", "producer"}))
            << "the refusal did not name the pair whose order has to change: "
            << settled.error().rendered();
}

/** A declaration excuses that read, and it binds no order. */
TEST(Order_Test, ADeclaredReadBindsNoOrder) {
    const auto settled = order(
            declaring(holding({"consumer", "producer"}), "consumer"),
            {reads("consumer", "OUT", "producer")});

    ASSERT_TRUE(settled.has_value()) << "a read the configuration declared was still refused";
    ASSERT_EQ(settled->lagged.size(), 1u);
    EXPECT_EQ(settled->lagged[0].consumer, "consumer");
}

/** A read answered by the oracle binds nothing: the forcing is answered before any module. */
TEST(Order_Test, AReadOfTheOracleBindsNoOrder) {
    const auto settled = order(
            holding({"consumer"}), {reads("consumer", "RAIN", "")});

    ASSERT_TRUE(settled.has_value())
            << "a read the forcing answers was ordered against something: "
            << (settled.has_value() ? std::string{} : settled.error().rendered());
    EXPECT_TRUE(settled->lagged.empty())
            << "a read the forcing answers was recorded as an excused edge, though there is "
               "no producer for it to have been excused from";
}

/**
 * A forcing read declared a step behind is refused, naming the variable and the module.
 *
 * The forcing is answered before any module runs, so there is no earlier step of it to take:
 * what `last_step` asks for is a value no module produced.
 */
TEST(Order_Test, AStartOfStepReadOfTheOracleIsRefused) {
    const auto settled = order(declaring(holding({"consumer"}), "consumer"),
                               {reads("consumer", "RAIN", "")});

    ASSERT_FALSE(settled.has_value())
            << "a `last_step` read of the forcing was allowed to settle";
    EXPECT_EQ(settled.error().first().kind, Fault::a_start_of_step_read_of_the_forcing);
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"RAIN", "consumer"}));
}

/**
 * A module reading its own output is named for that, even where a cycle runs through it too.
 *
 * The two are separate mistakes with separate repairs: breaking the cycle between the modules
 * leaves the self-read exactly as it was. A refusal that named only the cycle would send the
 * author away with half the work, and the self-read would surface on the next run instead.
 */
TEST(Order_Test, AModuleReadingItselfIsNamedEvenInsideACycle) {
    const auto settled = order(holding({"a", "b"}), {reads("a", "A_OUT", "a"),
                                                     reads("a", "B_OUT", "b"),
                                                     reads("b", "A_OUT", "a")});

    ASSERT_FALSE(settled.has_value());
    bool named_itself = false, named_the_cycle = false;
    for (const realization::config::Refusal &one : settled.error().all()) {
        if (one.kind == Fault::a_module_reads_its_own_output) named_itself = true;
        if (one.kind == Fault::reads_cannot_all_be_ordered
            || one.kind == Fault::reads_cannot_be_ordered_by_one_declaration) {
            named_the_cycle = true;
        }
    }
    EXPECT_TRUE(named_itself) << "the self-read was folded into the cycle and never named: "
                              << settled.error().rendered();
    EXPECT_TRUE(named_the_cycle) << "the cycle went unreported: " << settled.error().rendered();
}

/** A module reading what it produces itself is refused on its own terms. */
TEST(Order_Test, AModuleReadingItsOwnOutputIsRefused) {
    const auto settled = order(
            holding({"alone"}), {reads("alone", "OUT", "alone")});

    ASSERT_FALSE(settled.has_value());
    EXPECT_EQ(settled.error().first().kind, Fault::a_module_reads_its_own_output)
            << "a module reading itself was reported as an ordering problem between modules: "
            << settled.error().rendered();
    EXPECT_EQ(settled.error().first().tokens, (std::vector<std::string>{"alone", "OUT"}))
            << settled.error().rendered();
}

/**
 * Modules reading round to each other are refused as a loop, not as a bad order.
 *
 * Reordering only moves the refusal to the next read of the loop, so a refusal that said
 * "configure the producer first" would walk the reader round it. What has to happen instead
 * is that one read of the loop is declared, and the refusal says which ones would do.
 */
TEST(Order_Test, ReadsThatRunRoundAreRefusedAsALoop) {
    const auto settled = order(
            holding({"a", "b"}),
            {reads("b", "A_OUT", "a"), reads("a", "B_OUT", "b")});

    ASSERT_FALSE(settled.has_value());
    EXPECT_EQ(settled.error().first().kind, Fault::reads_cannot_all_be_ordered);
    // Both reads break the LOOP, but only one leaves an order that works: with 'a' configured
    // first, 'a' reading from 'b' is still a read of a module that has not run. Offering the
    // other would be advice that fails when followed.
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"'a' and 'b'", "'a' reading 'B_OUT'"}))
            << "the refusal did not name the group waiting on each other, or offered a "
               "declaration that breaks the loop and still leaves the order unsatisfiable: "
            << settled.error().rendered();
}

/** Declaring one read of a loop settles it, which is what the refusal asked for. */
TEST(Order_Test, DeclaringOneReadOfALoopSettlesIt) {
    const auto settled = order(
            declaring(holding({"a", "b"}), "a"),
            {reads("b", "A_OUT", "a"), reads("a", "B_OUT", "b")});

    ASSERT_TRUE(settled.has_value())
            << "doing what the loop refusal asked for did not settle it";
    EXPECT_EQ(settled->lagged.size(), 1u);
}

/** Ordering is counted over the whole tree, so a nesting does not excuse an inversion. */
TEST(Order_Test, ANestingDoesNotExcuseAnInversion) {
    ModuleNode root;
    ModuleNode consumer;
    consumer.name = "consumer";
    consumer.path = "consumer";
    root.children.push_back(std::move(consumer));
    ModuleNode holder;
    holder.name = "holder";
    holder.path = "holder";
    ModuleNode producer;
    producer.name = "producer";
    producer.path = "holder/producer";
    producer.model.outputs = {"OUT"};
    holder.children.push_back(std::move(producer));
    root.children.push_back(std::move(holder));

    const auto settled = order(
            ModuleTree{std::move(root)},
            {reads("consumer", "OUT", "holder/producer")});

    ASSERT_FALSE(settled.has_value())
            << "a module reading into a composition configured after it was accepted";
    EXPECT_EQ(settled.error().first().kind, Fault::a_read_runs_backwards);
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"consumer", "OUT", "holder/producer"}))
            << "the refusal did not name the module inside the nesting: "
            << settled.error().rendered();
}

/**
 * Where no single declaration settles it, the refusal says the order needs repairing too.
 *
 * Three modules round a loop, configured so that breaking the loop anywhere still leaves a
 * read of a module that has not run. Telling the reader to declare one read would be telling
 * them to do something that does not work.
 */
TEST(Order_Test, ALoopNoOneDeclarationSettlesSaysSo) {
    const auto settled = order(
            holding({"c", "b", "a"}),
            {reads("b", "A_OUT", "a"), reads("c", "B_OUT", "b"), reads("a", "C_OUT", "c")});

    ASSERT_FALSE(settled.has_value());
    EXPECT_EQ(settled.error().first().kind,
              Fault::reads_cannot_be_ordered_by_one_declaration);
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"'c', 'b' and 'a'", ""}))
            << "the group was named wrong, or a declaration was offered where none settles "
               "it: " << settled.error().rendered();
}

/**
 * A slot saying it takes the value from the start of the step binds no order.
 *
 * Said on the slot rather than by a stand-in on the level, and read off the tree rather than
 * handed in beside it -- so when the deprecated spelling goes, what carries it goes with it
 * and this keeps working.
 */
TEST(Order_Test, ASlotTakingTheStartOfTheStepBindsNoOrder) {
    ModuleNode root;
    ModuleNode consumer;
    consumer.name = "consumer";
    consumer.path = "consumer";
    consumer.model.inputs = {"IN_1"};
    consumer.filled_by["IN_1"].with = WithStep::last_step;
    root.children.push_back(std::move(consumer));
    ModuleNode producer;
    producer.name = "producer";
    producer.path = "producer";
    producer.model.outputs = {"OUT"};
    root.children.push_back(std::move(producer));

    const auto settled = order(
            ModuleTree{std::move(root)}, {reads("consumer", "OUT", "producer")});

    ASSERT_TRUE(settled.has_value())
            << "a read the slot itself declared was refused as though it had said nothing";
    ASSERT_EQ(settled->lagged.size(), 1u);
    EXPECT_EQ(settled->lagged[0].consumer, "consumer");
}


/**
 * Loops that share a module are ONE group, and no single declaration settles it.
 *
 * `{a<->b, b<->c}` is two cycles sharing `b`. Every member is mutually reachable, so breaking
 * one cycle leaves the other -- a refusal naming one of them would promise that settling it is
 * enough, and a reader following that gets a rebuild and a second refusal.
 */
TEST(Order_Test, LoopsSharingAModuleAreOneGroup) {
    const auto settled = order(
            holding({"a", "b", "c"}),
            {reads("b", "A_OUT", "a"), reads("a", "B_OUT", "b"),
             reads("c", "B_OUT_2", "b"), reads("b", "C_OUT", "c")});

    ASSERT_FALSE(settled.has_value());
    const std::string said = settled.error().rendered();
    EXPECT_EQ(settled.error().first().kind,
              Fault::reads_cannot_be_ordered_by_one_declaration)
            << "one declaration was offered for a group two cycles deep: " << said;
    EXPECT_EQ(settled.error().first().tokens,
              (std::vector<std::string>{"'a', 'b' and 'c'", ""}))
            << "the group was reported as less than all of it: " << said;
}

/**
 * Two loops that share nothing are each offered the declaration that settles it.
 *
 * `{a<->b}` and `{c<->d}` are two groups with no module in common, and declaring one read in
 * each settles both -- the configured order needs no repair at all.
 *
 * Each candidate is tried against its OWN group's reads. Tried against every read in the
 * configuration instead, the other group goes on circling whatever is removed here, so no
 * candidate survives and both groups are told to repair a `modules` order that was never the
 * problem.
 */
TEST(Order_Test, TwoLoopsSharingNothingAreEachOfferedTheirOwnRemedy) {
    const auto settled = order(
            holding({"a", "b", "c", "d"}),
            {reads("b", "A_OUT", "a"), reads("a", "B_OUT", "b"),
             reads("d", "C_OUT", "c"), reads("c", "D_OUT", "d")});

    ASSERT_FALSE(settled.has_value());
    const std::string said = settled.error().rendered();
    for (const realization::config::Refusal &one : settled.error().all())
        EXPECT_EQ(one.kind, Fault::reads_cannot_all_be_ordered)
                << "a group that one declaration settles was reported as needing the "
                   "`modules` order repaired: " << said;
    ASSERT_EQ(settled.error().all().size(), 2u) << said;
    EXPECT_EQ(settled.error().all()[0].tokens,
              (std::vector<std::string>{"'a' and 'b'", "'a' reading 'B_OUT'"}))
            << "the first group was not offered the declaration that settles it: " << said;
    EXPECT_EQ(settled.error().all()[1].tokens,
              (std::vector<std::string>{"'c' and 'd'", "'c' reading 'D_OUT'"}))
            << "the second group was not offered the declaration that settles it: " << said;
}

/**
 * Which group is reported does not depend on the order the modules were written in.
 *
 * Finding one cycle by walking took whichever the edge order reached first, so a modeller was
 * offered a particular read to lag in one writing of their file and not another -- list
 * position choosing the question rather than the answer.
 */
TEST(Order_Test, TheGroupReportedDoesNotMoveWithTheConfiguredOrder) {
    const std::vector<Binding> same_reads = {reads("b", "A_OUT", "a"), reads("a", "B_OUT", "b"),
                                             reads("c", "B_OUT_2", "b"),
                                             reads("b", "C_OUT", "c")};
    const auto one_way = order(holding({"a", "b", "c"}), same_reads);
    // The same reads, with the modules written in another order and the reads listed backwards.
    std::vector<Binding> reversed(same_reads.rbegin(), same_reads.rend());
    const auto other_way =
            order(holding({"c", "b", "a"}), reversed);

    ASSERT_FALSE(one_way.has_value());
    ASSERT_FALSE(other_way.has_value());
    EXPECT_EQ(one_way.error().first().kind, other_way.error().first().kind)
            << "the same reads were refused by different rules depending on how they were "
               "written:\n  " << one_way.error().rendered() << "\n  "
            << other_way.error().rendered();
    // The same one group both times, holding the same three modules. Only the order they are
    // listed in differs, and that follows the configured order rather than the order the
    // reads were written in.
    EXPECT_EQ(one_way.error().size(), other_way.error().size())
            << "the modules were split into a different number of groups depending on how "
               "the reads were written";
    EXPECT_EQ(one_way.error().first().tokens,
              (std::vector<std::string>{"'a', 'b' and 'c'", ""}))
            << one_way.error().rendered();
    EXPECT_EQ(other_way.error().first().tokens,
              (std::vector<std::string>{"'c', 'b' and 'a'", ""}))
            << other_way.error().rendered();
}

/**
 * A configuration holding both a group and an ordinary backwards read hears about both.
 *
 * Reported together rather than one at a time: writing what a refusal asks for and getting a
 * second refusal about something the first had already seen is a rebuild spent learning
 * nothing.
 */
TEST(Order_Test, AGroupAndABackwardsReadAreBothReported) {
    const auto settled = order(
            holding({"a", "b", "early", "late"}),
            {reads("b", "A_OUT", "a"), reads("a", "B_OUT", "b"),
             // Nothing to do with the group: 'early' reads a module configured after it.
             reads("early", "LATE_OUT", "late")});

    ASSERT_FALSE(settled.has_value());
    const std::string said = settled.error().rendered();
    ASSERT_EQ(settled.error().all().size(), 2u) << said;
    EXPECT_EQ(settled.error().all()[0].kind, Fault::reads_cannot_all_be_ordered);
    EXPECT_EQ(settled.error().all()[0].tokens,
              (std::vector<std::string>{"'a' and 'b'", "'a' reading 'B_OUT'"}))
            << "the group went unreported: " << said;
    EXPECT_EQ(settled.error().all()[1].kind, Fault::a_read_runs_backwards);
    EXPECT_EQ(settled.error().all()[1].tokens,
              (std::vector<std::string>{"early", "LATE_OUT", "late"}))
            << "a backwards read outside the group went unreported, so repairing the group "
               "would buy a second refusal: " << said;
}
