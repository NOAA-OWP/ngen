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
Configuration diagnostics for reporting errors found in parsing and interperting
a configuration.

Implements one `Fault` for each class of mistake, and allows the error
to parameterize by the details of the fault when it was encountered.
The specific fault(s) can then render consistently without re-writing 
similar error messages repeatedly.

The words a message is written in are part of that consistency, since the same
mistake described two ways reads as two different mistakes. These three carry a
distinction a reader is expected to draw:

    offers    advertised. The name is declared and reachable, whatever comes of
              reading it. A fault about what nothing `offers` is a name that was
              never resolved.
    provides  a value actually supplied -- by a module when it is asked, or by
              the configuration through `initialize`. A fault about what cannot
              be `provide`d is a name that resolved and a read that then failed.
    names     what a configuration entry does to point at something.

The rest of the vocabulary follows the same rule of one word per idea: a module
`declares` what its model has, `publishes` what it makes reachable, `reads` and
`takes` what it consumes, a variable `has` some number of values, and a
message says what `cannot` be done or what `must` be true.

*/

#ifndef NGEN_REALIZATION_DIAGNOSTICS_H
#define NGEN_REALIZATION_DIAGNOSTICS_H

#include <algorithm>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <nonstd/expected.hpp>

#include "ConfigurationException.hpp"

namespace realization {
namespace config {

/**
 * What a configuration got wrong.
 *
 * Two code paths that reject the
 * same mistake report the same @ref Fault
 */
enum class Fault {
    // --- What a composition holds, and what its modules are called -------------------------
    /**
     * `model_type_name` was not stated, and it is what a formulation is identified by.
     *
     * Tokens: its `instance_name` where this level gave it one, where it sits -- the positions
     * in `modules` that reach it from the root, joined by `/` -- the
     * `name` it is written as, and the `model_type_name` of the level holding it. NONE of
     * them for the root, which no level holds and no list places.
     */
    nothing_states_the_model_type,
    /** `model_type_name` contains a character that separates the levels of an identity.
        Tokens: the name written, the separators it may not contain. */
    model_type_has_a_separator,
    /** A composition was configured holding nothing, so there is no model anywhere under it.
        Token: the composition's `model_type_name`. */
    a_composition_holds_no_modules,
    /** `instance_name` contains a character that separates the levels of an identity.
        Tokens: the name written, the separators it may not contain. */
    instance_name_has_a_separator,
    /** Modules of one level answer to one name, however each of them came by it.
        Tokens: the name they share, then the place in `modules` of EVERY module sharing it,
        so the token list is as long as the collision is wide. */
    modules_are_known_by_one_name,

    // --- How a module's reads and publications are written ---------------------------------
    /** An `inputs` key on a module names a path, and a module reaches its own slots directly.
        Tokens: the key written, the separators that make it a path. */
    an_input_names_a_path,
    /** An `outputs` key names a path, and a module publishes only variables of its own.
        Tokens: the key written, the separators that make it a path. */
    an_output_names_a_path,
    /** `outputs` is written on a composition, which is read for no `outputs` of its own.
        Tokens: the name the entry would publish as, then the model variable it names -- the
        one whose module the entry belongs on. Both are present because the entry is judged
        well formed before it is judged misplaced. */
    an_outputs_key_on_a_composition,
    /** An `outputs` value is written as something other than a name.
        Token: the module's variable. */
    a_publication_is_not_a_name,
    /** An `outputs` value is empty, so the variable is published under no name at all.
        Token: the module's variable. */
    a_publication_has_no_name,

    // --- When a slot is filled, and whether it has a first step to answer -----------------
    /** `with` was given a spelling that names no value of the step.
        Tokens: the slot it was written on, then the spelling written. */
    a_fill_timing_is_not_known,
    /** `initialize` was given to a slot filled with this step's value, which has a value
        on every step including the first. Token: the slot. */
    an_initialize_without_a_lag,

    // --- What a variable's name must not contain -------------------------------------------
    /** A variable name contains a compound-identity separator, so no path or identity can
        address it. Tokens: the separator, the name, what it belongs to, then "model" where
        the model declared it or "published" where the configuration published it as that. */
    a_variable_name_has_a_separator,

    // --- What a module publishes, against what its model turned out to declare -------------
    /** A module publishes one of its INPUTS, which holds what was fed it rather than a result.
        Tokens: the published name, the model's name for it, then the module. */
    a_name_published_from_an_input,
    /** A module publishes a name its model declares no variable by, so nothing is renamed.
        Tokens: the published name, the model's name for it, then the module. */
    a_name_published_for_nothing,
    /** A module publishes one of its variables under the name of another of its own.
        Tokens: the published name, the model's name for it, then the module. */
    a_name_published_over_another_variable,

    // --- Where a statement belongs, and how far it reaches ---------------------------------
    /** A level's `inputs` names a slot nothing it can reach has.
        Tokens: the slot, the name as written, the level that wrote it, then the path part of
        that name, empty where it contains none. */
    nothing_beneath_has_the_slot,

    // --- Which of several providers fills a slot -------------------------------------------
    /** A slot is filled from a name nothing on its path, and not the oracle, offers.
        Tokens: the name written, the module holding the slot, then the slot. */
    nothing_offers_the_name,
    /** The nearest level offering the name offers it more than once, so it cannot fill the
        slot. Tokens: the name written, the module holding the slot, the slot, then every
        producer offering it at that level. */
    the_nearest_offer_of_the_name_is_contested,
    /** The forcing fills a name a module publishes somewhere the slot cannot reach.
        Tokens: the name written, the module holding the slot, the slot, then what
        publishes it. */
    the_oracle_answers_a_name_a_module_publishes,

    // --- When a value is produced, against when it is taken --------------------------------
    /** A module takes a value it produces itself, so it has not computed it yet.
        Tokens: the module, then the identifier. */
    a_module_reads_its_own_output,
    /** A slot takes a value from a module configured after it, and nothing stated so.
        Tokens: the module holding the slot, the identifier, then the module it comes from. */
    a_read_runs_backwards,
    /** A start-of-step take of the framework forcing, which has no update to come before.
        Tokens: the identifier, then the module holding the slot. */
    a_start_of_step_read_of_the_forcing,
    /** Modules wait round on each other, and no order satisfies them all.
        Tokens: the group as a list, then every declaration that would settle it, each
        written `'<the module>' reading '<the identifier>'` and joined by `, `. Only the
        ones that settle THIS group, so following any of them works. */
    reads_cannot_all_be_ordered,
    /** As above, and no single declaration settles it either: the order needs repairing too.
        Tokens: the group as a list, then an EMPTY second token -- it is that emptiness
        which chooses this fault over @ref reads_cannot_all_be_ordered. */
    reads_cannot_be_ordered_by_one_declaration,

    // --- What a level writes, and what it contributes to a nexus ---------------------------
    /** A selection names something no module beneath this level offers.
        Tokens: the name selected, then the level that selected it, empty at the root. */
    nothing_beneath_offers_the_name,
    /** A selected name is offered both by a module beneath and by the framework forcing.
        Tokens: the name selected, the module that also offers it, the level that selected
        it (empty at the root), then the path that would select the module's, spelled from
        that level. */
    a_module_and_the_oracle_both_offer_it,
    /** `output_header_fields` named some of the fields but not all of them.
        Tokens: how many headings, how many fields, the headings, the fields, then the level
        that stated them, empty at the root. */
    a_label_for_every_field_or_none,
    /** A producer cannot provide a value before its first update, and none was named.
        Tokens: the name read, the module reading it, the producer that cannot provide it,
        then the error it raised when it was asked. */
    nothing_answers_the_first_step,
    /** An `initialize` names a different number of values than the variable has.
        Tokens: the name read, the module reading it, how many values `initialize` names,
        then how many the variable has. */
    an_initialize_of_the_wrong_size,
    /** A module beneath the root contains a `serialization` key.
        Token: the module that stated it. */
    a_child_states_serialization,
    /** Keys about one model, written on a composition.
        Token: the keys, quoted and listed. */
    invalid_bmi_multi_keys,
    /** One module's value would be written in more than one field.
        Tokens: the name written, then the module producing it. */
    one_value_would_be_written_more_than_once,
    /** Two different values would be written under one heading. Token: the heading. */
    two_values_would_share_a_label,
    /** `main_output_variable` names something no module beneath this composition offers.
        Tokens: the name, then the level that stated it, empty at the root. */
    nothing_beneath_offers_the_main_output,
    /** `runoff_depth_variables` names something no module beneath that level offers.
        Tokens: the name, then the level that stated it. */
    nothing_beneath_offers_the_routed_name,
    /** A routed name is offered by the framework forcing rather than by a module here.
        Tokens: the name, then the level that stated it. */
    a_runoff_routed_from_the_forcing,
    /** One module's value would be routed more than once, so it would be added to itself.
        Tokens: the name routed, then the module producing it. */
    one_runoff_would_be_routed_more_than_once,

    // --- The order parameters are taken in -----------------------------------------------
    /** A parameter is taken from an identifier nothing in this composition produces.
        Tokens: the source named, the module or level that named it (empty at the root),
        then the parameter it would have been taken into. */
    a_parameter_source_produces_nothing,
    /** A parameter is taken from a name more than one module produces.
        Tokens: the source named, the module or level that named it (empty at the root), the
        parameter, then the modules that produce the name. */
    a_parameter_source_is_contested,
    /** A parameter is taken from the framework forcing, which has no value before the run.
        Tokens: the source named, the module, then the parameter. */
    a_parameter_sourced_from_the_forcing,
    /** A parameter is taken from a value produced by the very module it is set into.
        Tokens: the parameter, the module, then the source named. */
    a_parameter_sourced_from_its_own_module,
    /** A parameter names a BMI input, which is refilled from its provider before every update.
        Tokens: the input named, then the module. */
    a_parameter_naming_an_input,
    /** A composition's fan-out names a parameter no module beneath it has.
        Tokens: the parameter named, the level that named it (empty at the root), then the
        source it would have been taken from. */
    a_fan_out_reaches_no_module,
    /** One level states where a parameter comes from more than once.
        Tokens: the parameter, the module it is set into, the level that stated it (empty at
        the root), then the `model_params` keys it was stated under. */
    a_parameter_is_given_two_sources,
    /** Parameters are taken from each other in a loop no order settles.
        Token: the transfers of the loop, each as the module and the parameter it takes. */
    parameters_sourced_in_a_loop,
};


/**
 * @p names as a list a reader can scan: `'a', 'b' and 'c'`.
 *
 * @param before_the_last what separates the last two, e.g. `" and "` where a sentence 
 *        reads better for it and `", "` where the list is a set rather than a phrase.
 * @param nothing what an empty list reads as.
 */
inline std::string quoted_list(const std::vector<std::string> &names,
                               const std::string &before_the_last = ", ",
                               const std::string &nothing = "nothing") {
    if (names.empty()) return nothing;
    std::string sentence;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i != 0) sentence += (i + 1 == names.size()) ? before_the_last : ", ";
        sentence += "'" + names[i] + "'";
    }
    return sentence;
}

/**
 * One fault, as a value: what kind it is, and the configuration tokens it is about.
 *
 * The kind of fault and the tokens related to it. Not the entire error message.
 *
 * @ref tokens is positional and each @ref Fault documents what it expects.
 *  * Tokens should be findable in the configuration that caused the fault.
 * By convention, the first token is the one the config reader would want to search for,
 * and is provided by the `Refusal::at()` method.
 */
struct Refusal {
    Fault kind;
    std::vector<std::string> tokens;

    /** The first token in the list, which can, hopefully, 
     * point to the relevant location in the configuration.
     */
    const std::string &at() const {
        static const std::string none;
        return tokens.empty() ? none : tokens.front();
    }

    /** Two refusals are the same fault when they are about the same thing. @see Diagnostics */
    bool operator==(const Refusal &other) const {
        return kind == other.kind && tokens == other.tokens;
    }
};

/**
 * @p error is rendered as a human-readable message describing the refusal.
 *
 * The ONLY place the wording of a refusal lives, and one unbroken line per refusal: @ref
 * Diagnostics::rendered is what lays several of them out, indenting each under a `- `, so a
 * newline here would put the rest of a message outside that list.
 */
inline std::string render(const Refusal &error) {
    const auto token = [&error](std::size_t i) -> const std::string & {
        static const std::string none;
        return i < error.tokens.size() ? error.tokens[i] : none;
    };
    // A separator set arrives as the characters themselves, which read as one word unless they
    // are given one at a time: `'@/:'` looks like a path, `'@', '/' or ':'` looks like a choice.
    const auto as_choices = [&token](std::size_t i) {
        std::vector<std::string> each;
        for (char c : token(i)) each.push_back(std::string(1, c));
        return quoted_list(each, " or ");
    };
    // A level by its path. The outermost has none, so it is named for what it IS.
    const auto level_named = [&token](std::size_t i) {
        return token(i).empty() ? std::string("this formulation") : "'" + token(i) + "'";
    };
    // A count and what it counts, agreeing.
    const auto how_many = [&token](std::size_t i, const std::string &thing) {
        return token(i) + " " + thing + (token(i) == "1" ? "" : "s");
    };
    // Every token from @p i on, for a fault about a set whose size the configuration decides.
    const auto rest_from = [&error](std::size_t i) {
        return quoted_list({error.tokens.begin() + std::min(i, error.tokens.size()),
                            error.tokens.end()}, " and ");
    };
    switch (error.kind) {
        // --- What a composition holds, and what its modules are called ---------------------
        case Fault::nothing_states_the_model_type: {
            // A module is located by what the configuration did give it, falling back through
            // the name this level calls it, its place in the list, and the level holding it.
            const std::string which =
                    token(0).empty() ? "at position " + token(1) : "'" + token(0) + "'";
            const std::string holder =
                    token(3).empty() ? std::string{} : " of '" + token(3) + "'";
            // Nothing names the root but the key it is missing, so it is placed by being the
            // one nothing holds rather than by anything the configuration wrote.
            return (token(1).empty() ? std::string("The outermost `bmi_multi`")
                                     : "The " + token(2) + " module " + which + holder)
                 + " states no `model_type_name`, which is required. It should name the model or "
                   "formulation.";
        }
        case Fault::model_type_has_a_separator:
            return "model_type_name '" + token(0) + "' cannot contain " + as_choices(1) + ".";
        case Fault::a_composition_holds_no_modules:
            return "'" + token(0) + "' must contain at least one module in `modules`. "
                   "Configure the model directly where a `bmi_multi` was not what was meant.";
        case Fault::instance_name_has_a_separator:
            return "instance_name '" + token(0) + "' cannot contain " + as_choices(1) + ".";
        case Fault::modules_are_known_by_one_name:
            return "'" + token(0) + "' names the modules at positions " + rest_from(1)
                 + ". The modules of one `bmi_multi` must have unique `instance_name`s.";

        // --- How a module's reads and publications are written -----------------------------
        case Fault::an_input_names_a_path:
            return "Input slot '" + token(0) + "' cannot contain " + as_choices(1)
                 + ". A direct module declares its input slots with a model's variable name. "
                   "Only a `bmi_multi` can declare an input slot as a path to one of the "
                   "modules it contains.";
        case Fault::an_output_names_a_path:
            return "Output variable '" + token(0) + "' cannot contain " + as_choices(1)
                 + ". A direct module publishes its own variables under the names its model "
                   "declares. To publish one from the `bmi_multi` that contains it, move the "
                   "declaration there and write it as `publishes`: '<contained module>/<the "
                   "model's variable name>'.";
        case Fault::an_outputs_key_on_a_composition:
            return "`outputs` cannot be written on a `bmi_multi`. Move the `outputs` entry "
                   "for '" + token(0) + "' into the configuration of the direct module "
                   "holding '" + token(1) + "', or offer it from here with `publishes`: "
                   "\"<contained module>/" + token(1) + "\": \"" + token(0) + "\".";
        case Fault::a_publication_is_not_a_name:
            return "'" + token(0) + "' must be published as a string. An `outputs` entry is "
                   "written '\"<the module's variable>\": \"<the name it is published as>\"'.";
        case Fault::a_publication_has_no_name:
            return "'" + token(0) + "' must be published under a name, and the one given is "
                   "empty. An `outputs` entry is written '\"<the module's variable>\": \"<the "
                   "name it is published as>\"'. Provide a non-empty string, or remove the entry.";

        // --- When a slot is filled, and whether it has a first step to answer -------------
        case Fault::a_fill_timing_is_not_known:
            return "Input slot '" + token(0) + "' contains an unknown value for `with`: '"
                 + token(1) + "'. `with` must be either 'current_step' for the value its "
                   "producer computed this step, or 'last_step' for the value it held at the "
                   "start of the step.";
        case Fault::an_initialize_without_a_lag:
            return "Input slot '" + token(0) + "' declares `initialize` AND `with`: "
                   "'current_step'. A slot filled with 'current_step' has a value on every "
                   "step including the first. `initialize` has no meaning in this case. "
                   "Remove the `initialize`, or use `with`: 'last_step'.";

        // --- What a variable's name must not contain ---------------------------------------
        case Fault::a_variable_name_has_a_separator:
            return (token(3) == "published"
                            ? "'" + token(2) + "' is published as '" + token(1) + "'"
                            : "'" + token(2) + "' declares a variable called '" + token(1)
                                      + "'")
                 + ", which contains '" + token(0) + "'. An identity is assembled out of "
                   "'@', '/' and ':', so nothing can address a name containing one. "
                 + (token(3) == "published" ? "Publish it under a name without one."
                                            : "Rename it in the model.");

        // --- What a module publishes, against what its model turned out to declare ---------
        case Fault::a_name_published_from_an_input:
            return "'" + token(2) + "' cannot publish '" + token(1) + "' as '" + token(0)
                 + "': '" + token(1) + "' is declared as an INPUT. Publish an output of '"
                 + token(2) + "', or say where the input READS FROM.";
        case Fault::a_name_published_for_nothing:
            return "'" + token(2) + "' cannot publish '" + token(1) + "' as '" + token(0)
                 + "': its model declares no variable called '" + token(1)
                 + "'. Publish one it does declare.";
        case Fault::a_name_published_over_another_variable:
            return "'" + token(2) + "' cannot publish '" + token(1) + "' as '" + token(0)
                 + "': '" + token(0) + "' is already a name its model declares. Publish it "
                   "under one its model does not.";

        // --- Where a statement belongs, and how far it reaches -----------------------------
        case Fault::nothing_beneath_has_the_slot: {
            std::string level;
            if(token(2).empty()) level = "the outermost `bmi_multi`";
            else level =  "'" + token(2) + "'";
            // if a level wasn't used in the key the issues is that no model produces the name
            if (token(3).empty()) {
                return "'" + token(1) + "' is written in the `inputs` of " + level
                     + ", and no module beneath it declares an input called '" + token(0)
                     + "'. Name an input one of them does declare.";
            }
            return "'" + token(1) + "' is written in the `inputs` of " + level
                 + ", and no module beneath '" + token(3) + "' declares an input called '"
                 + token(0) + "'. Either that path names nothing there, or what it names does "
                   "not declare '" + token(0) + "'.";
        }

        case Fault::nothing_offers_the_name:
            return "'" + token(1) + "' cannot fill '" + token(2) + "' from '" + token(0)
                 + "': nothing it can reach offers that name. Publish it with `outputs` on "
                   "the module that produces it or `publishes` on a level holding that "
                   "module, or name that module here by the path that reaches it.";
        case Fault::the_nearest_offer_of_the_name_is_contested:
            return "'" + token(1) + "' cannot fill '" + token(2) + "' from '" + token(0)
                 + "': " + token(3)
                 + " each offer that name at the same level, and nothing nearer has it. "
                   "Publish one of them under a name of its own with `outputs` on that "
                   "module or `publishes` on a level holding it, or name the one meant here "
                   "by the path that reaches it.";
        case Fault::the_oracle_answers_a_name_a_module_publishes:
            return token(3) + " cannot publish '" + token(0)
                 + "': it conflicts with the forcing variable of the same name, which fills '"
                 + token(2) + "' of '" + token(1) + "' instead. Publish it under a name of "
                   "its own with `outputs` on that module or `publishes` on a level holding "
                   "it, or name that module from '" + token(1) + "' by the path that "
                   "reaches it.";

        // --- When a value is produced, against when it is taken ----------------------------
        case Fault::a_module_reads_its_own_output:
            return "'" + token(0) + "' cannot read '" + token(1)
                 + "' from itself: its inputs are set before it updates. Declare the read a "
                   "step behind with `\"with\": \"last_step\"`, or fill the slot from "
                   "another module.";
        case Fault::a_read_runs_backwards:
            return "'" + token(0) + "' cannot read '" + token(1) + "' from '" + token(2)
                 + "': '" + token(2) + "' is configured after it, so it has not run when the "
                   "slot is filled. Put '" + token(2) + "' before '" + token(0)
                 + "' in the `modules` of the level holding them, or declare the read a step "
                   "behind with `\"with\": \"last_step\"`.";
        case Fault::a_start_of_step_read_of_the_forcing:
            return "'" + token(1) + "' cannot take the framework forcing variable '"
                 + token(0) + "' using `\"with\": \"last_step\"`. Remove the `with` to use "
                   "the default, `\"current_step\"`.";
        case Fault::reads_cannot_all_be_ordered:
            return token(0) + " form a circular dependency: each has to run before the others. "
                   "Break the cycle with a `last_step` read, declared on the slot that reads "
                   "it as `\"inputs\": { \"<its own name for the slot>\": "
                   "{ \"from\": \"<what it reads>\", \"with\": \"last_step\" } }`, "
                   "applied to any one of these: "
                 + token(1) + ".";
        case Fault::reads_cannot_be_ordered_by_one_declaration:
            return token(0) + " form a circular dependency that no single `last_step` read "
                   "breaks: removing any one of their reads leaves either another cycle "
                   "through the same modules, or a read of a module configured after it. "
                   "Declare `last_step` on more than one of their reads, or correct the "
                   "`modules` order of the level holding them: compare the reads between "
                   "these modules against the order they are listed in.";

        // --- What a level writes, and what it contributes to a nexus ----------------------
        case Fault::nothing_beneath_offers_the_name:
            return level_named(1) + " cannot write '" + token(0)
                 + "': no module beneath it offers that name. An `output_variables` entry "
                   "names a value produced below, by its own name or by the path that "
                   "reaches it.";
        case Fault::a_module_and_the_oracle_both_offer_it:
            return level_named(2) + " cannot write '" + token(0) + "': both '" + token(1)
                 + "' and the framework forcing share the name. In `output_variables`, "
                   "either select the module's by its path, '" + token(3) + "', or have '"
                 + token(1) + "' publish it under a different name.";
        case Fault::a_label_for_every_field_or_none:
            return "`output_header_fields` on " + level_named(4)
                 + " must label every output field: it names " + how_many(0, "heading")
                 + ", " + token(2) + ", for " + how_many(1, "field") + ", " + token(3) + ".";
        case Fault::nothing_answers_the_first_step:
            return "'" + token(1) + "' takes '" + token(0)
                 + "' from the start of the step, and '" + token(2)
                 + "' cannot provide a value before it has run: " + token(3)
                 + ". Provide the value for that one step with `\"initialize\"` on the "
                   "slot, or configure '" + token(2) + "' before it and read what it "
                   "computes this step.";
        case Fault::an_initialize_of_the_wrong_size:
            return "'" + token(1) + "' names " + how_many(2, "value")
                 + " for the first step of its read of '" + token(0) + "', which has "
                 + how_many(3, "value") + ". `initialize` must name as many values as the "
                   "variable has.";
        case Fault::a_child_states_serialization:
            return "'" + token(0) + "' cannot contain a `serialization` key: it must be "
                   "stated on the outermost `bmi_multi`.";
        case Fault::invalid_bmi_multi_keys:
            return token(0) + " cannot be set on a `bmi_multi`. Each belongs to a single "
                   "model, so set it on the module that holds that model.";
        case Fault::one_value_would_be_written_more_than_once:
            return "'" + token(1) + "' cannot write '" + token(0)
                 + "' more than once. Remove the extra `output_variables` entries.";
        case Fault::two_values_would_share_a_label:
            return "'" + token(0) + "' labels two outputs. Every `output_header_fields` "
                   "entry must be unique.";
        case Fault::nothing_beneath_offers_the_main_output:
            return level_named(1) + " cannot contribute '" + token(0)
                 + "': no module beneath it offers that name. `main_output_variable` must "
                   "name a value produced below it, by its own name or by the path that "
                   "reaches it.";
        case Fault::nothing_beneath_offers_the_routed_name:
            return "'" + token(1) + "' cannot route '" + token(0)
                 + "': no module beneath it offers that name. A `runoff_depth_variables` "
                   "entry names a depth produced below, by its own name or by the path that "
                   "reaches it.";
        case Fault::a_runoff_routed_from_the_forcing:
            return "'" + token(1) + "' cannot route '" + token(0)
                 + "': `runoff_depth_variables` names a framework forcing rather than "
                   "runoff any module here produced. Remove '" + token(0)
                 + "' from the list.";
        case Fault::one_runoff_would_be_routed_more_than_once:
            return "'" + token(1) + "' cannot route '" + token(0)
                 + "' more than once. Remove the extra `runoff_depth_variables` entries.";

        // --- The order parameters are taken in --------------------------------------------
        case Fault::a_parameter_source_produces_nothing:
            return level_named(1) + " cannot take '" + token(2) + "' from '" + token(0)
                 + "': no module beneath it produces that name. In `model_params`, name a "
                   "value one of them produces, by its own name or by the path that reaches "
                   "it.";
        case Fault::a_parameter_source_is_contested:
            return level_named(1) + " cannot take '" + token(2) + "' from '" + token(0)
                 + "': " + token(3)
                 + " each produce that name. In `model_params`, name the one meant by its "
                   "path: `\"from\": \"<the module>/" + token(0) + "\"`.";
        case Fault::a_parameter_sourced_from_the_forcing:
            return "'" + token(1) + "' cannot take '" + token(2) + "' from '" + token(0)
                 + "' which is a forcing variable. A parameter cannot be set from a "
                   "forcing. Remove it from `model_params`.";
        case Fault::a_parameter_sourced_from_its_own_module:
            return "'" + token(1) + "' cannot take '" + token(0) + "' from '" + token(2)
                 + "': the same module produces that value. In `model_params`, take it from "
                   "another module, or give the value in place of the source: `\""
                 + token(0) + "\": <the value>`.";
        case Fault::a_parameter_naming_an_input:
            return "'" + token(1) + "' cannot take a parameter into '" + token(0)
                 + "' which is one of the module's input variables. A parameter cannot be "
                   "set into an input. Remove it from `model_params`.";
        case Fault::a_fan_out_reaches_no_module:
            return level_named(1) + " cannot set '" + token(0) + "' from '" + token(2)
                 + "': no module beneath it has a parameter of that name. Name a parameter "
                   "one of them has, or remove the `model_params` entry.";
        case Fault::a_parameter_is_given_two_sources:
            return "'" + token(1) + "' cannot take '" + token(0)
                 + "': `model_params` on " + level_named(2) + " states it under " + token(3)
                 + ". Remove all but one.";
        case Fault::parameters_sourced_in_a_loop:
            return "these parameters cannot be taken in any order: " + token(0)
                 + ". Each waits on a module another of them sets. In `model_params`, take "
                   "one of them from a module outside the loop, or give it a value in place "
                   "of its source: `\"<the parameter>\": <the value>`.";

        // Intentionally no default case: -Wswitch warns where a new Fault is added and not
        // handled here.
    }
    return "";  // unreachable: every Fault is handled above, and a new one must add its case
}

/**
 * Every fault one build found, in the order they were added.
 *
 * **Counted once**, not duplicated for each feature the configuration applies to.
 */
class Diagnostics {
  public:
    bool empty() const { return faults.empty(); }
    std::size_t size() const { return faults.size(); }
    const std::vector<Refusal> &all() const { return faults; }

    /**
     * The first fault added.
     *
     * @throws std::out_of_range if no faults have been added.
     */
    const Refusal &first() const {
        if (faults.empty()) throw std::out_of_range("Diagnostics is empty");
        return faults.front();
    }

    /** Record @p fault unless this already holds it. */
    void add(Refusal fault) {
        if (std::find(faults.begin(), faults.end(), fault) == faults.end()) {
            faults.push_back(std::move(fault));
        }
    }

    void add(Fault kind, std::vector<std::string> tokens) {
        add(Refusal{kind, std::move(tokens)});
    }

    /**
     * Every fault rendered into a string, in the order they were added.
     *
     * @param width where to wrap, or 0 to leave each refusal on one line. A wrapped refusal's
     *        continuation is indented under the marker that opened it. @see refuse, which
     *        asks for the wrapped form.
     */
    std::string rendered(std::size_t width = 0) const {
        if (faults.empty()) return "";
        // @p marker heads the first line and its width indents every line after it.
        const auto under = [width](const std::string &marker, const std::string &text) {
            const std::string indent(marker.size(), ' ');
            if (width == 0) return marker + text;
            std::string out = marker;
            std::size_t column = marker.size();
            bool fresh = true;
            std::istringstream words(text);
            for (std::string word; words >> word;) {
                // A word of its own is never split: a path or an identifier is worse to read
                // broken across lines than to read overlong.
                if (!fresh && column + 1 + word.size() > width) {
                    out += "\n" + indent;
                    column = indent.size();
                    fresh = true;
                }
                if (!fresh) { out += " "; ++column; }
                out += word;
                column += word.size();
                fresh = false;
            }
            return out;
        };

        std::string sentence = under("", render(faults.front()));
        if (faults.size() > 1) {
            sentence += "\n" + under("  ", "This configuration has "
                  + std::to_string(faults.size() - 1)
                  + (faults.size() == 2 ? " other fault, found:"
                                        : " other faults, found:"));
            for (std::size_t i = 1; i < faults.size(); ++i) {
                sentence += "\n" + under("  - ", render(faults[i]));
            }
        }
        return sentence;
    }

  private:
    std::vector<Refusal> faults;  //!< in the order added, no duplicates
};

/** The validated type on the expected arm, the collected Diagnostics on the error arm */
template <class T>
using Checked = nonstd::expected<T, Diagnostics>;

/** Raise a ConfigurationException and report the findings in @p found */
[[noreturn]] inline void refuse(const std::string &model_type, const Diagnostics &found) {
    throw realization::ConfigurationException(
            "Multi BMI formulation " + (model_type.empty() ? "" : "'" + model_type + "' ")
            + "cannot be created from config:\n" + found.rendered(96));
}

}  // namespace config
}  // namespace realization

#endif  // NGEN_REALIZATION_DIAGNOSTICS_H
