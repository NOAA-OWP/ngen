#include "gtest/gtest.h"

#include "HY_PointHydroNexus.hpp"
#include "HY_HydroLocation.hpp"
#include "HY_IndirectPosition.hpp"

#include <vector>
#include <memory>
using namespace hy_features::hydrolocation;

/** A formulation path is interned once; a case names one by the id its path was given. */
static const ngen::FormulationNameRegistry::Id LEFT   = ngen::FormulationNameRegistry::register_name("members/left:cfe");
static const ngen::FormulationNameRegistry::Id RIGHT  = ngen::FormulationNameRegistry::register_name("members/right:cfe");
static const ngen::FormulationNameRegistry::Id ABSENT = ngen::FormulationNameRegistry::register_name("members/absent:cfe");

class Nexus_Test : public ::testing::Test {

protected:

    Nexus_Test()
    {

    }

    ~Nexus_Test() override {

    }

    void SetUp() override;

    void TearDown() override;

    std::string abridged_json_file;
    std::string complete_json_file;
    std::string id_map_json_file;

};

void Nexus_Test::SetUp() {


}

void Nexus_Test::TearDown() {

}

//! Test that a HY_Hydrolocation can be created.
TEST_F(Nexus_Test, TestInit0)
{
    point_t point(50,30);                                                   //!< Test data location
    //HY_HydroLocationType type(HY_HydroLocationType::undefined);    //!< Test data type
    //HY_IndirectPosition pos;
    //std::shared_ptr<HY_HydroLocation>location = std::make_shared<HY_HydroLocation>(point, type, pos);
    std::vector<std::string> contrib = {"cat-1"};
    //HY_PointHydroNexus("nex-0", location, std::vector<string>(), contrib);
    HY_PointHydroNexus("nex-0", contrib);
    ASSERT_TRUE( true );
}

//! flush() releases the per-timestep flow state a nexus accumulates.
TEST_F(Nexus_Test, FlushReleasesAccumulatedFlowState)
{
    std::vector<std::string> receiving = {"cat-down"};
    std::vector<std::string> contributing = {"cat-up"};
    HY_PointHydroNexus nexus("nex-0", receiving, contributing);

    nexus.add_upstream_flow(10.0, "cat-up", 0);
    nexus.add_upstream_flow(5.0, "cat-up", 1);
    ASSERT_EQ(nexus.inspect_upstream_flows(0).second, 1);
    ASSERT_DOUBLE_EQ(nexus.inspect_upstream_flows(0).first, 10.0);
    ASSERT_EQ(nexus.inspect_upstream_flows(1).second, 1);

    nexus.flush(); // clear_completed defaults to false

    // All accumulated per-timestep flow state is released.
    EXPECT_EQ(nexus.inspect_upstream_flows(0).second, 0);
    EXPECT_DOUBLE_EQ(nexus.inspect_upstream_flows(0).first, 0.0);
    EXPECT_EQ(nexus.inspect_upstream_flows(1).second, 0);
    EXPECT_EQ(nexus.inspect_downstream_requests(0).second, 0);
}

//! clear_completed controls whether flush() also forgets which timesteps were
//! fully consumed (and are therefore locked against further operations).
TEST_F(Nexus_Test, FlushClearCompletedControlsCompletedTimestepTracking)
{
    // Build a nexus whose timestep 0 has been fully consumed. A timestep is
    // marked "completed" only when downstream requests sum to 100%, which needs
    // more than one partial request (a single 100% request does not complete it).
    auto build_completed_nexus = []() {
        std::vector<std::string> receiving = {"cat-a", "cat-b"};
        std::vector<std::string> contributing = {"cat-up"};
        auto n = std::make_unique<HY_PointHydroNexus>("nex-0", receiving, contributing);
        n->add_upstream_flow(10.0, "cat-up", 0);
        n->get_downstream_flow("cat-a", 0, 60.0);
        n->get_downstream_flow("cat-b", 0, 40.0); // total 100% -> timestep 0 completed
        return n;
    };

    // Sanity: a completed timestep rejects further upstream flow.
    {
        auto n = build_completed_nexus();
        EXPECT_ANY_THROW(n->add_upstream_flow(1.0, "cat-up", 0));
    }

    // flush(false) keeps the completed record: timestep 0 stays locked.
    {
        auto n = build_completed_nexus();
        n->flush(false);
        EXPECT_ANY_THROW(n->add_upstream_flow(1.0, "cat-up", 0));
    }

    // flush(true) clears the completed record: timestep 0 is usable again.
    {
        auto n = build_completed_nexus();
        n->flush(true);
        EXPECT_NO_THROW(n->add_upstream_flow(1.0, "cat-up", 0));
        EXPECT_EQ(n->inspect_upstream_flows(0).second, 1);
    }
}

//! Contributions in one formulation are summed across the catchments draining into the nexus,
TEST_F(Nexus_Test, AFormulationSumsTheCatchmentsContributingToIt)
{
    std::vector<std::string> receiving = {"cat-down"};
    std::vector<std::string> contributing = {"cat-a", "cat-b"};
    HY_PointHydroNexus nexus("nex-0", receiving, contributing);

    nexus.add_upstream_flow(3.0, "cat-a", 0, LEFT);
    nexus.add_upstream_flow(4.0, "cat-b", 0, LEFT);

    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-down", 0, 100.0, LEFT), 7.0);
}

//! Formulations are kept apart: two formulations answering for the same water reach the nexus as
//! two hydrographs, not as their total.
TEST_F(Nexus_Test, FormulationsAreNotSummedIntoEachOther)
{
    std::vector<std::string> receiving = {"cat-down"};
    std::vector<std::string> contributing = {"cat-a", "cat-b"};
    HY_PointHydroNexus nexus("nex-0", receiving, contributing);

    nexus.add_upstream_flow(3.0, "cat-a", 0, LEFT);
    nexus.add_upstream_flow(4.0, "cat-b", 0, LEFT);
    nexus.add_upstream_flow(10.0, "cat-a", 0, RIGHT);
    nexus.add_upstream_flow(20.0, "cat-b", 0, RIGHT);

    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-down", 0, 100.0, LEFT), 7.0);
    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-down", 0, 100.0, RIGHT), 30.0);
}

//! Every formulation a nexus holds is reported, so a caller draining the step can find them all
//! without being told what to expect.
TEST_F(Nexus_Test, TheFormulationsHeldForAStepAreReported)
{
    std::vector<std::string> receiving = {"cat-down"};
    std::vector<std::string> contributing = {"cat-a"};
    HY_PointHydroNexus nexus("nex-0", receiving, contributing);

    EXPECT_TRUE(nexus.get_formulations(0).empty()) << "a step with no contributions holds no formulation";

    nexus.add_upstream_flow(1.0, "cat-a", 0, RIGHT);
    nexus.add_upstream_flow(1.0, "cat-a", 0, LEFT);

    EXPECT_EQ(nexus.get_formulations(0), (std::vector<ngen::FormulationNameRegistry::Id>{LEFT, RIGHT}));
    EXPECT_TRUE(nexus.get_formulations(1).empty()) << "formulations are reported per step";
}

//! A catchment contributing without naming a formulation uses the unnamed one
TEST_F(Nexus_Test, AContributionNamingNoFormulationUsesTheUnnamedOne)
{
    std::vector<std::string> receiving = {"cat-down"};
    std::vector<std::string> contributing = {"cat-a"};
    HY_PointHydroNexus nexus("nex-0", receiving, contributing);

    nexus.add_upstream_flow(5.0, "cat-a", 0);

    EXPECT_EQ(nexus.get_formulations(0),
              (std::vector<ngen::FormulationNameRegistry::Id>{ngen::FormulationNameRegistry::unnamed}));
    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-down", 0, 100.0), 5.0);
}

//! Reading one formulation does not close the step against the others: a downstream takes them one
//! at a time, so draining the first must not take the rest away before they are asked for.
TEST_F(Nexus_Test, DrainingOneFormulationLeavesTheOthersReadable)
{
    std::vector<std::string> receiving = {"cat-down"};
    std::vector<std::string> contributing = {"cat-a"};
    HY_PointHydroNexus nexus("nex-0", receiving, contributing);

    nexus.add_upstream_flow(3.0, "cat-a", 0, LEFT);
    nexus.add_upstream_flow(9.0, "cat-a", 0, RIGHT);

    ASSERT_DOUBLE_EQ(nexus.get_downstream_flow("cat-down", 0, 100.0, LEFT), 3.0);
    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-down", 0, 100.0, RIGHT), 9.0)
        << "the step was closed by the first formulation being fully released";
}

//! Water may still be added for a formulation nothing has read yet, even once another has been
//! released -- the catchments feeding several of them need not do so in any order.
TEST_F(Nexus_Test, ReadingOneFormulationDoesNotFreezeAnother)
{
    std::vector<std::string> receiving = {"cat-down"};
    std::vector<std::string> contributing = {"cat-a", "cat-b"};
    HY_PointHydroNexus nexus("nex-0", receiving, contributing);

    nexus.add_upstream_flow(3.0, "cat-a", 0, LEFT);
    ASSERT_DOUBLE_EQ(nexus.get_downstream_flow("cat-down", 0, 100.0, LEFT), 3.0);

    ASSERT_NO_THROW(nexus.add_upstream_flow(9.0, "cat-b", 0, RIGHT));
    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-down", 0, 100.0, RIGHT), 9.0);

    // The formulation that was read is still closed to further water, as it always was.
    EXPECT_ANY_THROW(nexus.add_upstream_flow(1.0, "cat-b", 0, LEFT));
}

//! Each formulation is released up to 100% of its own sum, rather than sharing one allowance.
TEST_F(Nexus_Test, EachFormulationHasItsOwnHundredPercent)
{
    std::vector<std::string> receiving = {"cat-x", "cat-y"};
    std::vector<std::string> contributing = {"cat-a"};
    HY_PointHydroNexus nexus("nex-0", receiving, contributing);

    nexus.add_upstream_flow(10.0, "cat-a", 0, LEFT);
    nexus.add_upstream_flow(10.0, "cat-a", 0, RIGHT);

    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-x", 0, 60.0, LEFT), 6.0);
    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-x", 0, 60.0, RIGHT), 6.0)
        << "the second formulation was charged for what the first released";
    EXPECT_ANY_THROW(nexus.get_downstream_flow("cat-y", 0, 50.0, LEFT))
        << "a formulation released past 100% of its own sum";
}

//! Asking for a formulation the nexus is not holding is refused rather than answered with zero.
TEST_F(Nexus_Test, AnUnknownFormulationIsRefused)
{
    std::vector<std::string> receiving = {"cat-down"};
    std::vector<std::string> contributing = {"cat-a"};
    HY_PointHydroNexus nexus("nex-0", receiving, contributing);

    nexus.add_upstream_flow(3.0, "cat-a", 0, LEFT);

    EXPECT_ANY_THROW(nexus.get_downstream_flow("cat-down", 0, 100.0, ABSENT));
}

//! The step is released only once every formulation has been fully requested. A formulation completes
//! through partial requests -- a single 100% request never reaches this -- so the step must
//! survive the first formulation reaching 100% while another still has water to give.
TEST_F(Nexus_Test, TheStepClosesOnlyWhenEveryFormulationIsDrained)
{
    std::vector<std::string> receiving = {"cat-x", "cat-y"};
    std::vector<std::string> contributing = {"cat-a"};
    HY_PointHydroNexus nexus("nex-0", receiving, contributing);

    nexus.add_upstream_flow(10.0, "cat-a", 0, LEFT);
    nexus.add_upstream_flow(20.0, "cat-a", 0, RIGHT);

    ASSERT_DOUBLE_EQ(nexus.get_downstream_flow("cat-x", 0, 60.0, LEFT), 6.0);
    // Takes the left formulation to 100%, which must not close the step on the right.
    ASSERT_DOUBLE_EQ(nexus.get_downstream_flow("cat-y", 0, 40.0, LEFT), 4.0);

    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-x", 0, 60.0, RIGHT), 12.0)
        << "the step was closed by the left formulation being drained";
    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-y", 0, 40.0, RIGHT), 8.0);

    // Now every formulation is drained, so the step is closed to any further operation.
    EXPECT_ANY_THROW(nexus.add_upstream_flow(1.0, "cat-a", 0, LEFT));
}

namespace {

/**
 * A subclass overriding BOTH spellings of a flow, its unnamed one calling up to the base.
 *
 * That is the shape the base's delegation has to survive. Whether any subclass in the tree has
 * it is beside the point: the qualification that makes it safe reads as redundant, and this is
 * what says it is not.
 *
 * Re-entry is counted and bailed out of rather than left to run. A cycle here does not crash --
 * with optimisation the calls are tail calls -- so a test that let it run would hang a suite
 * instead of failing it.
 */
class ReentrantNexus : public HY_PointHydroNexus {
  public:
    using HY_PointHydroNexus::HY_PointHydroNexus;

    int unnamed_entries = 0;

    void add_upstream_flow(double val, std::string catchment_id, time_step_t t) override {
        if (++unnamed_entries > 4) return;
        HY_PointHydroNexus::add_upstream_flow(val, std::move(catchment_id), t);
    }

    void add_upstream_flow(double val, std::string catchment_id, time_step_t t,
                           ngen::FormulationNameRegistry::Id formulation) override {
        if (formulation == ngen::FormulationNameRegistry::unnamed) {
            add_upstream_flow(val, std::move(catchment_id), t);
            return;
        }
        HY_PointHydroNexus::add_upstream_flow(val, std::move(catchment_id), t, formulation);
    }
};

}  // namespace

/**
 * The unnamed spelling of a flow does not dispatch back into a subclass that overrides it.
 *
 * The base offers one operation under two spellings, and the unnamed one is written in terms of
 * the named one. Calling it virtually means a subclass that overrides both is re-entered by the
 * very function it just delegated to, and the two forward to each other without end. Nothing
 * crashes: the run simply stops making progress on its first step.
 *
 * @see HY_PointHydroNexus::add_upstream_flow, whose explicitly qualified call keeps this true.
 */
TEST_F(Nexus_Test, TheUnnamedSpellingDoesNotReEnterASubclass)
{
    std::vector<std::string> receiving = {"cat-down"};
    std::vector<std::string> contributing = {"cat-a"};
    ReentrantNexus nexus("nex-reentrant", receiving, contributing);

    nexus.add_upstream_flow(5.0, "cat-a", 0, ngen::FormulationNameRegistry::unnamed);

    EXPECT_EQ(nexus.unnamed_entries, 1)
        << "the base dispatched back into the subclass, so the two forward to each other and a "
           "run with such a nexus never finishes its first step";
    EXPECT_DOUBLE_EQ(nexus.get_downstream_flow("cat-down", 0, 100.0), 5.0)
        << "the flow did not arrive once";
}
