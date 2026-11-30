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
Implementation of the per-runoff nexus output manager.
*/

#include "PerRunoffNexusOutputMgr.hpp"

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace utils {

namespace {

/**
 * A step written to every one of this manager's outputs at once.
 *
 * Used where a row belongs in all of them, holding the step for each
 * and forwarding the same data to each.
 */
struct BroadcastStepOutput : FormulationStepOutput {
    std::vector<std::unique_ptr<FormulationStepOutput>> steps;

    void receive_data_entry(const std::string &nexus_id, const double flow_data_at_t) override {
        for (auto &step : steps) step->receive_data_entry(nexus_id, flow_data_at_t);
    }
};

}  // namespace

PerRunoffNexusOutputMgr::PerRunoffNexusOutputMgr(const std::vector<std::string> &runoff_names,
                                                 const std::string &output_root,
                                                 const Backing &backing,
                                                 const bool writes_unnamed) {
    if (runoff_names.empty()) {
        throw std::invalid_argument(
                "PerRunoffNexusOutputMgr needs at least one routed runoff to write");
    }
    for (const std::string &runoff : runoff_names) {
        const std::filesystem::path within = std::filesystem::path(output_root) / runoff;
        std::filesystem::create_directories(within);
        writers_.emplace(runoff, backing(within.string()));
    }
    // create the root level file for the unnamed formulation, if requested
    if (writes_unnamed) {
        const std::filesystem::path root = std::filesystem::path(output_root);
        std::filesystem::create_directories(root); // ensure the output root exists
        writers_.emplace(unnamed_writer_key(), backing(output_root));
    }
}

std::unique_ptr<FormulationStepOutput> PerRunoffNexusOutputMgr::prepare_for_step(
        const std::optional<std::string> &formulation_id, const time_marker &data_time_marker) {
    // get the writer for the specific formulation and prepare its step
    if (formulation_id) return writer_for(*formulation_id).prepare_for_step(data_time_marker);
    // collect a single step and broadcast it to all writers when a specific one
    // isn't given
    auto broadcast = std::make_unique<BroadcastStepOutput>();
    broadcast->steps.reserve(writers_.size());
    for (auto &[runoff, writer] : writers_) {
        (void)runoff;
        broadcast->steps.push_back(writer->prepare_for_step(data_time_marker));
    }
    return broadcast;
}

void PerRunoffNexusOutputMgr::receive_data_entry(const std::string &formulation_id,
                                                 const std::string &nexus_id,
                                                 const time_marker &data_time_marker,
                                                 double flow_data_at_t) {
    writer_for(formulation_id).receive_data_entry(nexus_id, data_time_marker, flow_data_at_t);
}

void PerRunoffNexusOutputMgr::close() {
    for (auto &[runoff, writer] : writers_) writer->close();
}

void PerRunoffNexusOutputMgr::commit_writes() {
    for (auto &[runoff, writer] : writers_) writer->commit_writes();
}

bool PerRunoffNexusOutputMgr::is_closed() {
    for (auto &[runoff, writer] : writers_) {
        if (!writer->is_closed()) return false;
    }
    return true;
}

NexusOutputsMgr &PerRunoffNexusOutputMgr::writer_for(const std::string &formulation_id) {
    const auto held = writers_.find(formulation_id);
    if (held != writers_.end()) return *held->second;

    // Every runoff this run writes, and the unnamed formulation, were built by the
    // constructor. Nothing is made here: a backing manager may be collective, so one
    // built part-way through a run is built on one rank and not the others.
    throw std::out_of_range(
            "No nexus output was prepared for the routed runoff '" + formulation_id
            + "'; it was not among the ones this run registered.");
}

const std::string &PerRunoffNexusOutputMgr::unnamed_writer_key() {
    static const std::string key = NexusOutputsMgr::default_formulation_id();
    return key;
}

}  // namespace utils
