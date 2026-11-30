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
Tests of which writer a contribution reaches, and of what is refused before a run starts.
*/

#include <gtest/gtest.h>

#include <filesystem>
#include <system_error>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "PerRunoffNexusOutputMgr.hpp"

namespace fs = std::filesystem;
using utils::FormulationStepOutput;
using utils::NexusOutputsMgr;
using utils::PerRunoffNexusOutputMgr;
using utils::time_marker;

namespace {

    /**
     * A directory of its own, removed when the test that made it ends.
     *
     * Removed by the destructor rather than at the next test's start, so a failed assertion
     * -- which returns from the test -- still leaves nothing behind.
     */
    class TempDir {
      public:
        TempDir() : path_(fs::temp_directory_path() /
                          ("ngen_per_runoff_nexus_test_" + std::to_string(++made()))) {
            fs::remove_all(path_);
            fs::create_directories(path_);
        }

        ~TempDir() {
            std::error_code ignored;  // nothing useful to do about it while unwinding
            fs::remove_all(path_, ignored);
        }

        TempDir(const TempDir &) = delete;
        TempDir &operator=(const TempDir &) = delete;

        operator const fs::path &() const { return path_; }
        std::string string() const { return path_.string(); }

        /** A member, because ADL would not find fs::operator/ for a type outside fs. */
        fs::path operator/(const std::string &child) const { return path_ / child; }

      private:
        /** Numbers the directories apart, so two tests never share one. */
        static int &made() {
            static int n = 0;
            return n;
        }

        fs::path path_;
    };

    /**
     * A backing manager that records what it was driven with instead of writing anything.
     *
     * Stands in for the CSV and NetCDF managers, which this type composes without knowing
     * what either of them does with what it is given -- so what is worth checking is where
     * each entry went and that every writer was driven, not what landed on disk.
     */
    struct Recording : public NexusOutputsMgr {
        explicit Recording(std::string root) : root(std::move(root)) {}

        /** The step output a caller receives; it hands entries back to the manager. */
        struct Step : public FormulationStepOutput {
            explicit Step(Recording &into) : into(into) {}
            void receive_data_entry(const std::string &nexus_id, const double flow) override {
                into.received.emplace_back(nexus_id, flow);
            }
            Recording &into;
        };

        std::unique_ptr<FormulationStepOutput> prepare_for_step(
                const std::optional<std::string> &formulation_id, const time_marker &) override {
            prepared.push_back(formulation_id.value_or(default_formulation_id()));
            return std::make_unique<Step>(*this);
        }

        void receive_data_entry(const std::string &, const std::string &nexus_id,
                                const time_marker &, const double flow) override {
            received.emplace_back(nexus_id, flow);
        }

        void close() override { closed = true; }
        void commit_writes() override { ++commits; }
        bool is_closed() override { return closed; }

        std::string root;
        std::vector<std::string> prepared;
        std::vector<std::pair<std::string, double>> received;
        bool closed = false;
        int commits = 0;
    };

    /** Builds a @ref Recording per root asked for, and keeps each so a case can read it. */
    struct Backings {
        PerRunoffNexusOutputMgr::Backing builder() {
            return [this](const std::string &root) -> std::shared_ptr<NexusOutputsMgr> {
                auto made = std::make_shared<Recording>(root);
                order.push_back(made);
                return made;
            };
        }

        /** The one built for @p root, or null where nothing was built there. */
        Recording *at_root(const std::string &root) const {
            for (const auto &one : order) {
                if (one->root == root) return one.get();
            }
            return nullptr;
        }

        std::vector<std::shared_ptr<Recording>> order;
    };

    const time_marker a_step{0, 0, "2020-01-01 00:00:00"};

}  // namespace

/**
 * One backing manager per routed runoff, each rooted at a directory named for that runoff.
 *
 * The directories are made here rather than left to a backing manager, because a manager that
 * opens a file on construction would fail on a path that does not exist yet.
 */
TEST(PerRunoffNexusOutputMgr_Test, EachRunoffGetsItsOwnWriterUnderItsOwnDirectory)
{
    const TempDir root;
    Backings built;
    PerRunoffNexusOutputMgr mgr({"cfe-A/Q_OUT", "cfe-B/Q_OUT"}, root.string(), built.builder(),
                                false);

    ASSERT_EQ(built.order.size(), 2u) << "a writer was shared between two routed runoffs";
    EXPECT_TRUE(fs::is_directory(root / "cfe-A" / "Q_OUT"));
    EXPECT_TRUE(fs::is_directory(root / "cfe-B" / "Q_OUT"));
    EXPECT_NE(built.at_root((root / "cfe-A" / "Q_OUT").string()), nullptr)
            << "a writer was not rooted at the directory named for its runoff";
    EXPECT_NE(built.at_root((root / "cfe-B" / "Q_OUT").string()), nullptr);
}

/** An entry reaches the writer for the runoff it names, and no other. */
TEST(PerRunoffNexusOutputMgr_Test, AnEntryGoesOnlyToTheWriterForItsRunoff)
{
    const TempDir root;
    Backings built;
    PerRunoffNexusOutputMgr mgr({"cfe-A/Q_OUT", "cfe-B/Q_OUT"}, root.string(), built.builder(),
                                false);

    auto step = mgr.prepare_for_step("cfe-A/Q_OUT", a_step);
    step->receive_data_entry("nex-1", 3.5);

    Recording *const a = built.at_root((root / "cfe-A" / "Q_OUT").string());
    Recording *const b = built.at_root((root / "cfe-B" / "Q_OUT").string());
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_EQ(a->received.size(), 1u);
    EXPECT_EQ(a->received[0].first, "nex-1");
    EXPECT_DOUBLE_EQ(a->received[0].second, 3.5);
    EXPECT_TRUE(b->received.empty()) << "one runoff's flow was written to another's output";
}

/**
 * A backing manager is driven as the only output of a single-formulation run.
 *
 * Its root already says which runoff it writes, so it is never handed the name -- every
 * backing manager would otherwise have to learn to do something with one.
 */
TEST(PerRunoffNexusOutputMgr_Test, ABackingManagerIsNotToldWhichRunoffItWrites)
{
    const TempDir root;
    Backings built;
    PerRunoffNexusOutputMgr mgr({"cfe-A/Q_OUT"}, root.string(), built.builder(), false);

    mgr.prepare_for_step("cfe-A/Q_OUT", a_step);

    Recording *const a = built.at_root((root / "cfe-A" / "Q_OUT").string());
    ASSERT_NE(a, nullptr);
    ASSERT_EQ(a->prepared.size(), 1u);
    EXPECT_EQ(a->prepared[0], "default")
            << "the runoff name was passed down to a manager that has no use for it";
}

/**
 * A run holding both an ensemble and a single model writes the unnamed one at the root.
 *
 * One catchment realized as several formulations and another as one answer at the same
 * nexuses, and the second answers under no name -- so the unnamed writer is built although
 * nothing named it, and it writes where a single-formulation run always wrote.
 */
TEST(PerRunoffNexusOutputMgr_Test, TheUnnamedFormulationWritesAtTheRoot)
{
    const TempDir root;
    Backings built;
    PerRunoffNexusOutputMgr mgr({"cfe-A/Q_OUT"}, root.string(), built.builder(), true);
    ASSERT_EQ(built.order.size(), 2u) << "the unnamed writer was not built with the named one";

    NexusOutputsMgr &base = mgr;
    auto step = base.prepare_for_step(a_step);
    step->receive_data_entry("nex-1", 1.25);

    Recording *const unnamed = built.at_root(root.string());
    ASSERT_NE(unnamed, nullptr) << "the unnamed formulation was not written at the output root";
    ASSERT_EQ(unnamed->received.size(), 1u);
    EXPECT_DOUBLE_EQ(unnamed->received[0].second, 1.25);
    EXPECT_TRUE(built.at_root((root / "cfe-A" / "Q_OUT").string())->received.empty())
            << "the unnamed formulation's flow was written into a named runoff's output";
}

/**
 * Where nothing is registered under no name, no writer is built at the output root.
 *
 * An empty file should indicate "no runnoff reached here", no file is "no runoff was asked for".
 */
TEST(PerRunoffNexusOutputMgr_Test, NothingUnnamedLeavesNoWriterAtTheRoot)
{
    const TempDir root;
    Backings built;
    PerRunoffNexusOutputMgr mgr({"cfe-A/Q_OUT", "cfe-B/Q_OUT"}, root.string(), built.builder(),
                                false);

    ASSERT_EQ(built.order.size(), 2u)
            << "a writer was built for a name nothing in this run answers under";
    EXPECT_EQ(built.at_root(root.string()), nullptr)
            << "a writer was rooted where a run of one formulation writes, so this run would "
               "leave an empty output file implying no runoff reached here";
    EXPECT_NE(built.at_root((root / "cfe-A" / "Q_OUT").string()), nullptr)
            << "a named runoff lost its own writer along with the unnamed one";
    EXPECT_NE(built.at_root((root / "cfe-B" / "Q_OUT").string()), nullptr);
}

/**
 * A step nothing was contributed for reaches every runoff this run writes.
 *
 * A nexus with no contributing catchments answers zero and still owes its row, and the layer
 * writing it has no formulation to name, so it asks under the default id. A run routing only
 * named runoffs holds no writer under that id, and each runoff's file owes the row just the
 * same: rows that skip a step put every later step of that file in the wrong place.
 */
TEST(PerRunoffNexusOutputMgr_Test, AStepNothingWasContributedForReachesEveryRunoff)
{
    const TempDir root;
    Backings built;
    PerRunoffNexusOutputMgr mgr({"cfe-A/Q_OUT", "cfe-B/Q_OUT"}, root.string(), built.builder(),
                                false);

    // What the surface layer does for a nexus nothing was contributed for.
    auto step = mgr.prepare_for_step(std::nullopt, a_step);
    step->receive_data_entry("nex-1", 0.0);

    Recording *const a = built.at_root((root / "cfe-A" / "Q_OUT").string());
    Recording *const b = built.at_root((root / "cfe-B" / "Q_OUT").string());
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_EQ(a->received.size(), 1u)
            << "a runoff's output is missing the row for a step nothing was contributed for";
    ASSERT_EQ(b->received.size(), 1u)
            << "only one runoff's output got the row for a step nothing was contributed for";
    EXPECT_EQ(a->received[0].first, "nex-1");
    EXPECT_DOUBLE_EQ(a->received[0].second, 0.0);
    EXPECT_EQ(b->received[0].first, "nex-1");
    EXPECT_DOUBLE_EQ(b->received[0].second, 0.0);
}

/**
 * A runoff nothing registered is refused rather than written somewhere.
 *
 * Reaching output under a name no formulation registered means the two resolutions
 * disagree -- an output written to by nothing, or a contribution with nowhere to go -- and a
 * run that finishes either way says nothing about which.
 */
TEST(PerRunoffNexusOutputMgr_Test, AnUnregisteredRunoffIsRefused)
{
    const TempDir root;
    Backings built;
    PerRunoffNexusOutputMgr mgr({"cfe-A/Q_OUT"}, root.string(), built.builder(), false);

    EXPECT_THROW(mgr.prepare_for_step("cfe-C/Q_OUT", a_step), std::out_of_range);
}

/** Naming no runoff at all is refused: a run with one has no use for this. */
TEST(PerRunoffNexusOutputMgr_Test, NamingNoRunoffIsRefused)
{
    const TempDir root;
    Backings built;

    EXPECT_THROW(PerRunoffNexusOutputMgr({}, root.string(), built.builder(), true),
                 std::invalid_argument);
}

/** Closing and committing reach every writer, not whichever was asked for last. */
TEST(PerRunoffNexusOutputMgr_Test, ClosingAndCommittingReachEveryWriter)
{
    const TempDir root;
    Backings built;
    PerRunoffNexusOutputMgr mgr({"cfe-A/Q_OUT", "cfe-B/Q_OUT"}, root.string(), built.builder(),
                                true);

    mgr.commit_writes();
    for (const auto &one : built.order) EXPECT_EQ(one->commits, 1) << "a writer was not committed";

    EXPECT_FALSE(mgr.is_closed());
    mgr.close();
    EXPECT_TRUE(mgr.is_closed());
    for (const auto &one : built.order) EXPECT_TRUE(one->closed) << "a writer was left open";
}

/** One writer still open means not closed: closed is a claim about every one of them. */
TEST(PerRunoffNexusOutputMgr_Test, OneWriterStillOpenMeansNotClosed)
{
    const TempDir root;
    Backings built;
    PerRunoffNexusOutputMgr mgr({"cfe-A/Q_OUT", "cfe-B/Q_OUT"}, root.string(), built.builder(),
                                true);

    // Two named, and the unnamed one this run states it has. Closing one of three is not
    // closing them all.
    ASSERT_EQ(built.order.size(), 3u);
    built.order[0]->close();

    EXPECT_FALSE(mgr.is_closed()) << "one writer was still open, but it reported itself closed";
}
