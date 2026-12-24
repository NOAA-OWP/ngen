#include "CatchmentNetcdfOutputWriter.hpp"
#include "utilities/multithreading.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <stdexcept>

#if NGEN_WITH_MPI && !NGEN_WITH_PARALLEL_NETCDF
#include "utilities/parallel_utils.h"
#endif

using utils::CatchmentNetcdfOutputWriter;

namespace {
#if NGEN_WITH_MPI
    bool mpi_initialized() {
        int flag;
        MPI_Initialized(&flag);
        return static_cast<bool>(flag);
    }
#endif

    const double fill_value = std::nan("");
}

CatchmentNetcdfOutputWriter::CatchmentNetcdfOutputWriter(const std::string& file_name,
                                                         std::vector<Variable> variables,
                                                         TimeSpan time_span,
                                                         std::shared_ptr<data_access::GenericDataProvider> provider,
                                                         std::vector<std::string> catchment_ids,
                                                         int obj_id,
                                                         size_t local_offset,
                                                         int instance_count,
                                                         size_t total_catchment_count)
    : file_name(file_name)
    , variables(std::move(variables))
    , time_span(time_span)
    , provider(std::move(provider))
    , catchment_ids(std::move(catchment_ids))
    , obj_id(obj_id)
    , local_offset(local_offset)
    , total_catchment_count(total_catchment_count)
{
    // As in PerFormulationNexusOutputMgr, times are NC_INT64 minutes written with nc_put_vara_longlong
    static_assert(sizeof(long long) == 8, "NC_INT64 values are written from long long");

    if (this->provider == nullptr) {
        throw std::invalid_argument("Catchment NetCDF output '" + file_name + "' requires a data provider.");
    }
    if (this->time_span.step_seconds <= 0 || this->time_span.step_seconds % 60 != 0
        || this->time_span.start % 60 != 0) {
        throw std::invalid_argument("Catchment NetCDF output '" + file_name + "' records time in minutes, so its "
                                    "start and step must be whole minutes.");
    }
    if (this->local_offset + this->catchment_ids.size() > this->total_catchment_count) {
        throw std::invalid_argument("Catchment NetCDF output '" + file_name + "' given catchments beyond its total "
                                    "catchment count.");
    }

    for (const auto& id : this->catchment_ids) {
        if (id.size() > id_string_width) {
            throw std::invalid_argument("Catchment id '" + id + "' is longer than the "
                                        + std::to_string(id_string_width) + " characters catchment NetCDF output "
                                        "holds.");
        }
    }

    std::filesystem::path parent = std::filesystem::path(file_name).parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent);
    }

    // No destructor runs if construction throws, so close any file opened before rethrowing
    try {
        set_up_file(instance_count);
    }
    catch (...) {
        if (netcdf_file_id != -1) {
            nc_close(netcdf_file_id);
            netcdf_file_id = -1;
        }
        throw;
    }

    is_open = true;
}

void CatchmentNetcdfOutputWriter::set_up_file(int instance_count)
{
    // Held while setting up, covering the NetCDF calls in helpers only called from here
    std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());

#if NGEN_WITH_MPI && NGEN_WITH_PARALLEL_NETCDF
    if (instance_count > 1 && mpi_initialized()) {
        create_file_parallel(MPI_COMM_WORLD);
        define_metadata();
        set_var_collective(nc_var_id_feature_id);
        for (int var_id : nc_var_ids) {
            set_var_collective(var_id);
        }
    }
    else if (instance_count == 1 || obj_id == 0) {
        create_file();
        define_metadata();
    }
    else {
        open_file();
        lookup_metadata();
    }
#elif NGEN_WITH_MPI && !NGEN_WITH_PARALLEL_NETCDF
    if (instance_count > 1 && mpi_initialized()) {
        gather_to_root = true;
        if (obj_id == 0) {
            gather_recvcounts.resize(instance_count);
            gather_displs.resize(instance_count);
        }
        const int local_count = static_cast<int>(this->catchment_ids.size());
        const int local_offset_int = static_cast<int>(this->local_offset);
        MPI_Gather(&local_count, 1, MPI_INT, gather_recvcounts.data(), 1, MPI_INT, 0, MPI_COMM_WORLD);
        MPI_Gather(&local_offset_int, 1, MPI_INT, gather_displs.data(), 1, MPI_INT, 0, MPI_COMM_WORLD);
        if (obj_id == 0) {
            create_file();
            define_metadata();
            gather_buffer.assign(this->total_catchment_count, fill_value);
        }
    }
    else if (instance_count == 1 || obj_id == 0) {
        create_file();
        define_metadata();
    }
    else {
        open_file();
        lookup_metadata();
    }
#else
    if (obj_id == 0) {
        create_file();
        define_metadata();
    }
    else {
        open_file();
        lookup_metadata();
    }
#endif

    if (netcdf_file_id != -1 && obj_id == 0) {
        write_times();
    }
    netcdf_lock.unlock();

    // Gathering ids from every rank is collective, so this happens outside the library lock
    write_catchment_ids();

    if (netcdf_file_id != -1) {
        std::unique_lock lock(multithreading::library_mutex<"netcdf">());
        check(nc_sync(netcdf_file_id), "sync metadata");
    }
}

CatchmentNetcdfOutputWriter::CatchmentNetcdfOutputWriter(const std::string& file_name,
                                                         std::vector<Variable> variables,
                                                         TimeSpan time_span,
                                                         std::shared_ptr<data_access::GenericDataProvider> provider,
                                                         std::vector<std::string> catchment_ids)
    : CatchmentNetcdfOutputWriter(file_name, std::move(variables), time_span, std::move(provider), catchment_ids,
                                  0, 0, 1, catchment_ids.size())
{
}

CatchmentNetcdfOutputWriter::~CatchmentNetcdfOutputWriter()
{
    if (netcdf_file_id != -1) {
        std::cout << "WARN: Catchment NetCDF output '" << file_name << "' being destroyed before it was closed.\n";
        try {
            close_file();
        }
        catch (const std::exception& e) {
            std::cout << "ERROR: Could not close catchment NetCDF output during destruction: " << e.what()
                      << std::endl;
        }
    }
}

void CatchmentNetcdfOutputWriter::update(long time_index, time_t epoch_time)
{
    if (is_closed()) {
        throw std::runtime_error("Cannot update closed catchment NetCDF output '" + file_name + "'.");
    }
    if (time_index < 0 || static_cast<size_t>(time_index) >= time_span.count) {
        throw std::runtime_error("Catchment NetCDF output '" + file_name + "' has no time index "
                                 + std::to_string(time_index) + "; it holds " + std::to_string(time_span.count)
                                 + " steps.");
    }
    const time_t expected = time_span.start + time_index * time_span.step_seconds;
    if (epoch_time != expected) {
        throw std::runtime_error("Catchment NetCDF output '" + file_name + "' expected epoch time "
                                 + std::to_string(expected) + " at time index " + std::to_string(time_index)
                                 + " but was given " + std::to_string(epoch_time) + ".");
    }

    std::vector<double> local_values(catchment_ids.size());
    for (size_t v = 0; v < variables.size(); ++v) {
        for (size_t c = 0; c < catchment_ids.size(); ++c) {
            CatchmentAggrDataSelector selector(catchment_ids[c], variables[v].name, epoch_time,
                                               time_span.step_seconds, variables[v].units,
                                               variables[v].array_element);
            local_values[c] = provider->get_value(selector, data_access::MEAN);
        }
        write_values(v, time_index, local_values);
    }

    // As in PerFormulationNexusOutputMgr, flush periodically rather than relying on chunk caching
    if (netcdf_file_id != -1 && (time_index + 1) % data_flush_interval == 0) {
        std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());
        check(nc_sync(netcdf_file_id), "sync after time index " + std::to_string(time_index));
    }

    if (static_cast<size_t>(time_index) + 1 == time_span.count) {
        close();
    }
}

void CatchmentNetcdfOutputWriter::close()
{
    if (is_closed()) {
        return;
    }
    if (netcdf_file_id != -1) {
        close_file();
    }
    is_open = false;
}

void CatchmentNetcdfOutputWriter::write_values(size_t var_index, long time_index,
                                               const std::vector<double>& local_values)
{
    size_t start[2] = {local_offset, static_cast<size_t>(time_index)};
    size_t count[2] = {local_values.size(), 1};
    const double* data = local_values.data();

#if NGEN_WITH_MPI && !NGEN_WITH_PARALLEL_NETCDF
    if (gather_to_root) {
        MPI_Gatherv(local_values.data(), static_cast<int>(local_values.size()), MPI_DOUBLE,
                    gather_buffer.data(), gather_recvcounts.data(), gather_displs.data(), MPI_DOUBLE,
                    0, MPI_COMM_WORLD);
        start[0] = 0;
        count[0] = total_catchment_count;
        data = gather_buffer.data();
    }
#endif

    if (netcdf_file_id == -1) {
        return;
    }
    std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());
    check(nc_put_vara_double(netcdf_file_id, nc_var_ids[var_index], start, count, data),
          "write variable '" + variables[var_index].name + "' at time index " + std::to_string(time_index));
}

void CatchmentNetcdfOutputWriter::check(int nc_status, const std::string& what) const
{
    if (nc_status != NC_NOERR) {
        throw std::runtime_error("Catchment NetCDF output '" + file_name + "' could not " + what + ": "
                                 + nc_strerror(nc_status));
    }
}

void CatchmentNetcdfOutputWriter::pack_id(const std::string& id, char* buffer)
{
    if (id.size() > id_string_width) {
        throw std::runtime_error("Catchment id '" + id + "' is longer than the " + std::to_string(id_string_width)
                                 + " characters catchment NetCDF output holds.");
    }
    std::memcpy(buffer, id.data(), id.size());
    std::memset(buffer + id.size(), '\0', id_string_width - id.size());
}

void CatchmentNetcdfOutputWriter::create_file()
{
    std::cout << "Creating catchment NetCDF file '" << file_name << "' for regular access." << std::endl;
    check(nc_create(file_name.c_str(), NC_NETCDF4 | NC_NOCLOBBER, &netcdf_file_id), "create the file");
}

#if NGEN_WITH_MPI && NGEN_WITH_PARALLEL_NETCDF
void CatchmentNetcdfOutputWriter::create_file_parallel(MPI_Comm comm)
{
    std::cout << "Creating catchment NetCDF file '" << file_name << "' for parallel access." << std::endl;
    check(nc_create_par(file_name.c_str(), NC_NETCDF4 | NC_NOCLOBBER, comm, MPI_INFO_NULL, &netcdf_file_id),
          "create the file for parallel access");
}

void CatchmentNetcdfOutputWriter::set_var_collective(int var_id) const
{
    check(nc_var_par_access(netcdf_file_id, var_id, NC_COLLECTIVE), "set collective access");
}
#endif

void CatchmentNetcdfOutputWriter::open_file()
{
    check(nc_open(file_name.c_str(), NC_WRITE, &netcdf_file_id), "open the file");
}

void CatchmentNetcdfOutputWriter::define_metadata()
{
    int feature_dim, time_dim, str_len_dim;
    check(nc_def_dim(netcdf_file_id, nc_dim_name_feature_id.c_str(), total_catchment_count, &feature_dim),
          "add dimension '" + nc_dim_name_feature_id + "'");
    check(nc_def_dim(netcdf_file_id, nc_dim_name_time.c_str(), time_span.count, &time_dim),
          "add dimension '" + nc_dim_name_time + "'");
    check(nc_def_dim(netcdf_file_id, nc_dim_name_id_str_len.c_str(), id_string_width, &str_len_dim),
          "add dimension '" + nc_dim_name_id_str_len + "'");

    auto put_attrs = [this](int var_id, const std::string& var_name,
                            const std::map<std::string, std::string>& attributes) {
        for (const auto& [key, value] : attributes) {
            const char* value_cstr[] = {value.c_str()};
            check(nc_put_att_string(netcdf_file_id, var_id, key.c_str(), 1, value_cstr),
                  "add attribute '" + key + "' to variable '" + var_name + "'");
        }
    };

    int id_dims[2] = {feature_dim, str_len_dim};
    check(nc_def_var(netcdf_file_id, nc_dim_name_feature_id.c_str(), NC_CHAR, 2, id_dims, &nc_var_id_feature_id),
          "add variable '" + nc_dim_name_feature_id + "'");
    put_attrs(nc_var_id_feature_id, nc_dim_name_feature_id, {{"long_name", "Catchment ID"}});

    check(nc_def_var(netcdf_file_id, nc_dim_name_time.c_str(), NC_INT64, 1, &time_dim, &nc_var_id_time),
          "add variable '" + nc_dim_name_time + "'");
    put_attrs(nc_var_id_time, nc_dim_name_time, {
        {"units", "minutes since 1970-01-01 00:00:00"},
        {"calendar", "gregorian"},
        {"long_name", "Time"}
    });

    int value_dims[2] = {feature_dim, time_dim};
    // In the feature dimension, a chunk spans every catchment; in time, one step
    size_t chunk_sizes[2] = {std::max<size_t>(total_catchment_count, 1), 1};
    for (const auto& variable : variables) {
        int var_id;
        check(nc_def_var(netcdf_file_id, variable.name.c_str(), NC_DOUBLE, 2, value_dims, &var_id),
              "add variable '" + variable.name + "'");
        if (!variable.units.empty()) {
            put_attrs(var_id, variable.name, {{"units", variable.units}});
        }
        check(nc_def_var_fill(netcdf_file_id, var_id, NC_FILL, &fill_value),
              "set fill value for variable '" + variable.name + "'");
        check(nc_def_var_chunking(netcdf_file_id, var_id, NC_CHUNKED, chunk_sizes),
              "set chunking for variable '" + variable.name + "'");
        nc_var_ids.push_back(var_id);
    }
}

void CatchmentNetcdfOutputWriter::lookup_metadata()
{
    check(nc_inq_varid(netcdf_file_id, nc_dim_name_feature_id.c_str(), &nc_var_id_feature_id),
          "find variable '" + nc_dim_name_feature_id + "'");
    check(nc_inq_varid(netcdf_file_id, nc_dim_name_time.c_str(), &nc_var_id_time),
          "find variable '" + nc_dim_name_time + "'");
    for (const auto& variable : variables) {
        int var_id;
        check(nc_inq_varid(netcdf_file_id, variable.name.c_str(), &var_id),
              "find variable '" + variable.name + "'");
        nc_var_ids.push_back(var_id);
    }
}

void CatchmentNetcdfOutputWriter::write_times() const
{
    std::vector<long long> minutes(time_span.count);
    for (size_t i = 0; i < time_span.count; ++i) {
        minutes[i] = (time_span.start + static_cast<long long>(i) * time_span.step_seconds) / 60;
    }
    const size_t start = 0;
    const size_t count = time_span.count;
    check(nc_put_vara_longlong(netcdf_file_id, nc_var_id_time, &start, &count, minutes.data()), "write times");
}

void CatchmentNetcdfOutputWriter::write_catchment_ids() const
{
    std::vector<char> packed(catchment_ids.size() * id_string_width);
    for (size_t i = 0; i < catchment_ids.size(); ++i) {
        pack_id(catchment_ids[i], packed.data() + i * id_string_width);
    }
    size_t start[2] = {local_offset, 0};
    size_t count[2] = {catchment_ids.size(), id_string_width};

#if NGEN_WITH_MPI && !NGEN_WITH_PARALLEL_NETCDF
    if (gather_to_root) {
        std::vector<std::string> all_ids = parallel::gather_strings(catchment_ids, MPI_COMM_WORLD);
        if (obj_id != 0) {
            return;
        }
        packed.assign(total_catchment_count * id_string_width, '\0');
        for (size_t i = 0; i < all_ids.size(); ++i) {
            pack_id(all_ids[i], packed.data() + i * id_string_width);
        }
        start[0] = 0;
        count[0] = total_catchment_count;
    }
#endif

    if (netcdf_file_id == -1) {
        return;
    }
    std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());
    check(nc_put_vara_text(netcdf_file_id, nc_var_id_feature_id, start, count, packed.data()),
          "write catchment ids");
}

void CatchmentNetcdfOutputWriter::close_file()
{
    std::unique_lock netcdf_lock(multithreading::library_mutex<"netcdf">());
    check(nc_close(netcdf_file_id), "close the file");
    netcdf_file_id = -1;
}
