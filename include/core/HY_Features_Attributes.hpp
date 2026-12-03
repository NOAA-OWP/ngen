#ifndef HY_FEATURES_ATTRIBUTES_H
#define HY_FEATURES_ATTRIBUTES_H

#include <JSONGeometry.hpp>
#include <features/FeatureBase.hpp>

#include <boost/geometry.hpp>

#include <cmath>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

namespace hy_features {
    namespace attributes {
      /**
       * Reading the hydrofabric attributes a feature is realized from.
      */

      // The two spellings of the area attribute
      /** The area attribute spelled with an underscore, as the model_params examples in the docs
       *  name it; tried first when a feature carries both spellings. */
      static const std::string area_sqkm_key = "area_sqkm";
      /** The area attribute spelled without an underscore, as the GeoJSON hydrofabrics and the
       *  v2.2 and v4.0 GeoPackage hydrofabrics in this repository spell it. */
      static const std::string areasqkm_key = "areasqkm";

      /** Where a catchment's areal extent is taken from when both are available. */
      enum class AreaSource {
        //! The area attribute the hydrofabric carries.
        attribute,
        //! The area of the divide polygon, measured on the WGS84 spheroid.
        geometry
      };

      /** The area attribute in km^2, where the feature carries it under either spelling. */
      inline std::optional<double> area_from_attribute(const geojson::Feature& feature){
        for (const std::string& key : {area_sqkm_key, areasqkm_key}) {
          if (feature->has_property(key)) {
            return feature->get_property(key).as_real_number();
          }
        }
        return std::nullopt;
      }

      /**
       * Measures whichever geometries enclose an area; anything else has none to give.
       *
       * The coordinates have to be WGS84 longitude/latitude in degrees. geojson::coordinate_t
       * declares that coordinate system in its type, which is what makes boost::geometry measure
       * on a spheroid -- WGS84 by default -- and answer in square meters; the same ring in a
       * cartesian type would measure in square degrees and be meaningless as an extent. Both
       * input formats satisfy the requirement: GeoJSON is WGS84 by definition, and the GeoPackage
       * reader reprojects to EPSG:4326 as it builds the geometry.
       *
       * A polygon is measured whichever way its rings are wound. geojson::polygon_t takes
       * boost::geometry's default clockwise orientation, under which a counter-clockwise outer ring,
       * as RFC 7946 specifies for GeoJSON, measures negative; its magnitude is the area it encloses.
       * Each polygon of a multipolygon is measured on its own, so parts wound differently add
       * rather than cancel.
      */
      struct area_from_geometry_visitor {
        std::optional<double> operator()(const geojson::polygon_t& polygon) const {
          return std::abs(boost::geometry::area(polygon));
        }
        std::optional<double> operator()(const geojson::multipolygon_t& multipolygon) const {
          double sum = 0.0;
          for (const geojson::polygon_t& polygon : multipolygon) {
            sum += std::abs(boost::geometry::area(polygon));
          }
          return sum;
        }
        //! A point or a line bounds nothing.
        template <typename T>
        std::optional<double> operator()(const T&) const { return std::nullopt; }
      };

      /**
       * The area a feature's geometry encloses, in square kilometers, where it encloses one.
       *
       * Read through the feature rather than copied out of it: a divide is large, and nothing
       * measuring one needs to own it.
       *
       * A zero result means the polygon is degenerate, which is no more an extent than no polygon
       * at all.
      */
      inline std::optional<double> area_from_geometry(const geojson::geometry& geometry){
        const std::optional<double> sqm = std::visit(area_from_geometry_visitor(), geometry);
        if (!sqm || !(*sqm > 0.0)) return std::nullopt;
        return *sqm / 1'000'000.0;
      }

      /**
       * The area a feature's own geometry encloses, in square kilometers, where it has a geometry
       * that encloses one.
       *
       * A feature read without its geometry has none to measure, which answers no area rather than
       * failing.
      */
      inline std::optional<double> area_from_feature_geometry(const geojson::Feature& feature){
        const std::shared_ptr<const geojson::geometry>& geometry = feature->geometry();
        if (!geometry) return std::nullopt;
        return area_from_geometry(*geometry);
      }

      /**
       * The areal extent of a catchment feature, in square kilometers.
       *
       * A hydrofabric gives this twice over: as an attribute, and as the divide whose area can be
       * measured. Either answers, so @p preferred decides only which is consulted first and the
       * other still serves when it is absent. Nothing guarantees they are equal, so which one to use
       * is a choice.
       *
       * @param feature The hydrofabric feature a catchment is realized from.
       * @param preferred Which source to consult first. Defaults to attribute.
       * @throws std::invalid_argument If the feature carries neither an area attribute nor a divide.
      */
      inline double area_sqkm(const geojson::Feature& feature,
                              AreaSource preferred = AreaSource::attribute){
        // Try the preferred source
        std::optional<double> area = preferred == AreaSource::attribute
                                       ? area_from_attribute(feature)
                                       : area_from_feature_geometry(feature);
        // The preferred source was nullopt, try the other one, the ternary switches
        if (!area) {
          area = preferred == AreaSource::attribute ? area_from_feature_geometry(feature)
                                                    : area_from_attribute(feature);
        }
        if (!area) {
          throw std::invalid_argument("Catchment '" + feature->get_id() + "' has no " + area_sqkm_key +
                                      " or " + areasqkm_key + " attribute and no divide to measure, so the "
                                      "area it distributes a value over is unknown.");
        }
        return *area;
      }
    }
}

#endif //HY_FEATURES_ATTRIBUTES_H
