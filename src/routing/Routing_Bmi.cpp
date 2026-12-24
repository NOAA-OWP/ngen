#include "Routing_Bmi.hpp"

#include <NGenConfig.h>

#include "bmi/Bmi_Py_Adapter.hpp"
#include "core/HY_Features_Ids.hpp"
#include "utilities/parallel_utils.h"

#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include <vector>

void ngen::run_routing_bmi(std::string const& t_route_config_file_with_path, NexusFlows const& nexus_flows)
{
    std::vector<double> const* routing_nexus_downflows = &nexus_flows.m3_s;
    std::vector<std::string> const* routing_nexus_ids = &nexus_flows.nexus_ids;

    size_t number_of_timesteps = nexus_flows.simulation_timesteps;
    if (nexus_flows.m3_s.size() != number_of_timesteps * nexus_flows.nexus_ids.size()) {
        throw std::runtime_error("Nexus flows to route do not reflect a full-duration run");
    }

    int mpi_rank = 0;

#if NGEN_WITH_MPI
    int mpi_num_procs = 1;
    MPI_Comm_rank(MPI_COMM_WORLD, &mpi_rank);
    MPI_Comm_size(MPI_COMM_WORLD, &mpi_num_procs);

    std::vector<double> all_nexus_downflows;
    std::vector<std::string> all_nexus_ids;

    if (mpi_num_procs > 1) {
        std::unordered_map<std::string, int> local_nexus_indexes;
        for (int i = 0; i < nexus_flows.nexus_ids.size(); ++i) {
            local_nexus_indexes[nexus_flows.nexus_ids[i]] = i;
        }
        // MPI_Gather all nexus IDs into a single vector
        all_nexus_ids = parallel::gather_strings(nexus_flows.nexus_ids, MPI_COMM_WORLD);
        if (mpi_rank == 0) {
            // filter to only the unique IDs
            std::sort(all_nexus_ids.begin(), all_nexus_ids.end());
            all_nexus_ids.erase(
                std::unique(all_nexus_ids.begin(), all_nexus_ids.end()),
                all_nexus_ids.end()
            );
        }
        // MPI_Broadcast so all processes share the nexus IDs
        all_nexus_ids = std::move(parallel::broadcast_strings(all_nexus_ids, MPI_COMM_WORLD));

        // MPI_Reduce to collect the results from processes
        if (mpi_rank == 0) {
            all_nexus_downflows.resize(number_of_timesteps * all_nexus_ids.size(), 0.0);
        }
        std::vector<double> local_buffer(number_of_timesteps);
        std::vector<double> receive_buffer(number_of_timesteps, 0.0);
        for (int i = 0; i < all_nexus_ids.size(); ++i) {
            std::string nexus_id = all_nexus_ids[i];
            auto local_index = local_nexus_indexes.find(nexus_id);
            if (local_index != local_nexus_indexes.end()) {
                // if this process has the id, copy the values to the buffer
                for (int step = 0; step < number_of_timesteps; ++step) {
                    std::size_t offset = step * nexus_flows.nexus_ids.size() + local_index->second;
                    local_buffer[step] = nexus_flows.m3_s[offset];
                }
            } else {
                // if this process does not have the id, fill with 0 to make sure it doesn't affect reduce sum
                std::fill(local_buffer.begin(), local_buffer.end(), 0.0);
            }
            MPI_Reduce(local_buffer.data(), receive_buffer.data(), number_of_timesteps, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
            if (mpi_rank == 0) {
                // copy reduce values to a combined downflows vector
                for (int step = 0; step < number_of_timesteps; ++step) {
                    std::size_t offset = step * all_nexus_ids.size() + i;
                    all_nexus_downflows[offset] = receive_buffer[step];
                    receive_buffer[step] = 0.0;
                }
            }
        }

        if (mpi_rank == 0) {
            // update root's local data for running t-route below
            routing_nexus_ids = &all_nexus_ids;
            routing_nexus_downflows = &all_nexus_downflows;
        }
    }
#endif // NGEN_WITH_MPI

    if (mpi_rank == 0) { // Run t-route from single process
        //LOG(LogLevel::INFO, "Running T-Route on nexus outflows.");

        // model for routing
        models::bmi::Bmi_Py_Adapter py_troute("T-Route", t_route_config_file_with_path, "troute_nwm_bmi.troute_bmi.BmiTroute", true);

        // tell BMI to resize nexus containers
        int64_t nexus_count = routing_nexus_ids->size();
        py_troute.SetValue("land_surface_water_source__volume_flow_rate__count", &nexus_count);
        py_troute.SetValue("land_surface_water_source__id__count", &nexus_count);
        // set up nexus id indexes
        std::vector<int> nexus_df_index;
        for (const auto& nexus_id : *routing_nexus_ids) {
            // Convert string ID into numbers for T-route index
            int id_as_int = -1;
            size_t sep_index = nexus_id.find(hy_features::identifiers::separator);
            if (sep_index != std::string::npos) {
                std::string numbers = nexus_id.substr(sep_index + hy_features::identifiers::separator.length());
                id_as_int = std::stoi(numbers);
            }
            if (id_as_int == -1) {
                throw std::runtime_error("Cannot convert the nexus ID to an integer: " + nexus_id);
            }
            nexus_df_index.push_back(id_as_int);
        }
        py_troute.SetValue("land_surface_water_source__id", nexus_df_index.data());
        for (int i = 0; i < number_of_timesteps; ++i) {
            std::vector<double> step_flows(routing_nexus_downflows->begin() + i * nexus_count,
                                           routing_nexus_downflows->begin() + (i + 1) * nexus_count);
            py_troute.SetValue("land_surface_water_source__volume_flow_rate", step_flows.data());
            py_troute.Update();
        }
        // Finalize will write the output file
        py_troute.Finalize();
    }
}
