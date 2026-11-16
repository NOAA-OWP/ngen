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
What a composition does with the modules it holds, tested inductively.

Test cases built purely from the C++ test model so they are uncondionally built and runnable.
This ensures the composition rules are excercised without any other depdencies.

Three suites, asking three different shapes of question:

  Bmi_Nested_Multi_Depth_Test   the same arrangement wrapped 0, 1, 2 and 3 levels deep. A rule
                                about a composition is a rule about any composition however
                                deep it sits, and the only way to say so is to wrap it and ask
                                again.
  Bmi_Nested_Multi_Test         what needs the models present but not the nesting.
  Bmi_Nested_Multi_Formulation_Test
                                what a configuration written at one level reaches, what it
                                refuses, and what a step does to the modules beneath it. Asked
                                once, of a composition holding models directly, since none of
                                it is about depth.
*/

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <memory>
#include <map>
#include <cstddef>
#include <string>
#include <vector>

#include <boost/property_tree/ptree.hpp>

#include "Bmi_Formulation_Mocks.hpp"
#include "realizations/catchment/Bmi_Multi_Formulation.hpp"
#include "CsvPerFeatureForcingProvider.hpp"
#include "WrappedDataProvider.hpp"
#include <span>
#include "UnitsHelper.hpp"
#include "Bmi_Testing_Util.hpp"
#include "ConfigurationException.hpp"
#include "Bmi_Cpp_Formulation.hpp"
#include "FileChecker.h"
#include <gmock/gmock.h>

using realization::Bmi_Multi_Formulation;

/**
 * Compositions holding compositions, built and run.
 *
 * The configuration path is covered by the phase suites, which ask what a configuration means
 * without loading a model. What these ask is whether a nesting of real models constructs,
 * whether a read reaches out of one, and whether what comes out is the value it should be --
 * the questions that need the models present.
 */
namespace {
/**
 * The run's forcing, and one more name it answers for.
 *
 * So a model input can be named after a forcing -- the simplest configuration there is, needing
 * no mapping at all -- while that same name is the identifier a different slot reads.
 */
class AndOneMoreName : public data_access::WrappedDataProvider {
  public:
    AndOneMoreName(std::unique_ptr<data_access::GenericDataProvider> forcing, std::string also,
                   double answers)
        : WrappedDataProvider(forcing.get()), held(std::move(forcing)), also(std::move(also)),
          answers(answers) {
        for (const std::string &name : wrapped_provider->get_available_variable_names())
            names.push_back(name);
        names.push_back(this->also);
    }

    std::span<const std::string> get_available_variable_names() const override { return names; }

    std::optional<std::string> units_of(const std::string &variable) const override {
        if (variable == also) return std::optional<std::string>{"m s-1"};
        return WrappedDataProvider::units_of(variable);
    }

    double get_value(const CatchmentAggrDataSelector &selector,
                     data_access::ReSampleMethod m) override {
        if (selector.get_variable_name() == also) return answers;
        return WrappedDataProvider::get_value(selector, m);
    }

    std::vector<double> get_values(const CatchmentAggrDataSelector &selector,
                                   data_access::ReSampleMethod m) override {
        if (selector.get_variable_name() == also) return {answers};
        return WrappedDataProvider::get_values(selector, m);
    }

  private:
    std::unique_ptr<data_access::GenericDataProvider> held;
    std::string also;
    double answers;
    std::vector<std::string> names;
};

/**
 * @p said with every run of whitespace collapsed to one space.
 *
 * A refusal is rendered wrapped to a column width, so where its lines break is a property of
 * how long the names in it happen to be. Asserting on the text without flattening it first
 * makes a case fail when a name grows, which says nothing about what was refused.
 * @see realization::config::Diagnostics::rendered
 */
std::string unwrapped(const std::string &said) {
    std::string flat;
    bool gap = false;
    for (const char c : said) {
        if (std::isspace(static_cast<unsigned char>(c))) { gap = true; continue; }
        if (gap && !flat.empty()) flat += ' ';
        gap = false;
        flat += c;
    }
    return flat;
}

}  // namespace

class Bmi_Nested_Multi_Test : public ::testing::Test {
  protected:
    ngen::test::Bmi_Testing_Util testUtil;
    std::string catchment_id = "cat-27";
    std::shared_ptr<forcing_params> forcing;

    void SetUp() override {
        ::testing::Test::SetUp();
        // Without this, unit conversion falls back to the raw forcing value, and a case
        // comparing a converted number passes only when another suite in this binary has
        // already initialized udunits.
        init_unit_system();
        forcing = std::make_shared<forcing_params>(
                forcing_params(testUtil.getForcingFilePath(catchment_id), "CsvPerFeature",
                               "2015-12-01 00:00:00", "2015-12-30 23:00:00"));
    }

    /** The forcings every test model's unused inputs are wired to, so a case is about one thing. */
    static std::map<std::string, std::string> fed_by_the_forcing() {
        return {{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                {"INPUT_VAR_2", "land_surface_air__pressure"}};
    }

    std::shared_ptr<Bmi_Multi_Formulation> create(const ngen::test::FormulationMock &of) {
        auto built = std::make_shared<Bmi_Multi_Formulation>(
                catchment_id, std::make_unique<CsvPerFeatureForcingProvider>(*forcing));
        boost::property_tree::ptree params = of.params();
        built->create_formulation(params);
        return built;
    }

    /** The same, reading the forcing given rather than the run's own. */
    std::shared_ptr<Bmi_Multi_Formulation> create(
            const ngen::test::FormulationMock &of,
            std::unique_ptr<data_access::GenericDataProvider> reading) {
        auto built = std::make_shared<Bmi_Multi_Formulation>(catchment_id, std::move(reading));
        boost::property_tree::ptree params = of.params();
        built->create_formulation(params);
        return built;
    }

    /* ------------------------------------------------------------------------------------------
     * Saying the same thing at every depth
     *
     * A rule about a composition is a rule about any composition, however deep it sits, so a
     * case asks it of a level wrapped in nothing, in one nesting, in two and in three. That is
     * the inductive half: wrapping an arrangement in another composition must not change what
     * it means, and the only way to say so is to wrap it and ask again.
     * --------------------------------------------------------------------------------------- */

    /** The config this model reads to expose `TAG` and its tagged outputs. */
    static constexpr int TAGGED_CONFIG = 3;

    /** What a tagged output carries: the instance's tag, times this, plus which output. */
    static constexpr int TAG_STRIDE = 1000;

    static double tagged(int tag, int which) { return tag * TAG_STRIDE + which; }

    /** Which instance produced @p value, which is what makes a misrouted read visible. */
    static int source_of(double value) { return static_cast<int>(value) / TAG_STRIDE; }

    /**
     * A module whose outputs say which instance produced them.
     *
     * `TAG` is a model variable set through BMI after construction -- not an input, so it is
     * not refilled every step, and not an output, so updating does not overwrite it. It is
     * the only thing in this model a parameter can be set into, which is what makes a
     * transferred value observable: the tagged outputs report whatever TAG was set to.
     */
    static ngen::test::FormulationMock taggedModule(
            const std::string &name, int tag,
            const std::map<std::string, std::string> &also = {}) {
        std::map<std::string, std::string> names = fed_by_the_forcing();
        for (const auto &entry : also) names[entry.first] = entry.second;
        return ngen::test::TestCpp::module("test_model", TAGGED_CONFIG)
                .with_instance_name(name)
                .with_model_params({{"TAG", static_cast<double>(tag)}})
                .with_inputs(names);
    }

    /** The path reaching a module held @p depth compositions down. Empty at the root. */
    static std::string levels_path(std::size_t depth) {
        std::string path;
        for (std::size_t i = 1; i <= depth; ++i)
            path = realization::Bmi_Formulation::qualified(path, "l" + std::to_string(i));
        return path;
    }

    /** @p var as a module held @p depth down is addressed, by the path reaching it. */
    static std::string through(std::size_t depth, const std::string &leaf,
                               const std::string &var) {
        return realization::Bmi_Formulation::qualified(
                realization::Bmi_Formulation::qualified(levels_path(depth), leaf), var);
    }

    /**
     * A root whose @p held sit @p depth compositions down, reachable at @ref levels_path.
     *
     * At depth 0 they are modules of the root itself, which is the base case: a rule that
     * holds for a level holds for the outermost one too.
     */
    ngen::test::FormulationMock holding(std::size_t depth,
                                        std::vector<ngen::test::FormulationMock> held,
                                        const std::string &main_output) {
        (void)main_output;  // a composition has no main output of its own; @see composing
        for (std::size_t i = depth; i >= 1; --i) {
            auto level = composing("l" + std::to_string(i), held);
            held = {level};
        }
        auto root = composing("root_multi", held);
        return root;
    }

    /**
     * As @ref holding, with the INNERMOST level stating @p routes.
     *
     * Routing is read where it was written, so the names stay the same at every depth -- a
     * level names what it routes without knowing what holds it -- and what changes is only the
     * path each one resolves to. At depth 0 the innermost level is the root, which is the base
     * case: a composition that routes is one whether or not anything holds it.
     */
    ngen::test::FormulationMock holding_routed(std::size_t depth,
                                               std::vector<ngen::test::FormulationMock> held,
                                               const std::string &main_output,
                                               const std::vector<std::string> &routes) {
        (void)main_output;
        for (std::size_t i = depth; i >= 1; --i) {
            auto level = composing("l" + std::to_string(i), held);
            if (i == depth) level.with_runoff_depth_variables(routes);
            held = {level};
        }
        auto root = composing("root_multi", held);
        if (depth == 0) root.with_runoff_depth_variables(routes);
        return root;
    }

    /**
     * As @ref holding, with the INNERMOST level naming @p defaults.
     *
     * `default_output_values` names an identifier at a level and reaches the slots of that
     * level's own modules, so it is stated where the modules reading it sit. At depth 0 that
     * level is the root, which is the base case.
     */
    ngen::test::FormulationMock holding_defaulted(
            std::size_t depth, std::vector<ngen::test::FormulationMock> held,
            const std::string &main_output, const std::map<std::string, double> &defaults) {
        (void)main_output;
        for (std::size_t i = depth; i >= 1; --i) {
            auto level = composing("l" + std::to_string(i), held);
            if (i == depth) level.with_default_output_values(defaults);
            held = {level};
        }
        auto root = composing("root_multi", held);
        if (depth == 0) root.with_default_output_values(defaults);
        return root;
    }

    /** What @p of answered with, keyed by the name each answer reaches a nexus under. */
    static std::map<std::string, double> contributionsOf(
            const std::shared_ptr<Bmi_Multi_Formulation> &of, int step) {
        std::map<std::string, double> by_name;
        for (const auto &[formulation, response] : of->get_response(step, 3600))
            by_name[ngen::FormulationNameRegistry::name(formulation)] =
                    response.in(ngen::Quantity::depth).value();
        return by_name;
    }

    /** The values of @p steps-th step, in the order `output_variables` named them. */
    static std::vector<double> runFor(const std::shared_ptr<Bmi_Multi_Formulation> &of,
                                      int steps) {
        std::vector<double> values;
        for (int step = 0; step < steps; ++step) {
            of->get_response(step, 3600);
            values = of->get_output_values_for_timestep(step);
        }
        return values;
    }

    /** The forcing every case here runs against, for asking it what it reports. */
    CsvPerFeatureForcingProvider forcingProvider() const {
        return CsvPerFeatureForcingProvider(*forcing);
    }

    /** The values of every step up to @p steps, in the order `output_variables` named them. */
    static std::vector<std::vector<double>> runEachStep(
            const std::shared_ptr<Bmi_Multi_Formulation> &of, int steps) {
        std::vector<std::vector<double>> per_step;
        for (int step = 0; step < steps; ++step) {
            of->get_response(step, 3600);
            per_step.push_back(of->get_output_values_for_timestep(step));
        }
        return per_step;
    }

    /** A composition, named, holding @p held. */
    static ngen::test::FormulationMock composing(
            const std::string &name, const std::vector<ngen::test::FormulationMock> &held) {
        ngen::test::FormulationMock level("bmi_multi");
        // What a composition states: what it calls itself, and what it holds. A composition
        // loads nothing and answers with its last module's main output, so the loading and
        // main-output keys are refused on one.
        level.with_model_type(name).with_instance_name(name);
        for (const auto &one : held) level.with_module(one);
        return level;
    }
};

/** How a case spells a selection: by the bare name, or by the path that reaches it. */
enum class Spelling { bare, by_path };

/**
 * The same rules, asked at every depth.
 *
 * Each case wraps its arrangement in nothing, one nesting, two and three, and asserts the same
 * thing of all four. A rule that holds only at the root is not a rule about compositions.
 */
class Bmi_Nested_Multi_Depth_Test
    : public Bmi_Nested_Multi_Test,
      public ::testing::WithParamInterface<std::tuple<std::size_t, Spelling>> {
  protected:
    /** How many compositions this instance nests the modules under. */
    std::size_t depth() const { return std::get<0>(GetParam()); }

    /** Which spelling this instance states its selections in. */
    Spelling spells() const { return std::get<1>(GetParam()); }

    /** @p var of the module @p leaf, addressed at the depth this instance runs at. */
    std::string here(const std::string &leaf, const std::string &var) const {
        return through(depth(), leaf, var);
    }

    /**
     * @p var of @p leaf, spelled the way this instance states a selection.
     *
     * A bare name and the path that reaches it are two spellings of one question, and a
     * selection written either way must name the same thing. Used where which spelling was
     * used is incidental to what the case is about; a case that is ABOUT a spelling says so
     * outright instead.
     */
    std::string selected(const std::string &leaf, const std::string &var) const {
        return spells() == Spelling::by_path ? through(depth(), leaf, var) : var;
    }
};

/**
 * A slot reads what its OWN entry names, not a slot whose model name its identifier matches.
 *
 * A model may name an input after one of ngen's forcings -- the simplest configuration there
 * is, needing no mapping -- which makes that name both a slot of the model and an identifier
 * anything may read. Here INPUT_VAR_1 reads a module, and INPUT_VAR_2 reads the forcing called
 * `INPUT_VAR_1`. Answering a slot by the identifier it reads rather than by the name it is
 * filed under hands INPUT_VAR_2 whatever INPUT_VAR_1 was bound to: the wrong number, and read
 * back out of a model where the forcing would have answered it directly.
 *
 * The two slots must be bound to DIFFERENT things for the mix-up to be visible at all -- both
 * reading the forcing would be the same provider either way.
 *
 * The model computes OUTPUT_VAR_1 as INPUT_VAR_1 and OUTPUT_VAR_2 as twice INPUT_VAR_2, so
 * what each slot was handed is readable on its own.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, ASlotReadsWhatItsOwnEntryNames) {
    static constexpr double ANSWERS = 7.5;
    static constexpr int PRODUCER = 3;

    auto producer = taggedModule("producer", PRODUCER).with_outputs({{"OUTPUT_TAG_1", "MOVES"}});
    auto reader = ngen::test::TestCpp::module("reader_model", 0)
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_1", "MOVES"},
                                        {"INPUT_VAR_2", "INPUT_VAR_1"}})
                          .with_outputs({{"OUTPUT_VAR_1", "FROM_SLOT_1"},
                                         {"OUTPUT_VAR_2", "TWICE_SLOT_2"}});
    auto outer = holding(depth(), {producer, reader}, "FROM_SLOT_1");
    // By bare name, which the compositions holding the reader carry up.
    outer.with_output_variables({"FROM_SLOT_1", "TWICE_SLOT_2"});

    const auto multi = create(outer, std::make_unique<AndOneMoreName>(
            std::make_unique<CsvPerFeatureForcingProvider>(*forcing), "INPUT_VAR_1", ANSWERS));
    multi->get_response(0, 3600);

    const auto native = [&](const std::string &name) {
        return multi->get_value(CatchmentAggrDataSelector(catchment_id, name, 0, 0, ""),
                                data_access::MEAN);
    };

    EXPECT_NEAR(native("TWICE_SLOT_2"), 2 * ANSWERS, 1e-9)
            << "INPUT_VAR_2 was answered by the entry filed for the slot its identifier names, "
               "rather than by its own";
    EXPECT_EQ(source_of(native("FROM_SLOT_1")), PRODUCER)
            << "INPUT_VAR_1 did not read the module it was given";
}

/**
 * A number on a composition reaches every module beneath it that holds that parameter.
 *
 * What a `model_params` entry on a composition means once the hydrofabric has answered it: one
 * value, stated once, taken by every module beneath that has somewhere to put it. Neither
 * module names it, and a member added later would be reached without the configuration being
 * told about it again.
 *
 * Both modules report the tag they ran with, so the value is observed arriving rather than
 * assumed to have been set.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, ANumberOnACompositionReachesEveryModuleBeneathIt) {
    static constexpr double SPREAD = 6.0;

    const auto untagged = [this](const std::string &name, const std::string &as) {
        return ngen::test::TestCpp::module("test_model", TAGGED_CONFIG)
                .with_instance_name(name)
                .with_inputs(fed_by_the_forcing())
                .with_outputs({{"OUTPUT_TAG_1", as}});
    };
    auto first = untagged("first", "FIRST_OUT");
    auto second = untagged("second", "SECOND_OUT");

    // The last module's output heads the composition: what a composition answers with is
    // what the last thing it runs produced.
    auto outer = holding(depth(), {first, second}, "SECOND_OUT");
    outer.with_model_params({{"TAG", SPREAD}})
         .with_output_variables({selected("first", "FIRST_OUT"),
                                 selected("second", "SECOND_OUT")});
    const auto multi = create(outer);
    multi->get_response(0, 3600);

    const auto native = [&](const std::string &name) {
        return multi->get_value(CatchmentAggrDataSelector(catchment_id, name, 0, 0, ""),
                                data_access::MEAN);
    };

    EXPECT_EQ(source_of(native("FIRST_OUT")), static_cast<int>(SPREAD))
            << "the first module did not run with the tag the composition set";
    EXPECT_EQ(source_of(native("SECOND_OUT")), static_cast<int>(SPREAD))
            << "the second module did not run with the tag the composition set";
}

/**
 * A number addressed by path reaches the module that path names, and no other.
 *
 * The spelling calibration reaches for when two modules take the same parameter and are meant
 * to take different values for it -- an A/B of one model against another, or one model against
 * itself. It is the same block and the same mechanism as the bare name above; what changes is
 * only how much of the tree the key addresses.
 *
 * Both values are given outright, so neither module is named as a source for the other and
 * nothing here depends on the order they run in.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, ANumberAddressedByPathReachesOnlyTheModuleItNames) {
    static constexpr double TO_FIRST = 6.0;
    static constexpr double TO_SECOND = 7.0;

    const auto untagged = [this](const std::string &name, const std::string &as) {
        return ngen::test::TestCpp::module("test_model", TAGGED_CONFIG)
                .with_instance_name(name)
                .with_inputs(fed_by_the_forcing())
                .with_outputs({{"OUTPUT_TAG_1", as}});
    };
    auto first = untagged("first", "FIRST_OUT");
    auto second = untagged("second", "SECOND_OUT");

    // The last module's output heads the composition: what a composition answers with is
    // what the last thing it runs produced.
    auto outer = holding(depth(), {first, second}, "SECOND_OUT");
    outer.with_model_params({{through(depth(), "first", "TAG"), TO_FIRST},
                             {through(depth(), "second", "TAG"), TO_SECOND}})
         .with_output_variables({selected("first", "FIRST_OUT"),
                                 selected("second", "SECOND_OUT")});
    const auto multi = create(outer);
    multi->get_response(0, 3600);

    const auto native = [&](const std::string &name) {
        return multi->get_value(CatchmentAggrDataSelector(catchment_id, name, 0, 0, ""),
                                data_access::MEAN);
    };

    EXPECT_EQ(source_of(native("FIRST_OUT")), static_cast<int>(TO_FIRST))
            << "the first module did not take the value written against its own path";
    EXPECT_EQ(source_of(native("SECOND_OUT")), static_cast<int>(TO_SECOND))
            << "the second module did not take the value written against its own path";
}

/**
 * A module's own parameter is not overwritten by the composition's fan-out.
 *
 * The shape every calibration writes: a value on the composition standing for "every module
 * beneath, unless it says otherwise", and a module that says otherwise. The module's entry is
 * about that module in particular and the fan-out is about all of them, so the particular one
 * stands -- and it has to stand even though a module's literal never becomes a transfer at
 * all, being applied as the module is built, long before any fan-out is settled.
 */
TEST_F(Bmi_Nested_Multi_Test, AModulesOwnParameterIsNotOverriddenByACompositionsFanOut) {
    auto only = taggedModule("only", 2).with_outputs({{"OUTPUT_TAG_1", "ONLY_OUT"}});
    auto root = composing("root_multi", {only});
    root.with_model_params({{"TAG", 6.0}})
        .with_output_variables({"ONLY_OUT"});

    const auto multi = create(root);
    multi->get_response(0, 3600);

    EXPECT_EQ(source_of(multi->get_value(
                      CatchmentAggrDataSelector(catchment_id, "ONLY_OUT", 0, 0, ""),
                      data_access::MEAN)),
              2)
            << "the composition's fan-out overwrote the value the module stated for itself";
}

/**
 * Where two levels both state a parameter, the nearer one is what the module takes.
 *
 * Nearest wins, as it does for a read: the level closer to the module is the more particular
 * statement about it, and the outer one is what the levels above say about everything they
 * hold. Neither is an error -- an outer default with an inner override is the point of saying
 * it at a level at all.
 */
TEST_F(Bmi_Nested_Multi_Test, ANearerLevelsParameterWinsOverAnOuterOne) {
    auto deep = ngen::test::TestCpp::module("test_model", TAGGED_CONFIG)
                        .with_instance_name("deep")
                        .with_inputs(fed_by_the_forcing())
                        .with_outputs({{"OUTPUT_TAG_1", "DEEP_OUT"}});
    auto inner = composing("holder", {deep});
    inner.with_model_params({{"TAG", 7.0}});
    auto root = composing("root_multi", {inner});
    root.with_model_params({{"TAG", 5.0}})
        .with_output_variables({"DEEP_OUT"});

    const auto multi = create(root);
    multi->get_response(0, 3600);

    EXPECT_EQ(source_of(multi->get_value(
                      CatchmentAggrDataSelector(catchment_id, "DEEP_OUT", 0, 0, ""),
                      data_access::MEAN)),
              7)
            << "the outer level's value reached the module in place of the nearer level's";
}

INSTANTIATE_TEST_SUITE_P(
        NestedLevels, Bmi_Nested_Multi_Depth_Test,
        ::testing::Combine(::testing::Values(0u, 1u, 2u, 3u),
                           ::testing::Values(Spelling::bare, Spelling::by_path)),
        [](const ::testing::TestParamInfo<std::tuple<std::size_t, Spelling>> &at) {
            return "depth" + std::to_string(std::get<0>(at.param))
                 + (std::get<1>(at.param) == Spelling::by_path ? "_by_path" : "_bare");
        });


/* ------------------------------------------------------------------------------------------
 * What a composition answers as a provider
 *
 * A composition is a `DataProvider` like any other, and something upstream of it -- a nexus, an
 * output manager, another formulation reading it -- asks it what period it covers and how long a
 * record is. None of that goes through the resolution phases, so it is asked here directly.
 * --------------------------------------------------------------------------------------- */

/** The period a composition covers is its forcing's, asked plainly or asked for everything. */
TEST_P(Bmi_Nested_Multi_Depth_Test, ThePeriodACompositionCoversIsItsForcings) {
    auto only = taggedModule("only", 1);
    const auto multi = create(holding(depth(), {only}, through(depth(), "only",
                                                                 "OUTPUT_TAG_1")));

    ASSERT_NE(forcing->simulation_start_t, 0)
            << "the forcing period starts at the epoch, so it cannot be told from a model clock";

    EXPECT_EQ(multi->get_data_start_time(), forcing->simulation_start_t);
    EXPECT_EQ(multi->get_data_stop_time(), forcing->simulation_end_t);
    // The unnamed and the wildcard forms mean "everything this answers for", which is the
    // forcing's period rather than any one variable's.
    EXPECT_EQ(multi->get_variable_time_begin(""), forcing->simulation_start_t);
    EXPECT_EQ(multi->get_variable_time_end(""), forcing->simulation_end_t);
    EXPECT_EQ(multi->get_variable_time_begin("*"), forcing->simulation_start_t);
    EXPECT_EQ(multi->get_variable_time_end("*"), forcing->simulation_end_t);
}

/** Asked the period of a name it does not answer for, a composition refuses and says which. */
TEST_P(Bmi_Nested_Multi_Depth_Test, AskingThePeriodOfANameNothingAnswersForIsRefused) {
    static constexpr const char *unknown = "NOTHING_PRODUCES_THIS";
    auto only = taggedModule("only", 1);
    const auto multi = create(holding(depth(), {only}, through(depth(), "only",
                                                                 "OUTPUT_TAG_1")));

    EXPECT_THROW(multi->get_variable_time_begin(unknown), std::runtime_error);
    EXPECT_THROW(multi->get_variable_time_end(unknown), std::runtime_error);
    try {
        multi->get_variable_time_begin(unknown);
        FAIL() << "the period of a name nothing answers for was answered rather than refused";
    } catch (const std::exception &refused) {
        EXPECT_NE(std::string(refused.what()).find(unknown), std::string::npos)
                << "the refusal did not name what was asked for: " << refused.what();
    }
}

/** A record duration comes from whatever beneath can report one, and is the same at any depth. */
TEST_P(Bmi_Nested_Multi_Depth_Test, ARecordDurationComesFromWhateverCanReportOne) {
    auto only = taggedModule("only", 1);
    const auto multi = create(holding(depth(), {only}, through(depth(), "only",
                                                                 "OUTPUT_TAG_1")));

    EXPECT_EQ(multi->record_duration(), forcingProvider().record_duration())
            << "the composition did not report the duration of the records it reads";
}

/**
 * A composition keeps no index of steps, and says so rather than answering.
 *
 * A model's variable answers with whatever it last computed, so there is no series here for a
 * point in time to fall in. Something asking anyway is told what it asked, not given a number.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AskingWhichStepHoldsAPointInTimeIsRefused) {
    auto only = taggedModule("only", 1);
    const auto multi = create(holding(depth(), {only}, through(depth(), "only",
                                                                 "OUTPUT_TAG_1")));

    try {
        multi->get_ts_index_for_time(forcing->simulation_start_t);
        FAIL() << "a step index was produced by a composition that keeps none";
    } catch (const std::exception &refused) {
        EXPECT_NE(std::string(refused.what()).find("get_ts_index_for_time"), std::string::npos)
                << "the refusal did not say what was asked of it: " << refused.what();
    }
}

/**
 * A value read out of a nesting actually arrives, at every depth.
 *
 * The producer sits inside a composition of its own and the consumer outside it, so the value
 * is carried up out of that nesting to be read. The cases below ask whether an arrangement
 * BUILDS; this one runs a step and compares the number, which is the only way to catch a name
 * that resolves at construction and then does not move a value -- the tagged output says which
 * instance produced what came through.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AValueReadAcrossANestingArrives) {
    static constexpr int PRODUCER = 3;

    auto producer = taggedModule("producer", PRODUCER, {})
                            .with_outputs({{"OUTPUT_TAG_1", "CROSSED"}});
    // The consumer copies INPUT_VAR_1 to OUTPUT_VAR_1, so what it writes is what it read.
    auto consumer = ngen::test::TestCpp::module()
                            .with_instance_name("consumer")
                            .with_inputs({{"INPUT_VAR_1", "CROSSED"},
                                          {"INPUT_VAR_2", "land_surface_air__pressure"}})
                            .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});
    auto holder = composing("holder", {producer});

    const auto multi = create(holding(depth(), {holder, consumer}, "COPIED")
                                      .with_output_variables({selected("consumer",
                                                                      "COPIED")}));

    const std::vector<double> values = runFor(multi, 1);

    ASSERT_EQ(values.size(), 1u);
    EXPECT_EQ(source_of(values[0]), PRODUCER)
            << "the consumer wrote " << values[0] << ", produced by instance "
            << source_of(values[0]) << " rather than " << PRODUCER << ", at depth "
            << depth();
}

/** A composition holding a composition answers with what the module inside it computed. */
TEST_P(Bmi_Nested_Multi_Depth_Test, ACompositionMayHoldAComposition) {
    static constexpr int DEEP = 5;

    auto deep = taggedModule("deep", DEEP).with_outputs({{"OUTPUT_TAG_1", "DEEP_OUT"}});
    auto holder = composing("holder", {deep});
    auto outer = holding(depth(), {holder}, "DEEP_OUT")
                         .with_output_variables({selected("holder/deep",
                                                         "DEEP_OUT")});

    const std::vector<double> values = runFor(create(outer), 1);

    ASSERT_EQ(values.size(), 1u);
    EXPECT_EQ(source_of(values[0]), DEEP)
            << "the composition answered with " << values[0] << ", produced by instance "
            << source_of(values[0]) << " rather than the module held inside the one it holds";
}

/**
 * A module inside a nesting reads a module outside it.
 *
 * The read travels outward, which is the one direction resolution goes, and the outermost
 * composition answers it -- a nesting cannot settle a read whose answer is not inside it, and
 * does not try.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AModuleInsideANestingReadsOneOutsideIt) {
    auto producer = ngen::test::TestCpp::module()
                            .with_instance_name("producer")
                            .with_inputs(fed_by_the_forcing())
                            .with_outputs({{"OUTPUT_VAR_1", "REACHED"}});
    auto deep = ngen::test::TestCpp::module()
                        .with_instance_name("deep")
                        .with_inputs({{"INPUT_VAR_1", "REACHED"},
                                      {"INPUT_VAR_2", "land_surface_air__pressure"}})
                        .with_outputs({{"OUTPUT_VAR_1", "DEEP_OUT"}});
    auto outer = holding(depth(), {producer, composing("holder", {deep})}, "DEEP_OUT")
                         .with_output_variables({selected("holder/deep", "DEEP_OUT")});

    ASSERT_NO_THROW(create(outer))
            << "a read inside a nesting did not reach the module beside the nesting";
}

/**
 * A name produced inside a nesting is reachable from outside it, by its bare name.
 *
 * A composition offers upward whatever it reaches. The search still only travels outward from
 * the level asking -- it never descends into a sibling -- but what a level offers includes
 * what its nestings carry up, so a module several levels in can be asked for without the
 * asker knowing where it sits.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, ANameInsideANestingIsReachableFromOutside) {
    auto deep = ngen::test::TestCpp::module()
                        .with_instance_name("deep")
                        .with_inputs(fed_by_the_forcing())
                        .with_outputs({{"OUTPUT_VAR_1", "CARRIED_UP"}});
    auto outer_reader = ngen::test::TestCpp::module()
                                .with_instance_name("reader")
                                .with_inputs({{"INPUT_VAR_1", "CARRIED_UP"},
                                              {"INPUT_VAR_2", "land_surface_air__pressure"}})
                                .with_outputs({{"OUTPUT_VAR_1", "READER_OUT"}});
    auto outer = holding(depth(), {composing("holder", {deep}), outer_reader}, "READER_OUT")
                         .with_output_variables({selected("reader", "READER_OUT")});

    ASSERT_NO_THROW(create(outer))
            << "a name a nesting carries upward was not reachable from beside it";
}

/** Ordering is counted across a nesting: wrapping an out-of-order pair does not excuse it. */
TEST_P(Bmi_Nested_Multi_Depth_Test, ANestingDoesNotExcuseAReadOfAModuleConfiguredAfterIt) {
    auto reader = ngen::test::TestCpp::module()
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_1", "LATER"},
                                        {"INPUT_VAR_2", "land_surface_air__pressure"}})
                          .with_outputs({{"OUTPUT_VAR_1", "READER_OUT"}});
    auto deep = ngen::test::TestCpp::module()
                        .with_instance_name("deep")
                        .with_inputs(fed_by_the_forcing())
                        .with_outputs({{"OUTPUT_VAR_1", "LATER"}});
    // The producer sits inside a composition configured AFTER the module reading it.
    auto outer = holding(depth(), {reader, composing("holder", {deep})}, "READER_OUT")
                         .with_output_variables({selected("reader", "READER_OUT")});

    try {
        create(outer);
        FAIL() << "a module reading into a composition configured after it was accepted";
    } catch (const std::exception &e) {
        const std::string said = e.what();
        const std::string names_it = realization::Bmi_Formulation::qualified(
                levels_path(depth()), "holder/deep");
        EXPECT_NE(unwrapped(said).find(names_it), std::string::npos)
                << "the refusal did not name the module inside the nesting: " << said;
        EXPECT_NE(unwrapped(said).find("configured after it"), std::string::npos) << said;
    }
}

/** Declaring the read settles it, and the declaration is said on the slot taking it. */
TEST_P(Bmi_Nested_Multi_Depth_Test, ADeclaredReadAcrossANestingIsAccepted) {
    auto reader = ngen::test::TestCpp::module()
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                          .with_lagged_input("INPUT_VAR_1", "LATER", 0.0)
                          .with_outputs({{"OUTPUT_VAR_1", "READER_OUT"}});
    auto deep = ngen::test::TestCpp::module()
                        .with_instance_name("deep")
                        .with_inputs(fed_by_the_forcing())
                        .with_outputs({{"OUTPUT_VAR_1", "LATER"}});
    auto outer = holding(depth(), {reader, composing("holder", {deep})}, "READER_OUT")
                         .with_output_variables({selected("reader", "READER_OUT")});

    ASSERT_NO_THROW(create(outer))
            << "a read the slot declared as taking the start of the step was still refused";
}

/**
 * A bare name two modules beneath produce is written once for each, labeled by what reaches it.
 *
 * Nothing goes quiet in a selection: matching one of several producers would report one
 * model's value and silently drop the others. Each field is addressed by the path to the
 * value, so the two are told apart however alike their names are.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, ASelectedNameTwoModulesProduceIsWrittenForEach) {
    auto first = ngen::test::TestCpp::module()
                         .with_instance_name("first")
                         .with_inputs(fed_by_the_forcing())
                         .with_outputs({{"OUTPUT_VAR_1", "SHARED"}});
    auto second = ngen::test::TestCpp::module()
                          .with_instance_name("second")
                          .with_inputs(fed_by_the_forcing())
                          .with_outputs({{"OUTPUT_VAR_1", "SHARED"}});
    auto outer = holding(depth(), {first, second}, "SHARED")
                         .with_output_variables({"SHARED"});

    std::shared_ptr<Bmi_Multi_Formulation> built;
    ASSERT_NO_THROW(built = create(outer));

    std::vector<std::string> labels;
    for (const auto &field : built->get_output_fields()) labels.push_back(field.output_name);
    ASSERT_EQ(labels.size(), 2u)
            << "a name both modules produce was written once, so one model's value was dropped";
    EXPECT_EQ(labels[0], through(depth(), "first", "SHARED"));
    EXPECT_EQ(labels[1], through(depth(), "second", "SHARED"));
}

/** A selection naming one producer by path writes that one, under the name as written. */
TEST_P(Bmi_Nested_Multi_Depth_Test, ASelectionByPathWritesTheOneItNames) {
    auto first = ngen::test::TestCpp::module()
                         .with_instance_name("first")
                         .with_inputs(fed_by_the_forcing())
                         .with_outputs({{"OUTPUT_VAR_1", "SHARED"}});
    auto second = ngen::test::TestCpp::module()
                          .with_instance_name("second")
                          .with_inputs(fed_by_the_forcing())
                          .with_outputs({{"OUTPUT_VAR_1", "SHARED"}});
    auto outer = holding(depth(), {first, second}, "SHARED");
    outer         .with_output_variables({through(depth(), "second", "SHARED")});

    std::shared_ptr<Bmi_Multi_Formulation> built;
    ASSERT_NO_THROW(built = create(outer));

    std::vector<std::string> labels;
    for (const auto &field : built->get_output_fields()) labels.push_back(field.output_name);
    ASSERT_EQ(labels.size(), 1u);
    EXPECT_EQ(labels[0], through(depth(), "second", "SHARED"));
}

/** A parameter taken from another module arrives in the receiving model. */
TEST_P(Bmi_Nested_Multi_Depth_Test, AParameterTakenFromAnotherModuleArrives) {
    static constexpr int SOURCE = 4;
    static constexpr int TAKER = 7;

    // The source publishes one of its tagged outputs under a name of its own, so what the
    // taker reads says which instance it came from.
    auto source = taggedModule("source", SOURCE, {})
                          .with_outputs({{"OUTPUT_TAG_1", "SEED"}});
    // The taker's TAG is set from that value rather than from the configuration, so its own
    // tagged outputs report what arrived.
    auto taker = taggedModule("taker", TAKER, {});
    taker.with_model_param_from_module("TAG", "SEED").with_outputs({{"OUTPUT_TAG_1", "TAKEN"}});

    const auto multi = create(holding(depth(), {source, taker}, "TAKEN")
                                      .with_output_variables({selected("taker",
                                                                      "TAKEN")}));

    const std::vector<double> values = runFor(multi, 1);

    ASSERT_EQ(values.size(), 1u);
    // The taker was configured with TAG=7 and then had it SET from the source's first tagged
    // output, which carries tagged(SOURCE, 1). So the taker's own tag is that number, and its
    // output reports it back -- which is the transferred value arriving, observed rather than
    // assumed.
    EXPECT_EQ(source_of(values[0]), static_cast<int>(tagged(SOURCE, 1)))
            << "the taker ran with tag " << source_of(values[0]) << " rather than the "
            << tagged(SOURCE, 1) << " it was given, so the parameter did not replace the one "
            << "its own configuration set, at depth " << depth();
    EXPECT_NE(source_of(values[0]), TAKER)
            << "the taker kept the tag its configuration set, so nothing was transferred";
}

/**
 * A kept value the framework cannot convert is handed over as it stands, not as zero.
 *
 * The converter does not carry the values it failed on, so whoever throws has to fill them in;
 * the decision point answers with zero where they are missing. A latched read crossing an
 * unconvertible pair is the case that exercises it -- the water-density family reaches a reader
 * this way on ordinary configurations, and `relaxed` is the default.
 *
 * The producer's value is constant here, so this says nothing about the lag; what it pins is
 * that the number arriving is the number held.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AKeptValueThatCannotBeConvertedArrivesAsItStands) {
    static constexpr int PRODUCER = 6;

    // OUTPUT_TAG_1 is declared in metres and INPUT_VAR_1 in mm/s, which udunits will not relate.
    auto producer = taggedModule("producer", PRODUCER, {})
                            .with_outputs({{"OUTPUT_TAG_1", "MOVES"}});
    auto reader = ngen::test::TestCpp::module()
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                          .with_outputs({{"OUTPUT_VAR_1", "SEEN"}});
    reader.with_lagged_input("INPUT_VAR_1", "MOVES");

    auto outer = holding(depth(), {producer, reader}, "SEEN");
    outer.with_output_variables({selected("reader", "SEEN")}).with_unit_conversion("relaxed");
    const auto multi = create(outer);

    multi->get_response(0, 3600);
    const double seen = multi->get_value(
            CatchmentAggrDataSelector(catchment_id, here("reader", "SEEN"), 0, 0, ""),
            data_access::MEAN);

    EXPECT_EQ(source_of(seen), PRODUCER)
            << "the reader was handed " << seen << " where the producer holds "
            << tagged(PRODUCER, 1) << " -- an unconvertible pair was answered with zero rather "
               "than with the value as it stands";
}

/**
 * A parameter may be taken from another module's PARAMETER, not only from what it offers.
 *
 * A parameter is a variable a model answers for and lists as neither an input nor an output,
 * so it appears in no enumeration and is reached only by name. This is the shape the feature
 * exists for: a soil property one model holds authoritatively and another is merely configured
 * with, where the holder publishes it as nothing.
 *
 * `TAG` is such a variable on this model -- set through BMI, in neither list -- so the source
 * offers nothing at all here and the value still crosses.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AParameterMayBeTakenFromAnotherModulesParameter) {
    static constexpr int SOURCE = 8;

    // Publishes nothing: its TAG is reachable only because a parameter is asked for by name.
    auto source = taggedModule("source", SOURCE, {});
    auto taker = taggedModule("taker", 1, {}).with_outputs({{"OUTPUT_TAG_1", "TAKEN"}});
    taker.with_model_param_from_module("TAG", here("source", "TAG"));

    const auto multi = create(holding(depth(), {source, taker}, "TAKEN")
                                      .with_output_variables({selected("taker", "TAKEN")}));

    const std::vector<double> values = runFor(multi, 1);

    ASSERT_EQ(values.size(), 1u);
    EXPECT_EQ(source_of(values[0]), SOURCE)
            << "the taker ran with tag " << source_of(values[0]) << " rather than the "
            << SOURCE << " its source holds as a parameter, at depth " << depth();
}

/**
 * A parameter is exchanged before anything reads a model's state for the run.
 *
 * Parameters are set once, after construction and before the first update. "Before the first
 * update" is not enough on its own: the latch answering a start-of-step read takes its
 * first-step value off the producer at construction, so a parameter applied after that is
 * applied after a value has already been read from a model the configuration had not finished
 * describing.
 *
 * The taker's own `model_params` give it a tag of 0 and the transfer gives it the source's, so
 * what the reader is handed on the first step says which of the two the latch captured.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AParameterIsExchangedBeforeAnyStateIsReadForTheRun) {
    static constexpr int SOURCE = 5;

    auto source = taggedModule("source", SOURCE, {}).with_outputs({{"OUTPUT_TAG_1", "SEED"}});
    // Tagged 0 by its own configuration; the transfer is what makes it SOURCE.
    auto taker = taggedModule("taker", 0, {});
    taker.with_model_param_from_module("TAG", "SEED").with_outputs({{"OUTPUT_TAG_1", "TAKEN"}});
    auto reader = ngen::test::TestCpp::module()
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                          .with_outputs({{"OUTPUT_VAR_1", "SEEN"}});
    reader.with_lagged_input("INPUT_VAR_1", "TAKEN");

    auto outer = holding(depth(), {source, taker, reader}, "SEEN");
    outer.with_output_variables({selected("reader", "SEEN")}).with_unit_conversion("relaxed");
    const auto multi = create(outer);

    multi->get_response(0, 3600);
    const double first_step = multi->get_value(
            CatchmentAggrDataSelector(catchment_id, here("reader", "SEEN"), 0, 0, ""),
            data_access::MEAN);

    EXPECT_EQ(source_of(first_step), static_cast<int>(tagged(SOURCE, 1)))
            << "the first step read " << first_step << ", produced by instance "
            << source_of(first_step) << " rather than " << tagged(SOURCE, 1)
            << " -- the value was taken off the taker before its parameter was set";
}

/**
 * A parameter taken from a module is converted into the units the taking model declares.
 *
 * Every other value this framework moves between models is converted; a parameter is the same
 * transfer at a different moment, so it is the same arithmetic. What makes it work is that the
 * producing formulation can say what its value is in -- a module answers `units_of` from its
 * own model -- and a composition reports what the module producing the name reports. Without
 * that the conversion is fed nothing and silently passes the number through.
 *
 * The test model declares MODEL_VAR_1 and OUTPUT_VAR_4 in metres and MODEL_VAR_2 and
 * OUTPUT_VAR_5 in millimetres, which is the one convertible pair it offers. The transfer is
 * read BEFORE any module updates, so the source has to offer something it holds without
 * having run: OUTPUT_VAR_5 is 1 from construction, where OUTPUT_VAR_4 is 0 until its model
 * echoes MODEL_VAR_1 on the first step.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AParameterIsConvertedIntoTheTakingModelsUnits) {
    auto source = ngen::test::TestCpp::module("source_model", 2)
                          .with_instance_name("source")
                          .with_inputs(fed_by_the_forcing())
                          .with_outputs({{"OUTPUT_VAR_5", "IN_MILLIMETRES"}});
    // Takes the millimetre value into a metre variable, and echoes it back out in metres.
    auto taker = ngen::test::TestCpp::module("taker_model", 2)
                         .with_instance_name("taker")
                         .with_inputs(fed_by_the_forcing())
                         .with_outputs({{"OUTPUT_VAR_4", "ECHOED"}});
    taker.with_model_param_from_module("MODEL_VAR_1", "IN_MILLIMETRES");

    const auto multi = create(holding(depth(), {source, taker}, "ECHOED")
                                      .with_output_variables(
                                              {selected("taker", "ECHOED")}));

    const std::vector<double> values = runFor(multi, 1);

    ASSERT_EQ(values.size(), 1u);
    // The source offers 1 millimetre. Taken into a metre variable that is 0.001 metres, which
    // OUTPUT_VAR_4 echoes. Unconverted it would arrive as 1.
    EXPECT_DOUBLE_EQ(values[0], 0.001)
            << "the taker read " << values[0] << " metres from a source reporting 1 millimetre, "
            << "so the value crossed without being converted, at depth " << depth();
}

/**
 * A field whose value comes from a forcing is read over the step AFTER the one reported.
 *
 * A module's variable answers with whatever the model last computed, so a read of one is
 * indifferent to the period it asks for. A forcing is a series, and
 * @ref CsvPerFeatureForcingProvider::get_value picks records out by the period, so the
 * selector a field is read with decides which hour of the file the field carries.
 *
 * A step covering [t0, t1) is driven by the forcing read from t0 -- the rate to apply across
 * it -- and produces its output at t1. The output pass reads from t1 instead, because it
 * builds its selector from where the models stand once the step is done, so the field
 * carries the rate for the NEXT step rather than the one its own modules ran on.
 *
 * This pins what the run does, not what it ought to do. It is upstream's reading, kept so
 * that what every existing run writes does not change here; @see
 * Bmi_Multi_Formulation::get_output_values_for_timestep, where the TODO about it sits. The
 * case exists so that the choice cannot change without someone saying so.
 *
 * Three steps, over a forcing whose value moves every hour, so a value landing one row out
 * cannot pass by coinciding with its neighbour. Expected values are read from a second provider
 * over the same file rather than spelled out, so this says which hour each row carries rather
 * than restating the file.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AFieldTakenFromAForcingIsReadOverTheStepAfterTheOneReported) {
    // Read but not wired to anything: a forcing is offered to the whole composition whether a
    // module takes it or not, and selecting one no module reads keeps the value clear of
    // whatever a model would have done with it.
    static constexpr const char *unread_forcing = "land_surface_wind__y_component_of_velocity";
    auto only = ngen::test::TestCpp::module()
                        .with_instance_name("only")
                        .with_inputs(fed_by_the_forcing())
                        .with_outputs({{"OUTPUT_VAR_1", "COMPUTED"}});
    const auto multi = create(holding(depth(), {only}, "COMPUTED")
                                      .with_output_variables({unread_forcing}));

    constexpr int steps = 3;
    const std::vector<std::vector<double>> per_step = runEachStep(multi, steps);

    // The same file, read directly over each step's own hour. Output units are left empty, as
    // the formulation leaves them, so neither number is converted and the comparison is between
    // two readings of one series.
    CsvPerFeatureForcingProvider series(*forcing);
    const time_t first_step_start = series.get_data_start_time();
    const long step_seconds = series.record_duration();

    ASSERT_EQ(per_step.size(), static_cast<std::size_t>(steps));
    for (int step = 0; step < steps; ++step) {
        const time_t step_start = first_step_start + step * step_seconds;
        const double at_this_step = series.get_value(
                CatchmentAggrDataSelector(catchment_id, unread_forcing, step_start, step_seconds,
                                          ""),
                data_access::MEAN);
        const double at_the_next_step = series.get_value(
                CatchmentAggrDataSelector(catchment_id, unread_forcing, step_start + step_seconds,
                                          step_seconds, ""),
                data_access::MEAN);
        // Worth saying out loud: the two differ, or the check below could be satisfied by either.
        ASSERT_NE(at_this_step, at_the_next_step)
                << "the forcing does not move between steps " << step << " and " << step + 1
                << ", so this step cannot say which of them was read";

        ASSERT_EQ(per_step[step].size(), 1u);
        EXPECT_EQ(per_step[step][0], at_the_next_step)
                << "step " << step << " reported " << per_step[step][0] << ", where the forcing "
                << "holds " << at_the_next_step << " over the step after it and "
                << at_this_step << " over the step itself, which is what drove its modules";
    }
}

/**
 * A value read by the path to the module offering it arrives, at every depth.
 *
 * Runs a step rather than only building. A path is an ADDRESS the composition resolves, and
 * what the reading module does afterwards is ask its provider for a name -- so a path left on
 * resolves at build time, installs the right provider, and then asks that provider for
 * something it has never heard of. Only reading the number back says the value moved.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AValueReadByPathArrives) {
    static constexpr int DEEP = 6;

    auto deep = taggedModule("deep", DEEP, {}).with_outputs({{"OUTPUT_TAG_1", "CARRIED_UP"}});
    // The reader copies INPUT_VAR_1 to OUTPUT_VAR_1, so what it writes is what it read.
    auto outer_reader = ngen::test::TestCpp::module()
                                .with_instance_name("reader")
                                .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                                .with_outputs({{"OUTPUT_VAR_1", "READER_OUT"}});
    // Written at the ROOT, which is an ancestor of both sides, so both halves are descents
    // into its own subtree. The reader stating it would be a sideways reference: `reader` sits
    // beside `holder` rather than above it, and naming the name the holder publishes it as inside
    // another container is what the ancestry rule refuses.
    auto outer = holding(depth(), {composing("holder", {deep}), outer_reader}, "READER_OUT");
    outer.with_map("inputs", {{through(depth(), "reader", "INPUT_VAR_1"),
                               through(depth(), "holder/deep", "CARRIED_UP")}})
         .with_output_variables({selected("reader", "READER_OUT")});
    const auto multi = create(outer);

    const std::vector<double> values = runFor(multi, 1);

    ASSERT_EQ(values.size(), 1u);
    EXPECT_EQ(source_of(values[0]), DEEP)
            << "the reader wrote " << values[0] << ", produced by instance "
            << source_of(values[0]) << " rather than " << DEEP
            << ", so the path named the module and then no value came through it, at depth "
            << depth();
}

/**
 * A path reaches a module's variable by the model's own name for it, past a rename.
 *
 * A publication is a symlink under a path and a rename only bare: `holder/deep/OUTPUT_TAG_1`
 * reaches the same leaf as `holder/deep/CARRIED_UP`, because a path is already scoped to one
 * module and that module's own spelling under it cannot collide with anything outside it.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, APathReachesAModulesOwnNameForAVariable) {
    static constexpr int DEEP = 6;

    auto deep = taggedModule("deep", DEEP, {}).with_outputs({{"OUTPUT_TAG_1", "CARRIED_UP"}});
    auto outer_reader = ngen::test::TestCpp::module()
                                .with_instance_name("reader")
                                .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                                .with_outputs({{"OUTPUT_VAR_1", "READER_OUT"}});
    // Written at the ROOT, which is an ancestor of both sides, so both halves are descents
    // into its own subtree. The reader stating it would be a sideways reference: `reader` sits
    // beside `holder` rather than above it, and naming the model's own name for it inside
    // another container is what the ancestry rule refuses.
    auto outer = holding(depth(), {composing("holder", {deep}), outer_reader}, "READER_OUT");
    outer.with_map("inputs", {{through(depth(), "reader", "INPUT_VAR_1"),
                               through(depth(), "holder/deep", "OUTPUT_TAG_1")}})
         .with_output_variables({selected("reader", "READER_OUT")});
    const auto multi = create(outer);

    const std::vector<double> values = runFor(multi, 1);

    ASSERT_EQ(values.size(), 1u);
    EXPECT_EQ(source_of(values[0]), DEEP)
            << "a path spelling the model's own name for a published variable did not reach it, "
               "at depth " << depth();
}

/**
 * A field answered by a forcing is described by the forcing, not left blank.
 *
 * A field's description and its value are two halves of one answer, and both are asked of
 * whoever answers for the value -- which for a forcing echoed to output is the forcing
 * provider rather than any submodule.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AFieldAnsweredByAForcingCarriesTheForcingsUnits) {
    static constexpr const char *a_forcing = "land_surface_air__pressure";
    auto only = ngen::test::TestCpp::module()
                        .with_instance_name("only")
                        .with_inputs(fed_by_the_forcing())
                        .with_outputs({{"OUTPUT_VAR_1", "COMPUTED"}});
    const auto multi = create(holding(depth(), {only}, "COMPUTED")
                                      .with_output_variables({a_forcing, selected("only", "COMPUTED")}));

    const std::vector<utils::OutputField> fields = multi->get_output_fields();

    ASSERT_EQ(fields.size(), 2u);
    ASSERT_EQ(fields[0].source_name, a_forcing);
    // What the forcing itself reports, rather than spelled out here: this says the field is
    // described by its source, not what that source happens to call its units today.
    EXPECT_EQ(fields[0].units, forcingProvider().units_of(a_forcing))
            << "a field answered by a forcing was not described by the forcing";
    EXPECT_TRUE(fields[0].units.has_value())
            << "the forcing this case reads reports no units for '" << a_forcing
            << "', so this case cannot tell a described field from an undescribed one";
    // The module's own field is described by its submodule, as before.
    EXPECT_EQ(fields[1].source_name, here("only", "COMPUTED"));
}

/**
 * A routed runoff reaches a nexus as its own answer, produced by the module it names.
 *
 * The whole point of routing: a catchment realized as an ensemble answers once per member
 * rather than once. The tags make a misrouted read visible -- each answer has to carry the
 * number of the instance the configuration named, not of whichever one came last.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, EachRoutedRunoffIsItsOwnAnswer) {
    static constexpr int LEFT = 2;
    static constexpr int RIGHT = 5;

    auto left = taggedModule("left", LEFT).with_outputs({{"OUTPUT_TAG_1", "DEPTH"}});
    auto right = taggedModule("right", RIGHT).with_outputs({{"OUTPUT_TAG_1", "DEPTH"}});
    const auto multi = create(holding_routed(depth(), {left, right}, "DEPTH", {"DEPTH"}));

    const std::map<std::string, double> answered = contributionsOf(multi, 0);

    ASSERT_EQ(answered.size(), 2u)
            << "a catchment realized as two members answered " << answered.size()
            << " time(s), at depth " << depth();
    const std::string from_left = through(depth(), "left", "DEPTH");
    const std::string from_right = through(depth(), "right", "DEPTH");
    ASSERT_EQ(answered.count(from_left), 1u) << "nothing arrived as '" << from_left << "'";
    ASSERT_EQ(answered.count(from_right), 1u) << "nothing arrived as '" << from_right << "'";
    EXPECT_EQ(source_of(answered.at(from_left)), LEFT)
            << "the answer named for 'left' was produced by instance "
            << source_of(answered.at(from_left));
    EXPECT_EQ(source_of(answered.at(from_right)), RIGHT);
}

/**
 * A composition routing nothing answers once, under its own identity.
 *
 * Every configuration written before routing existed, and every one running a single model.
 * The answer is its `main_output_variable`, which is what it always was.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, ACompositionRoutingNothingAnswersOnce) {
    auto only = taggedModule("only", 1).with_outputs({{"OUTPUT_TAG_1", "DEPTH"}});
    const auto multi = create(holding(depth(), {only}, "DEPTH"));

    const auto answers = multi->get_response(0, 3600);

    ASSERT_EQ(answers.size(), 1u)
            << "a composition that routes nothing answered more than once, at depth "
            << depth();
    EXPECT_EQ(answers.begin()->first, ngen::FormulationNameRegistry::unnamed)
            << "the one answer of a composition that routes nothing was not the unnamed "
               "formulation, so it would not reach a nexus.";
}

/**
 * What will be contributed is known before the first step, not discovered during it.
 *
 * A run prepares an output per routed runoff from this, so a disagreement between what is
 * prepared and what arrives is invisible -- an output written to by nothing, or a contribution
 * with nowhere to go, and a run that finishes either way.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, WhatWillBeContributedIsKnownBeforeTheRun) {
    auto left = taggedModule("left", 2).with_outputs({{"OUTPUT_TAG_1", "DEPTH"}});
    auto right = taggedModule("right", 5).with_outputs({{"OUTPUT_TAG_1", "DEPTH"}});
    const auto multi = create(holding_routed(depth(), {left, right}, "DEPTH", {"DEPTH"}));

    std::vector<std::string> promised;
    for (const auto id : multi->response_ids())
        promised.push_back(ngen::FormulationNameRegistry::name(id));

    EXPECT_EQ(promised, (std::vector<std::string>{through(depth(), "left", "DEPTH"),
                                                  through(depth(), "right", "DEPTH")}));

    // And what actually arrives is exactly that, which is the agreement a run depends on.
    std::vector<std::string> arrived;
    for (const auto &[formulation, value] : multi->get_response(0, 3600))
        arrived.push_back(ngen::FormulationNameRegistry::name(formulation));
    EXPECT_EQ(arrived, promised) << "a contribution arrived that no output was prepared for";
}

/** A composition that routes nothing yields the unnamed response (main output variable). */
TEST_P(Bmi_Nested_Multi_Depth_Test, ACompositionRoutingNothingPromisesTheUnnamedOne) {
    auto only = taggedModule("only", 1).with_outputs({{"OUTPUT_TAG_1", "DEPTH"}});
    const auto multi = create(holding(depth(), {only}, "DEPTH"));

    const std::vector<ngen::FormulationNameRegistry::Id> promised = multi->response_ids();

    // Said as a count and then as a name, because an id is a dense integer whose particular
    // value says nothing: a failure on either half should read as what went wrong.
    ASSERT_EQ(promised.size(), 1u)
            << "a composition routing nothing promised " << promised.size()
            << " contributions, where the one it gives is its main output";
    EXPECT_EQ(promised.front(), ngen::FormulationNameRegistry::unnamed)
            << "that one was promised under '"
            << ngen::FormulationNameRegistry::name(promised.front())
            << "' rather than the unnamed id. What is promised here is what a run prepares an "
               "output for, so a name that never arrives leaves that output holding nothing";
}

/** Routing a name no module beneath that level produces is refused while the config is read. */
TEST_P(Bmi_Nested_Multi_Depth_Test, RoutingANameNothingProducesIsRefused) {
    auto only = taggedModule("only", 1).with_outputs({{"OUTPUT_TAG_1", "DEPTH"}});

    EXPECT_THROW(create(holding_routed(depth(), {only}, "DEPTH", {"ABSENT"})),
                 realization::ConfigurationException)
            << "a runoff nothing produces was accepted, so a nexus would wait for a "
               "contribution that never comes, at depth " << depth();
}

/** Routing one value twice would add it to itself at the nexus, and is refused. */
TEST_P(Bmi_Nested_Multi_Depth_Test, RoutingOneValueTwiceIsRefused) {
    auto only = taggedModule("only", 1).with_outputs({{"OUTPUT_TAG_1", "DEPTH"}});

    EXPECT_THROW(create(holding_routed(depth(), {only}, "DEPTH", {"DEPTH", here("only", "DEPTH")})),
                 realization::ConfigurationException);
}

/** One module routing several of its own variables contributes each separately. */
TEST_P(Bmi_Nested_Multi_Depth_Test, OneModuleMayRouteSeveralOfItsOwnVariables) {
    static constexpr int ONLY = 3;

    auto only = taggedModule("only", ONLY)
                        .with_outputs({{"OUTPUT_TAG_1", "FAST"}, {"OUTPUT_TAG_2", "SLOW"}});
    const auto multi =
            create(holding_routed(depth(), {only}, "FAST", {"FAST", "SLOW"}));

    const std::map<std::string, double> answered = contributionsOf(multi, 0);

    ASSERT_EQ(answered.size(), 2u)
            << "two variables of one module collapsed into one contribution, at depth "
            << depth();
    // Each tagged output carries which of them it is, so the two answers are told apart by
    // more than their names: FAST is the module's first and SLOW its second.
    EXPECT_EQ(answered.at(through(depth(), "only", "FAST")), tagged(ONLY, 1));
    EXPECT_EQ(answered.at(through(depth(), "only", "SLOW")), tagged(ONLY, 2));
}


/* ------------------------------------------------------------------------------------------
 * What a run does with a value whose units it cannot convert
 *
 * The test model declares OUTPUT_TAG_n in metres and OUTPUT_VAR_1 in `mm/s`, so reading one
 * into the other is a pair udunits cannot relate -- which is the shape every case here needs
 * and the shape most of this suite runs through without noticing, because the default carries
 * on. @see realization::config::UnitConversionPolicy
 * --------------------------------------------------------------------------------------- */

/** The default carries on, which is what ngen has always done and what this suite relies on. */
TEST_P(Bmi_Nested_Multi_Depth_Test, AnUnconvertiblePairCarriesOnByDefault) {
    auto producer = taggedModule("producer", 3, {}).with_outputs({{"OUTPUT_TAG_1", "CROSSED"}});
    auto consumer = ngen::test::TestCpp::module()
                            .with_instance_name("consumer")
                            .with_inputs({{"INPUT_VAR_1", "CROSSED"},
                                          {"INPUT_VAR_2", "land_surface_air__pressure"}})
                            .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});

    // A step, not just a build: an input is filled before every update, so the crossing is at
    // the first step rather than while the configuration is read.
    const auto multi = create(holding(depth(), {producer, consumer}, "COPIED")
                                      .with_output_variables({selected("consumer", "COPIED")}));
    EXPECT_NO_THROW(runFor(multi, 1));
}

/** `strict` stops the run, naming both units and the entry that would let this one through. */
TEST_P(Bmi_Nested_Multi_Depth_Test, StrictStopsAnUnconvertiblePair) {
    auto producer = taggedModule("producer", 3, {}).with_outputs({{"OUTPUT_TAG_1", "CROSSED"}});
    auto consumer = ngen::test::TestCpp::module()
                            .with_instance_name("consumer")
                            .with_inputs({{"INPUT_VAR_1", "CROSSED"},
                                          {"INPUT_VAR_2", "land_surface_air__pressure"}})
                            .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});
    auto outer = holding(depth(), {producer, consumer}, "COPIED");
    outer.with_output_variables({selected("consumer", "COPIED")}).with_unit_conversion("strict");

    const auto multi = create(outer);
    try {
        runFor(multi, 1);
        FAIL() << "a value whose units could not be converted was used under 'strict'";
    } catch (const std::exception &e) {
        const std::string said = e.what();
        // Both ends, because both are what a reader needs to decide which one is wrong.
        EXPECT_NE(unwrapped(said).find("'m'"), std::string::npos) << said;
        EXPECT_NE(unwrapped(said).find("'mm/s'"), std::string::npos) << said;
        // And the entry to paste, so what to write is read off the message.
        EXPECT_NE(unwrapped(said).find("\"from\": \"m\", \"to\": \"mm/s\""), std::string::npos)
                << "the refusal did not say what would let this one conversion through: " << said;
    }
}

/**
 * Naming a conversion lets that one through and leaves every other one stopping the run.
 *
 * The point of naming them rather than relaxing the run: a modeller who knows what one
 * mislabelled pair means does not thereby accept a different mislabelling elsewhere in the
 * same tree.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, NamingAConversionRelaxesThatOneAlone) {
    auto producer = taggedModule("producer", 3, {}).with_outputs({{"OUTPUT_TAG_1", "CROSSED"}});
    auto consumer = ngen::test::TestCpp::module()
                            .with_instance_name("consumer")
                            .with_inputs({{"INPUT_VAR_1", "CROSSED"},
                                          {"INPUT_VAR_2", "land_surface_air__pressure"}})
                            .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});

    // Both crossings this configuration makes, and no more: the producer's metres filling an
    // input declared `mm/s`, and the consumer's `mm/s` read back as the depth a response is.
    // Naming one and not the other leaves the other stopping the run, which is the point.
    auto named = holding(depth(), {producer, consumer}, "COPIED");
    named.with_output_variables({selected("consumer", "COPIED")})
         .with_relaxed_conversions({{"m", "mm/s"}, {"mm/s", "m"}});
    EXPECT_NO_THROW(runFor(create(named), 1))
            << "the conversion the configuration named was still refused";

    // A different pair, leaving both of this configuration's own still unnamed -- which is what
    // tells naming conversions apart from asking for 'relaxed'.
    auto other = holding(depth(), {producer, consumer}, "COPIED");
    other.with_output_variables({selected("consumer", "COPIED")})
         .with_relaxed_conversions({{"kg m-2 s-1", "mm s-1"}});
    // Built on its own, so what stops it is the crossing at the first step and not a
    // configuration refused for some reason of its own.
    const auto unnamed = create(other);
    try {
        runFor(unnamed, 1);
        FAIL() << "naming one conversion let an unrelated one through as well";
    } catch (const std::exception &e) {
        const std::string said = e.what();
        EXPECT_NE(unwrapped(said).find("'m'"), std::string::npos) << said;
        EXPECT_NE(unwrapped(said).find("'mm/s'"), std::string::npos)
                << "the run was stopped by something other than the pair this configuration "
                   "left unnamed: " << said;
    }
}

/**
 * A composition answers with its main output variable whichever order its modules sit in.
 *
 * The module that answers is looked for among the names each module SELECTS TO WRITE, while
 * the name looked for may be what this level PUBLISHES a variable as -- two different lists.
 * A search finding nothing in the first is left where it started, at the primary module, which
 * need not have the variable at all, so the order `modules` are written in would decide
 * whether the first step throws.
 *
 * Asked at both orders, because one order answering on its own says nothing.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, TheMainOutputIsFoundWhicheverOrderTheModulesSitIn) {
    const auto a_pair = [this](bool producer_first) {
        auto producer = ngen::test::TestCpp::module()
                                .with_instance_name("producer")
                                .with_inputs(fed_by_the_forcing())
                                // Published, so the main output below is NOT a BMI spelling.
                                .with_outputs({{"OUTPUT_VAR_1", "ANSWERED"}});
        auto other = ngen::test::TestCpp::module()
                             .with_instance_name("other")
                             .with_inputs(fed_by_the_forcing())
                             .with_outputs({{"OUTPUT_VAR_1", "UNRELATED"}});
        std::vector<ngen::test::FormulationMock> held;
        if (producer_first) held = {producer, other};
        else held = {other, producer};
        auto outer = holding(depth(), held, "ANSWERED");
        outer.with_output_variables({selected("producer", "ANSWERED")}).with_unit_conversion("relaxed");
        return outer;
    };

    for (const bool producer_first : {true, false}) {
        const auto multi = create(a_pair(producer_first));
        // A response, not just a build: the module is asked for the variable on the first step.
        EXPECT_NO_THROW(multi->get_response(0, 3600))
                << "the main output variable was not found with the producer configured "
                << (producer_first ? "first" : "second");
    }
}

/**
 * A composition naming a `main_output_variable` contributes THAT value, not the default.
 *
 * The key is the single-valued form of `runoff_depth_variables` written on a collection: the
 * one routable variable this level declares for everything it holds. A composition has no
 * model, but it does have a namespace, so naming a variable in it says something well formed.
 *
 * A contribution reaches the nexus under the DECLARING LEVEL's own identity, which at the
 * root is the unnamed formulation.
 *
 * The FIRST module is named although the last is the default, so answering with the declared
 * value and answering with the default are told apart.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, ACompositionContributesTheMainOutputItNames) {
    static constexpr int FIRST = 2;
    static constexpr int LAST = 5;

    auto first = taggedModule("first", FIRST).with_outputs({{"OUTPUT_TAG_1", "FIRST_DEPTH"}});
    auto last = taggedModule("last", LAST).with_outputs({{"OUTPUT_TAG_1", "LAST_DEPTH"}});
    auto outer = holding(depth(), {first, last}, "");
    outer.with_main_output("FIRST_DEPTH");

    const auto multi = create(outer);
    const auto answers = multi->get_response(0, 3600);

    ASSERT_EQ(answers.size(), 1u)
            << "a composition declaring one value contributed " << answers.size()
            << " time(s), at depth " << depth();
    EXPECT_EQ(answers.begin()->first, ngen::FormulationNameRegistry::unnamed)
            << "the declared value did not reach the nexus under this formulation's own "
               "identity, so a single-level run would write somewhere it never wrote";

    const std::map<std::string, double> by_name = contributionsOf(multi, 0);
    ASSERT_EQ(by_name.size(), 1u);
    EXPECT_EQ(source_of(by_name.begin()->second), FIRST)
            << "the composition answered with instance " << source_of(by_name.begin()->second)
            << " rather than the one it named, so the default was taken over the declaration";
}

/**
 * Each level that declares one contributes it, and the nexus tells them apart.
 *
 * Two containers, each declaring the one routable variable for what it holds. The root
 * declares nothing, so what it contributes is what THEY declare -- the union across siblings
 * -- and each arrives under its own declaring level's identity, which is what lets a nexus
 * keeping a running sum per formulation hold them apart instead of adding them together.
 *
 * This is the whole point of the key composing rather than being the root's alone: a member
 * says once what it contributes, and every level above answers for it without restating it.
 */
TEST_F(Bmi_Nested_Multi_Test, EachLevelDeclaringOneContributesItUnderItsOwnName) {
    static constexpr int IN_A = 2;
    static constexpr int IN_B = 5;

    auto a1 = taggedModule("a1", IN_A).with_outputs({{"OUTPUT_TAG_1", "A_DEPTH"}});
    auto b1 = taggedModule("b1", IN_B).with_outputs({{"OUTPUT_TAG_1", "B_DEPTH"}});
    auto held_a = composing("A", {a1});
    held_a.with_main_output("A_DEPTH");
    auto held_b = composing("B", {b1});
    held_b.with_main_output("B_DEPTH");

    const auto answered = contributionsOf(create(composing("root_multi", {held_a, held_b})), 0);

    ASSERT_EQ(answered.size(), 2u)
            << "two levels each declaring one value contributed " << answered.size()
            << " time(s) between them";
    ASSERT_EQ(answered.count("A"), 1u) << "nothing arrived under 'A', the outer level's own "
                                          "declaration";
    ASSERT_EQ(answered.count("B"), 1u) << "nothing arrived under 'B', the inner level's own "
                                          "declaration";
    EXPECT_EQ(source_of(answered.at("A")), IN_A);
    EXPECT_EQ(source_of(answered.at("B")), IN_B);
}

/**
 * A level declaring one stands in for what it holds, rather than adding to it.
 *
 * The same water would otherwise reach the nexus twice: once as the level that produced it
 * declared it, and again as an ancestor whose own declaration already accounts for it. An
 * outer declaration wins outright for its subtree, which is the rule `runoff_depth_variables`
 * composes by and the reason it composes by it.
 */
TEST_F(Bmi_Nested_Multi_Test, ALevelDeclaringOneStandsInForWhatItHolds) {
    auto a1 = taggedModule("a1", 2).with_outputs({{"OUTPUT_TAG_1", "A_DEPTH"}});
    auto held = composing("A", {a1});
    held.with_main_output("A_DEPTH");
    auto root = composing("root_multi", {held});
    root.with_main_output("A_DEPTH");

    const auto answers = create(root)->get_response(0, 3600);

    ASSERT_EQ(answers.size(), 1u)
            << "the same water reached the nexus " << answers.size() << " times";
    EXPECT_EQ(answers.begin()->first, ngen::FormulationNameRegistry::unnamed)
            << "the one contribution was not the outermost level's, so an inner declaration "
               "outranked the ancestor that already accounts for it";
}

/**
 * A main output several modules offer contributes EACH of them, told apart by its producer.
 *
 * The ensemble, and the A/B comparison, exactly: two members producing the same variable are
 * two answers about different water, and naming it once contributes both. Each is qualified
 * by the path that reaches it, which is what gives the nexus unique names to hold them apart
 * rather than adding them into one account.
 *
 * The same rule a selection labels its fields by -- the name as written where it names one
 * thing, most qualified where it does not -- so the two places a name may expand answer it
 * the same way.
 */
TEST_F(Bmi_Nested_Multi_Test, AMainOutputSeveralModulesOfferContributesEachOfThem) {
    static constexpr int LEFT = 2;
    static constexpr int RIGHT = 5;

    auto left = taggedModule("left", LEFT).with_outputs({{"OUTPUT_TAG_1", "DEPTH"}});
    auto right = taggedModule("right", RIGHT).with_outputs({{"OUTPUT_TAG_1", "DEPTH"}});
    auto root = composing("root_multi", {left, right});
    root.with_main_output("DEPTH");

    const auto answered = contributionsOf(create(root), 0);

    ASSERT_EQ(answered.size(), 2u)
            << "a catchment realized as two members contributed " << answered.size()
            << " time(s)";
    ASSERT_EQ(answered.count("left/DEPTH"), 1u) << "nothing arrived as 'left/DEPTH'";
    ASSERT_EQ(answered.count("right/DEPTH"), 1u) << "nothing arrived as 'right/DEPTH'";
    EXPECT_EQ(source_of(answered.at("left/DEPTH")), LEFT);
    EXPECT_EQ(source_of(answered.at("right/DEPTH")), RIGHT);
}

/**
 * What a level routes supersedes a `main_output_variable` anywhere, rather than refusing.
 *
 * Stating both is allowed, and `runoff_depth_variables` is the one that answers. The two say
 * different things -- one names what reaches a nexus, the other what a composition offers
 * when nothing is routed -- so holding both is not a contradiction to refuse, and the one
 * that names a contribution outright is the one that means it.
 *
 * Here the root routes one module and names another as its main output. What reaches the
 * nexus is what was routed.
 */
TEST_F(Bmi_Nested_Multi_Test, WhatIsRoutedSupersedesAMainOutputVariable) {
    static constexpr int ROUTED = 2;
    static constexpr int NAMED = 5;

    auto routed = taggedModule("routed", ROUTED).with_outputs({{"OUTPUT_TAG_1", "ROUTED"}});
    auto named = taggedModule("named", NAMED).with_outputs({{"OUTPUT_TAG_1", "NAMED"}});
    auto root = composing("root_multi", {routed, named});
    root.with_main_output("NAMED").with_runoff_depth_variables({"ROUTED"});

    const auto answered = contributionsOf(create(root), 0);

    ASSERT_EQ(answered.size(), 1u)
            << "a level naming both ways of contributing contributed " << answered.size()
            << " time(s)";
    ASSERT_EQ(answered.count("routed/ROUTED"), 1u)
            << "what arrived was not what the level routed";
    EXPECT_EQ(source_of(answered.at("routed/ROUTED")), ROUTED);
}

/**
 * A level's routing is not suppressed by a `main_output_variable` on a level ABOVE it.
 *
 * The one place the two keys do not share the level-wise rule. A `main_output_variable` says
 * what a level offers when nothing beneath it is routed, so it has nothing to say about a
 * level that routes: a declaration naming a contribution outright is not silenced by one
 * naming a default above it.
 */
TEST_F(Bmi_Nested_Multi_Test, AnOuterMainOutputDoesNotSuppressRoutingBeneathIt) {
    static constexpr int DEEP = 4;

    auto a1 = taggedModule("a1", DEEP).with_outputs({{"OUTPUT_TAG_1", "A_DEPTH"}});
    auto held = composing("A", {a1});
    held.with_runoff_depth_variables({"A_DEPTH"});
    auto root = composing("root_multi", {held});
    root.with_main_output("A_DEPTH");

    const auto answered = contributionsOf(create(root), 0);

    ASSERT_EQ(answered.size(), 1u);
    ASSERT_EQ(answered.count("A/a1/A_DEPTH"), 1u)
            << "the nested level's routing was suppressed by the main_output_variable above it";
    EXPECT_EQ(source_of(answered.at("A/a1/A_DEPTH")), DEEP);
}

/**
 * A `main_output_variable` the level's own namespace does not offer is refused at build.
 *
 * A level declares what it contributes in ITS vocabulary: a variable of a module it holds
 * directly, a name one of the compositions it holds publishes upward, or a path reaching
 * further down. Refused while the configuration is read rather than at the first step, when a
 * run has opened its output files and taken a partition.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AMainOutputTheNamespaceDoesNotOfferIsRefused) {
    auto only = ngen::test::TestCpp::module()
                        .with_instance_name("only")
                        .with_inputs(fed_by_the_forcing())
                        .with_outputs({{"OUTPUT_VAR_1", "SOMETHING"}});
    auto outer = holding(depth(), {only}, "");
    outer.with_main_output("NOTHING_OFFERS_THIS")
         .with_output_variables({selected("only", "SOMETHING")})
         .with_unit_conversion("relaxed");

    try {
        create(outer);
        FAIL() << "a composition declared a value nothing beneath it offers";
    } catch (const std::exception &e) {
        const std::string said = e.what();
        EXPECT_NE(unwrapped(said).find("NOTHING_OFFERS_THIS"), std::string::npos) << said;
        EXPECT_NE(unwrapped(said).find("no module beneath it offers that name"), std::string::npos) << said;
    }
}

/**
 * The deprecated `default_output_values` says about a slot what the row form says.
 *
 * A level naming a default for an identifier is read as every slot of that level reading that
 * identifier taking the value from the start of the step, standing in with that number over the
 * first one. So a configuration written the old way keeps its meaning: the backward read is
 * accepted, the first step reads the number named, and the steps after it read the producer a
 * step behind.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, TheDeprecatedDefaultIsReadAsAStatementAboutTheSlot) {
    static constexpr double first_step = 42.0;

    auto reader = ngen::test::TestCpp::module()
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"},
                                        {"INPUT_VAR_1", "MOVES"}})
                          .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});
    auto producer = ngen::test::TestCpp::module()
                            .with_instance_name("producer")
                            .with_inputs(fed_by_the_forcing())
                            .with_outputs({{"OUTPUT_VAR_1", "MOVES"}});
    // The reader is configured FIRST, so without the declaration this read runs backwards and
    // the configuration is refused. Nothing on the slot says otherwise -- the level does.
    auto outer = holding_defaulted(depth(), {reader, producer}, "MOVES",
                                   {{"MOVES", first_step}});
    outer.with_output_variables({selected("producer", "MOVES")}).with_unit_conversion("relaxed");
    const auto multi = create(outer);

    constexpr int steps = 3;
    std::vector<double> produced, read_back;
    for (int step = 0; step < steps; ++step) {
        multi->get_response(step, 3600);
        produced.push_back(multi->get_value(
                CatchmentAggrDataSelector(catchment_id, here("producer", "MOVES"), 0, 0, ""),
                data_access::MEAN));
        read_back.push_back(multi->get_value(
                CatchmentAggrDataSelector(catchment_id, here("reader", "COPIED"), 0, 0, ""),
                data_access::MEAN));
    }

    ASSERT_NE(produced.front(), produced.back())
            << "the producer's value did not move, so this case cannot tell a lagged read from "
               "a current one";
    EXPECT_EQ(read_back[0], first_step)
            << "the first step read " << read_back[0] << " where the deprecated key named "
            << first_step;
    for (int step = 1; step < steps; ++step)
        EXPECT_EQ(read_back[step], produced[step - 1])
                << "at step " << step << " the reader held " << read_back[step]
                << ", where the value from the start of that step was " << produced[step - 1];
}

/**
 * What a slot says about itself outranks what the level said about the name.
 *
 * The two can disagree, and a statement about one read is the more particular of the two. Here
 * the level names a default for the identifier and the slot says it takes THIS step's value, so
 * the slot wins and the read is answered from the producer of the same step.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AStatedTimingOutranksTheDeprecatedDefault) {
    auto producer = ngen::test::TestCpp::module()
                            .with_instance_name("producer")
                            .with_inputs(fed_by_the_forcing())
                            .with_outputs({{"OUTPUT_VAR_1", "MOVES"}});
    auto reader = ngen::test::TestCpp::module()
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                          .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});
    reader.with_input_timing("INPUT_VAR_1", "MOVES", "current_step");
    // The producer is configured first, so this step's value is there to be read.
    auto outer = holding_defaulted(depth(), {producer, reader}, "MOVES",
                                   {{"MOVES", 42.0}});
    outer.with_output_variables({selected("producer", "MOVES")}).with_unit_conversion("relaxed");
    const auto multi = create(outer);

    constexpr int steps = 3;
    std::vector<double> produced, read_back;
    for (int step = 0; step < steps; ++step) {
        multi->get_response(step, 3600);
        produced.push_back(multi->get_value(
                CatchmentAggrDataSelector(catchment_id, here("producer", "MOVES"), 0, 0, ""),
                data_access::MEAN));
        read_back.push_back(multi->get_value(
                CatchmentAggrDataSelector(catchment_id, here("reader", "COPIED"), 0, 0, ""),
                data_access::MEAN));
    }

    ASSERT_NE(produced.front(), produced.back())
            << "the producer's value did not move, so this case cannot tell this step's value "
               "from the one before it";
    for (int step = 0; step < steps; ++step)
        EXPECT_EQ(read_back[step], produced[step])
                << "at step " << step << " the reader held " << read_back[step]
                << " where its producer computed " << produced[step] << " in the same step";
}

/**
 * `initialize` answers the first step, and nothing after it.
 *
 * The step a declared read has no previous value for. Every later step is answered by what the
 * producer held when the step opened -- @see ADeclaredReadMeansTheSameInEitherOrder -- and the
 * first has nothing before it, so without this the reader is handed whatever the producing
 * model initialized its output to: a number the configuration did not ask for and cannot see.
 *
 * Measured over three steps against a value that moves, so that "the configured value once"
 * and "the configured value always" are told apart.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, InitializeAnswersTheFirstStepAndNothingAfterIt) {
    static constexpr double first_step = 42.0;

    auto reader = ngen::test::TestCpp::module()
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                          .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});
    reader.with_lagged_input("INPUT_VAR_1", "MOVES", first_step);
    auto producer = ngen::test::TestCpp::module()
                            .with_instance_name("producer")
                            .with_inputs(fed_by_the_forcing())
                            .with_outputs({{"OUTPUT_VAR_1", "MOVES"}});
    auto outer = holding(depth(), {reader, producer}, "MOVES");
    outer.with_output_variables({selected("producer", "MOVES")}).with_unit_conversion("relaxed");
    const auto multi = create(outer);

    constexpr int steps = 3;
    std::vector<double> produced, read_back;
    for (int step = 0; step < steps; ++step) {
        multi->get_response(step, 3600);
        produced.push_back(multi->get_value(
                CatchmentAggrDataSelector(catchment_id, here("producer", "MOVES"), 0, 0, ""),
                data_access::MEAN));
        read_back.push_back(multi->get_value(
                CatchmentAggrDataSelector(catchment_id, here("reader", "COPIED"), 0, 0, ""),
                data_access::MEAN));
    }

    ASSERT_NE(produced.front(), produced.back())
            << "the producer's value did not move, so this case cannot tell the configured "
               "first step from a value that simply never changed";

    EXPECT_EQ(read_back[0], first_step)
            << "the first step read " << read_back[0] << " where the configuration asked for "
            << first_step << ", so `initialize` named a value nothing used";
    // And then it steps aside: the later steps are the producer a step behind, as they would be
    // without any `initialize` at all.
    for (int step = 1; step < steps; ++step)
        EXPECT_EQ(read_back[step], produced[step - 1])
                << "at step " << step << " the reader held " << read_back[step]
                << ", where the value from the start of that step was " << produced[step - 1]
                << " -- the stand-in did not step aside";
}

/**
 * A declared read means the same thing whichever order the pair is configured in.
 *
 * This is the point of being able to declare it. The value is KEPT at the step boundary, before
 * any module of the step has run, so what the reader is answered with does not depend on where
 * its producer sits in `modules` -- a fact about the list, which the declaration is supposed to
 * be independent of.
 *
 * Reading the producer live is right only while that producer runs LATER: it has not recomputed
 * yet, so what it holds already is the start-of-step value. Configured the other way round it
 * has recomputed, and a live read quietly returns this step's value instead -- the annotation
 * accepted and not honoured, which is the failure this whole key exists to prevent.
 *
 * So both orders are asked, against a value that moves, and held to the same answer.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, ADeclaredReadMeansTheSameInEitherOrder) {
    const auto readings = [this](bool reader_first) {
        auto reader = ngen::test::TestCpp::module()
                              .with_instance_name("reader")
                              .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                              .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});
        reader.with_lagged_input("INPUT_VAR_1", "MOVES");
        auto producer = ngen::test::TestCpp::module()
                                .with_instance_name("producer")
                                .with_inputs(fed_by_the_forcing())
                                .with_outputs({{"OUTPUT_VAR_1", "MOVES"}});
        std::vector<ngen::test::FormulationMock> held;
        if (reader_first) held = {reader, producer};
        else held = {producer, reader};
        auto outer = holding(depth(), held, "MOVES");
        outer.with_output_variables({selected("producer", "MOVES")}).with_unit_conversion("relaxed");
        const auto multi = create(outer);

        std::vector<std::pair<double, double>> per_step;  // producer, reader
        for (int step = 0; step < 3; ++step) {
            multi->get_response(step, 3600);
            per_step.emplace_back(
                    multi->get_value(CatchmentAggrDataSelector(catchment_id, here("producer", "MOVES"),
                                                               0, 0, ""), data_access::MEAN),
                    multi->get_value(CatchmentAggrDataSelector(catchment_id, here("reader", "COPIED"),
                                                               0, 0, ""), data_access::MEAN));
        }
        return per_step;
    };

    const auto reader_first = readings(true);
    const auto producer_first = readings(false);

    ASSERT_NE(reader_first.front().first, reader_first.back().first)
            << "the producer's value did not move, so neither order can be told from the other";

    for (std::size_t step = 0; step < reader_first.size(); ++step) {
        EXPECT_EQ(reader_first[step].second, producer_first[step].second)
                << "at step " << step << " the reader held " << reader_first[step].second
                << " with itself configured first and " << producer_first[step].second
                << " with its producer first, so the declaration means two different things "
                   "depending on the order of `modules`";
    }
    // And what it means is the start of the step, in both.
    for (std::size_t step = 1; step < producer_first.size(); ++step)
        EXPECT_EQ(producer_first[step].second, producer_first[step - 1].first)
                << "at step " << step << ", with the producer configured FIRST, the reader held "
                << producer_first[step].second << " where the start of that step was "
                << producer_first[step - 1].first;
}


/* ------------------------------------------------------------------------------------------
 * What a start-of-step read is refused for
 *
 * Three statements a configuration can make that the timing cannot keep. Each is a case where
 * the read would otherwise be accepted and answered with something other than what was asked
 * for, which is the failure the timing exists to prevent.
 * --------------------------------------------------------------------------------------- */

/**
 * A start-of-step read of the forcing is refused: there is no update to come before.
 *
 * A forcing reads BY PERIOD, so every read of one is already the value for the step asked
 * for -- there is no earlier value of it to keep. Refused rather than ignored: a configuration
 * that says which value of the step it wants and is handed the other one is exactly what
 * saying so is meant to rule out.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AStartOfStepReadOfTheForcingIsRefused) {
    auto only = ngen::test::TestCpp::module()
                        .with_instance_name("only")
                        .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                        .with_outputs({{"OUTPUT_VAR_1", "COMPUTED"}});
    only.with_lagged_input("INPUT_VAR_1", "land_surface_wind__x_component_of_velocity");
    auto outer = holding(depth(), {only}, "COMPUTED");
    outer.with_output_variables({selected("only", "COMPUTED")}).with_unit_conversion("relaxed");

    try {
        create(outer);
        FAIL() << "a start-of-step read of the forcing was accepted";
    } catch (const std::exception &e) {
        const std::string said = e.what();
        EXPECT_NE(unwrapped(said).find("cannot take the framework forcing variable"), std::string::npos) << said;
        EXPECT_NE(unwrapped(said).find("current_step"), std::string::npos)
                << "the refusal did not say what the forcing does have: " << said;
    }
}

/**
 * A start-of-step read of a multi-valued variable is accepted, not refused.
 *
 * What is kept at the boundary is as many values as the variable has, so the arrangement
 * stands. This pins the arrangement being accepted and the variable genuinely having several;
 * @ref AStartOfStepReadOfAnArrayHandsOverEveryValue follows the values through to the reader.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AStartOfStepReadOfAnArrayIsAccepted) {
    auto producer = ngen::test::TestCpp::module()
                            .with_instance_name("producer")
                            .with_inputs(fed_by_the_forcing())
                            .with_outputs({{"OUTPUT_VAR_3", "CARRIES_THREE"}});
    auto reader = ngen::test::TestCpp::module()
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                          .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});
    reader.with_lagged_input("INPUT_VAR_1", "CARRIES_THREE");
    auto outer = holding(depth(), {producer, reader}, "COPIED");
    outer.with_output_variables({selected("producer", "CARRIES_THREE")}).with_unit_conversion("relaxed");

    std::shared_ptr<Bmi_Multi_Formulation> built;
    ASSERT_NO_THROW(built = create(outer))
            << "a start-of-step read of a variable that has three values was refused";

    // Worth saying out loud: OUTPUT_VAR_3 accumulates +1/+2/+3 a step, so its three values do
    // differ. A variable whose values were all equal would make the whole question moot.
    built->get_response(0, 3600);
    built->get_response(1, 3600);
    const std::vector<double> carried = built->get_values(
            CatchmentAggrDataSelector(catchment_id, here("producer", "CARRIES_THREE"), 0, 0, ""),
            data_access::MEAN);
    ASSERT_EQ(carried.size(), 3u);
    EXPECT_NE(carried[0], carried[1])
            << "the producer's three values are equal, so nothing here is about arrays";
}

/** An `initialize` naming a different number of values than the variable has is refused. */
TEST_P(Bmi_Nested_Multi_Depth_Test, AnInitializeOfTheWrongSizeIsRefused) {
    auto producer = ngen::test::TestCpp::module()
                            .with_instance_name("producer")
                            .with_inputs(fed_by_the_forcing())
                            .with_outputs({{"OUTPUT_VAR_3", "CARRIES_THREE"}});
    auto reader = ngen::test::TestCpp::module()
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                          .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});
    // Two values for a variable that has three.
    reader.with_lagged_input("INPUT_VAR_1", "CARRIES_THREE", std::vector<double>{1.0, 2.0});
    auto outer = holding(depth(), {producer, reader}, "COPIED");
    outer.with_output_variables({selected("reader", "COPIED")}).with_unit_conversion("relaxed");

    try {
        create(outer);
        FAIL() << "an initialize two values long was accepted for a variable that has three";
    } catch (const std::exception &e) {
        const std::string said = e.what();
        EXPECT_NE(unwrapped(said).find("names 2 values for the first step"), std::string::npos) << said;
        EXPECT_NE(unwrapped(said).find("which has 3 values"), std::string::npos)
                << "the refusal did not say how many the variable has: " << said;
    }
}

/**
 * An `initialize` naming as many values as the variable has answers the first step with
 * all of them.
 *
 * Read back through ECHO_VAR_3, which is INPUT_VAR_3 unchanged, so what the reader was handed
 * is observable rather than inferred from the run not being refused. The named values stand in
 * for the producer and are converted into the reader's units as its values would be, so they
 * are read back in the producer's.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AnInitializeMayNameEveryValueTheVariableHas) {
    const std::vector<double> named{7.0, 8.0, 9.0};
    auto producer = ngen::test::TestCpp::module("producer_model", 0)
                            .with_instance_name("producer")
                            .with_inputs(fed_by_the_forcing())
                            .with_outputs({{"OUTPUT_VAR_3", "CARRIES_THREE"}});
    auto reader = ngen::test::TestCpp::module("reader_model", 6)
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                                        {"INPUT_VAR_2", "land_surface_air__pressure"}})
                          .with_outputs({{"ECHO_VAR_3", "SEEN"}});
    reader.with_lagged_input("INPUT_VAR_3", "CARRIES_THREE", named);
    auto outer = holding(depth(), {producer, reader}, "CARRIES_THREE");
    outer.with_output_variables({selected("producer", "CARRIES_THREE")}).with_unit_conversion("relaxed");
    const auto multi = create(outer);

    std::vector<std::vector<double>> seen;
    for (int step = 0; step < 2; ++step) {
        multi->get_response(step, 3600);
        seen.push_back(multi->get_values(
                CatchmentAggrDataSelector(catchment_id, here("reader", "SEEN"), 0, 0, "m"),
                data_access::MEAN));
    }

    ASSERT_EQ(seen[0].size(), named.size())
            << "the reader was handed " << seen[0].size() << " values on the first step where "
               "the configuration named " << named.size();
    for (std::size_t n = 0; n < named.size(); ++n)
        EXPECT_NEAR(seen[0][n], named[n], 1e-9)
                << "value " << n << " of the first step was " << seen[0][n]
                << " where the configuration named " << named[n];
    // And then they step aside, as the one-value form does.
    EXPECT_NE(seen[1], seen[0])
            << "the named values answered after the first step as well, so they stand in for "
               "the producer rather than seeding it";
}

/**
 * A start-of-step read of an array hands the reader every value, a step behind.
 *
 * Read back through ECHO_VAR_3, which is INPUT_VAR_3 unchanged, so what the reader was handed
 * for a three-valued input is observable from outside it. Every other output of this model
 * computes something, and a value a model made cannot be told from one it received.
 *
 * The producer is configured FIRST, the order in which reading it live would give this step's
 * values rather than the start of the step's. Both are read in millimetres so the one
 * conversion between the pair's declared units happens on both sides of the comparison.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AStartOfStepReadOfAnArrayHandsOverEveryValue) {
    auto producer = ngen::test::TestCpp::module("producer_model", 0)
                            .with_instance_name("producer")
                            .with_inputs(fed_by_the_forcing())
                            // OUTPUT_VAR_3 accumulates +1/+2/+3 a step: three values that
                            // differ from each other AND move every step.
                            .with_outputs({{"OUTPUT_VAR_3", "CARRIES_THREE"}});
    auto reader = ngen::test::TestCpp::module("reader_model", 6)
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                                        {"INPUT_VAR_2", "land_surface_air__pressure"}})
                          .with_outputs({{"ECHO_VAR_3", "SEEN"}});
    reader.with_lagged_input("INPUT_VAR_3", "CARRIES_THREE");
    auto outer = holding(depth(), {producer, reader}, "CARRIES_THREE");
    outer.with_output_variables({selected("producer", "CARRIES_THREE")}).with_unit_conversion("relaxed");
    const auto multi = create(outer);

    const auto in_millimetres = [&](const std::string &name) {
        return multi->get_values(
                CatchmentAggrDataSelector(catchment_id, name, 0, 0, "mm"), data_access::MEAN);
    };

    constexpr int steps = 3;
    std::vector<std::vector<double>> produced, seen;
    for (int step = 0; step < steps; ++step) {
        multi->get_response(step, 3600);
        produced.push_back(in_millimetres(here("producer", "CARRIES_THREE")));
        seen.push_back(in_millimetres(here("reader", "SEEN")));
    }

    ASSERT_EQ(produced.front().size(), 3u);
    // Worth saying out loud twice over: the three differ from one another, so a broadcast is
    // visible; and they move, so a stale value is visible too.
    ASSERT_NE(produced.front()[0], produced.front()[1])
            << "the producer's three values are equal, so a broadcast of one over them would "
               "be indistinguishable from keeping all three";
    ASSERT_NE(produced.front()[0], produced.back()[0])
            << "the producer's values did not move, so a start-of-step read cannot be told "
               "from a current one";

    for (int step = 1; step < steps; ++step) {
        ASSERT_EQ(seen[step].size(), 3u)
                << "the reader was handed " << seen[step].size() << " values at step " << step;
        for (std::size_t n = 0; n < 3; ++n)
            EXPECT_NEAR(seen[step][n], produced[step - 1][n], 1e-9)
                    << "at step " << step << " value " << n << " the reader was handed "
                    << seen[step][n] << ", where its producer held " << produced[step - 1][n]
                    << " at the start of that step and " << produced[step][n] << " by the end";
    }
}

/**
 * A timing statement addresses ONE read: `(module, slot)` is the address.
 *
 * Two slots of ONE module reading ONE identifier, with different timings, each honoured on its
 * own. That is what keying a statement by the slot buys: a key naming only the level and the
 * identifier would be shared by both, and declaring it for one would declare it for the other.
 *
 * The model computes OUTPUT_VAR_1 as INPUT_VAR_1 and OUTPUT_VAR_2 as twice INPUT_VAR_2, so what
 * each slot was handed is readable separately -- which is what makes "each on its own" a
 * measurement rather than a claim. The producer is configured FIRST, the order in which a
 * current-step read and a start-of-step read of the same producer differ.
 *
 * INPUT_VAR_2 is declared in Pa and the value is mm/s, which udunits will not relate; the run
 * asks for `relaxed` so that pass-through is allowed, since this case is about which STEP each
 * slot was answered from and not about units.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, ATimingStatementAddressesOneReadAlone) {
    auto producer = ngen::test::TestCpp::module("producer_model", 0)
                            .with_instance_name("producer")
                            .with_inputs(fed_by_the_forcing())
                            .with_outputs({{"OUTPUT_VAR_1", "MOVES"}});
    // Both slots read MOVES. INPUT_VAR_1 takes the start of the step; INPUT_VAR_2 says nothing
    // and so takes this step's value, which is the default.
    auto reader = ngen::test::TestCpp::module("reader_model", 0)
                          .with_instance_name("reader")
                          .with_inputs({{"INPUT_VAR_2", "MOVES"}})
                          .with_outputs({{"OUTPUT_VAR_1", "LAGGED"},
                                         {"OUTPUT_VAR_2", "TWICE_CURRENT"}});
    reader.with_lagged_input("INPUT_VAR_1", "MOVES");
    auto outer = holding(depth(), {producer, reader}, "MOVES");
    outer.with_output_variables({selected("producer", "MOVES")}).with_unit_conversion("relaxed");
    const auto multi = create(outer);

    const auto native = [&](const std::string &name) {
        return multi->get_value(CatchmentAggrDataSelector(catchment_id, name, 0, 0, ""),
                                data_access::MEAN);
    };

    constexpr int steps = 3;
    std::vector<double> produced, lagged, twice_current;
    for (int step = 0; step < steps; ++step) {
        multi->get_response(step, 3600);
        produced.push_back(native(here("producer", "MOVES")));
        lagged.push_back(native(here("reader", "LAGGED")));
        twice_current.push_back(native(here("reader", "TWICE_CURRENT")));
    }

    ASSERT_NE(produced.front(), produced.back())
            << "the producer's value did not move, so the two timings cannot be told apart";

    for (int step = 1; step < steps; ++step) {
        // The slot that declared it: the value from the start of the step.
        EXPECT_EQ(lagged[step], produced[step - 1])
                << "at step " << step << " the slot declaring the start of the step was handed "
                << lagged[step] << ", where the start of that step was " << produced[step - 1];
        // The slot beside it, which declared nothing: this step's value, doubled by the model.
        EXPECT_EQ(twice_current[step], 2.0 * produced[step])
                << "at step " << step << " the slot that declared nothing was handed "
                << (twice_current[step] / 2.0) << ", where this step's value was "
                << produced[step] << " -- one slot's declaration reached the other";
    }
}


/* ------------------------------------------------------------------------------------------
 * What a formulation writes where it names nothing
 *
 * `output_variables` is optional, and what is written without it is the last module's outputs.
 * A composition has no outputs of its own -- only the outermost level resolves, so a nesting
 * never selects -- so what it offers is every leaf beneath it, which is what these ask for.
 * --------------------------------------------------------------------------------------- */

/**
 * Naming no outputs writes what the last module offers, under a name that reaches it.
 *
 * A field is addressed by a name, and a name reaches one value only where one leaf offers it.
 * Both modules here are the same model, so every name the last one offers is offered by the
 * other as well, and the path is what says which of the two is meant. The parallel case,
 * @ref NamingNoOutputsWritesTheModelsOwnNameWhereNothingContestsIt, is the same question asked
 * where nothing collides, and there the model's own spelling is what is written.
 *
 * Where the last module is a composition, it is every leaf beneath it, addressed by the path
 * that reaches it -- so a nesting that names no outputs writes the values it holds rather than
 * an empty row.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, NamingNoOutputsWritesWhatTheLastModuleOffers) {
    auto first = taggedModule("first", 1);
    auto second = taggedModule("second", 2);
    const auto multi = create(holding(depth(), {first, second},
                                      here("second", "OUTPUT_TAG_1")));

    const std::vector<std::string> writing = multi->get_output_variable_names();
    ASSERT_FALSE(writing.empty())
            << "a composition naming no outputs wrote nothing at all";

    if (depth() == 0) {
        // The last module of the root is a model, and its sibling is the same model, so every
        // name is contested and each is written under the path that reaches it.
        EXPECT_EQ(writing.front(), here("second", "OUTPUT_VAR_1"))
                << "the root wrote a name that does not say which of two modules it reaches";
        EXPECT_EQ(std::count(writing.begin(), writing.end(),
                             here("second", "OUTPUT_TAG_1")),
                  1)
                << "the last module's outputs were not all written";
    }
    else {
        // The last module is a composition, so every leaf beneath it is written, each said by
        // the path to the module that produces it.
        EXPECT_NE(std::find(writing.begin(), writing.end(), here("first", "OUTPUT_VAR_1")),
                  writing.end())
                << "a leaf of the nesting was not written under the path that reaches it";
        EXPECT_NE(std::find(writing.begin(), writing.end(), here("second", "OUTPUT_VAR_1")),
                  writing.end())
                << "the other member's leaf of the same name was not written beside it";
    }
}

/**
 * Naming no outputs writes the model's own name where nothing contests it.
 *
 * The same question as @ref NamingNoOutputsWritesWhatTheLastModuleOffers with the collision
 * taken away: one module, so every name it offers reaches it and nothing else. The path
 * appears only where a name needs it.
 *
 * A nesting still writes by path, and for a different reason -- the last module is then a
 * composition, so what is written is the leaves beneath it, which are reached by path whether
 * their names collide or not.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, NamingNoOutputsWritesTheModelsOwnNameWhereNothingContestsIt) {
    auto only = taggedModule("only", 1);
    const auto multi = create(holding(depth(), {only}, here("only", "OUTPUT_TAG_1")));

    const std::vector<std::string> writing = multi->get_output_variable_names();
    ASSERT_FALSE(writing.empty())
            << "a composition naming no outputs wrote nothing at all";

    if (depth() == 0) {
        EXPECT_EQ(writing.front(), "OUTPUT_VAR_1")
                << "the root qualified a name no other module offers";
        EXPECT_EQ(std::count(writing.begin(), writing.end(), std::string{"OUTPUT_TAG_1"}), 1)
                << "the module's outputs were not all written";
    }
    else {
        EXPECT_NE(std::find(writing.begin(), writing.end(), here("only", "OUTPUT_VAR_1")),
                  writing.end())
                << "the leaf of the nesting was not written under the path that reaches it";
    }
}

/**
 * Naming no outputs writes a row with one value per field it describes.
 *
 * The companion to the case above, which asks what the HEADER says. A header and its row are
 * one statement: `get_output_fields` promises a value per field, positionally aligned, and a
 * writer lays out its sink from the fields before any data arrives.
 *
 * Worth asking apart from the header, because the two are reached by different paths: the
 * fields come from the tree, one per leaf beneath the nesting, and the values are asked of
 * the composition. Every other case here that runs steps names its outputs, so without this
 * one the default path is exercised for its fields and never for its values.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, NamingNoOutputsWritesAValueForEveryLabel) {
    auto first = taggedModule("first", 1);
    auto second = taggedModule("second", 2);
    const auto multi = create(holding(depth(), {first, second},
                                      here("second", "OUTPUT_TAG_1")));

    const std::vector<double> values = runFor(multi, 1);
    const std::vector<utils::OutputField> fields = multi->get_output_fields();

    ASSERT_FALSE(fields.empty()) << "a composition naming no outputs described no fields";
    EXPECT_EQ(values.size(), fields.size())
            << "the row written does not match the header: " << fields.size()
            << " field(s) were described and " << values.size() << " value(s) written";
}

/** Every field written by default is described, however far the value is reached from. */
TEST_P(Bmi_Nested_Multi_Depth_Test, AFieldWrittenByDefaultIsDescribed) {
    auto only = taggedModule("only", 1);
    const auto multi = create(holding(depth(), {only}, here("only", "OUTPUT_TAG_1")));

    const std::vector<utils::OutputField> fields = multi->get_output_fields();
    ASSERT_FALSE(fields.empty());
    for (const utils::OutputField &field : fields)
        EXPECT_TRUE(field.units.has_value())
                << "'" << field.source_name << "' was written with no units, although the "
                   "module producing it declares some";
}

/**
 * Labels may be named without the variables being named.
 *
 * What is written is known either way, so a label list is held to the same count rule rather
 * than read and quietly ignored.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, LabelsMayBeNamedWithoutTheVariables) {
    auto only = ngen::test::TestCpp::module()
                        .with_instance_name("only")
                        .with_inputs(fed_by_the_forcing())
                        .with_outputs({{"OUTPUT_VAR_1", "COMPUTED"}});
    auto outer = holding(depth(), {only}, here("only", "COMPUTED"));
    const std::size_t writing = create(outer)->get_output_variable_names().size();

    std::vector<std::string> labels;
    for (std::size_t i = 0; i < writing; ++i) labels.push_back("h" + std::to_string(i));
    auto named = holding(depth(), {only}, here("only", "COMPUTED"));
    named.with_output_header_fields(labels);

    const auto multi = create(named);
    const std::vector<utils::OutputField> fields = multi->get_output_fields();
    ASSERT_EQ(fields.size(), writing);
    EXPECT_EQ(fields.front().output_name, "h0")
            << "labels named without a selection were read and then ignored";
}

/** Naming fewer labels than are written is refused, selection or no selection. */
TEST_P(Bmi_Nested_Multi_Depth_Test, LabelsForSomeFieldsAreRefused) {
    auto only = taggedModule("only", 1);
    auto named = holding(depth(), {only}, here("only", "OUTPUT_TAG_1"));
    named.with_output_header_fields({"only_one"});

    try {
        create(named);
        FAIL() << "a label list covering some of what is written was accepted";
    } catch (const std::exception &refused) {
        const std::string said = refused.what();
        EXPECT_NE(unwrapped(said).find("must label every output field"), std::string::npos) << said;
    }
}


/* ------------------------------------------------------------------------------------------
 * The units a composition reports
 * --------------------------------------------------------------------------------------- */

/** Units are reported for a value the composition answers for but writes no field of. */
TEST_P(Bmi_Nested_Multi_Depth_Test, UnitsAreReportedForAValueNoFieldIsWrittenFor) {
    auto only = taggedModule("only", 1);
    auto outer = holding(depth(), {only}, here("only", "OUTPUT_TAG_1"));
    // One field written, of a different variable, so OUTPUT_VAR_2 is answered for and unwritten.
    //
    // Named by the path, not bare: `OUTPUT_VAR_1` is the model's own name and nothing
    // publishes it, so it is in the namespace of the level holding `only` and no further. A
    // bare selection of it at the root would reach nothing once a nesting is in the way, and
    // this case is about what `units_of` answers rather than about how a name is spelled.
    outer.with_output_variables({here("only", "OUTPUT_VAR_1")});
    const auto multi = create(outer);

    const auto described = multi->units_of(here("only", "OUTPUT_VAR_2"));
    ASSERT_TRUE(described.has_value())
            << "a value the composition answers for was described by nothing";
    EXPECT_EQ(*described, "m/s");
}

/** A value reports the same units named plainly and named by the path to its producer. */
TEST_P(Bmi_Nested_Multi_Depth_Test, UnitsAreTheSameNamedPlainlyAndNamedByPath) {
    auto only = taggedModule("only", 1);
    const auto multi = create(holding(depth(), {only}, here("only", "OUTPUT_TAG_1")));

    const auto by_path = multi->units_of(here("only", "OUTPUT_VAR_2"));
    // One module offers it, so the bare name reaches it too.
    const auto plainly = multi->units_of("OUTPUT_VAR_2");
    ASSERT_TRUE(by_path.has_value());
    EXPECT_EQ(plainly, by_path)
            << "the same value was described differently depending on how it was named";
}

/** A published name keeps the units of the variable behind it. */
TEST_P(Bmi_Nested_Multi_Depth_Test, APublishedNameKeepsTheUnitsOfItsVariable) {
    auto only = ngen::test::TestCpp::module()
                        .with_instance_name("only")
                        .with_inputs(fed_by_the_forcing())
                        .with_outputs({{"OUTPUT_VAR_2", "RENAMED"}});
    const auto multi = create(holding(depth(), {only}, here("only", "RENAMED")));

    const auto described = multi->units_of(here("only", "RENAMED"));
    ASSERT_TRUE(described.has_value())
            << "a published name was described by nothing, although the variable behind it is";
    EXPECT_EQ(*described, "m/s")
            << "publishing a variable under another name changed what it is measured in";
}

/** Nothing is reported for a name nothing answers for. */
TEST_P(Bmi_Nested_Multi_Depth_Test, NothingIsReportedForANameNothingAnswersFor) {
    auto only = taggedModule("only", 1);
    const auto multi = create(holding(depth(), {only}, here("only", "OUTPUT_TAG_1")));

    EXPECT_FALSE(multi->units_of("NOTHING_ANSWERS_FOR_THIS").has_value())
            << "a name nothing answers for was described anyway";
}


/* ------------------------------------------------------------------------------------------
 * What a composition does with the modules it holds, asked of a FLAT one
 *
 * The cases above wrap one arrangement 0 to 3 levels deep, because a rule about a composition
 * is a rule about any composition however deep it sits. These ask things that have nothing to
 * do with depth -- what a configuration written at one level reaches, what it refuses, what a
 * step does to the modules beneath it -- so they are asked once, of a composition holding
 * models directly, rather than four times over for no gain.
 * --------------------------------------------------------------------------------------- */

class Bmi_Nested_Multi_Formulation_Test : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        // As ngen's main() does: the conversions a composition performs between its modules
        // need the unit system loaded, and nothing else here loads it.
        init_unit_system();
    }

    void SetUp() override {
        testing::Test::SetUp();
        forcing_params_example = std::make_shared<forcing_params>(
                forcing_params(testUtil.getForcingFilePath(feature_id), "CsvPerFeature",
                               "2015-12-01 00:00:00", "2015-12-30 23:00:00"));
    }

    /**
     * Every item of @p var_name as the module at @p mod_index holds it.
     *
     * A parameter is in none of the lists BMI publishes -- that is what makes it one -- so
     * nothing a formulation offers can be asked for it. Reaching the model is the only way to
     * see what a parameter was set to, and a parameter of several items has to be read whole.
     */
    template <class N>
    static std::vector<double> get_friend_nested_var_values(
            const Bmi_Multi_Formulation& formulation, const int mod_index,
            const std::string& var_name) {
        std::shared_ptr<N> nested = std::static_pointer_cast<N>(formulation.modules[mod_index]);
        return models::bmi::GetValue<double>(*nested->get_bmi_model(), var_name);
    }

    /** The one feature every case here composes for. */
    std::string feature_id = "cat-27";

    /** That feature's forcing, read by whatever a case composes. */
    std::shared_ptr<forcing_params> forcing_params_example;

    ngen::test::Bmi_Testing_Util testUtil;
};

/**
 * Parameter arrays are properly assigned to nested modules from the config.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, ACompositionsArrayParameterReachesEveryModuleBeneathIt) {
    const std::vector<double> SPREAD{4.0, 2.0, 7.0};

    const auto a_module = [](const std::string& name, const std::string& publishes) {
        return ngen::test::TestCpp::module("test_cpp_model")
                .with_instance_name(name)
                .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                              {"INPUT_VAR_2", "land_surface_air__pressure"}})
                .with_outputs({{"OUTPUT_VAR_1", publishes}});
    };
    auto composition = ngen::test::TestMulti::formulation("array_params", "SECOND_OUT")
            .with_module(a_module("first", "FIRST_OUT"))
            .with_module(a_module("second", "SECOND_OUT"))
            .with_output_variables({"SECOND_OUT"})
            .with_model_param_values("PARAM_ARRAY", SPREAD);

    Bmi_Multi_Formulation formulation(
            feature_id,
            std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
    boost::property_tree::ptree params = composition.params();
    formulation.create_formulation(params);

    for (int i = 0; i < 2; ++i)
        EXPECT_EQ(get_friend_nested_var_values<Bmi_Cpp_Formulation>(formulation, i, "PARAM_ARRAY"),
                  SPREAD)
                << "module " << i << " was not given every item the composition set";
}

/**
 * Parameter arrays are properly assigned to nested modules from another module.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, AParameterTakenFromAnotherModuleArrivesWhole) {
    const std::vector<double> THREE{4.0, 2.0, 7.0};

    const auto cpp = [](const std::string& name) {
        return ngen::test::TestCpp::module(name + "_model", 3)
                .with_instance_name(name)
                .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                              {"INPUT_VAR_2", "land_surface_air__pressure"}});
    };
    auto producer = cpp("prod").with_outputs({{"OUTPUT_VAR_3", "CARRIES_THREE"},
                                              {"OUTPUT_VAR_1", "PROD_OUT"}});
    producer.with_model_param_values("OUTPUT_VAR_3", THREE);
    auto taker = cpp("taker").with_outputs({{"OUTPUT_VAR_1", "TAKEN"}});
    taker.with_model_param_from_module("PARAM_ARRAY", "CARRIES_THREE");

    auto composition = ngen::test::TestMulti::formulation("whole_transfer", "TAKEN")
            .with_module(producer).with_module(taker)
            .with_output_variables({"TAKEN"});

    Bmi_Multi_Formulation formulation(
            feature_id,
            std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
    boost::property_tree::ptree params = composition.params();
    formulation.create_formulation(params);

    EXPECT_EQ(get_friend_nested_var_values<Bmi_Cpp_Formulation>(formulation, 1, "PARAM_ARRAY"),
              THREE)
            << "the taker did not receive every value the source holds";
}

/**
 * A key about one model, written on a composition, is refused and names that key.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, AKeyAboutOneModelOnACompositionIsRefused) {
    auto held = ngen::test::TestCpp::module("held_model", 2).with_instance_name("held");
    auto composition = ngen::test::TestMulti::formulation("keys_on_a_composition", "OUTPUT_VAR_1")
            .with_module(held);
    composition.with_library("not_a_library_a_composition_loads");

    Bmi_Multi_Formulation formulation(
            feature_id,
            std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
    boost::property_tree::ptree params = composition.params();

    try {
        formulation.create_formulation(params);
        FAIL() << "a `library_file` written on a composition was accepted";
    } catch (const realization::ConfigurationException &refused) {
        const std::string said = refused.what();
        EXPECT_NE(said.find(BMI_REALIZATION_CFG_PARAM_OPT__LIB_FILE), std::string::npos)
                << "the refusal did not name the key to move:\n  " << said;
    }
}

/**
 * `serialization` written on a held module is refused, naming that module.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, SerializationStatedOnAHeldModuleIsRefused) {
    boost::property_tree::ptree serialization;
    serialization.put("path", "somewhere.ser");

    auto held = ngen::test::TestCpp::module("held_model", 2).with_instance_name("held");
    held.with_block("serialization", serialization);
    auto composition = ngen::test::TestMulti::formulation("serialization_beneath",
                                                          "OUTPUT_VAR_1")
            .with_module(held);

    Bmi_Multi_Formulation formulation(
            feature_id,
            std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
    boost::property_tree::ptree params = composition.params();

    try {
        formulation.create_formulation(params);
        FAIL() << "`serialization` on a held module was accepted";
    } catch (const realization::ConfigurationException &refused) {
        const std::string said = refused.what();
        EXPECT_NE(said.find("held"), std::string::npos)
                << "the refusal did not name the module that stated it:\n  " << said;
    }
}

/**
 * A parameter taken from a module reporting different units arrives converted.
 *
 * The two ends of a transfer need not measure in the same unit. The C++ test model declares
 * `OUTPUT_VAR_5` in `mm` and `MODEL_VAR_1` in `m` for this: 5000 of the first is 5 of the
 * second, so what the taker holds says whether the conversion was applied or discarded.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, AParameterTakenFromAnotherModuleArrivesConverted) {
    const auto cpp = [](const std::string& name) {
        return ngen::test::TestCpp::module(name + "_model", 2)
                .with_instance_name(name)
                .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                              {"INPUT_VAR_2", "land_surface_air__pressure"}});
    };
    // The producer publishes its millimetre variable, holding a value before anything runs.
    auto producer = cpp("prod").with_outputs({{"OUTPUT_VAR_5", "DEPTH_IN_MM"},
                                              {"OUTPUT_VAR_1", "PROD_OUT"}});
    producer.with_model_params({{"OUTPUT_VAR_5", 5000.0}});
    // The taker asks for it into a parameter the model declares in metres.
    auto taker = cpp("taker").with_outputs({{"OUTPUT_VAR_1", "TAKEN"}});
    taker.with_model_param_from_module("MODEL_VAR_1", "DEPTH_IN_MM");

    auto composition = ngen::test::TestMulti::formulation("converted_transfer", "TAKEN")
            .with_module(producer).with_module(taker)
            .with_output_variables({"TAKEN"});

    Bmi_Multi_Formulation formulation(
            feature_id,
            std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
    boost::property_tree::ptree params = composition.params();
    formulation.create_formulation(params);

    EXPECT_EQ(get_friend_nested_var_values<Bmi_Cpp_Formulation>(formulation, 1, "MODEL_VAR_1"),
              (std::vector<double>{5.0}))
            << "5000 mm reached a parameter declared in m as something other than 5 m, so the "
               "conversion was not what the model was set with";
}

/**
 * A unit conversion that cannot land in the slot's type stops the run, whatever the policy.
 *
 * `MODEL_VAR_WHOLE` measures what `MODEL_VAR_1` measures, in the same units, and holds it as
 * an integer. 5000 mm is 5 m and keeps; 5001 mm is 5.001 m and is cast toward zero on the way
 * in, so the model would be set to 5 -- a number this framework worked out to be wrong rather
 * than one anything configured.
 *
 * Refused for now because the loss is this framework's own conversion doing it, rather than
 * anything the configuration asked for. That may need relaxing later.
 *
 * Its pair is the case above, which moves 5000 mm into a slot that can hold 5 m and expects it
 * to arrive. The two differ in the destination's type and nothing else.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, AConversionThatCannotLandInTheSlotsTypeIsRefused) {
    const auto wired = [](double published_mm) {
        const auto cpp = [](const std::string& name) {
            return ngen::test::TestCpp::module(name + "_model", 2)
                    .with_instance_name(name)
                    .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                                  {"INPUT_VAR_2", "land_surface_air__pressure"}});
        };
        auto producer = cpp("prod").with_outputs({{"OUTPUT_VAR_5", "DEPTH_IN_MM"},
                                                  {"OUTPUT_VAR_1", "PROD_OUT"}});
        producer.with_model_params({{"OUTPUT_VAR_5", published_mm}});
        auto taker = cpp("taker").with_outputs({{"OUTPUT_VAR_1", "TAKEN"}});
        taker.with_model_param_from_module("MODEL_VAR_WHOLE", "DEPTH_IN_MM");
        return ngen::test::TestMulti::formulation("narrowed_transfer", "TAKEN")
                .with_module(producer).with_module(taker)
                .with_output_variables({"TAKEN"});
    };
    const auto built = [this](ngen::test::FormulationMock composition) {
        Bmi_Multi_Formulation formulation(
                feature_id,
                std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
        boost::property_tree::ptree params = composition.params();
        formulation.create_formulation(params);
    };

    EXPECT_NO_THROW(built(wired(5000.0)))
            << "5000 mm is exactly 5 m, which an integer slot holds as it stands -- refusing "
               "it would refuse a conversion that loses nothing";

    EXPECT_THROW(built(wired(5001.0)), realization::ConfigurationException)
            << "5001 mm is 5.001 m, which an integer slot cannot hold: the model would be set "
               "to 5 and the run would report a value nothing configured";
}

/**
 * A value no conversion touched narrows into the slot, and the run carries on.
 *
 * The same slot and the same fraction as the case above, stated directly rather than reached
 * through a unit conversion. Two models disagreeing about a type -- one offering a fraction,
 * one holding whole numbers -- is a MODELLING decision, and truncation may be exactly what
 * was meant, so a warning is issued, but not fatal. What the framework will not do
 * is make a value wrong itself and pass it off as configured, which is the case above.
 *
 * So the pair differ in one thing: who made the value unable to land.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, AValueNoConversionTouchedNarrowsIntoTheSlotAndTheRunCarriesOn) {
    auto only = ngen::test::TestCpp::module("only_model", 2)
            .with_instance_name("only")
            .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                          {"INPUT_VAR_2", "land_surface_air__pressure"}})
            .with_outputs({{"OUTPUT_VAR_1", "ONLY_OUT"}});
    only.with_model_params({{"MODEL_VAR_WHOLE", 5.001}});
    auto composition = ngen::test::TestMulti::formulation("narrowed_param", "ONLY_OUT")
            .with_module(only)
            .with_output_variables({"ONLY_OUT"});

    Bmi_Multi_Formulation formulation(
            feature_id,
            std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
    boost::property_tree::ptree params = composition.params();
    ASSERT_NO_THROW(formulation.create_formulation(params))
            << "a value the configuration stated as it stands was refused for not landing "
               "whole -- that is the model's declared type doing its job, not this "
               "framework's mistake to refuse";

    EXPECT_EQ(get_friend_nested_var_values<Bmi_Cpp_Formulation>(formulation, 0,
                                                                "MODEL_VAR_WHOLE"),
              (std::vector<double>{5.0}))
            << "5.001 reached an integer slot as something other than 5, so it was not cast "
               "toward zero the way the warning at the wiring says it is";
}

/**
 * A composition routing nothing by name still contributes one runoff, under its own identity.
 *
 * `routable_runoff` holds what this formulation answers with, and it is never empty: a
 * composition that states no `runoff_depth_variables` gets one entry made for it at
 * construction, holding its main output and its own registered id.
 *
 * The id is asserted against `registered_id()`, ensuring consistency with the registry.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, ACompositionRoutingNothingContributesOneRunoffUnderItsOwnIdentity) {
    auto only = ngen::test::TestCpp::module("only_model")
            .with_instance_name("only")
            .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                          {"INPUT_VAR_2", "land_surface_air__pressure"}})
            .with_outputs({{"OUTPUT_VAR_1", "ONLY_OUT"}});
    auto composition = ngen::test::TestMulti::formulation("unrouted", "ONLY_OUT")
            .with_module(only)
            .with_output_variables({"ONLY_OUT"});

    Bmi_Multi_Formulation formulation(
            feature_id,
            std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
    boost::property_tree::ptree params = composition.params();
    formulation.create_formulation(params);

    const std::vector<ngen::FormulationNameRegistry::Id> ids = formulation.response_ids();
    ASSERT_EQ(ids.size(), 1u)
            << "a composition routing nothing said it answers under " << ids.size()
            << " ids, where the one runoff it contributes is its main output";
    EXPECT_EQ(ids.front(), formulation.registered_id())
            << "the one id it answers under is not its own, so a contribution would be filed "
               "against a formulation that is not this one";

    const Responses answered = formulation.get_response(0, 3600);
    ASSERT_EQ(answered.size(), 1u)
            << "a step produced " << answered.size()
            << " contributions where what it answers under promised one";
    EXPECT_EQ(answered.begin()->first, ids.front())
            << "the contribution a step produced is filed under a different id from the one "
               "response_ids promises, so the two disagree about the same composition";
}

/**
 * A source that fits neither way is passed over, and refused where the run asks.
 *
 * Three values for a slot that holds one is not a shape anything can make sense of: it is not
 * the one value that means all of them, and it is not the count the model declared. Setting it
 * would hand the model more than it copies and lose the rest without saying so.
 *
 * Both halves are asserted, because a policy with only one side tested is a policy nothing
 * holds to.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, AParameterSourceThatFitsNeitherWayIsPassedOverOrRefused) {
    const auto cpp = [](const std::string& name) {
        return ngen::test::TestCpp::module(name + "_model", 3)
                .with_instance_name(name)
                .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                              {"INPUT_VAR_2", "land_surface_air__pressure"}});
    };
    const auto wired = [&cpp](bool strict) {
        auto producer = cpp("prod").with_outputs({{"OUTPUT_VAR_3", "CARRIES_THREE"},
                                                  {"OUTPUT_VAR_1", "PROD_OUT"}});
        auto taker = cpp("taker").with_outputs({{"OUTPUT_VAR_1", "TAKEN"}});
        // CARRIES_THREE holds three; TAG holds one.
        taker.with_model_param_from_module("TAG", "CARRIES_THREE");
        auto composition = ngen::test::TestMulti::formulation("neither_way", "TAKEN")
                .with_module(producer).with_module(taker)
                .with_output_variables({"TAKEN"});
        if (strict) composition.with_param("parameter_policy", "strict");
        return composition;
    };

    // Relaxed, which is what a configuration gets without asking: the model keeps what it had.
    {
        Bmi_Multi_Formulation formulation(
                feature_id,
                std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
        boost::property_tree::ptree params = wired(false).params();
        ASSERT_NO_THROW(formulation.create_formulation(params))
                << "a parameter that could not be set stopped a run that did not ask it to";
        EXPECT_EQ(get_friend_nested_var_values<Bmi_Cpp_Formulation>(formulation, 1, "TAG"),
                  (std::vector<double>{0.0}))
                << "three values were written into a parameter that holds one";
    }
    // Strict, which is the run asking to be told.
    {
        Bmi_Multi_Formulation formulation(
                feature_id,
                std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
        boost::property_tree::ptree params = wired(true).params();
        EXPECT_THROW(formulation.create_formulation(params), realization::ConfigurationException)
                << "'strict' did not refuse a parameter that could not be set";
    }
}

/**
 * An input of several items whose units will not convert is said, and refused where asked.
 *
 * The unit policy answers at every crossing: an input filled, a response read, a parameter
 * set. A slot of several items is no exception -- a conversion it cannot make is said under
 * the default setting and refused under `strict`, the same as a slot of one.
 *
 * `INPUT_VAR_3` is three items in `mm`; a pressure forcing is in `Pa`, which udunits cannot
 * relate to a length. That is the shape of the pairs this policy exists for.
 *
 * Both halves are asserted at a step rather than at build, because filling an input is
 * something that happens on every update and nowhere else.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, AnArrayInputWhoseUnitsWillNotConvertIsSaidAndThenRefusedWhenStrict) {
    const auto wired = [](bool strict) {
        // Init config 1 declares INPUT_VAR_3, an array of three doubles in 'mm'.
        auto only = ngen::test::TestCpp::module("test_cpp_model", 1)
                .with_instance_name("only")
                .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                              {"INPUT_VAR_2", "land_surface_air__pressure"},
                              {"INPUT_VAR_3", "land_surface_air__pressure"}})
                .with_outputs({{"OUTPUT_VAR_1", "ONLY_OUT"}});
        auto composition = ngen::test::TestMulti::formulation("array_units", "ONLY_OUT")
                .with_module(only)
                .with_output_variables({"ONLY_OUT"});
        if (strict) composition.with_unit_conversion("strict");
        return composition;
    };
    const auto stepped = [this](ngen::test::FormulationMock composition) {
        Bmi_Multi_Formulation formulation(
                feature_id,
                std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
        boost::property_tree::ptree params = composition.params();
        formulation.create_formulation(params);
        formulation.get_response(0, 3600);
    };

    // The default, which says to carry on: the values are used as they stand.
    EXPECT_NO_THROW(stepped(wired(false)))
            << "an array input whose units would not convert stopped a run that had not asked "
               "to be stopped -- the same configuration on a single-item slot carries on";

    // Asked to be told, and told in the framework's words rather than udunits'.
    EXPECT_THROW(stepped(wired(true)), realization::ConfigurationException)
            << "'strict' did not refuse an array input whose units would not convert";
}

/**
 * A composition's `model_params` reaches the same slots a module's own `model_params` does.
 *
 * The two are one statement written in two places: a composition's entry says "whichever
 * module beneath has this", and a module's own entry says "this one". A slot either spelling
 * can name must be a slot both can name, or the same configuration means different things
 * depending on which line of the file it is written on -- and the one that silently reaches
 * nothing is the composition's, since a fan-out that lands nowhere is only a note.
 *
 * `OUTPUT_VAR_1` is the slot that tells the two apart, because it is published: a model that
 * publishes its state takes its starting value that way, so a published name is one a
 * parameter has to be able to reach from either spelling.
 *
 * Both halves set the SAME slot on the SAME model to the same value, so what is compared is
 * where the statement was written and nothing else.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, ACompositionReachesTheSlotsAModulesOwnEntryReaches) {
    const double SET_TO = 11.5;
    const auto a_module = [](const std::string& name) {
        return ngen::test::TestCpp::module("test_cpp_model")
                .with_instance_name(name)
                .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                              {"INPUT_VAR_2", "land_surface_air__pressure"}})
                .with_outputs({{"OUTPUT_VAR_1", name + "_OUT"}});
    };
    const auto built = [this](ngen::test::FormulationMock composition) {
        auto formulation = std::make_unique<Bmi_Multi_Formulation>(
                feature_id,
                std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
        boost::property_tree::ptree params = composition.params();
        formulation->create_formulation(params);
        return formulation;
    };

    // Written on the module, naming it: the "this one" spelling.
    {
        auto on_the_module = a_module("only").with_model_params({{"OUTPUT_VAR_1", SET_TO}});
        const auto formulation =
                built(ngen::test::TestMulti::formulation("own_entry", "only_OUT")
                              .with_module(on_the_module)
                              .with_output_variables({"only_OUT"}));
        EXPECT_EQ(get_friend_nested_var_values<Bmi_Cpp_Formulation>(*formulation, 0,
                                                                    "OUTPUT_VAR_1"),
                  (std::vector<double>{SET_TO}))
                << "a module's own entry did not set a slot the model publishes";
    }
    // Written on the composition, naming no module: the same slot, on the same model.
    {
        const auto formulation =
                built(ngen::test::TestMulti::formulation("fanned_out", "only_OUT")
                              .with_module(a_module("only"))
                              .with_output_variables({"only_OUT"})
                              .with_model_params({{"OUTPUT_VAR_1", SET_TO}}));
        EXPECT_EQ(get_friend_nested_var_values<Bmi_Cpp_Formulation>(*formulation, 0,
                                                                    "OUTPUT_VAR_1"),
                  (std::vector<double>{SET_TO}))
                << "a composition's entry did not reach a slot the module's own entry reaches";
    }
}

/**
 * A parameter naming something the model does not have is passed over, or refused by name.
 *
 * The policy says a parameter that cannot be set is said and passed over when relaxed,
 * or refused when strict.
 *
 * Both halves are asserted, and the strict half asserts the refusal's TYPE, because an
 * adapter error escaping would also stop the run and would look like the policy working.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, AParameterNamingNothingTheModelHasIsPassedOverOrRefused) {
    const auto wired = [](bool strict) {
        auto only = ngen::test::TestCpp::module("only_model", 3)
                .with_instance_name("only")
                .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                              {"INPUT_VAR_2", "land_surface_air__pressure"}})
                .with_outputs({{"OUTPUT_VAR_1", "ONLY_OUT"}})
                .with_model_params({{"NOT_A_VARIABLE_THIS_MODEL_HAS", 1.0}});
        auto composition = ngen::test::TestMulti::formulation("unknown_slot", "ONLY_OUT")
                .with_module(only)
                .with_output_variables({"ONLY_OUT"});
        if (strict) composition.with_param("parameter_policy", "strict");
        return composition;
    };

    // Relaxed, which is what a configuration gets without asking.
    {
        Bmi_Multi_Formulation formulation(
                feature_id,
                std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
        boost::property_tree::ptree params = wired(false).params();
        ASSERT_NO_THROW(formulation.create_formulation(params))
                << "a parameter the model does not have stopped a run that did not ask it to";
    }
    // Strict, which is the run asking to be told -- in the framework's words, not the adapter's.
    {
        Bmi_Multi_Formulation formulation(
                feature_id,
                std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
        boost::property_tree::ptree params = wired(true).params();
        EXPECT_THROW(formulation.create_formulation(params), realization::ConfigurationException)
                << "'strict' did not refuse a parameter naming nothing the model has";
    }
}

/**
 * A parameter written as something that cannot be passed to BMI is passed over, or refused
 * by name.
 *
 * A string is not a shape a BMI parameter can take. That is the same kind of mistake as a
 * parameter the model does not have -- the configuration asked for something that cannot be
 * set -- so it answers to `parameter_policy` the same way, rather than always being a warning.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, AParameterWrittenAsSomethingBmiCannotCarryIsPassedOverOrRefused) {
    const auto wired = [](bool strict) {
        auto only = ngen::test::TestCpp::module("only_model", 3)
                .with_instance_name("only")
                .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                              {"INPUT_VAR_2", "land_surface_air__pressure"}})
                .with_outputs({{"OUTPUT_VAR_1", "ONLY_OUT"}});
        // A model_params entry whose value is a string, which BMI has no way to take.
        only.with_param("model_params.PARAM_ARRAY", "not a number");
        auto composition = ngen::test::TestMulti::formulation("unusable_shape", "ONLY_OUT")
                .with_module(only)
                .with_output_variables({"ONLY_OUT"});
        if (strict) composition.with_param("parameter_policy", "strict");
        return composition;
    };

    // Relaxed, which is what a configuration gets without asking.
    {
        Bmi_Multi_Formulation formulation(
                feature_id,
                std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
        boost::property_tree::ptree params = wired(false).params();
        ASSERT_NO_THROW(formulation.create_formulation(params))
                << "a parameter that could not be set stopped a run that did not ask it to";
    }
    // Strict, which is the run asking to be told.
    {
        Bmi_Multi_Formulation formulation(
                feature_id,
                std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
        boost::property_tree::ptree params = wired(true).params();
        EXPECT_THROW(formulation.create_formulation(params), realization::ConfigurationException)
                << "'strict' did not refuse a parameter that cannot be passed to BMI";
    }
}

/**
 * One value taken from another module broadcasts across a parameter of several items.
 *
 * Broadcast is a property of the slot, not of where the value came from: `perform_set` fills
 * the whole slot from a single value, so a transfer supplying one reaches all three items
 * exactly as a configuration writing one does.
 *
 * Every item is read back, because the first alone cannot tell a filled slot from one where
 * only that item landed.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, OneValueTakenFromAnotherModuleFillsAParameterOfSeveral) {
    const auto cpp = [](const std::string& name) {
        return ngen::test::TestCpp::module(name + "_model", 3)
                .with_instance_name(name)
                .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                              {"INPUT_VAR_2", "land_surface_air__pressure"}});
    };
    auto producer = cpp("prod").with_outputs({{"OUTPUT_VAR_1", "ONE_VALUE"}});
    producer.with_model_params({{"OUTPUT_VAR_1", 9.0}});   // a value to read before anything runs
    auto taker = cpp("taker").with_outputs({{"OUTPUT_VAR_2", "TAKEN"}});
    taker.with_model_param_from_module("PARAM_ARRAY", "ONE_VALUE");

    auto composition = ngen::test::TestMulti::formulation("one_value", "TAKEN")
            .with_module(producer).with_module(taker)
            .with_output_variables({"TAKEN"});

    Bmi_Multi_Formulation formulation(
            feature_id,
            std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
    boost::property_tree::ptree params = composition.params();
    formulation.create_formulation(params);

    EXPECT_EQ(get_friend_nested_var_values<Bmi_Cpp_Formulation>(formulation, 1, "PARAM_ARRAY"),
              (std::vector<double>{9.0, 9.0, 9.0}))
            << "the one value taken did not broadcast across every item";
}

/**
 * Asking for a whole window in one call lands where stepping through it one at a time lands.
 *
 * The same composition over the same window, run both ways, and the two are compared against
 * each other rather than against spelled values.
 *
 * `reader` reads a name `late` publishes, so it sees that value a step behind. That is what
 * makes the two runs distinguishable at all: a window kept per step is read four times for
 * four values, where a window kept once is read four times for one.
 *
 * Only over forcing that moves. Flat forcing agrees either way, so the ASSERT below holds the
 * window to that rather than trusting the file to supply it.
 */
TEST_F(Bmi_Nested_Multi_Formulation_Test, AskingForSeveralStepsAtOnceMatchesSteppingThroughThem) {
    // A window the x-wind forcing moves across; the ASSERT below is what holds it to that,
    // since a flat window would agree either way.
    const int target = 7;

    const auto compose = [&]() {
        auto reader = ngen::test::TestCpp::module("reader_model")
                .with_instance_name("reader")
                .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                .with_outputs({{"OUTPUT_VAR_1", "READER_OUT"}});
        // Declared, not implied: a composition refuses a read of a name published after it
        // unless the read says it is a step behind. `initialize` is the first step's
        // stand-in, before `late` has published anything.
        reader.with_lagged_input("INPUT_VAR_1", "LATE_OUT", std::vector<double>{0.0});
        auto late = ngen::test::TestCpp::module("late_model")
                .with_instance_name("late")
                .with_inputs({{"INPUT_VAR_1", "land_surface_wind__x_component_of_velocity"},
                              {"INPUT_VAR_2", "land_surface_air__pressure"}})
                .with_outputs({{"OUTPUT_VAR_1", "LATE_OUT"}});
        return ngen::test::TestMulti::formulation("a_step_behind", "READER_OUT")
                .with_module(reader).with_module(late)
                .with_output_variables({"READER_OUT"});
    };
    const auto built = [&]() {
        auto f = std::make_unique<Bmi_Multi_Formulation>(
                feature_id,
                std::make_unique<CsvPerFeatureForcingProvider>(*forcing_params_example));
        auto composition = compose();
        boost::property_tree::ptree params = composition.params();
        f->create_formulation(params);
        return f;
    };

    auto stepped = built();
    std::vector<double> at_the_step_before;
    for (int i = 0; i <= target; ++i) {
        stepped->get_response(i, 3600).primary();
        if (i == target - 1) at_the_step_before = stepped->get_output_values_for_timestep(i);
    }
    const std::vector<double> one_at_a_time = stepped->get_output_values_for_timestep(target);

    ASSERT_NE(one_at_a_time, at_the_step_before)
            << "what this reports does not move across the window, so the two runs would "
               "agree whether or not each step is opened against its own producer";

    auto caught_up = built();
    caught_up->get_response(target, 3600).primary();   // the same steps, in one call
    const std::vector<double> in_one_call = caught_up->get_output_values_for_timestep(target);

    // Composed, not spelled: what the run produces is the other run's business, and only
    // their agreement is this case's.
    EXPECT_THAT(in_one_call,
                ::testing::Pointwise(::testing::DoubleNear(1e-15), one_at_a_time));
}

/**
 * Exceeding the end time is the conjunction over every leaf, however deep.
 *
 * A composition holds rather than runs, so it has no setting of its own: what it answers is
 * what its leaves agree on, and one leaf refusing is enough. Over the TRANSITIVE leaf set
 * rather than the immediate children, which is what asking it at each depth settles.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, ExceedingTheEndTimeIsTheConjunctionOverEveryLeaf) {
    auto permissive = taggedModule("permissive", 1);
    permissive.allowing_exceed_end_time(true);
    auto strict = taggedModule("strict", 2);
    strict.allowing_exceed_end_time(false);

    const auto multi = create(holding(depth(), {permissive, strict},
                                      here("strict", "OUTPUT_TAG_1")));

    // Worth saying out loud: the permissive leaf alone answers true, so a composition
    // answering false is the strict one being heard rather than the default standing.
    const auto all_permissive = create(holding(depth(), {permissive},
                                               here("permissive", "OUTPUT_TAG_1")));
    ASSERT_TRUE(all_permissive->get_allow_model_exceed_end_time())
            << "nothing here allows exceeding the end time, so the case cannot tell a leaf "
               "being heard from the setting never arriving";

    EXPECT_FALSE(multi->get_allow_model_exceed_end_time())
            << "a composition allowed exceeding the end time though a leaf beneath it does not";
}

/* ------------------------------------------------------------------------------------------
 * What a statement at one level reaches, and what the root's one file carries
 *
 * A composition holds rather than runs, so a block written on one is a statement about what it
 * holds. These ask how far down that reaches, and -- for `output_variables`, where more than
 * one level may write one -- how the levels' selections come together into the single file the
 * root owns.
 * --------------------------------------------------------------------------------------- */

/** The labels @p of would write, in order. */
static std::vector<std::string> labels_of(const std::shared_ptr<Bmi_Multi_Formulation> &of) {
    std::vector<std::string> labels;
    for (const auto &field : of->get_output_fields()) labels.push_back(field.output_name);
    return labels;
}

/**
 * An `inputs` entry stated at a level reaches every slot of that name beneath it.
 *
 * The same traversal the parameter fan-out already does, over input slots instead: one
 * statement on the holder, and the slot of that name is wired however deep it sits.
 *
 * Named by the path that reaches the producer, so this asks about the fan-out alone and does
 * not also depend on `publishes` being read.
 */
TEST_P(Bmi_Nested_Multi_Depth_Test, AnInputStatedAtALevelReachesEverySlotBeneathIt) {
    static constexpr int PRODUCER = 3;

    auto producer = taggedModule("producer", PRODUCER)
                            .with_outputs({{"OUTPUT_TAG_1", "FROM_PRODUCER"}});
    // The consumer copies INPUT_VAR_1 to OUTPUT_VAR_1, so what it writes is what it read.
    auto consumer = ngen::test::TestCpp::module()
                            .with_instance_name("consumer")
                            .with_inputs({{"INPUT_VAR_2", "land_surface_air__pressure"}})
                            .with_outputs({{"OUTPUT_VAR_1", "COPIED"}});

    auto outer = holding(depth(), {producer, consumer}, here("consumer", "OUTPUT_VAR_1"));
    outer.with_map("inputs", {{through(depth(), "consumer", "INPUT_VAR_1"),
                               through(depth(), "producer", "OUTPUT_TAG_1")}});
    outer.with_output_variables({here("consumer", "OUTPUT_VAR_1")}).with_unit_conversion("relaxed");

    const auto multi = create(outer);
    multi->get_response(0, 3600);

    EXPECT_EQ(source_of(multi->get_value(
                      CatchmentAggrDataSelector(catchment_id, here("consumer", "OUTPUT_VAR_1"),
                                                0, 0, ""),
                      data_access::MEAN)),
              PRODUCER)
            << "an `inputs` entry stated at a level did not reach the slot of that name "
               "beneath it, at depth " << depth();
}

/**
 * A selection written only on a nested level still reaches the root's file.
 *
 * The root owning the file does not make it the only level that may select: a nested level's
 * selection is that module's contribution to the one file.
 *
 * Asked on its own because it is what makes @ref SelectionsFromTwoLevelsUnionIntoTheRootsFile
 * and @ref TheSameColumnSelectedAtTwoLevelsIsWrittenOnce mean anything -- a union that
 * silently DROPPED the child's selection would leave the same one column behind as a union
 * that worked.
 */
TEST_F(Bmi_Nested_Multi_Test, AChildsSelectionAloneReachesTheRootsFile) {
    auto held = composing("inner", {taggedModule("producer", 1)});
    held.with_output_variables({"producer/OUTPUT_TAG_2"});

    const std::vector<std::string> labels = labels_of(create(composing("root_multi", {held})));

    EXPECT_EQ(labels.size(), 1u)
            << "a selection written on a nested level did not reach the root's file, " << labels.size()
            << " field(s) were written";
}

/** Selections written at two levels union into the root's one file. */
TEST_F(Bmi_Nested_Multi_Test, SelectionsFromTwoLevelsUnionIntoTheRootsFile) {
    auto held = composing("inner", {taggedModule("producer", 1)});
    held.with_map("publishes", {{"producer/OUTPUT_TAG_1", "inner_out"},
                                {"producer/OUTPUT_TAG_2", "also_out"}});
    held.with_output_variables({"inner_out"});

    auto root = composing("root_multi", {held});
    root.with_output_variables({"also_out"});

    const std::vector<std::string> labels = labels_of(create(root));

    ASSERT_EQ(labels.size(), 2u)
            << "the root's file did not carry both levels' selections";
    EXPECT_NE(std::find(labels.begin(), labels.end(), "inner_out"), labels.end())
            << "the nested level's selection was dropped from the root's file";
    EXPECT_NE(std::find(labels.begin(), labels.end(), "also_out"), labels.end())
            << "the root's own selection was dropped from its file";
}

/**
 * One value selected at two levels is written once.
 *
 * Deduped by what the field IS -- the producing path and the variable -- not by the text that
 * selected it, so the same value named bare by a child and by path at the root is one field.
 *
 * The boundary against `Select_Test::OneValueSelectedTwiceIsRefused`, which refuses the same
 * value named twice WITHIN one level: there the author wrote it twice, here two levels each
 * stated something true of themselves and the engine reconciles them.
 */
TEST_F(Bmi_Nested_Multi_Test, TheSameColumnSelectedAtTwoLevelsIsWrittenOnce) {
    auto held = composing("inner", {taggedModule("producer", 1)});
    held.with_map("publishes", {{"producer/OUTPUT_TAG_1", "shared"}});
    held.with_output_variables({"shared"});

    auto root = composing("root_multi", {held});
    root.with_output_variables({"inner/producer/OUTPUT_TAG_1"});

    const std::vector<std::string> labels = labels_of(create(root));

    ASSERT_EQ(labels.size(), 1u)
            << "one value selected at two levels was written as " << labels.size() << " fields";
    EXPECT_EQ(labels.front(), "inner/producer/OUTPUT_TAG_1")
            << "the surviving field was labeled '" << labels.front() << "', one of the two names "
               "written for it, rather than by the identity neither level can claim";
}

/**
 * Two surviving fields that would share a label are qualified instead.
 *
 * The rule `select` already applies within one level, extended across the union. The author
 * wrote a name that does not uniquely identify a field, so the label they see is not the one
 * they wrote.
 *
 * The boundary against `Select_Test::TwoValuesUnderOneLabelAreRefused`, which refuses two
 * values under one label within a level.
 */
TEST_F(Bmi_Nested_Multi_Test, TwoFieldsThatWouldShareALabelAreQualified) {
    auto a = composing("A", {taggedModule("a1", 1)});
    a.with_map("publishes", {{"a1/OUTPUT_TAG_1", "runoff"}});
    auto b = composing("B", {taggedModule("b1", 2)});
    b.with_map("publishes", {{"b1/OUTPUT_TAG_1", "runoff"}});

    auto root = composing("root_multi", {a, b});
    root.with_output_variables({"runoff"});

    const std::vector<std::string> labels = labels_of(create(root));

    ASSERT_EQ(labels.size(), 2u)
            << "a selection naming what two containers publish gave " << labels.size()
            << " field(s) rather than one each";
    EXPECT_EQ(std::count(labels.begin(), labels.end(), std::string{"runoff"}), 0)
            << "two fields were written under the one label the author wrote, so a reader "
               "cannot tell which container each came from";
}
