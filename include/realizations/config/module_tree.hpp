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
A multi module composition as a tree, representing scope, and the namespace each node
offers.

Built AFTER the modules are constructed, from @ref ModelMetaData -- what each model reported
when it was asked, once. That is what lets this phase refuse a name published that no model
declares, or a slot no module beneath it has. Neither is visible in the configuration text
alone.

How to read the terms in this code. The parse's vocabulary carries over unchanged -- see
composition.hpp for `module`, `leaf` and `composition` -- with the tree's own added:

  node      one module placed in this tree, a @ref ModuleNode. Every module is a node; the two
            words differ only in what they emphasise, the configuration or the structure it
            was placed into.
  parent    the composition holding a node. Its children are the modules it holds, which is
            how `publishes` names them: `<child>/<name in that child>`.
  ancestor  a node's parent, or its parent's, to any depth.
  scope     a namespace, never a node. `<scope>/<name in that scope>` is how a path resolves.
  leaf variable
            a variable the model at a leaf answers for, a @ref LeafVariable: an output it
            computes, or a parameter it is given once before the run. Both are values of the
            model's own. An input slot is written into as well, but refilled from its provider
            every update, so it holds its provider's value and is not one of these. `leaf` by
            itself keeps its parse meaning, a module running a model, and never a variable.
  offers    a node's namespace: what an unqualified name written AT that node reaches. Every
            output of its direct leaf children, plus whatever the compositions it holds
            travelled up. Each entry also knows the path of the leaf producing it.
  publishes the configuration declaring a child's variable to export, under the
            same name or a new one.
  travels_up
            whether one entry exports to the parent's namespace. For a leaf's output,
            true only where this node published it; always true once it is being carried.

The tree is then used to build and read a namespace:
  A leaf's OUTPUTS enter its container's namespace, under the model's own name unless that
  container renames them. Exposing one to the parent's namespace takes a publish declaration
  on that container; unpublished, it stops there and only a path reaches it from above.
  Nothing flows downward.

  A name in a namespace is read from it. @see detail::in_namespace.
  Parameters and input slots are never in one, so they are ADDRESSED instead -- by a path, or
  by a bare name at any depth. @see detail::find, and detail::find_nearest, which repeats
  that search outward from where the name was written until a node answers.

These types resemble composition.hpp's, but are the typed value representations
of the validated configuration that can be reasoned about.

*/

#ifndef NGEN_REALIZATION_MODULE_TREE_H
#define NGEN_REALIZATION_MODULE_TREE_H

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "realizations/config/composition.hpp"

namespace realization {
namespace config {
namespace multi {


namespace detail {
/** Defined below with the other path helpers; declared here so @ref ModuleTree can prune. */
inline bool contains(const std::string &ancestor, const std::string &path);
}  // namespace detail

/**
 * Metadata of a *loaded* model.
 *
 * A snapshot: read once, when the model was asked, and never refreshed.
 */
struct ModelMetaData {
    std::vector<std::string> inputs;   //!< the model's own names for what it reads into
    std::vector<std::string> outputs;  //!< the model's own names for what it offers

    /**
     * The model's own names for the parameters it can be given.
     *
     * A parameter is anything the model answers for that is not in @ref inputs -- an input is
     * refilled before every update, so a value given before the run would not survive to be
     * read. An @ref outputs entry may be one.
     *
     * Not every parameter it has: only the names the configuration mentioned that this model
     * turned out to answer to. @see realization::Bmi_Formulation::is_bmi_parameter
     */
    std::vector<std::string> parameters;
};

/**
 * One entry of a `modules` array, and what it holds.
 *
 * @ref model is empty where the module is a composition, which holds rather than runs.
 */
struct ModuleMetaData {
    std::optional<ModelMetaData> model; //!< nullopt on a composition
    std::vector<ModuleMetaData> holds;  //!< the modules it holds, where it is a composition
};

/**
 * One variable of a model, and both names it answers to.
 *
 * An unqualified request is matched against @ref identifier unless @ref NameKind says
 * otherwise -- that is the name the configuration controls. A PATH may use either: it is
 * already scoped to one module, so the model's own name under it collides with nothing
 * outside that module.
 */
struct LeafVariable {
    std::string producer;    //!< the PATH of the module that produces it
    std::string model_name;  //!< queried from the model
    /** @ref model_name, or the configured alias. Never aliased for a parameter.
        @see ModuleNode::identifier_for */
    std::string identifier;
};

/** Which kind of thing a @ref LeafVariable is. */
enum class VariableKind {
    an_output,    //!< a value the model produces
    a_parameter,  //!< a value the model is given once, before the run
    an_input,     //!< a slot the model reads into, refilled from its provider before an update
};

/**
 * One node of the composition tree: a composition, or a module.
 *
 * @ref children are the compositions and modules beneath this one; a path walks them and ends
 * at a variable one of their models declares. `inner/deep/INPUT_VAR_2` names `INPUT_VAR_2` in
 * the node at `inner/deep`, which is why splitting at the last separator is always right: a
 * variable's name never contains one.
 *
 * Held by value, with no pointer to the holder. A node's place is said by @ref path, which
 * cannot dangle when the tree is copied or a vector of children grows.
 */
struct ModuleNode {
    /** What its parent calls it. Empty at the root, which nothing above has named. */
    std::string name;

    /** The path from the root, as a configuration writes one. Empty at the root. */
    std::string path;

    /** The modules this node holds, in configured order. */
    std::vector<ModuleNode> children;

    /** What the model here reported, where this is a module. Empty for a composition. */
    ModelMetaData model;

    /**
     * The identifier each of this model's variables is known by, keyed by the model's own name.
     *
     * The configuration's half of a variable's identity, from all three spellings it can be
     * written in: a slot's `from`, an `outputs` alias, and the deprecated undirected map. A
     * variable with no entry is known by its own name.
     */
    std::map<std::string, std::string> identifiers;

    /**
     * What the configuration states should fill each input slot.
     *
     * A slot with no entry is one the configuration states nothing for, which is not the
     * same as one that goes unfilled. @see InputSlot::from
     */
    std::map<std::string, InputSlot> filled_by;

    /**
     * A leaf variable this node offers into its namespace, under the identity this node
     * knows it by.
     *
     * A namespace is what anything written AT this node may ask for unqualified: every
     * output of every leaf this node holds directly, under the model's own name or under what
     * this node publishes it as, plus every name the compositions it holds publish upward.
     *
     * One leaf variable is offered by every node that reaches it, so it appears once per
     * node, each time under that node's own identity for it.
     */
    struct Offered {
        //! whose @ref LeafVariable::identifier is what THIS node calls it
        LeafVariable variable;
        //! whether this node re-exports it, so it reaches the node above.
        //! @see set_namespace, which decides it
        bool travels_up = false;
    };

    /**
     * This node's namespace: what it offers to an unqualified name. @see Offered, and
     * @ref set_namespace, which fills this.
     *
     * Empty for a leaf, whose namespace is its model's own vocabulary. @ref model holds that.
     */
    std::vector<Offered> offers;

    /**
     * `publishes` as the configuration wrote it, keyed `<child>/<name in that child>`.
     *
     * The re-export: naming a child's variable here is what carries it past this node.
     * Exporting the same name is fine.
     *
     * @see set_namespace, which reads it both to rename what this node offers and
     *      to decide what reaches the node above.
     */
    std::map<std::string, std::string> publishes;

    /**
     * What the configuration states should fill @p slot, or null where it states nothing.
     */
    const InputSlot *slot_for(const std::string &slot) const {
        const auto configured = filled_by.find(slot);
        return configured == filled_by.end() ? nullptr : &configured->second;
    }

    /** 
     * Which value of the step fills @p slot.
     * 
     * Defaults to WithStep::current_step if not provided by configuration.
     */
    WithStep timing_for(const std::string &slot) const {
        const InputSlot *const configured = slot_for(slot);
        return configured == nullptr ? WithStep::current_step : configured->with;
    }

    /**
     * The identifier @p slot is known by as a variable of @p kind, or @p slot itself where
     * the configuration named no other.
     *
     * @p slot is the model's own name; the answer is the configuration's name for it. What
     * that name means follows the kind: an output's is what this node offers it as, an
     * input's is the name it reads from.
     *
     * A parameter is always its own name -- only inputs and outputs are ever written into
     * @ref identifiers.
     */
    const std::string &identifier_for(const std::string &slot, VariableKind kind) const {
        if (kind == VariableKind::a_parameter) return slot;
        const auto named = identifiers.find(slot);
        return named == identifiers.end() ? slot : named->second;
    }

    /** Whether this node is a leaf: it has no children, and so is where a model runs. */
    bool is_leaf() const { return children.empty(); }

    /**
     * Appends every output produced at or beneath this node to @p into, each paired with the
     * leaf node that produces it.
     */
    void collect_outputs(std::vector<std::pair<const ModuleNode *, std::string>> &into) const {
        //model.outputs is empty for non-leaf nodes
        for (const std::string &produced : model.outputs) {
            into.emplace_back(this, produced);
        }
        for (const ModuleNode &child : children) {
            child.collect_outputs(into);
        }
    }
};

/** The whole tree, and the ways of asking it something. */
class ModuleTree {
  public:
    explicit ModuleTree(ModuleNode root) : node_(std::move(root)) {}

    const ModuleNode &root() const { return node_; }

    /** The node at @p path, or null where nothing is there. */
    const ModuleNode *at(const std::string &path) const { return find_node(node_, path); }

    /**
     * What the configuration states should fill @p slot of the module at @p path.
     *
     * Null where either is absent, so a caller asking about one slot of one module answers
     * both questions at once. @see ModuleNode::slot_for
     */
    const InputSlot *slot_for(const std::string &path, const std::string &slot) const {
        const ModuleNode *const node = at(path);
        return node == nullptr ? nullptr : node->slot_for(slot);
    }

    /** Every output variable beneath the root.  */
    std::vector<LeafVariable> output_variables() const {
        return variables(VariableKind::an_output);
    }

    /**
     * Every output variable beneath @p relative_to -- the node at that path, and every node
     * under it, however deep.
     *
     * What is REACHABLE from the path, (not the same as @ref ModuleNode::offers, 
     * which is the namespace).
     *
     * @param relative_to The path to a node. Empty is the root, the degenerate case.
     */
    std::vector<LeafVariable> output_variables(const std::string &relative_to) const;

    /**
     * Every leaf variable of @p kind, each qualified by the path to the model holding it.
     *
     * In the order the tree is walked, which is configured order at every node, so what comes
     * back does not depend on how anything is stored.
     */
    std::vector<LeafVariable> variables(VariableKind kind) const {
        std::vector<LeafVariable> found;
        gather(node_, kind, found);
        return found;
    }

    /**
     * Every potential source of a parameter.
     *
     * Gathered from output variables or parameters known to nodes beneath the root.
     *
     * Ordered as @ref variables orders it, one entry per model name.
     */
    std::vector<LeafVariable> parameter_sources() const {
        std::vector<LeafVariable> found = variables(VariableKind::an_output);
        for (LeafVariable &one : variables(VariableKind::a_parameter)) {
            const bool already = std::any_of(
                    found.begin(), found.end(), [&one](const LeafVariable &kept) {
                        return kept.producer == one.producer && kept.model_name == one.model_name;
                    });
            if (!already) found.push_back(std::move(one));
        }
        return found;
    }

  private:
    static const ModuleNode *find_node(const ModuleNode &in, const std::string &path) {
        // A subtree that does not contain @p path cannot hold it, so it is not walked. The
        // root contains everything, so the walk always starts.
        if (!detail::contains(in.path, path)) return nullptr;
        if (in.path == path) return &in;
        for (const ModuleNode &child : in.children) {
            if (const ModuleNode *found = find_node(child, path)) return found;
        }
        return nullptr;
    }

    /** What the model itself calls its variables of @p kind. */
    static const std::vector<std::string> &model_names(const ModelMetaData &model,
                                                       VariableKind kind) {
        switch (kind) {
            case VariableKind::an_output:   return model.outputs;
            case VariableKind::a_parameter: return model.parameters;
            case VariableKind::an_input:    return model.inputs;
        }
        return model.outputs;  // not reachable: every kind is answered above
    }

    /** Gather all leaf variables (by model name) beneath the given node. */
    static void gather(const ModuleNode &in, VariableKind kind, std::vector<LeafVariable> &into) {
        for (const std::string &name : model_names(in.model, kind)) {
            into.push_back({in.path, name, in.identifier_for(name, kind)});
        }
        for (const ModuleNode &child : in.children) {
            gather(child, kind, into);
        }
    }

    ModuleNode node_;
};

namespace detail {

/** Whether @p ancestor contains @p path -- the same node, or one anywhere beneath it. */
inline bool contains(const std::string &ancestor, const std::string &path) {
    if (ancestor.empty()) return true;  // the root holds every node
    if (path == ancestor) return true;
    // Beneath it, rather than merely starting the same way: `l1a` does not sit under `l1`.
    const auto &separator = Bmi_Formulation::compound_id_level_separator;
    return path.starts_with(ancestor)
        && path.compare(ancestor.size(), separator.size(), separator) == 0;
}

/** The path above @p path: `l1/cfe/Q` gives `l1/cfe`, and `cfe` gives the empty root path. */
inline std::string parent_of(const std::string &path) {
    const auto cut = path.rfind(Bmi_Formulation::compound_id_level_separator);
    return cut == std::string::npos ? std::string{} : path.substr(0, cut);
}

/**
 * The part of @p path below @p ancestor: `l1/l2/cfe` under `l1` gives `l2/cfe`.
 *
 * Empty where there is no such part: @p path is @p ancestor itself, or is not beneath it.
 */
inline std::string relative_to(const std::string &path, const std::string &ancestor) {
    if (ancestor.empty()) return path;
    if (path == ancestor || !contains(ancestor, path)) return {};
    return path.substr(ancestor.size() + Bmi_Formulation::compound_id_level_separator.size());
}

/** Whether @p declared holds @p name. */
inline bool declares(const std::vector<std::string> &declared, const std::string &name) {
    return std::find(declared.begin(), declared.end(), name) != declared.end();
}

/** Which of a @ref LeafVariable's two names is wanted. */
enum class NameKind {
    the_identifier,  //!< the node's name for it
    the_model_name,  //!< the model's own name
    either_name,     //!< whichever of the two answers
};

/**
 * Every @ref LeafVariable in @p variables that a QUALIFIED @p name reaches, beneath @p path.
 *
 * `cfe/Q` read from `l1` is `Q` of the module at `l1/cfe`. The path half may name that
 * module or any composition above it; the variable half must match exactly, by either name.
 *
 * Empty where @p name carries no path, or names no variable (`cfe/`).
 */
inline std::vector<const LeafVariable *> find_qualified(
        const std::vector<LeafVariable> &variables, const std::string &path,
        const std::string &name) {
    const std::string parent = parent_of(name);
    const std::string target_variable = Bmi_Formulation::unqualified(name);
    if (parent.empty() || target_variable.empty()) return {};

    std::vector<const LeafVariable *> found;
    for (const LeafVariable &variable : variables) {
        if (!contains(path, variable.producer)) continue;
        // @ref LeafVariable::producer is absolute; @p parent is relative to @p path. Make
        // the producer relative to @p path too, so the two can be compared.
        if (!contains(parent, relative_to(variable.producer, path))) continue;
        if (target_variable == variable.identifier || target_variable == variable.model_name) {
            found.push_back(&variable);
        }
    }
    return found;
}

/**
 * Every @ref LeafVariable in @p variables known by an UNQUALIFIED @p name, beneath @p path.
 *
 * The ADDRESSING rule: @p path bounds it and nothing else, so every variable beneath answers
 * at any depth, published or not. @p kind picks which of the two names to look for.
 */
inline std::vector<const LeafVariable *> find_unqualified(
        const std::vector<LeafVariable> &variables, const std::string &path,
        const std::string &name, NameKind kind) {
    const bool by_identifier = kind == NameKind::the_identifier
            || kind == NameKind::either_name;
    const bool by_model_name = kind == NameKind::the_model_name
            || kind == NameKind::either_name;

    std::vector<const LeafVariable *> found;
    for (const LeafVariable &variable : variables) {
        if (!contains(path, variable.producer)) continue;  // not ours to answer with
        if ((by_identifier && variable.identifier == name)
                || (by_model_name && variable.model_name == name)) {
            found.push_back(&variable);
        }
    }
    return found;
}

/**
 * Every @ref LeafVariable in @p variables known by @p name under @p kind, reachable from
 * @p path.
 *
 * @p name may be a path or a name
 */
inline std::vector<const LeafVariable *> find(
        const std::vector<LeafVariable> &variables, const std::string &path,
        const std::string &name, NameKind kind = NameKind::the_identifier) {
    return parent_of(name).empty() ? find_unqualified(variables, path, name, kind)
                                   : find_qualified(variables, path, name);
}

/**
 * Every leaf variable @p name names, searched OUTWARD from @p path rather than beneath one
 * node.
 *
 * A name is read against the node it was written on first, then against that node's parent,
 * and outward from there -- so the second step is what reaches a sibling, and a module can be
 * written, or moved, without knowing what holds it. The nearest ancestor that offers the name
 * answers; a node that offers it more than once is handed back as it stands, for the caller
 * to refuse.
 */
inline std::vector<const LeafVariable *> find_nearest(
        const std::vector<LeafVariable> &variables, const std::string &path,
        const std::string &name) {
    std::string looking_in = path;
    for (;;) {
        std::vector<const LeafVariable *> found = find(variables, looking_in, name);
        if (!found.empty() || looking_in.empty()) return found;
        looking_in = parent_of(looking_in);
    }
}

/**
 * What @p name maps to in the namespace of the node at @p node_path.
 *
 * An unqualified @p name is answered from that namespace alone, which keeps model names out of
 * an ancestor's vocabulary. Every match is returned, so a name two nodes both offer answers
 * twice.
 *
 * @p name as a path reaches deeper, staying within @p node_path.
 * A path to a LEAF names the model's own vocabulary, or the name its holder offers it as:
 * returns at most one.
 * A path to a composition reaches its namespace: returns every match in it.
 */
inline std::vector<ModuleNode::Offered> in_namespace(const ModuleTree &tree,
                                                     const std::string &node_path,
                                                     const std::string &name) {
    const ModuleNode *const node = tree.at(node_path);
    if (node == nullptr) return {};
    std::vector<ModuleNode::Offered> found;
    // An unqualified name is matched in this node's namespace.
    const auto cut = name.rfind(Bmi_Formulation::compound_id_level_separator);
    if (cut == std::string::npos) {
        for (const ModuleNode::Offered &one : node->offers) {
            if (one.variable.identifier == name) found.push_back(one);
        }
        return found;
    }

    // Resolve the path to the node via the qualified name.
    const ModuleNode *const target =
            tree.at(Bmi_Formulation::qualified(node_path, parent_of(name)));
    if (target == nullptr) return {};
    const std::string variable_name = Bmi_Formulation::unqualified(name);

    if (target->is_leaf()) {
        // The model produces it: one, under the model's own name.
        if (declares(target->model.outputs, variable_name)) {
            found.push_back({{target->path, variable_name, variable_name}, false});
        } else {
            // Otherwise the holder may offer it under that name. Two of a leaf's outputs
            // CAN be published under one name, so stop at the first: a path names one.
            const ModuleNode *const holder = tree.at(parent_of(target->path));
            if (holder != nullptr) {
                for (const ModuleNode::Offered &one : holder->offers) {
                    if (one.variable.producer == target->path
                            && one.variable.identifier == variable_name) {
                        found.push_back(one);
                        break;  // a path names ONE variable, so the first match answers
                    }
                }
            }
        }
    } else {
        // Every match in the composition's own namespace.
        for (const ModuleNode::Offered &one : target->offers) {
            if (one.variable.identifier == variable_name) found.push_back(one);
        }
    }
    return found;
}

/**
 * How @ref Member::names and @ref MultiModule::default_output_values are kept working.
 *
 * Reaches only what @p node's model declares, so a composition takes nothing from either.
 * Every use of the retired keys is here, so dropping them is one deletion: this and its call.
 */
inline void apply_deprecated_keys(const Member &configured,
                                  const std::map<std::string, double> &old_defaults,
                                  ModuleNode &node, ModuleNode &parent, Diagnostics &found) {
    // An entry naming nothing the model takes or gives does nothing, and one the directed
    // keys already spoke for keeps what they state.
    for (const auto &entry : configured.names) {
        if (node.identifiers.count(entry.first) != 0) continue;
        const bool takes = declares(node.model.inputs, entry.first);
        const bool gives = declares(node.model.outputs, entry.first);
        if (takes || gives) node.identifiers[entry.first] = entry.second;
    }

    // the output half of `names` applied now that we have the model.outputs
    // only applies if the directed key didn't already set the alias to publish
    for (const auto &entry : configured.names) {
        if (declares(node.model.outputs, entry.first)) {
            // a bmi output variable name containing what we use as a path separator
            // would cause trouble, complain loudly
            const auto check =
                    entry.second.find_first_of(Bmi_Formulation::compound_id_separators);
            if (check != std::string::npos) {
                found.add(Fault::a_variable_name_has_a_separator,
                          {std::string(1, entry.second[check]), entry.second, entry.first,
                           "published"});
                continue;
            }
            parent.publishes.emplace(Bmi_Formulation::qualified(node.name, entry.first),
                                     entry.second);
        }
    }

    if (old_defaults.empty()) return;
    for (const std::string &slot : node.model.inputs) {
        const auto var = node.identifier_for(slot, VariableKind::an_input);
        // look up the old default entry for the var
        const auto stood_in = old_defaults.find(var);
        if (stood_in == old_defaults.end()) continue;
        // set the value from the old default form into the slot
        InputSlot &slot_fill = node.filled_by[slot];
        // the slot's own configuration beats the old default. Testing timing_stated is
        // enough: `initialize` cannot be stated without `with`.
        if (slot_fill.timing_stated) continue;
        slot_fill.with = WithStep::last_step;
        slot_fill.initialize = {stood_in->second};
    }
}

/**
 * Work out @p node's namespace from what it holds and what it publishes.
 *
 * The rules are in the file header. Their reasons: a model's vocabulary is large and
 * collision-prone, so a leaf's outputs reach its container and no further; a container's
 * published names are few and deliberate, so once published a name travels without being
 * restated at every node.
 *
 * A rename REPLACES -- the child's name is gone from this node's namespace and only the
 * published one answers. Under a union both would answer and a colliding name would stay
 * ambiguous, so renaming ONE of two colliding names is enough.
 *
 * Called as each node finishes being placed, so a child's namespace is ready
 * by the time its parent asks what it offers.
 */
inline void set_namespace(ModuleNode &node) {
    for (const ModuleNode &child : node.children) {
        // The declaration lives on the PARENT, keyed by which child and that child's own
        // name for the variable: a container decides what its children expose, not the child.
        // Empty where this node published nothing for it.
        const auto published_as = [&node, &child](const std::string &identifier) {
            const auto configured = node.publishes.find(
                    Bmi_Formulation::qualified(child.name, identifier));
            return configured == node.publishes.end() ? std::string{} : configured->second;
        };

        if (child.is_leaf()) {
            for (const std::string &produced : child.model.outputs) {
                const std::string published = published_as(produced);
                node.offers.push_back({{child.path, produced,
                                         published.empty() ? produced : published},
                                        !published.empty()});
            }
            continue;
        }
        // Only what a composition published travels up out of it. What it holds otherwise
        // is reachable by path and by nothing else.
        for (const ModuleNode::Offered &one : child.offers) {
            if (!one.travels_up) continue;
            const std::string published = published_as(one.variable.identifier);
            node.offers.push_back({{one.variable.producer, one.variable.model_name,
                                    published.empty() ? one.variable.identifier : published},
                                   true});
        }
    }
}

/**
 * Set what fills each slot, from a NODE's `inputs`, on the leaves beneath it.
 *
 * The key names a slot of a model, and only a LEAF has one -- so a single entry reaches every
 * leaf beneath that has a slot of that name, at any depth. Written as a path, it reaches the
 * leaf that path names, or every leaf beneath the node it names.
 *
 * A leaf's own entry holds against an outer one. The rule is structural -- the nearer
 * statement in the tree wins -- but no depth is compared here: @ref set_modules reaches
 * inner nodes first, and this skips a slot already spoken for.
 *
 * Refused where no leaf beneath has the slot.
 *
 * Walks the nodes itself rather than calling @ref detail::find, which answers the same
 * question with detached @ref LeafVariable copies. This has to WRITE
 * @ref ModuleNode::filled_by on each leaf it reaches, and read what is already there.
 */
inline void set_slot_fills(const std::map<std::string, InputSlot> &configured, ModuleNode &node,
                           Diagnostics &found) {
    for (const auto &entry : configured) {
        // entry.first names the slot to fill; entry.second states what fills it
        const std::string parent = parent_of(entry.first);
        const std::string target_slot = Bmi_Formulation::unqualified(entry.first);
        const InputSlot &source = entry.second;
        std::size_t reached = 0;

        const auto fan_out = [&](ModuleNode &module, auto &&self) -> void {
            // A composition has no slots of its own, so it only carries the statement down.
            if (!module.is_leaf()) {
                for (ModuleNode &child : module.children) {
                    self(child, self);
                }
                return;
            }
            // The model's own name for the slot, never an identifier
            if (!declares(module.model.inputs, target_slot)) {
                return;
            }
            // The path may name the module, or any ancestor that reaches it.
            if (!parent.empty() && !contains(parent, relative_to(module.path, node.path))) {
                return;
            }
            // Counted before the check below, so a statement that reached a slot but lost
            // to one already there is not refused as a no-op.
            ++reached;
            // Already set means set by something NEARER: inner nodes are reached first.
            if (module.filled_by.count(target_slot) != 0) return;
            module.filled_by[target_slot] = source;
            // The entry was written at @p node, so a path in its `from` is read against
            // @p node -- not against the leaf it has just landed on.
            module.filled_by[target_slot].relative_to = node.path;
            // This slot's identifier is the variable it reads FROM.
            // @see ModuleNode::identifier_for
            if (!source.from.empty()) module.identifiers[target_slot] = source.from;
        };
        // One declaration reaches every leaf beneath that has the slot, unless something
        // nearer already spoke for it.
        fan_out(node, fan_out);

        if (reached == 0) {
            found.add(Fault::nothing_beneath_has_the_slot,
                      {target_slot, entry.first, node.path, parent});
        }
    }
}

/**
 * Refuses any variable @p node's model declares whose name carries a separator.
 *
 * An identity is built by joining on those characters, so a variable called `A/B` at `l1`
 * reads back as the variable `B` of a module called `A`. Refused here rather than left to
 * resolve as nothing: @ref in_namespace splits such a name at the separator and
 * looks for a node that was never there, while @ref find matches it, so the two disagree
 * about what it means.
 */
inline void refuse_separators_in_names(const ModuleNode &node, Diagnostics &found) {
    const auto check = [&node, &found](const std::vector<std::string> &names) {
        for (const std::string &name : names) {
            const auto at = name.find_first_of(Bmi_Formulation::compound_id_separators);
            if (at != std::string::npos) {
                found.add(Fault::a_variable_name_has_a_separator,
                          {std::string(1, name[at]), name, node.path, "model"});
            }
        }
    };
    check(node.model.inputs);
    check(node.model.outputs);
    check(node.model.parameters);
}

/**
 * Sets the modules @p node holds, from what @p configured lists, to whatever depth they go.
 *
 * Each becomes a child node: a leaf where a model was loaded for it, a composition where it
 * holds more. The rest of @p node follows from having them -- @ref ModuleNode::publishes is
 * gathered here, and @ref ModuleNode::offers and each leaf's @ref ModuleNode::filled_by are
 * read off the modules once they are in place.
 */
inline void set_modules(const MultiModule &configured, const std::vector<ModuleMetaData> &loaded,
                        ModuleNode &node, Diagnostics &found) {
    node.children.reserve(configured.modules.size());
    // Before the loop, so each module can add to it rather than be overwritten by it.
    node.publishes = configured.publishes;

    for (std::size_t i = 0; i < configured.modules.size(); ++i) {
        // Asked of the configuration's shape, since the node's own children are placed below.
        const bool is_a_leaf = configured.modules[i].is_leaf();

        ModuleNode child;
        child.name = configured.modules[i].level_name;
        child.path = Bmi_Formulation::qualified(node.path, child.name);
        // A leaf is a module running a model: the only thing with a model to copy, with
        // slots of its own to fill, and with outputs for the node above to publish.
        if (is_a_leaf) {
            // should have metadata for each, at() used just in case
            if (loaded.at(i).model) {
                child.model = *loaded[i].model;
                refuse_separators_in_names(child, found);
            }
            for (const auto &entry : configured.modules[i].inputs) {
                child.filled_by[entry.first] = entry.second;
                // Written on the module, so its paths are read against the module: a leaf
                // holds nothing, so there are no containers for one to cross.
                child.filled_by[entry.first].relative_to = child.path;
                if (!entry.second.from.empty()) {
                    child.identifiers[entry.first] = entry.second.from;
                }
            }
            // the containing @p node publishes the output names of the model
            for (const auto &entry : configured.modules[i].outputs) {
                node.publishes.emplace(Bmi_Formulation::qualified(child.name, entry.first),
                                       entry.second);
            }
        }
        // Set the output identifiers
        for (const auto &entry : configured.modules[i].outputs) {
            if (is_a_leaf) {
                const bool gives = declares(child.model.outputs, entry.first);
                const bool takes = declares(child.model.inputs, entry.first);
                if (!gives) {
                    found.add(takes ? Fault::a_name_published_from_an_input
                                    : Fault::a_name_published_for_nothing,
                              {entry.second, entry.first, child.path});
                    continue;
                }
            }
            child.identifiers[entry.first] = entry.second;
        }
        // The alias may not be a name the model declares itself, in either list.
        for (const auto &named : configured.modules[i].outputs) {
            if (named.first == named.second) continue;  // naming it after itself says nothing
            const bool over_an_input = declares(child.model.inputs, named.second);
            const bool over_an_output = declares(child.model.outputs, named.second);
            if (over_an_input || over_an_output) {
                found.add(Fault::a_name_published_over_another_variable,
                          {named.second, named.first, child.path});
            }
        }
        // The outputs above have already been emplaced, so these only apply to what the
        // current configuration keys left unhandled.
        apply_deprecated_keys(configured.modules[i], configured.default_output_values, child,
                              node, found);

        //and do it again
        if (!is_a_leaf) {
            set_modules(*configured.modules[i].as_composition, loaded.at(i).holds, child,
                        found);
        }

        node.children.push_back(std::move(child));
    }

    // Every child is placed and its own subtree finished: this node can now read its
    // namespace off them, and a slot statement written here can reach the leaves beneath.
    set_namespace(node);
    set_slot_fills(configured.inputs, node, found);
}

}  // namespace detail

/** @copydoc ModuleTree::output_variables(const std::string &) */
inline std::vector<LeafVariable> ModuleTree::output_variables(
        const std::string &relative_to) const {
    std::vector<LeafVariable> beneath;
    for (const LeafVariable &leaf : output_variables()) {
        if (detail::contains(relative_to, leaf.producer)) beneath.push_back(leaf);
    }
    return beneath;
}

/**
 * The tree @p configured describes, with @p loaded saying what each module turned out to have.
 *
 * @p loaded is positional against `configured.modules`, one entry per module, since that is the
 * order a configuration wrote them in and the order they were built in. A mismatch throws -- it
 * is a bug in whatever loaded them, not a configuration to diagnose.
 */
inline Checked<ModuleTree> build(const MultiModule &configured,
                                 const std::vector<ModuleMetaData> &loaded) {
    Diagnostics found;
    ModuleNode root;
    detail::set_modules(configured, loaded, root, found);
    if (!found.empty()) return nonstd::make_unexpected(std::move(found));
    return ModuleTree{std::move(root)};
}

}  // namespace multi
}  // namespace config
}  // namespace realization

#endif  // NGEN_REALIZATION_MODULE_TREE_H
