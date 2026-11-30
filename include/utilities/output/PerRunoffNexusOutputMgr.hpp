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

A nexus output manager which creates one backing manager per keyed runoff
entry at a nexus and forwards writes to them based on the runoff name.
*/

#ifndef NGEN_PER_RUNOFF_NEXUS_OUTPUT_MGR_HPP
#define NGEN_PER_RUNOFF_NEXUS_OUTPUT_MGR_HPP

#include "NexusOutputsMgr.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace utils {

    /**
     * One backing nexus output manager per routed runoff, each writing under its own directory.
     *
     * A catchment realized as several formulations releases one flow per routed runoff at the
     * same nexus and step, and the managers that write those flows key on the nexus alone. So
     * one of them is built per routed runoff, rooted at a directory named for that runoff.
     *
     * So a run routing `CFE-A/Q_OUT` and `CFE-B/Q_OUT` writes
     *
     *     <root>/CFE-A/Q_OUT/<whatever the backing manager writes>
     *     <root>/CFE-B/Q_OUT/<whatever the backing manager writes>
     *
     * and a reader still finds a nexus by the name the backing manager gave its file.
     *
     * A registered name *may* never actually be given data to write, but the writer is created
     * regardless, so an empty file indicates no data was ever passed along for that name.
     * No file at all indicates the name was never registered for potential output.
     *
     * The unnamed formulation has no name to make a directory from, so its writer is the
     * output root itself, beside the per-runoff directories.
     *
     * A run with a single formulation has one runoff and uses its backing manager directly.
     */
    class PerRunoffNexusOutputMgr : public NexusOutputsMgr {
      public:
        /** Builds a backing manager that writes into the directory @p output_root. */
        using Backing =
                std::function<std::shared_ptr<NexusOutputsMgr>(const std::string &output_root)>;

        /**
         * @param runoff_names The routed runoffs to write, as @ref ngen::FormulationNameRegistry
         *        names them. Each becomes a directory under @p output_root.
         * @param output_root Where the per-runoff directories are made.
         * @param backing Builds one manager per runoff, given the directory it writes into.
         * @param writes_unnamed When true, a writer is created at @p output_root, representing
         *        the unnamed formulation, so whatever the backing manager writes for a nexus
         *        appears there alongside the named runoffs' directories.
         * @throws std::invalid_argument Where no runoffs were named.
         */
        PerRunoffNexusOutputMgr(const std::vector<std::string> &runoff_names,
                                const std::string &output_root, const Backing &backing,
                                bool writes_unnamed);

        /**
         * The step of the writer for @p formulation_id, or a single step broadcast to every
         * writer when @p formulation_id is the nullopt.
         *
         * A backing manager is not told which runoff it writes: it has exactly one and its
         * root says which, so each is driven as though it were the only output of the run.
         */
        std::unique_ptr<FormulationStepOutput> prepare_for_step(
                const std::optional<std::string> &formulation_id,
                const time_marker &data_time_marker) override;

        void receive_data_entry(const std::string &formulation_id, const std::string &nexus_id,
                                const time_marker &data_time_marker,
                                double flow_data_at_t) override;

        void close() override;

        void commit_writes() override;

        /** Closed once every writer is: one still open and this is still receiving. */
        bool is_closed() override;

      private:
        /**
         * The manager writing @p formulation_id.
         *
         * @throws std::out_of_range Where no runoff of that name was registered, which
         *         includes the unnamed one where no writer was built for it.
         */
        NexusOutputsMgr &writer_for(const std::string &formulation_id);

        /** What the formulation with no name is held under: what a backing manager calls it. */
        const std::string &unnamed_writer_key();

        /** One per routed runoff, and the unnamed one where a writer was built for it. */
        std::map<std::string, std::shared_ptr<NexusOutputsMgr>> writers_;
    };

}

#endif // NGEN_PER_RUNOFF_NEXUS_OUTPUT_MGR_HPP
