#include "GeoJSONHydrofabricReader.hpp"

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#include "core/HY_Features_Ids.hpp"

namespace ngen {
namespace hydrofabric {

namespace {

//! Whether @p a and @p b name one file, however they spell it.
bool same_file(const std::string& a, const std::string& b)
{
    if (a == b) {
        return true;
    }
    std::error_code error;
    const bool equivalent = std::filesystem::equivalent(a, b, error);
    return !error && equivalent;
}

/**
 * The features of one role from a file that holds both, told apart by the type before the
 * separator in each feature's id.
 *
 * @param[in] all Every feature read from the file
 * @param[in] divides Whether to keep the divides, rather than the nexuses
 * @param[in] path The file read, for error messages
 * @throws std::runtime_error for a feature whose id has no type, or a type that is neither a
 *         divide's nor a nexus's, since there's no telling which role it belongs to
 */
geojson::GeoJSON select_role(const geojson::GeoJSON& all, bool divides, const std::string& path)
{
    namespace ids = hy_features::identifiers;

    std::vector<std::string> selected;
    for (const auto& feature : *all) {
        const std::string id = feature->get_id();
        const std::string_view type = ids::id_type(id);
        if (type.empty()) {
            throw std::runtime_error(
                "feature '" + id + "' in " + path + ", which holds both divides and nexuses, has no type "
                "before a '" + ids::separator + "' in its id, so its role can't be told"
            );
        }
        const bool is_divide = ids::isCatchment(type);
        if (!is_divide && !ids::isNexus(type)) {
            throw std::runtime_error(
                "feature '" + id + "' in " + path + ", which holds both divides and nexuses, has type '" +
                std::string(type) + "', which is neither a divide's nor a nexus's"
            );
        }
        if (is_divide == divides) {
            selected.push_back(id);
        }
    }
    return std::make_shared<geojson::FeatureCollection>(*all, selected);
}

} // namespace

GeoJSONHydrofabricReader::GeoJSONHydrofabricReader(std::string divides_path, std::string nexus_path)
  : divides_path_(std::move(divides_path))
  , nexus_path_(std::move(nexus_path))
  , one_file_(same_file(divides_path_, nexus_path_))
{}

HydrofabricVersion GeoJSONHydrofabricReader::version() const noexcept
{
    return HydrofabricVersion::V1_GEOJSON;
}

geojson::GeoJSON GeoJSONHydrofabricReader::read_divides(const std::vector<std::string>& ids)
{
    geojson::GeoJSON divides = geojson::read(divides_path_, ids);
    return one_file_ ? select_role(divides, true, divides_path_) : divides;
}

geojson::GeoJSON GeoJSONHydrofabricReader::read_nexus(const std::vector<std::string>& ids)
{
    geojson::GeoJSON nexuses = geojson::read(nexus_path_, ids);
    return one_file_ ? select_role(nexuses, false, nexus_path_) : nexuses;
}

} // namespace hydrofabric
} // namespace ngen
