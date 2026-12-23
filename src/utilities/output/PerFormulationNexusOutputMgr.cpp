/*
Created by Robert Bartel on 12/5/25.
Copyright (C) 2025-2026 Lynker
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
*/

#include "PerFormulationNexusOutputMgr.hpp"
#include "utilities/multithreading.hpp"

#include <cstdint>
#include <cstring>
#include <filesystem>

#if NGEN_WITH_MPI && !NGEN_WITH_PARALLEL_NETCDF
#include "utilities/parallel_utils.h"
#endif

struct PerFormulationStepOutput : utils::FormulationStepOutput
{
    PerFormulationStepOutput(std::string formulation_id, utils::time_marker time, utils::PerFormulationNexusOutputMgr &output_mgr)
        : formulation_id_(std::move(formulation_id))
        , time_(std::move(time))
        , output_mgr_(output_mgr)
    { }
    const std::string formulation_id_;
    const utils::time_marker time_;
    utils::PerFormulationNexusOutputMgr &output_mgr_;

    void receive_data_entry(const std::string &nexus_id, const double flow_data_at_t) override {
        output_mgr_.receive_data_entry(formulation_id_, nexus_id, time_, flow_data_at_t);
    }
};

utils::PerFormulationNexusOutputMgr::PerFormulationNexusOutputMgr(
    const std::vector<std::string>& nexus_ids,
    std::shared_ptr<std::vector<std::string>> formulation_ids,
    const std::string& output_root,
    const size_t total_timesteps,
    const int obj_id,
    const int local_offset,
    const int instance_count,
    const int total_nexus_count) : local_offset(local_offset),
                                   nexus_ids(nexus_ids),
                                   total_timesteps(total_timesteps),
                                   obj_id(obj_id),
                                   total_nexus_count(total_nexus_count)
{
    // This instance will later create a NetCDF variable for Time that is of type NC_INT64 and then subsequently
    // put values into it using the nc_put_vara_longlong function.  Because NC_INT64 values appear to always be
    // 8 bytes (https://docs.unidata.ucar.edu/nug/current/md_types.html#data_type), we are sanity checking up
    // front:
    if (sizeof(long long) != 8) {
        throw std::runtime_error("Unsupported platform for PerFormulationNexusOutputMgr: `long long` values "
            "are not the same size as an NC_INT64 var");
    }

    // TODO: look at potentially making this configurable rather than static
    data_flush_interval = 100;

    // TODO: definitely come back in future and make this configurable (but only when executing with MPI).
    use_collective_nc_var_access = true;

    // TODO: look at making these chunking details more configurable
    use_chunking_flow_var = true;
    // In the nexus_id dimension, set chunk size to be the nexus count
    flow_var_chunk_size_per_dim[0] = total_nexus_count;
    // Chunk size is just 1 in the time step dimensions
    flow_var_chunk_size_per_dim[1] = 1;

    // TODO: (later) in future modify if we decide this class needs to support multiple formulations
    // Should always have one formulation at least, so
    if (formulation_ids == nullptr || formulation_ids->empty()) {
        this->formulation_id = default_formulation_id();
    }
    else if (formulation_ids->size() > 1) {
        throw std::runtime_error("PerFormulationNexusOutputMgr currently cannot have more than one formulation id.");
    }
    else {
        this->formulation_id = (*formulation_ids)[0];
    }

    // Initialize data structure for holding nexus data and set with default of fill value
    current_nexus_data = std::vector<double>(nexus_ids.size(), flow_var_fill_value);

    // Initialize data structure for holding the index of a given nexus in some other instance data structures
    for (size_t n = 0; n < nexus_ids.size(); ++n) {
        nexus_data_indices[this->nexus_ids[n]] = n;
    }

    // use the filesystem::path to handle things like trailing / and empty/relative paths
    nexus_outfile = (std::filesystem::path(output_root)
                     / ("formulation_" + this->formulation_id + "_nexuses.nc")).string();

    // Ensure the output directory exists before creating files in it. Like the sibling output
    // managers, this class owns creating what it writes into -- config parsing only normalizes the
    // root and no caller is required to pre-create it.
    if (!output_root.empty()) {
        std::filesystem::create_directories(output_root);
    }

    // Held for the rest of construction. It covers the NetCDF calls in the private helpers that only the
    // constructor calls, which therefore don't lock themselves.
    std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());

    // To support unit testing when not running via MPI, but when MPI and parallel netcdf are compiled in, we
    // have to detect things.
#if NGEN_WITH_MPI && NGEN_WITH_PARALLEL_NETCDF
    // If:      >=2 mgr instances in simulation **AND** MPI is initialized
    // Then:    true parallel execution use case, where instances in all ranks need to run same commands
    // ->       for all obj_ids/ranks, run parallel create + setup dims/vars
    if (instance_count > 1 && isMpiInitialized()) {
        create_netcdf_file_parallel(MPI_COMM_WORLD);
        setup_netcdf_metadata();
        if (use_collective_nc_var_access) {
            set_nc_var_parallel_collective(nc_var_id_nexus_id);
            set_nc_var_parallel_collective(nc_var_id_flow);
        }
    }
    // If:      1 mgr instance in simulation
    //          **OR**
    //          >=2 mgr instances in simulation **AND** MPI not initialized **AND** "this" is obj_id 0
    // Then:    this is obj_id 0 in a non-parallel use case (either nothing to parallelize or not initialized)
    // ->       call non-parallel create + setup dims/vars
    else if (instance_count == 1 || obj_id == 0) {
        create_netcdf_file();
        setup_netcdf_metadata();
    }
    // If:      >=2 mgr instances in simulation **AND** MPI not initialized **AND** "this" is **not** obj_id 0
    // Then:    this is some non-primary obj_id in a non-parallel use case (obj_id 0 creates, so just open/lookup)
    // ->       call open + lookup dims/vars
    else {
        open_netcdf_file();
        lookup_netcdf_metadata();
    }
#elif NGEN_WITH_MPI && !NGEN_WITH_PARALLEL_NETCDF
    // Gather-to-rank-0 path: only rank 0 ever touches the NetCDF file; non-root ranks send their data to
    // rank 0 each commit and rank 0 issues serial NetCDF C API writes covering the full global array.
    if (instance_count > 1 && isMpiInitialized()) {
        gather_to_root = true;

        // Cache per-rank counts and write offsets so commit_writes can drive MPI_Gatherv without recomputing
        // per timestep.
        if (obj_id == 0) {
            gather_recvcounts.resize(instance_count);
            gather_displs.resize(instance_count);
        }
        const int local_nexus_count = static_cast<int>(nexus_ids.size());
        const int local_offset_int = static_cast<int>(this->local_offset);
        MPI_Gather(&local_nexus_count, 1, MPI_INT, gather_recvcounts.data(), 1, MPI_INT, 0, MPI_COMM_WORLD);
        MPI_Gather(&local_offset_int, 1, MPI_INT, gather_displs.data(), 1, MPI_INT, 0, MPI_COMM_WORLD);

        if (obj_id == 0) {
            create_netcdf_file();
            setup_netcdf_metadata();
            gather_flow_buffer.assign(total_nexus_count, flow_var_fill_value);
        }
    }
    // No MPI run in progress (e.g., in-process tests): use the same multi-instance fallback as the parallel
    // build path - rank/obj_id 0 creates and sets up, others open and look up metadata.
    else if (instance_count == 1 || obj_id == 0) {
        create_netcdf_file();
        setup_netcdf_metadata();
    }
    else {
        open_netcdf_file();
        lookup_netcdf_metadata();
    }
#else

    // As with MPI-case code above, to support testing, support possibility of multiple instances opened,
    // with obj_id 0 being the "primary".
    // As such, only let obj_id 0 create and setup the file; have any others just open and lookup metadata
    if (obj_id == 0) {
        create_netcdf_file();
        setup_netcdf_metadata();
    }
    else {
        open_netcdf_file();
        lookup_netcdf_metadata();
    }
#endif

    if (netcdf_file_id != -1) {
        int nc_status = nc_sync(netcdf_file_id);
        if (nc_status != NC_NOERR) {
            throw std::runtime_error("Could not sync metadata during setup of '" + nexus_outfile + "': "
                + parse_netcdf_return_code(nc_status));
        }
    }

    // Reaching here means setup completed without throwing; flip from the default closed state to open.
    is_file_open = true;
}

utils::PerFormulationNexusOutputMgr::PerFormulationNexusOutputMgr(
    const std::vector<std::string> nexus_ids,
    std::shared_ptr<std::vector<std::string>> formulation_ids,
    const std::string& output_root,
    const size_t total_timesteps)
        : PerFormulationNexusOutputMgr(nexus_ids, formulation_ids, output_root, total_timesteps, 0, 0, 1,
                         nexus_ids.size()
                                      ) {}

utils::PerFormulationNexusOutputMgr::~PerFormulationNexusOutputMgr() {
    if (netcdf_file_id != -1) {
        std::cout << "WARN: Nexus NetCDF file manager being destroyed before file was otherwise closed.\n";
        try {
            close_netcdf_file();
        }
        catch (const std::exception& e) {
            std::cout << "ERROR: Could not close nexus Netcdf file during manager destruction: " << e.what()
                << std::endl;
        }
    }
}

void utils::PerFormulationNexusOutputMgr::close() {
    if (is_closed()) return;
    if (netcdf_file_id != -1) {
        close_netcdf_file();
    }
    is_file_open = false;
}

void utils::PerFormulationNexusOutputMgr::commit_writes() {
    // Can't write a closed manager
    if (is_closed()) {
        return;
    }

    // A step nothing was contributed for is committed as fill, not skipped.
    // @ref current_time_index counts the steps THIS instance has committed, and skipping
    // shifts every later step into the wrong slot. Skipping also leaves the other instances
    // waiting in the collective gather below, which this one would never enter.
    const bool contributed_to = !current_formulation_id.empty();

    int nc_status;

    // On the first write, also write the nexus id variable values
    write_nexus_ids_once();

    // Default: this instance writes its own local slice straight from current_nexus_data.
    //size_t nexus_dim_index = 0;
    //size_t time_dim_index = 1;
    size_t start_f[2] = {SIZE_MAX, static_cast<size_t>(current_time_index)};
    size_t count_f[2] = {SIZE_MAX, 1};
    const double* flow_data = nullptr;

#if NGEN_WITH_MPI && !NGEN_WITH_PARALLEL_NETCDF
    if (gather_to_root) {
        // obj_id 0 writes the time axis but may have received nothing this step, so the time
        // comes from the instances that did.
        //
        // They have to agree on it: otherwise the time axis would describe one step while the
        // flows written beneath it came from another.
        long long step_epoch = 0;
        MPI_Allreduce(&current_epoch_time, &step_epoch, 1, MPI_LONG_LONG, MPI_MAX,
                      MPI_COMM_WORLD);
        if (contributed_to && current_epoch_time != step_epoch) {
            throw std::runtime_error(
                    "Nexus file '" + nexus_outfile + "' was given time "
                    + std::to_string(current_epoch_time) + " for step "
                    + std::to_string(current_time_index) + " where another instance gave "
                    + std::to_string(step_epoch) + ": the instances writing one file are not "
                    "on the same step.");
        }
        current_epoch_time = step_epoch;

        // All ranks contribute via MPI_Gatherv; on rank 0 the slice covers the full nexus dimension and the
        // data buffer is the consolidated rank-0 receive buffer rather than this rank's local data.
        MPI_Gatherv(current_nexus_data.data(), static_cast<int>(current_nexus_data.size()), MPI_DOUBLE,
                    gather_flow_buffer.data(), gather_recvcounts.data(), gather_displs.data(), MPI_DOUBLE,
                    0, MPI_COMM_WORLD);
        start_f[0] = 0;
        count_f[0] = static_cast<size_t>(total_nexus_count);
        flow_data = gather_flow_buffer.data();
    }
    else
#endif
    {
        start_f[0] = local_offset;
        count_f[0] = nexus_ids.size();
        flow_data = current_nexus_data.data();
    }

    // Only instances that own the file (i.e., have a valid netcdf_file_id) issue NetCDF calls.  This
    // distinguishes gather-mode non-root ranks (which have netcdf_file_id == -1 and only participate in the
    // MPI_Gatherv above) from every other configuration, where each instance opened or created the file and
    // writes its own slice.
    if (netcdf_file_id != -1) {
        std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());

        // For just obj_id 0, write the time value
        if (obj_id == 0) {
            long long epoch_minutes = current_epoch_time / 60;
            const size_t start_t = static_cast<size_t>(current_time_index);
            const size_t count_t = 1;
            nc_status = nc_put_vara_longlong(netcdf_file_id, nc_var_id_time, &start_t, &count_t, &epoch_minutes);
            if (nc_status != NC_NOERR) {
                throw std::runtime_error("Error writing time value to nexus file '" + nexus_outfile + "' ("
                    + parse_netcdf_return_code(nc_status) + ") at time index " + std::to_string(current_time_index) + ".");
            }
        }

        // TODO: perhaps later a configurable option about whether we should throw an exception if any nexuses
        //  didn't have a data value set (i.e., are still set to flow_var_fill_value)
        nc_status = nc_put_vara_double(netcdf_file_id, nc_var_id_flow, start_f, count_f, flow_data);
        if (nc_status != NC_NOERR) {
            throw std::runtime_error("Error writing flow value to nexus file '" + nexus_outfile + "' ("
                + parse_netcdf_return_code(nc_status) + ") at time index " + std::to_string(current_time_index) + ".");
        }
    }

    current_time_index++;

    // Trigger a flush to disk every so often
    // It might be nice to utilize NetCDF's built-in chunk caching, but with MPI it looks like we can't:
    //  https://support.hdfgroup.org/documentation/hdf5/latest/group___f_a_p_l.html#ga034a5fc54d9b05296555544d8dd9fe89
    if (netcdf_file_id != -1 && current_time_index % data_flush_interval == 0) {
        std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());
        nc_status = nc_sync(netcdf_file_id);
        if (nc_status != NC_NOERR) {
            throw std::runtime_error("Error syncing/flushing data to nexus file '" + nexus_outfile + "' after "
                + "write for time step " + std::to_string(current_time_index) + ": "
                + parse_netcdf_return_code(nc_status));
        }
    }

    current_epoch_time = 0;
    // Reset all current values to default of fill value now that they are no longer current
    for (size_t i = 0; i < current_nexus_data.size(); ++i) {
        current_nexus_data[i] = flow_var_fill_value;
    }
    current_formulation_id.clear();

    if (current_time_index == total_timesteps) {
        close();
    }
}

bool utils::PerFormulationNexusOutputMgr::is_closed() {
    return !is_file_open;
}

std::shared_ptr<std::vector<std::string>> utils::PerFormulationNexusOutputMgr::get_filenames() {
    auto filenames = std::make_shared<std::vector<std::string>>();
    filenames->push_back(nexus_outfile);
    return filenames;
}

std::unique_ptr<utils::FormulationStepOutput> utils::PerFormulationNexusOutputMgr::prepare_for_step(const std::optional<std::string>& formulation_id,
                                                                                                    const time_marker& data_time_marker) {
    if (is_closed()) {
        throw std::runtime_error("Can't run PerFormulationNexusOutputMgr::prepare_for_step() if instance is closed");
    }
    // Nothing contributed still belongs to the one formulation this manager writes.
    const std::string named = formulation_id.value_or(this->formulation_id);
    if (current_formulation_id.empty()) {
        current_formulation_id = named;
    }
    else if (current_formulation_id != named) {
        throw std::runtime_error(
            "Cannot receive data for formulation " + named +
            " when expecting data for " + current_formulation_id + ".");
    }

    if (data_time_marker.sim_time_index != current_time_index) {
        throw std::runtime_error(
            "Cannot receive data for formulation " + named +
            " at time index " + std::to_string(data_time_marker.sim_time_index) + " when expecting data for "
            + "time index " + std::to_string(current_time_index) + ".");
    }

    if (current_epoch_time == 0) {
        current_epoch_time = data_time_marker.epoch_time;
    }
    else if (current_epoch_time != data_time_marker.epoch_time) {
        throw std::runtime_error(
            "Cannot receive data for formulation " + named +
            ": expected '" + std::to_string(current_epoch_time) + "' for epoch time at current time " +
            "index " + std::to_string(current_time_index) + " but got '"
            + std::to_string(data_time_marker.epoch_time) + "'.");
    }

    return make_unique<PerFormulationStepOutput>(named, data_time_marker, *this);
}

void utils::PerFormulationNexusOutputMgr::receive_data_entry(const std::string& formulation_id,
                                                             const std::string& nexus_id,
                                                             const time_marker& data_time_marker,
                                                             double flow_data_at_t) {
    current_nexus_data[nexus_data_indices.at(nexus_id)] = flow_data_at_t;
}

#if NGEN_WITH_MPI
bool utils::PerFormulationNexusOutputMgr::isMpiInitialized() {
    int mpi_init_flag;
    MPI_Initialized(&mpi_init_flag);
    return static_cast<bool>(mpi_init_flag);
}
#endif

std::string utils::PerFormulationNexusOutputMgr::parse_netcdf_return_code(const int nc_status) {
    switch (nc_status) {
    case NC_NOERR:
        return "";
    case NC_EBADID:
        return "not a valid NetCDF ID";
    case NC_EBADNAME:
        return "not a valid NetCDF name";
    case NC_EBADGRPID:
        return "bad group id or nc_id that does not contain group id";
    case NC_EDIMSIZE:
        return "invalid dimension size";
    case NC_EEXIST:
        return "already exists";
    case NC_EFILEMETA:
        return "error with NetCDF-4 file-level metadata in HDF5 file (NetCDF-4 files only)";
    case NC_EGLOBAL:
        return "attempting to set on NC_GLOBAL";
    case NC_EHDFERR:
        return "HDF5 error (NetCDF-4 files only)";
    case NC_EINVAL:
        return "invalid input params to backing netcdf function";
    case NC_ELATEDEF:
        return "attempting to set after data is written";
    case NC_EMAXDIMS:
        return "maximum number of dimensions exceeded";
    case NC_EMAXNAME:
        return "name too long";
    case NC_ENAMEINUSE:
        return "name already in use";
    case NC_ENFILE:
        return "too many files open";
    case NC_ENOMEM:
        return "system out of or otherwise unable to allocate memory";
    case NC_ENOPAR:
        return "library was not built with parallel I/O features";
    case NC_ENOTBUILT:
        return "library was not built with NetCDF-4 or PnetCDF";
    case NC_ENOTINDEFINE:
        return "not in define mode";
    case NC_ENOTVAR:
        return "not a variable";
    case NC_EPERM:
        return "insufficient permissions or writing to read-only item";
    case NC_EUNLIMIT:
        return "unlimited dimension size already in use";
    case NC_EINVALCOORDS:
        return "index exceeds dimension bounds";
    case NC_EBADCHUNK:
        return "bad chunk size";
    default:
        return "unrecognized error code '" + std::to_string(nc_status) + "'";
    }
}

void utils::PerFormulationNexusOutputMgr::pack_nexus_id(const std::string& nexus_id, char* buffer) {
    if (nexus_id.size() > nexus_id_string_width) {
        throw std::runtime_error("Nexus id '" + nexus_id + "' length " + std::to_string(nexus_id.size())
            + " exceeds the maximum NetCDF feature id width of " + std::to_string(nexus_id_string_width) + ".");
    }
    std::memcpy(buffer, nexus_id.data(), nexus_id.size());
    std::memset(buffer + nexus_id.size(), '\0', nexus_id_string_width - nexus_id.size());
}

void utils::PerFormulationNexusOutputMgr::add_dimension(const std::string& dim_name, const size_t size,
                                                        int* dim_id_ptr) const {
    int nc_status = nc_def_dim(netcdf_file_id, dim_name.c_str(), size, dim_id_ptr);

    if (nc_status != NC_NOERR) {
        throw std::runtime_error("Cannot add dimension '" + dim_name + "': "
            + parse_netcdf_return_code(nc_status));
    }
}

void utils::PerFormulationNexusOutputMgr::add_variable(const std::string& var_name, nc_type var_type,
                                                       const std::vector<int>& dimension_nc_ids,
                                                       int* var_id_ptr) const {
    int nc_status = nc_def_var(netcdf_file_id, var_name.c_str(), var_type, dimension_nc_ids.size(), dimension_nc_ids.data(), var_id_ptr);
    if (nc_status == NC_NOERR) {
        return;
    }
    std::string dim_str = std::to_string(dimension_nc_ids[0]);
    for (size_t i = 1; i < dimension_nc_ids.size(); ++i) {
        dim_str += "," + std::to_string(dimension_nc_ids[i]);
    }
    throw std::runtime_error("Cannot add variable '" + var_name + "' with nc_type " + std::to_string(var_type)
        + " and dims [" + dim_str + "]: " + parse_netcdf_return_code(nc_status));
}

void utils::PerFormulationNexusOutputMgr::add_variable(const std::string& var_name, nc_type var_type,
                                                       const std::vector<int>& dim_nc_ids,
                                                       const std::map<std::string, std::string>& attributes,
                                                       int* var_id_ptr) const {
    add_variable(var_name, var_type, dim_nc_ids, var_id_ptr);
    int nc_status;
    for (std::pair<const std::string, const std::string> attr_pair : attributes) {
        const char* val_cstr[] = {const_cast<char*>(attr_pair.second.c_str())};
        nc_status = nc_put_att_string(netcdf_file_id, *var_id_ptr, attr_pair.first.c_str(), 1, val_cstr);
        if (nc_status != NC_NOERR) {
            throw std::runtime_error("Cannot add attribute '" + attr_pair.first + "' with nc_type "
                + std::to_string(var_type) + " for variable '" + var_name + "': "
                + parse_netcdf_return_code(nc_status));
        }
    }
}

void utils::PerFormulationNexusOutputMgr::add_variable(const std::string& var_name, nc_type var_type,
                                                       const std::vector<int>& dim_nc_ids,
                                                       const std::map<std::string, std::string>& attributes,
                                                       const void* fill_value,
                                                       int* var_id_ptr) const {
    add_variable(var_name, var_type, dim_nc_ids, attributes, var_id_ptr);
    int nc_status = nc_def_var_fill(netcdf_file_id, *var_id_ptr, NC_FILL, fill_value);
    if (nc_status != NC_NOERR) {
        throw std::runtime_error("Cannot set fill value for variable '" + var_name + "': "
            + parse_netcdf_return_code(nc_status));
    }
}

void utils::PerFormulationNexusOutputMgr::create_netcdf_file() {
    // Bail with error if this has already been run
    if (netcdf_file_id != -1) {
        throw std::runtime_error("Cannot create netCDF file after already created and have nc_id set.");
    }
    std::cout << "Creating nexus NetCDF file '" << nexus_outfile << "' for regular access." << std::endl;
    int nc_status = nc_create(nexus_outfile.c_str(), NC_NETCDF4 | NC_NOCLOBBER, &netcdf_file_id);
    if (nc_status != NC_NOERR) {
        throw std::runtime_error("PerFormulationNexusOutputMgr id " + std::to_string(obj_id) + " could not "
            + "create file '" + nexus_outfile + "' for regular access: " + parse_netcdf_return_code(nc_status));
    }
}

#if NGEN_WITH_MPI && NGEN_WITH_PARALLEL_NETCDF
void utils::PerFormulationNexusOutputMgr::create_netcdf_file_parallel(MPI_Comm mpi_comm) {
    // Bail with error if this has already been run
    if (netcdf_file_id != -1) {
        throw std::runtime_error("Cannot (parallel) create netCDF file after already created and have nc_id set.");
    }
    std::cout << "Creating nexus NetCDF file '" << nexus_outfile << "' for parallel access." << std::endl;
    int nc_status = nc_create_par(nexus_outfile.c_str(), NC_NETCDF4 | NC_NOCLOBBER, mpi_comm, MPI_INFO_NULL, &netcdf_file_id);
    if (nc_status != NC_NOERR) {
        throw std::runtime_error("PerFormulationNexusOutputMgr id " + std::to_string(obj_id) + " could not "
            + "create file '" + nexus_outfile + "' for parallel access: " + parse_netcdf_return_code(nc_status));
    }
}
#endif

void utils::PerFormulationNexusOutputMgr::close_netcdf_file() {
    std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());
    int nc_status = nc_close(netcdf_file_id);
    if (nc_status != NC_NOERR) {
        throw std::runtime_error("Error closing nexus file '" + nexus_outfile + "' after write for "
            + "FINAL time step " + std::to_string(current_time_index) + ": "
            + parse_netcdf_return_code(nc_status));
    }
    netcdf_file_id = -1;
}

void utils::PerFormulationNexusOutputMgr::open_netcdf_file() {
    // Bail with error if this has already been run
    if (netcdf_file_id != -1) {
        throw std::runtime_error("Cannot open netCDF file after already have nc_id set.");
    }
    // While I thought about retries, because things are serial in this scenario, if it doesn't work the
    // first time, it still won't for the second, etc.
    int nc_status = nc_open(nexus_outfile.c_str(), NC_WRITE, &netcdf_file_id);
    if (nc_status != NC_NOERR) {
        throw std::runtime_error("PerFormulationNexusOutputMgr obj_id " + std::to_string(obj_id) + " could not "
            + " open file '" + nexus_outfile + "': "
            + parse_netcdf_return_code(nc_status));
    }
}

void utils::PerFormulationNexusOutputMgr::lookup_netcdf_metadata() {
    int nc_status = nc_inq_varid(netcdf_file_id, nc_dim_name_nexus_id.c_str(), &nc_var_id_nexus_id);
    if (nc_status != NC_NOERR) {
        throw std::runtime_error("Failed to lookup Nexus_id NetCDF variable: " + parse_netcdf_return_code(nc_status));
    }
    nc_status = nc_inq_varid(netcdf_file_id, nc_dim_name_time.c_str(), &nc_var_id_time);
    if (nc_status != NC_NOERR) {
        throw std::runtime_error("Failed to lookup Time NetCDF variable: " + parse_netcdf_return_code(nc_status));
    }
    nc_status = nc_inq_varid(netcdf_file_id, nc_var_name_flow.c_str(), &nc_var_id_flow);
    if (nc_status != NC_NOERR) {
        throw std::runtime_error("Failed to lookup Flow NetCDF variable: " + parse_netcdf_return_code(nc_status));
    }
}

void utils::PerFormulationNexusOutputMgr::setup_netcdf_metadata() {
    int nc_nex_id_dim_id, nc_time_dim_id, nc_id_str_len_dim_id;

    add_dimension(nc_dim_name_nexus_id, total_nexus_count, &nc_nex_id_dim_id);
    add_dimension(nc_dim_name_time, total_timesteps, &nc_time_dim_id);
    // Fixed-width string-length dimension backing the 2-D char feature_id variable, so the full id string
    // (prefix included) is preserved verbatim rather than collapsed to a numeric value.
    add_dimension(nc_dim_name_id_str_len, nexus_id_string_width, &nc_id_str_len_dim_id);

    std::map<std::string, std::string> nex_id_var_attrs = {{"long_name", "Feature ID"}};
    add_variable(nc_dim_name_nexus_id, NC_CHAR, {nc_nex_id_dim_id, nc_id_str_len_dim_id}, nex_id_var_attrs,
                 &nc_var_id_nexus_id);

    std::map<std::string, std::string> time_var_attrs = {
        {"units", "minutes since 1970-01-01 00:00:00"},
        {"calendar", "gregorian"},
        {"long_name", "Time"}
    };
    add_variable(nc_dim_name_time, NC_INT64, {nc_time_dim_id}, time_var_attrs, &nc_var_id_time);

    std::map<std::string, std::string> flow_var_attrs = {
        {"units", "m3 s-1"},
        {"long_name", "Simulated Surface Runoff"}
    };
    add_variable(nc_var_name_flow, NC_DOUBLE, {nc_nex_id_dim_id, nc_time_dim_id}, flow_var_attrs,
                 &flow_var_fill_value, &nc_var_id_flow);

    if (use_chunking_flow_var) {
        std::cout << "Setting nexus NetCDF variable '" << nc_var_name_flow << "' up for chunking ("
            << std::to_string(flow_var_chunk_size_per_dim[0]) + "," + std::to_string(flow_var_chunk_size_per_dim[1])
            << ")" << std::endl;
        int nc_status = nc_def_var_chunking(netcdf_file_id, nc_var_id_flow, NC_CHUNKED, flow_var_chunk_size_per_dim);
        if (nc_status != NC_NOERR) {
            throw std::runtime_error("Could not set up chunking for variable '" + nc_var_name_flow + "': "
                + parse_netcdf_return_code(nc_status));
        }
    }
}

void utils::PerFormulationNexusOutputMgr::write_nexus_ids_once() const {
    // Only do anything on the first time step
    if (current_time_index != 0)
        return;

    // Pack each local nexus id verbatim (full string, prefix included) into a contiguous block of fixed-width,
    // null-padded char records (one record of nexus_id_string_width chars per nexus).
    std::vector<char> packed_nex_ids(nexus_ids.size() * nexus_id_string_width);
    for (size_t i = 0; i < nexus_ids.size(); ++i) {
        pack_nexus_id(nexus_ids[i], packed_nex_ids.data() + i * nexus_id_string_width);
    }

#if NGEN_WITH_MPI && !NGEN_WITH_PARALLEL_NETCDF
    if (gather_to_root) {
        // Gather every rank's full nexus id strings to rank 0 (in rank-contiguous order), then rank 0 packs
        // them into the fixed-width, null-padded char block and writes it once.
        std::vector<std::string> all_nex_ids = parallel::gather_strings(nexus_ids, MPI_COMM_WORLD);
        if (obj_id != 0) {
            return;
        }
        std::vector<char> all_packed_nex_ids(static_cast<size_t>(total_nexus_count) * nexus_id_string_width);
        for (size_t i = 0; i < all_nex_ids.size(); ++i) {
            pack_nexus_id(all_nex_ids[i], all_packed_nex_ids.data() + i * nexus_id_string_width);
        }
        std::vector<size_t> start{0, 0};
        std::vector<size_t> count{static_cast<size_t>(total_nexus_count), nexus_id_string_width};
        std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());
        int nc_status = nc_put_vara_text(netcdf_file_id, nc_var_id_nexus_id, start.data(), count.data(),
                                         all_packed_nex_ids.data());
        if (nc_status != NC_NOERR) {
            throw std::runtime_error("Error writing nexus ids to netcdf for nexus output manager: "
                + parse_netcdf_return_code(nc_status));
        }
        return;
    }
#endif

    std::vector<size_t> start{this->local_offset, 0};
    std::vector<size_t> count{nexus_ids.size(), nexus_id_string_width};

    std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());
    int nc_status = nc_put_vara_text(netcdf_file_id, nc_var_id_nexus_id, start.data(), count.data(),
                                     packed_nex_ids.data());
    if (nc_status != NC_NOERR) {
        throw std::runtime_error("Error writing nexus ids to netcdf for nexus output manager: "
            + parse_netcdf_return_code(nc_status));
    }
}

#if NGEN_WITH_MPI && NGEN_WITH_PARALLEL_NETCDF
void utils::PerFormulationNexusOutputMgr::set_nc_var_parallel_collective(const int nc_var_id) const {
    int nc_status = nc_var_par_access(netcdf_file_id, nc_var_id, NC_COLLECTIVE);

    if (nc_status == NC_NOERR) {
        std::cout << "Setting NetCDF var '" << std::to_string(nc_var_id) << "' to NC_COLLECTIVE." << std::endl;
        return;
    }
    throw std::runtime_error("Failed to set variable id '" + std::to_string(nc_var_id) + "' to NC_COLLECTIVE "
        + "access: " + parse_netcdf_return_code(nc_status));
}
#endif
