#ifdef NGEN_NETCDF_TESTS_ACTIVE

#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <span>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "netcdf.h"

#include "CatchmentNetcdfOutputWriter.hpp"
#include "test_temp_paths.hpp"

namespace {

/**
 * Values encoding what was asked for: 1000 per catchment number, plus minutes since the start, plus 0.5 for
 * variable "b", plus 100000 per array element. Records the units of the last request per variable.
 */
class Encoding_Provider : public data_access::GenericDataProvider {
  public:
    explicit Encoding_Provider(time_t start) : start(start) {}

    std::span<const std::string> get_available_variable_names() const override { return names; }

    double get_value(const CatchmentAggrDataSelector& s, data_access::ReSampleMethod) override {
        ++requests;
        last_units[s.get_variable_name()] = s.get_output_units();
        last_duration = s.get_duration_secs();
        double cat = std::stod(s.get_id().substr(s.get_id().find('-') + 1));
        return s.get_array_element() * 100000 + cat * 1000 + (s.get_init_time() - start) / 60 + (s.get_variable_name() == "b" ? 0.5 : 0.0);
    }

    std::vector<double> get_values(const CatchmentAggrDataSelector& s, data_access::ReSampleMethod m) override {
        return {get_value(s, m)};
    }

    std::map<std::string, std::string> last_units;
    long last_duration = 0;
    int requests = 0;

  private:
    time_t start;
    std::vector<std::string> names{"a", "b"};
};

using Writer = utils::CatchmentNetcdfOutputWriter;

class NetCDF_File {
  public:
    explicit NetCDF_File(const std::string& path) {
        if (nc_open(path.c_str(), NC_NOWRITE, &id) != NC_NOERR) {
            throw std::runtime_error("could not open " + path);
        }
    }
    ~NetCDF_File() { nc_close(id); }

    int var(const std::string& name) const {
        int var_id;
        EXPECT_EQ(nc_inq_varid(id, name.c_str(), &var_id), NC_NOERR) << name;
        return var_id;
    }

    size_t dim(const std::string& name) const {
        int dim_id;
        size_t len = 0;
        EXPECT_EQ(nc_inq_dimid(id, name.c_str(), &dim_id), NC_NOERR) << name;
        nc_inq_dimlen(id, dim_id, &len);
        return len;
    }

    std::vector<double> values(const std::string& name, size_t features, size_t times) const {
        std::vector<double> out(features * times);
        nc_get_var_double(id, var(name), out.data());
        return out;
    }

    std::string string_attr(const std::string& var_name, const std::string& attr) const {
        char* value = nullptr;
        EXPECT_EQ(nc_get_att_string(id, var(var_name), attr.c_str(), &value), NC_NOERR);
        std::string result = value ? value : "";
        nc_free_string(1, &value);
        return result;
    }

    std::vector<std::string> ids(size_t features) const {
        std::vector<char> raw(features * Writer::id_string_width);
        nc_get_var_text(id, var(Writer::nc_dim_name_feature_id), raw.data());
        std::vector<std::string> out;
        for (size_t i = 0; i < features; ++i) {
            out.emplace_back(raw.data() + i * Writer::id_string_width,
                             strnlen(raw.data() + i * Writer::id_string_width, Writer::id_string_width));
        }
        return out;
    }

    int id;
};

} // namespace

class CatchmentNetcdfOutputWriter_Test : public ::testing::Test {
  protected:
    const time_t start = 1448928000; // 2015-12-01 00:00:00
    const Writer::TimeSpan span{start, 3600, 3};
    const std::vector<Writer::Variable> variables{{"a", "m"}, {"b", ""}};
    std::shared_ptr<Encoding_Provider> provider = std::make_shared<Encoding_Provider>(start);

    std::string path(const std::string& name) { return ngen::test::test_temp_path(name).string(); }
};

TEST_F(CatchmentNetcdfOutputWriter_Test, LaysOutTimesIdsAndVariablesOnCreation) {
    std::string file = path("out/cat.nc");
    Writer writer(file, variables, span, provider, {"cat-1", "cat-2"});
    writer.close();

    NetCDF_File nc(file);
    EXPECT_EQ(nc.dim(Writer::nc_dim_name_feature_id), 2u);
    EXPECT_EQ(nc.dim(Writer::nc_dim_name_time), 3u);
    EXPECT_EQ(nc.ids(2), (std::vector<std::string>{"cat-1", "cat-2"}));

    std::vector<long long> minutes(3);
    nc_get_var_longlong(nc.id, nc.var(Writer::nc_dim_name_time), minutes.data());
    EXPECT_EQ(minutes, (std::vector<long long>{start / 60, start / 60 + 60, start / 60 + 120}));
    EXPECT_EQ(nc.string_attr(Writer::nc_dim_name_time, "units"), "minutes since 1970-01-01 00:00:00");

    EXPECT_EQ(nc.string_attr("a", "units"), "m");
    // No values were written, so every value is the NaN fill
    for (double v : nc.values("a", 2, 3)) {
        EXPECT_TRUE(std::isnan(v));
    }
    EXPECT_EQ(provider->requests, 0);
}

TEST_F(CatchmentNetcdfOutputWriter_Test, RequestsTheArrayElementOfEachVariable) {
    std::string file = path("elements.nc");
    Writer writer(file, {{"a", "m"}, {"b", "", 2}}, {start, 3600, 1}, provider, {"cat-1", "cat-2"});
    writer.update(0, start);

    NetCDF_File nc(file);
    EXPECT_EQ(nc.values("a", 2, 1), (std::vector<double>{1000, 2000}));
    EXPECT_EQ(nc.values("b", 2, 1), (std::vector<double>{201000.5, 202000.5}));
}

TEST_F(CatchmentNetcdfOutputWriter_Test, UpdateWritesEachVariableForEachCatchmentAtTheStep) {
    std::string file = path("cat.nc");
    Writer writer(file, variables, span, provider, {"cat-1", "cat-2"});
    writer.update(0, start);
    writer.update(1, start + 3600);
    EXPECT_EQ(provider->last_units["a"], "m");
    EXPECT_EQ(provider->last_units["b"], "");
    EXPECT_EQ(provider->last_duration, 3600);
    writer.close();

    NetCDF_File nc(file);
    // (feature_id, time) layout: catchment-major
    std::vector<double> a = nc.values("a", 2, 3);
    EXPECT_EQ(a[0], 1000.0);
    EXPECT_EQ(a[1], 1060.0);
    EXPECT_TRUE(std::isnan(a[2]));
    EXPECT_EQ(a[3], 2000.0);
    EXPECT_EQ(a[4], 2060.0);
    std::vector<double> b = nc.values("b", 2, 3);
    EXPECT_EQ(b[0], 1000.5);
    EXPECT_EQ(b[4], 2060.5);
}

TEST_F(CatchmentNetcdfOutputWriter_Test, ClosesAfterTheLastStep) {
    Writer writer(path("cat.nc"), variables, span, provider, {"cat-1"});
    for (long i = 0; i < 3; ++i) {
        writer.update(i, start + i * 3600);
    }
    EXPECT_TRUE(writer.is_closed());
    EXPECT_THROW(writer.update(2, start + 2 * 3600), std::runtime_error);
    writer.close();
}

TEST_F(CatchmentNetcdfOutputWriter_Test, RejectsStepsOutsideTheSpanOrAtTheWrongTime) {
    Writer writer(path("cat.nc"), variables, span, provider, {"cat-1"});
    EXPECT_THROW(writer.update(3, start + 3 * 3600), std::runtime_error);
    EXPECT_THROW(writer.update(-1, start - 3600), std::runtime_error);
    EXPECT_THROW(writer.update(1, start), std::runtime_error);
    writer.close();
}

TEST_F(CatchmentNetcdfOutputWriter_Test, RejectsInvalidConstruction) {
    EXPECT_THROW(Writer(path("a.nc"), variables, span, nullptr, {"cat-1"}), std::invalid_argument);
    EXPECT_THROW(Writer(path("b.nc"), variables, Writer::TimeSpan{start, 90, 3}, provider, {"cat-1"}),
                 std::invalid_argument);
    EXPECT_THROW(Writer(path("c.nc"), variables, span, provider, {std::string(33, 'x')}), std::invalid_argument);
    EXPECT_FALSE(std::filesystem::exists(path("c.nc")));
}

TEST_F(CatchmentNetcdfOutputWriter_Test, RefusesToReplaceAnExistingFile) {
    std::string file = path("cat.nc");
    { Writer writer(file, variables, span, provider, {"cat-1"}); writer.close(); }
    EXPECT_THROW(Writer(file, variables, span, provider, {"cat-1"}), std::runtime_error);
}

/** Without MPI initialized, instance 0 creates the file and others open it, each writing its own block. */
TEST_F(CatchmentNetcdfOutputWriter_Test, InstancesShareAFileInBlocks) {
    std::string file = path("cat.nc");
    {
        Writer first(file, variables, span, provider, {"cat-1", "cat-2"}, 0, 0, 2, 3);
        Writer second(file, variables, span, provider, {"cat-3"}, 1, 2, 2, 3);
        first.update(0, start);
        second.update(0, start);
        first.close();
        second.close();
    }
    NetCDF_File nc(file);
    EXPECT_EQ(nc.ids(3), (std::vector<std::string>{"cat-1", "cat-2", "cat-3"}));
    std::vector<double> a = nc.values("a", 3, 3);
    EXPECT_EQ(a[0], 1000.0);
    EXPECT_EQ(a[3], 2000.0);
    EXPECT_EQ(a[6], 3000.0);
}

#endif // NGEN_NETCDF_TESTS_ACTIVE
