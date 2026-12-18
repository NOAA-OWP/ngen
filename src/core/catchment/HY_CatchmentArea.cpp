#include "HY_CatchmentArea.hpp"

#include <stdexcept>
#include <utility>

HY_CatchmentArea::HY_CatchmentArea()
{
    //ctor
}

HY_CatchmentArea::HY_CatchmentArea(std::string catchment_id,
                                   std::shared_ptr<realization::Formulation> formulation,
                                   std::optional<double> area_sqkm,
                                   std::shared_ptr<const geojson::geometry> bounds)
    : HY_CatchmentRealization(std::move(catchment_id), std::move(formulation))
    , bounds(std::move(bounds))
    , area(area_sqkm)
{
}


HY_CatchmentArea::HY_CatchmentArea(std::string catchment_id,
                                   std::shared_ptr<realization::Formulation> formulation,
                                   const geojson::Feature& feature,
                                   hy_features::attributes::AreaSource preferred)
    : HY_CatchmentArea(std::move(catchment_id), std::move(formulation),
                       hy_features::attributes::area_sqkm(feature, preferred),
                       feature->geometry())
{
}


HY_CatchmentArea::~HY_CatchmentArea()
{
    //dtor
}

HY_CatchmentArea::Contributions HY_CatchmentArea::get_response(time_step_t t_index, time_step_t t_delta)
{
    if (!area) {
        // Early exit if we don't have area to work with
        throw std::runtime_error("Catchment '" + get_catchment_id() + "' has no areal extent, "
                                 "volumetric flow cannot be computed.");
    }
    // delegate to get the realization's formulation response for this step
    Contributions contributions = HY_CatchmentRealization::get_response(t_index, t_delta);
    // Every formulation is a depth over the same catchment, so each converts over the whole area
    for (auto &[id, response] : contributions) {
        // take a depth from the formulation and compute the volume and flow rate
        const std::optional<double> depth = response.in(Quantity::depth);
        if (!depth) {
            // Named where the catchment is realized as several formulations. One realized as a
            // single formulation has nothing to name it by: that formulation is the unnamed one.
            const std::string &named = ngen::FormulationNameRegistry::name(id);
            throw std::runtime_error(
                    "Catchment '" + get_catchment_id() + "' is realized as an area, which "
                    "rescales a depth over its extent, and "
                    + (named.empty() ? std::string("its formulation did")
                                     : "the formulation '" + named + "' did")
                    + " not provide a depth in meters to rescale; it expressed "
                    + ngen::expressed_by(response) + ".");
        }
        const double meters = *depth;
        const double volume_m3 = meters * (*area * 1'000'000.0);
        // set the volume quantity
        response.set(Quantity::volume, volume_m3);
        // set the flow rate
        if (t_delta > 0) {
            response.set(Quantity::volumetric_flow, volume_m3 / (double)t_delta);
        }
    }
    return contributions;
}
