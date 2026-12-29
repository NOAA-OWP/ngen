#ifndef NGEN_REALIZATION_GLOBAL_CONFIG_H
#define NGEN_REALIZATION_GLOBAL_CONFIG_H

#include <array>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>

#include "JSONProperty.hpp"

namespace realization {
namespace config {

/**
 * @brief Identifier for a realization-level configuration block that
 *        can be inherited down into each formulation's params.
 *
 * The inheritance convention is: if a realization-level JSON document
 * carries a block under the key identified by this enum, every
 * formulation built by `Formulation_Manager` receives that block in
 * its params unless the per-formulation config already declares it.
 * Within a multi-BMI formulation, the block is further propagated
 * into each submodule's params on the same "child wins" basis.
 *
 * Adding a new realization-level inheritable block is a three-step:
 *   1) add an enum entry here, before `HOW_MANY`;
 *   2) add a matching `case` in `to_key_string()` below;
 *   3) add it to `every_global_config_key` below.
 * The rest of the plumbing (parsing, injection, submodule propagation)
 * iterates that list, and each of the three steps fails to compile
 * without the others.
 */
enum class GlobalConfigKey {
    /** The `serialization` block consumed by the BMI serialization
     *  protocols (Ngen{Serialization,Deserialization}Protocol). */
    SERIALIZATION,
    /**
     * The `parameter_policy` key: what to do with a parameter that could not be set.
     *
     * `"relaxed"`, the default, says so and carries on; `"strict"` refuses. It governs every
     * way a parameter can fail to arrive, not only a fan-out that reaches nobody.
     *
     * Not named for its subject the way `unit_conversion` is, because `model_parameters`
     * would sit one letter-group from `model_params`, which is where the VALUES are written.
     * Two keys that close together, meaning different things and taking different shapes,
     * is a trap worth a less symmetrical name.
     * @see realization::config::ParameterPolicy
     */
    PARAMETER_POLICY,
    /**
     * Not a key: how many there are, which is what keeps the list below honest.
     *
     * Every entry above must appear in `every_global_config_key`, and nothing in the
     * compiler's reach says so except counting them.
     */
    HOW_MANY,
};

/** @brief Top-level JSON key string for a given GlobalConfigKey. */
inline const char* to_key_string(GlobalConfigKey which) {
    switch (which) {
        case GlobalConfigKey::SERIALIZATION: return "serialization";
        case GlobalConfigKey::PARAMETER_POLICY: return "parameter_policy";
        case GlobalConfigKey::HOW_MANY: break;  // not a key; @see GlobalConfigKey::HOW_MANY
    }
    // Enum is exhaustively handled above; any future addition must
    // supply a case or compilation should fail at the call site.
    return "";
}

/**
 * Every block a realization may carry, which is what everything that inherits one walks.
 *
 * The convention above holds only where each site walks the whole set. A site naming the keys
 * it happens to know inherits those and passes over the rest in silence: the block is read
 * from the configuration, stored, and never reaches a formulation, so a run configured with it
 * behaves as though it were not there and says nothing about why. That is the failure this
 * exists to make impossible -- there is one list, the sites iterate it, and a key left out of
 * it does not compile.
 */
inline constexpr std::array every_global_config_key = {
        GlobalConfigKey::SERIALIZATION,
        GlobalConfigKey::PARAMETER_POLICY,
};
static_assert(every_global_config_key.size()
                      == static_cast<std::size_t>(GlobalConfigKey::HOW_MANY),
              "a GlobalConfigKey was added without adding it to every_global_config_key, so "
              "nothing would inherit a block written under it");

/**
 * @brief Copy a named config block from @p parent into @p child,
 *        unless the child already declares its own entry for the same
 *        key.
 *
 * Per-child entries always win; the parent value is a default, not
 * an override. This is the single mechanism for realization-level
 * config inheritance — `Formulation_Manager` calls it to seed every
 * formulation from parsed top-level blocks, and
 * `Bmi_Multi_Formulation` calls it during submodule setup to carry
 * the same defaults further down the tree.
 *
 * No-op if the parent has no entry under @p which.
 */
inline void apply_config(geojson::PropertyMap&       child,
                         const geojson::PropertyMap& parent,
                         GlobalConfigKey             which) {
    const char* key = to_key_string(which);
    auto src_it = parent.find(key);
    if (src_it == parent.end()) return;
    if (child.count(key) != 0) return;
    child.emplace(key, src_it->second);
}


/**
 * What a run does with a model parameter it cannot set.
 *
 * A parameter may fail to arrive for several reasons that are all the same question: a value
 * of a shape the model did not declare, a type BMI cannot carry, a model that rejects or
 * ignores the set, a fan-out naming one nothing beneath it has. None of these stops a run:
 * every one is reported and passed over, which is what a configuration has always done with a
 * parameter a model would not take, and what a calibration sweeping many configurations
 * wants -- a value it could not set reported, rather than a run that stops.
 *
 * A run that would rather be told asks for `strict`, and each of them refuses.
 *
 */
struct ParameterPolicy {
    bool refuses = false;  //!< `"strict"`; `"relaxed"` by default
};

/**
 * The parameter policy @p properties asks for, where it asks for one at all.
 *
 * Empty where the level configured nothing, which is NOT the same as a level configuring
 * `relaxed`: these blocks inherit on a child-wins basis, so a level that configured nothing
 * takes what the level above it decided, and one that configured `relaxed` has overruled a
 * `strict` above it. Collapsing the two here leaves an inner level nothing to state -- the
 * default and the override would be the same value, so nothing downstream could tell which it
 * was given.
 *
 * A caller with nowhere further out to look spells the default itself:
 * `parameter_policy_in(...).value_or(ParameterPolicy{})`.
 */
inline std::optional<ParameterPolicy> parameter_policy_in(
        const geojson::PropertyMap &properties) {
    const auto stated = properties.find(to_key_string(GlobalConfigKey::PARAMETER_POLICY));
    if (stated == properties.end()) return std::nullopt;
    ParameterPolicy policy;
    const std::string spelled = stated->second.as_string();
    if (spelled == "strict") policy.refuses = true;
    else if (spelled != "relaxed")
        throw std::runtime_error(
                "parameter_policy is '" + spelled + "'. It is 'strict', which refuses a "
                "parameter that cannot be set, or 'relaxed', which says so and carries on.");
    return policy;
}

} // namespace config
} // namespace realization

#endif // NGEN_REALIZATION_GLOBAL_CONFIG_H
