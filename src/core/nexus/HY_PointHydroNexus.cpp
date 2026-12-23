#include "HY_PointHydroNexus.hpp"

#include <exception>

struct invalid_downstream_request : public std::exception
{
  const char *what() const noexcept override { return "All downstream catchments can not request more than 100% of flux in total"; }
};

struct add_to_summed_nexus : public std::exception
{
  const char *what() const noexcept override { return "Can not add water to a summed point nexus"; }
};

struct request_from_empty_nexus : public std::exception
{
  const char *what() const noexcept override { return "Can not release water from an empty nexus"; }
};

struct completed_time_step : public std::exception
{
  const char *what() const noexcept override { return "Can not operate on a completed time step"; }
};

HY_PointHydroNexus::HY_PointHydroNexus(std::string nexus_id, Catchments receiving_catchments) : HY_HydroNexus( nexus_id, receiving_catchments), upstream_flows()
{

}

HY_PointHydroNexus::HY_PointHydroNexus(std::string nexus_id, Catchments receiving_catchments, Catchments contributing_catchments) : HY_HydroNexus( nexus_id, receiving_catchments, contributing_catchments), upstream_flows()
{

}

HY_PointHydroNexus::~HY_PointHydroNexus()
{
    //dtor
}

double HY_PointHydroNexus::get_downstream_flow(std::string catchment_id, time_step_t t, double percent_flow)
{
    // Qualified, so it reaches THIS class's four-argument form rather than a subclass's.
    return HY_PointHydroNexus::get_downstream_flow(catchment_id, t, percent_flow,
                                                   ngen::FormulationNameRegistry::unnamed);
}

std::vector<ngen::FormulationNameRegistry::Id>
HY_PointHydroNexus::get_formulations(time_step_t t) const
{
    std::vector<ngen::FormulationNameRegistry::Id> held;
    const auto at_t = upstream_flows.find(t);
    if ( at_t == upstream_flows.end() ) return held;
    // A slot exists for every formulation the run registered; only the ones something
    // contributed to are reported, so a nexus no catchment routes a given member into
    // never names it.
    for (std::size_t formulation = 0; formulation < at_t->second.size(); ++formulation) {
        if (!at_t->second[formulation].empty()) {
            held.push_back(static_cast<ngen::FormulationNameRegistry::Id>(formulation));
        }
    }
    return held;
}

double HY_PointHydroNexus::get_downstream_flow(std::string catchment_id, time_step_t t,
                                               double percent_flow,
                                               ngen::FormulationNameRegistry::Id formulation)
{

    if ( completed.find(t) != completed.end() ) throw completed_time_step();

    auto s1 = upstream_flows.find(t);

    if ( percent_flow > 100.0)
    {
        // no downstream may ever receive more than 100% of flows

        throw invalid_downstream_request();
    }

    if ( get_contributing_catchments().size() == 0 ) {
        // there are no contributing catchments so there is no flow to release
        return 0.0;
    }

    else if ( s1 == upstream_flows.end() )
    {
        // there are no recorded flows for this time.
        // throw exception

        std::cerr << "No recorded flows for time step " << t << "\n";
        std::cerr << "catchment id requesting flow: " << catchment_id << "\n";
        std::cerr << "Nex id: " << id << std::endl;

        throw request_from_empty_nexus();
    }
    else
    {
        // Each formulation is accounted for on its own: summed over the catchments contributing to
        // it, and released up to 100% of that sum. The step is finished once every formulation has
        // been fully released, not once the first one has.
        if ( formulation >= s1->second.size() || s1->second[formulation].empty() )
        {
            std::cerr << "No recorded flows for formulation '"
                      << ngen::FormulationNameRegistry::name(formulation)
                      << "' at time step " << t << "\n";
            std::cerr << "catchment id requesting flow: " << catchment_id << "\n";
            std::cerr << "Nex id: " << id << std::endl;

            throw request_from_empty_nexus() ;
        }
        const auto& contributions = s1->second[formulation];

        auto& summed_at_t = slots_for(summed_flows, t);

        if ( !summed_at_t[formulation].has_value() )
        {
            // the flows have not been summed calculate the sum
            // and store it into summed_flows
            double sum {};
            for(auto& n : contributions )
            {
                sum += n.second;
            }

            summed_at_t[formulation] = sum;

            // mark downstream request with the amount of flow requested
            // and the catchment making the request

            slots_for(downstream_requests, t)[formulation]
                    .push_back(flows(catchment_id,percent_flow));

            // record the total requests for this formulation at this time
            slots_for(total_requests, t)[formulation] = percent_flow;

            // release flux
            return sum * (percent_flow / 100);
        }
        else
        {
            // flows have been summed so some water has allready been release

            auto& requested = slots_for(total_requests, t)[formulation];

            if ( requested + percent_flow > 100.0 )
            {
                    // if the amount of flow allready released plus the amount
                    // of this release is greater than 100 throw an error
                    throw invalid_downstream_request();
            }
            else
            {
                // update the total_request for this timesteo
                requested += percent_flow;

                // add this request to recorded downstream requests
                slots_for(downstream_requests, t)[formulation]
                        .push_back(flows(catchment_id,percent_flow));

                double released_flux = *summed_at_t[formulation] * (percent_flow / 100.0);

                // all water has been requested for every formulation, so remove bookeeping
                if ( is_fully_released(t) )
                {
                    upstream_flows.erase(t);
                    downstream_requests.erase(t);
                    summed_flows.erase(t);
                    total_requests.erase(t);

                    completed.emplace(t);
                }

                return released_flux;
            }
        }
    }
}

bool HY_PointHydroNexus::is_fully_released(time_step_t t) const
{
    // Asked only part way through a release, so both are present. Absent means nothing was
    // ever contributed at t, so we can't consider it released.
    const auto at_t = upstream_flows.find(t);
    const auto requested_at_t = total_requests.find(t);
    if ( at_t == upstream_flows.end() || requested_at_t == total_requests.end() ) return false;

    for (std::size_t formulation = 0; formulation < at_t->second.size(); ++formulation)
    {
        if ( at_t->second[formulation].empty() ) continue;   // nothing contributed to this one
        // A formulation past the end of the requests has had nothing taken from it, so it is
        // owed water rather than finished with.
        if ( formulation >= requested_at_t->second.size() ) return false;
        if ( 100.0 - requested_at_t->second[formulation] >= 0.00005 ) return false;
    }
    return true;
}

void HY_PointHydroNexus::add_upstream_flow(double val, std::string catchment_id, time_step_t t)
{
    // explicitly qualified to avoid a possible delegation loop
    HY_PointHydroNexus::add_upstream_flow(val, std::move(catchment_id), t,
                                          ngen::FormulationNameRegistry::unnamed);
}

void HY_PointHydroNexus::add_upstream_flow(double val, std::string catchment_id, time_step_t t,
                                           ngen::FormulationNameRegistry::Id formulation)
{
    std::lock_guard<std::mutex> lock(contribution_mutex);

    if ( completed.find(t) != completed.end() ) throw completed_time_step();

    // Whether water may still be added is asked of this formulation alone: another having
    // been read says nothing about this one, and the catchments contributing to several of
    // them are not obliged to do so in any particular order.
    const auto summed_at_t = summed_flows.find(t);
    if ( summed_at_t != summed_flows.end() && formulation < summed_at_t->second.size()
         && summed_at_t->second[formulation].has_value() )
    {
        // summed flows exist we can not add water for a time step when
        // one or more catchments have made downstream requests

        throw add_to_summed_nexus();
    }

    slots_for(upstream_flows, t)[formulation].push_back(flows(catchment_id,val));
}

std::pair<double, int> HY_PointHydroNexus::inspect_upstream_flows(time_step_t t)
{
    // explicitly qualified to avoid a possible delegation loop
    return HY_PointHydroNexus::inspect_upstream_flows(t, ngen::FormulationNameRegistry::unnamed);
}

std::pair<double, int> HY_PointHydroNexus::inspect_upstream_flows(
        time_step_t t, ngen::FormulationNameRegistry::Id formulation)
{
    const auto s1 = upstream_flows.find(t);
    if ( s1 == upstream_flows.end() || formulation >= s1->second.size() )
    {
        return std::pair<double, int>(0.0, 0);
    }

    const auto& contributions = s1->second[formulation];
    double total_upstream_flows = 0.0;
    for (const auto& p : contributions )
    {
        total_upstream_flows += p.second;
    }

    return std::pair<double, int>(total_upstream_flows, static_cast<int>(contributions.size()));
}

std::pair<double, int> HY_PointHydroNexus::inspect_downstream_requests(time_step_t t)
{
    // explicitly qualified to avoid a possible delegation loop
    return HY_PointHydroNexus::inspect_downstream_requests(
            t, ngen::FormulationNameRegistry::unnamed);
}

std::pair<double, int> HY_PointHydroNexus::inspect_downstream_requests(
        time_step_t t, ngen::FormulationNameRegistry::Id formulation)
{
    const auto s1 = downstream_requests.find(t);
    if ( s1 == downstream_requests.end() || formulation >= s1->second.size() )
    {
        return std::pair<double, int>(0.0, 0);
    }

    const auto& requests = s1->second[formulation];
    double total_downstream_requests = 0.0;
    for (const auto& p : requests )
    {
        total_downstream_requests += p.second;
    }

    return std::pair<double, int>(total_downstream_requests, static_cast<int>(requests.size()));
}

std::string HY_PointHydroNexus::get_flow_units()
{
    return std::string("m3/s");
}

void HY_PointHydroNexus::flush(bool clear_completed)
{
    // Release the memory held for all accumulated time steps.
    upstream_flows.clear();
    downstream_requests.clear();
    summed_flows.clear();
    total_requests.clear();
    if (clear_completed) {
        completed.clear();
    }
}
