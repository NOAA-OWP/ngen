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

Test the lookback provider's window semantics.
*/

#include <gtest/gtest.h>

#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "LookbackProvider.hpp"
#include "UnitsHelper.hpp"

using data_access::GenericDataProvider;
using data_access::LookbackProvider;
using data_access::MEAN;
using data_access::ReSampleMethod;

namespace {

/** A run of steps, oldest first, as the provider takes a history. */
using History = std::vector<std::vector<double>>;

constexpr auto RAIN = "RAIN";
constexpr auto TEMP = "TEMP";

/** A producer reporting whatever the test last set, for either of two variables. */
class Producer : public GenericDataProvider {
public:
    /** What the producer reports until the test advances it. */
    std::vector<double> now{0.0};

    std::span<const std::string> get_available_variable_names() const override { return names; }

    std::optional<std::string> units_of(const std::string &variable) const override {
        return variable == RAIN ? std::optional<std::string>{"mm"} : std::nullopt;
    }

    long get_data_start_time() const override { return 0; }
    long get_data_stop_time() const override { return std::numeric_limits<long>::max(); }
    long record_duration() const override { return 3600; }
    std::size_t get_ts_index_for_time(const time_t &) const override { return 0; }

    double get_value(const CatchmentAggrDataSelector &, ReSampleMethod) override {
        return now.front();
    }

    std::vector<double> get_values(const CatchmentAggrDataSelector &, ReSampleMethod) override {
        return now;
    }

private:
    std::vector<std::string> names{RAIN, TEMP};
};

/** A producer whose scalar read answers differently from its vector read. */
class TellingProducer : public Producer {
public:
    double get_value(const CatchmentAggrDataSelector &, ReSampleMethod) override { return -1.0; }
};

/** A read of @p variable, asking for it in @p units. */
CatchmentAggrDataSelector read(const std::string &variable, const std::string &units = "") {
    return CatchmentAggrDataSelector("cat-1", variable, 0, 3600, units);
}

/** Advance @p producer to @p value and hold it as @p window's newest step. */
void step(Producer &producer, LookbackProvider &window, std::vector<double> value) {
    producer.now = std::move(value);
    window.keep("cat-1", 0, 3600);
}

} // namespace

/** Every case needs the unit system the conversions are made against, as ngen's main() does. */
class LookbackProvider_Test : public ::testing::Test {
protected:
    void SetUp() override { init_unit_system(); }
};

/** Before anything is kept there is no step to answer from, and the window is empty. */
TEST_F(LookbackProvider_Test, ANewWindowHoldsNothing) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 3);

    EXPECT_EQ(window.window_size(), 0u);
    EXPECT_TRUE(window.get_values(read(RAIN), MEAN).empty());
    EXPECT_TRUE(window.get_value_window().empty());
    EXPECT_TRUE(window.get_values_window().empty());

    // an empty vector makes sense for get_values, an empty double isn't possible
    // so asking for a value with no window established is out of range
    EXPECT_THROW(window.get_value(read(RAIN), MEAN), std::out_of_range)
            << "a scalar read of an empty window answered with a value nothing produced";
}

/** Until as many steps are kept as were asked for, the window is as long as what it holds. */
TEST_F(LookbackProvider_Test, AWindowGrowsUntilItIsFull) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 3);

    step(producer, window, {1.0});
    EXPECT_EQ(window.window_size(), 1u);
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{1.0}));

    step(producer, window, {2.0});
    EXPECT_EQ(window.window_size(), 2u);
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{1.0, 2.0}));

    step(producer, window, {3.0});
    EXPECT_EQ(window.window_size(), 3u);
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{1.0, 2.0, 3.0}));
}

/**
 * Once full, keeping a step drops the oldest and the rest keep their order.
 *
 * Run two past the end so that the answer is read from a window whose newest step is neither
 * the first nor the last slot of the ring.
 */
TEST_F(LookbackProvider_Test, AFullWindowDropsTheOldest) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 3);

    for (double value : {1.0, 2.0, 3.0, 4.0, 5.0}) {
        step(producer, window, {value});
    }

    EXPECT_EQ(window.window_size(), 3u);
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{3.0, 4.0, 5.0}));
}

/** A window of one holds the newest step and nothing behind it. */
TEST_F(LookbackProvider_Test, AWindowOfOneHoldsOnlyTheNewest) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 1);

    step(producer, window, {4.0});
    step(producer, window, {5.0});

    EXPECT_EQ(window.window_size(), 1u);
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{5.0}));
}

/** An initial value is one step, which a read answers with before anything is kept. */
TEST_F(LookbackProvider_Test, AnInitialValueStandsInForTheStepBeforeTheFirst) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 3, History{{9.0}});

    EXPECT_EQ(window.window_size(), 1u);
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{9.0}));
    EXPECT_EQ(window.get_values(read(RAIN), MEAN), (std::vector<double>{9.0}));
}

/** A kept step follows the initial one, which stays until the window has filled past it. */
TEST_F(LookbackProvider_Test, AKeptStepFollowsAnInitialOne) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 3, History{{9.0}});

    step(producer, window, {1.0});

    EXPECT_EQ(window.window_size(), 2u);
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{9.0, 1.0}));
    EXPECT_EQ(window.get_values(read(RAIN), MEAN), (std::vector<double>{1.0}));
}

/** An initial value carries every value the variable has, as a kept step does. */
TEST_F(LookbackProvider_Test, AnInitialValueHoldsEveryValueTheVariableCarries) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2, History{{9.0, 90.0}});

    const auto steps = window.get_values_window();
    ASSERT_EQ(steps.size(), 1u);
    EXPECT_EQ(steps[0], (std::vector<double>{9.0, 90.0}));
    EXPECT_EQ(window.get_values(read(RAIN), MEAN), (std::vector<double>{9.0, 90.0}));
}

/** A history shorter than the window fills as much of it as it covers, and grows from there. */
TEST_F(LookbackProvider_Test, AHistoryShorterThanTheWindowLeavesItShort) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 3, History{{1.0}, {2.0}});

    EXPECT_EQ(window.window_size(), 2u);
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{1.0, 2.0}));

    step(producer, window, {3.0});
    EXPECT_EQ(window.window_size(), 3u);
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{1.0, 2.0, 3.0}));
}

/** Of a history longer than the window, the steps nearest the first kept one are taken. */
TEST_F(LookbackProvider_Test, AHistoryLongerThanTheWindowKeepsTheMostRecent) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2, History{{1.0}, {2.0}, {3.0}});

    EXPECT_EQ(window.window_size(), 2u);
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{2.0, 3.0}));
}

/**
 * A history filling the window leaves it full, and the next kept step drops the oldest.
 *
 * The step after a full history is the one that has to wrap, so it says whether seeding
 * leaves the ring where keeping would have.
 */
TEST_F(LookbackProvider_Test, AStepKeptAfterAFullHistoryDropsTheOldest) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2, History{{1.0}, {2.0}});

    EXPECT_EQ(window.get_value_window(), (std::vector<double>{1.0, 2.0}));

    step(producer, window, {3.0});
    EXPECT_EQ(window.get_value_window(), (std::vector<double>{2.0, 3.0}));
}

/**
 * Steps a long history drops are not examined, only the ones the window takes.
 *
 * The dropped step carries a different count of values, which would be refused were it taken.
 */
TEST_F(LookbackProvider_Test, StepsDroppedFromALongHistoryAreNotExamined) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 1, History{{1.0, 10.0}, {2.0}});

    EXPECT_EQ(window.window_size(), 1u);
    EXPECT_EQ(window.get_values(read(RAIN), MEAN), (std::vector<double>{2.0}));
}

/** A history whose steps disagree on how many values they carry does not fit, and is refused. */
TEST_F(LookbackProvider_Test, AHistoryOfUnevenStepsIsRefused) {
    Producer producer;

    EXPECT_THROW(LookbackProvider(&producer, RAIN, 3, History{{1.0}, {2.0, 20.0}}),
                 std::invalid_argument);
}

/**
 * A read answers from the newest kept step, not from what the producer reports now.
 *
 * The producer is advanced after the step is kept, so the two differ and the answer says
 * which one was taken.
 */
TEST_F(LookbackProvider_Test, AReadAnswersFromWhatWasKeptNotTheProducer) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 3);

    step(producer, window, {1.0});
    producer.now = {99.0};

    EXPECT_EQ(window.get_values(read(RAIN), MEAN), (std::vector<double>{1.0}));
    EXPECT_DOUBLE_EQ(window.get_value(read(RAIN), MEAN), 1.0);
}

/** Every value the variable carries is held, so a step comes back whole. */
TEST_F(LookbackProvider_Test, EachStepHoldsEveryValueTheVariableCarries) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2);

    step(producer, window, {1.0, 10.0});
    step(producer, window, {2.0, 20.0});
    step(producer, window, {3.0, 30.0});

    const auto steps = window.get_values_window();
    ASSERT_EQ(steps.size(), 2u);
    EXPECT_EQ(steps[0], (std::vector<double>{2.0, 20.0}));
    EXPECT_EQ(steps[1], (std::vector<double>{3.0, 30.0}));
    EXPECT_EQ(window.get_values(read(RAIN), MEAN), (std::vector<double>{3.0, 30.0}));
}

/** The scalar window takes one value from each step, the one a scalar read gives. */
TEST_F(LookbackProvider_Test, TheScalarWindowTakesOneValueFromEachStep) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2);

    step(producer, window, {1.0, 10.0});
    step(producer, window, {2.0, 20.0});

    EXPECT_EQ(window.get_value_window(), (std::vector<double>{1.0, 2.0}));
    EXPECT_DOUBLE_EQ(window.get_value(read(RAIN), MEAN), 2.0);
}

/**
 * A read answers with the step the window ends on, which is the newest held.
 *
 * Both ends of the window are named, so the step a read takes is stated against the window's
 * order rather than apart from it.
 */
TEST_F(LookbackProvider_Test, AReadAnswersWithTheStepTheWindowEndsOn) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 3);

    step(producer, window, {1.0, 10.0});
    step(producer, window, {2.0, 20.0});

    const auto steps = window.get_values_window();
    ASSERT_EQ(steps.size(), 2u);
    EXPECT_EQ(steps.front(), (std::vector<double>{1.0, 10.0}));
    EXPECT_EQ(steps.back(), (std::vector<double>{2.0, 20.0}));
    EXPECT_EQ(window.get_values(read(RAIN), MEAN), steps.back());
    EXPECT_DOUBLE_EQ(window.get_value(read(RAIN), MEAN), steps.back().front());
}

/** A variable carrying one value gives steps that each hold that one value. */
TEST_F(LookbackProvider_Test, TheWindowOfAScalarVariableIsOneValuePerStep) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2);

    step(producer, window, {1.0});
    step(producer, window, {2.0});

    const auto steps = window.get_values_window();
    ASSERT_EQ(steps.size(), 2u);
    EXPECT_EQ(steps[0], (std::vector<double>{1.0}));
    EXPECT_EQ(steps[1], (std::vector<double>{2.0}));
}

/** Every value of every step is converted, not only the one a scalar read takes. */
TEST_F(LookbackProvider_Test, EveryValueOfEveryStepIsConverted) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2);

    step(producer, window, {1000.0, 10000.0});
    step(producer, window, {2000.0, 20000.0});

    const auto steps = window.get_values_window("m");
    ASSERT_EQ(steps.size(), 2u);
    ASSERT_EQ(steps[0].size(), 2u);
    EXPECT_DOUBLE_EQ(steps[0][0], 1.0);
    EXPECT_DOUBLE_EQ(steps[0][1], 10.0);
    EXPECT_DOUBLE_EQ(steps[1][0], 2.0);
    EXPECT_DOUBLE_EQ(steps[1][1], 20.0);
}

/** Only the variable held is answered this way; any other name is read from the producer live. */
TEST_F(LookbackProvider_Test, AnotherNameIsAnsweredByTheProducer) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 3);

    step(producer, window, {1.0});
    producer.now = {99.0};

    EXPECT_EQ(window.get_values(read(TEMP), MEAN), (std::vector<double>{99.0}));
    EXPECT_DOUBLE_EQ(window.get_value(read(TEMP), MEAN), 99.0);
}

/** Another name takes the producer's own scalar read, not the first of its vector read. */
TEST_F(LookbackProvider_Test, AnotherNameTakesTheProducersScalarRead) {
    TellingProducer producer;
    LookbackProvider window(&producer, RAIN, 2);
    producer.now = {99.0};

    EXPECT_DOUBLE_EQ(window.get_value(read(TEMP), MEAN), -1.0);
    EXPECT_EQ(window.get_values(read(TEMP), MEAN), (std::vector<double>{99.0}));
}

/** What the producer says about itself is what the window reports, holding none of it. */
TEST_F(LookbackProvider_Test, TheProducerAnswersWhatItIsAskedAboutItself) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 3);

    EXPECT_EQ(window.units_of(RAIN), std::optional<std::string>{"mm"});
    EXPECT_EQ(window.record_duration(), 3600);
    EXPECT_EQ(window.get_available_variable_names().size(), 2u);
}

/** A read asking for other units gets the window converted, step by step. */
TEST_F(LookbackProvider_Test, AWindowIsConvertedToTheUnitsTheReadAsksFor) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2);

    step(producer, window, {1000.0});
    step(producer, window, {2000.0});

    const auto converted = window.get_value_window("m");
    ASSERT_EQ(converted.size(), 2u);
    EXPECT_DOUBLE_EQ(converted[0], 1.0);
    EXPECT_DOUBLE_EQ(converted[1], 2.0);
    EXPECT_DOUBLE_EQ(window.get_value(read(RAIN, "m"), MEAN), 2.0);
}

/** Nothing is converted for a read that names no units, which is what the producer reports in. */
TEST_F(LookbackProvider_Test, AReadAskingForNoUnitsGetsWhatWasKept) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2);

    step(producer, window, {1000.0});

    EXPECT_EQ(window.get_value_window(), (std::vector<double>{1000.0}));
}

/**
 * A conversion that cannot be made names the variable and carries the values that went in.
 *
 * The values are asserted because the decision point downstream passes them through when it
 * has them, and answers with zero when it does not.
 */
TEST_F(LookbackProvider_Test, AFailedConversionCarriesTheValuesThatWentIn) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2);

    step(producer, window, {5.0});
    // A conversion that can be made, so what follows fails on the conversion, not on parsing.
    ASSERT_DOUBLE_EQ(window.get_value_window("m").front(), 0.005);

    try {
        window.get_value_window("degC");
        FAIL() << "a conversion from mm to degC was made";
    } catch (const UnitsHelper::unit_conversion_exception &uce) {
        EXPECT_EQ(uce.provider_var_name, RAIN);
        EXPECT_EQ(uce.unconverted_values, (std::vector<double>{5.0}));
    }
}

/** A window of no steps has nothing to answer from, and is refused on construction. */
TEST_F(LookbackProvider_Test, AWindowMustKeepAtLeastOneStep) {
    Producer producer;

    EXPECT_THROW(LookbackProvider(&producer, RAIN, 0), std::invalid_argument);
}

/** A step carrying a different count of values than the first does not fit, and is refused. */
TEST_F(LookbackProvider_Test, AStepOfADifferentWidthIsRefused) {
    Producer producer;
    LookbackProvider window(&producer, RAIN, 2);

    step(producer, window, {1.0});
    producer.now = {1.0, 2.0};

    EXPECT_THROW(window.keep("cat-1", 0, 3600), std::runtime_error);
}
