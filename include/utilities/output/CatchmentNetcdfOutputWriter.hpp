#ifndef NGEN_CATCHMENTNETCDFOUTPUTWRITER_HPP
#define NGEN_CATCHMENTNETCDFOUTPUTWRITER_HPP

#if NGEN_WITH_NETCDF

#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "netcdf.h"
#if NGEN_WITH_MPI
#if NGEN_WITH_PARALLEL_NETCDF
#include "netcdf_par.h"
#endif
#include "mpi.h"
#endif

#include "CatchmentStepWriter.hpp"
#include "forcing/GenericDataProvider.hpp"

namespace utils
{
    /**
     * Writes catchment output to a NetCDF file, pulling each step's values from a data provider.
     *
     * The file holds a fixed span of time steps for a fixed set of catchments. Each output variable is a double
     * variable dimensioned (``feature_id``, ``time``). The time coordinate and catchment ids are written when the file
     * is created; @ref update then writes one step's values for every variable and catchment.
     *
     * NetCDF and MPI usage follow @ref PerFormulationNexusOutputMgr. With MPI, every instance (one per rank) covers its
     * own contiguous block of catchments in a single shared file, and all instances must construct, @ref update and
     * @ref close together, since these involve collective operations:
     *
     * - with parallel NetCDF, every rank opens the file and writes its own block;
     * - without it, ranks gather their values to rank 0, which alone opens and writes the file.
     *
     * Without MPI initialized (e.g. in tests), instance 0 creates the file and any others open it.
     */
    class CatchmentNetcdfOutputWriter : public CatchmentStepWriter
    {
      public:
        /**
         * An output variable: the name to request from the provider and write, the units to request it in, and which
         * element to request if the provider has an array for it.
         */
        struct Variable
        {
            std::string name;
            std::string units;
            int array_element = 0;
        };

        /** The time steps the file holds: @ref count steps of @ref step_seconds, starting at @ref start. */
        struct TimeSpan
        {
            time_t start;
            long step_seconds;
            size_t count;
        };

        /**
         * Create the file and write its time coordinate and catchment ids.
         *
         * @param file_name Path of the file to create. Its directory is created if needed; the file must not exist.
         * @param variables The variables to write, in order.
         * @param time_span The time steps the file holds. Start and step must be whole minutes.
         * @param provider Where values come from: asked for each variable on each catchment, with the step's time span.
         * @param catchment_ids The catchments this instance writes.
         * @param obj_id This instance's id among those sharing the file; the MPI rank when using MPI.
         * @param local_offset Where this instance's catchments start along the ``feature_id`` dimension.
         * @param instance_count The number of instances sharing the file.
         * @param total_catchment_count The number of catchments across all instances sharing the file.
         */
        CatchmentNetcdfOutputWriter(const std::string& file_name,
                                    std::vector<Variable> variables,
                                    TimeSpan time_span,
                                    std::shared_ptr<data_access::GenericDataProvider> provider,
                                    std::vector<std::string> catchment_ids,
                                    int obj_id,
                                    size_t local_offset,
                                    int instance_count,
                                    size_t total_catchment_count);

        /** Create a file written by this instance alone. */
        CatchmentNetcdfOutputWriter(const std::string& file_name,
                                    std::vector<Variable> variables,
                                    TimeSpan time_span,
                                    std::shared_ptr<data_access::GenericDataProvider> provider,
                                    std::vector<std::string> catchment_ids);

        ~CatchmentNetcdfOutputWriter() override;

        /**
         * Request every variable for every catchment of this instance over the step, and write the values.
         *
         * Closes the writer after writing the last step of the time span.
         *
         * @throws std::runtime_error If the writer is closed, the index is outside the time span, or @p epoch_time is
         *         not the start of that step.
         */
        void update(long time_index, time_t epoch_time) override;

        void close() override;

        bool is_closed() const { return !is_open; }

        const std::string& get_file_name() const { return file_name; }

        //! Width of the fixed-length strings holding catchment ids in the file.
        static constexpr size_t id_string_width = 32;

        inline static const std::string nc_dim_name_feature_id = "feature_id";
        inline static const std::string nc_dim_name_time = "time";
        inline static const std::string nc_dim_name_id_str_len = "feature_id_str_len";

      private:
        //! Create or open the file as this instance's role requires, and write what is known up front.
        void set_up_file(int instance_count);
        void create_file();
#if NGEN_WITH_MPI && NGEN_WITH_PARALLEL_NETCDF
        void create_file_parallel(MPI_Comm comm);
        void set_var_collective(int var_id) const;
#endif
        void open_file();
        void define_metadata();
        void lookup_metadata();
        void write_times() const;
        void write_catchment_ids() const;
        void write_values(size_t var_index, long time_index, const std::vector<double>& local_values);
        void close_file();
        void check(int nc_status, const std::string& what) const;

        static void pack_id(const std::string& id, char* buffer);

        const std::string file_name;
        const std::vector<Variable> variables;
        const TimeSpan time_span;
        const std::shared_ptr<data_access::GenericDataProvider> provider;
        const std::vector<std::string> catchment_ids;
        const int obj_id;
        const size_t local_offset;
        const size_t total_catchment_count;

        //! How many steps are written between flushes of the file to disk.
        const long data_flush_interval = 100;

        int netcdf_file_id = -1;
        int nc_var_id_feature_id = -1;
        int nc_var_id_time = -1;
        std::vector<int> nc_var_ids;

        //! Tracked apart from @ref netcdf_file_id because gather-mode ranks other than 0 never open the file.
        bool is_open = false;

#if NGEN_WITH_MPI && !NGEN_WITH_PARALLEL_NETCDF
        bool gather_to_root = false;
        std::vector<int> gather_recvcounts;
        std::vector<int> gather_displs;
        std::vector<double> gather_buffer;
#endif
    };
}

#endif // NGEN_WITH_NETCDF

#endif // NGEN_CATCHMENTNETCDFOUTPUTWRITER_HPP
