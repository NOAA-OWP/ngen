#ifndef HY_HYDRONEXUS_H
#define HY_HYDRONEXUS_H

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <boost/geometry.hpp>
#include <boost/geometry/geometries/geometries.hpp>
#include <HY_Catchment.hpp>
#include <FormulationNameRegistry.hpp>
#include <HY_HydroLocation.hpp>

class HY_HydroNexus
{
    public:

    typedef long time_step_t;

    //using Catchments = std::vector<std::shared_ptr<HY_Catchment>>;
    using Catchments = std::vector<std::string>;
    using HydroLocation = std::shared_ptr<hy_features::hydrolocation::HY_HydroLocation>;

    HY_HydroNexus(std::string nexus_id, Catchments receiving_catchments);
    HY_HydroNexus(std::string nexus_id, Catchments receiving_catchments, Catchments contributing_catchments);
    HY_HydroNexus(std::string nexus_id, HydroLocation location, Catchments receiving_catchments, Catchments contributing_catchments);

    virtual ~HY_HydroNexus();

    //NJF Why protect these intrfaces??? protected:

    /** Increase the downstream flow for timestep_t by input amount*/
    virtual void add_upstream_flow(double val, std::string catchement_id, time_step_t t)=0;

    /** get a precentage of the downstream flow at requested time_step. Record the requesting percentage*/
    virtual double get_downstream_flow(std::string catchment_id, time_step_t t, double percent_flow)=0;

    /**
     * Contribute to one named formulation of this nexus.
     * 
     * Each formulation must accumulate indepdently.
     */
    virtual void add_upstream_flow(double val, std::string catchment_id, time_step_t t,
                                   ngen::FormulationNameRegistry::Id formulation)=0;

    /**
     * The requested percentage of one named formulation's downstream flow.
     *
     * Each formulation is released on its own, up to a hundred percent of its own sum.
     */
    virtual double get_downstream_flow(std::string catchment_id, time_step_t t,
                                       double percent_flow,
                                       ngen::FormulationNameRegistry::Id formulation)=0;

    /**
     * The formulations this nexus holds contributions for at @p t, in id order.
     *
     * What a caller draining the step reads to find them all without being told what to
     * expect. One entry, @ref ngen::FormulationNameRegistry::unnamed, for a nexus holding a
     * single answer per catchment.
     */
    virtual std::vector<ngen::FormulationNameRegistry::Id> get_formulations(time_step_t t) const=0;

    /** Inspect the upstream flows at a given time step, Return the total flow and the number of contributing catchments */
    virtual std::pair<double, int> inspect_upstream_flows(time_step_t t)=0;
    
    /** Inspect the downstream requests at a given time step, Return the total request and the number of requesting catchments */
    virtual std::pair<double, int> inspect_downstream_requests(time_step_t t)=0;

    /**
     * One named formulation's upstream flows at @p t: its total, and how many catchments
     * contributed to it.
     */
    virtual std::pair<double, int> inspect_upstream_flows(
            time_step_t t, ngen::FormulationNameRegistry::Id formulation)=0;

    /**
     * One named formulation's downstream requests at @p t: their total, and how many
     * catchments made them.
     */
    virtual std::pair<double, int> inspect_downstream_requests(
            time_step_t t, ngen::FormulationNameRegistry::Id formulation)=0;

    /** get the units that the flows are described in */
    virtual std::string get_flow_units()=0;

    /**
     * @brief Release the internal per-timestep state of the nexus.
     *
     * A nexus accumulates flow state for each time step it sees. On long runs
     * that growth is unbounded, so callers should release state once a time
     * step's data has been consumed. The accumulator state is always released.
     *
     * Separately, the nexus records which time steps are "completed" (fully
     * drained -- 100% of the flow requested). That record is a correctness
     * guard: add/get on a completed time step throws rather than re-processing
     * water that is already allocated. It only ever grows.
     *
     * @param clear_completed also drop the completed-time-step record.
     *        - false: keep the guard, so a stray add/get on an already-drained
     *          time step still throws (but the record keeps growing).
     *        - true: bound that record too, at the cost of the guard -- a later
     *          add/get on a dropped time step is silently re-accumulated, not
     *          rejected. Safe only for a caller that advances strictly forward
     *          and never revisits a flushed time step (e.g. SurfaceLayer).
     */
    virtual void flush(bool clear_completed = false) = 0;
    
    /** Get the catchments that receive flow from this hydro nexus */
    const Catchments& get_receiving_catchments() {
        return receiving_catchments;
    }

    /** Get the catchments that contribute flow to this hydro nexus */
    const Catchments& get_contributing_catchments() {
    return contributing_catchments;
    }

    /** Return the id of this hydro nexus */
    std::string& get_id() { return id; }

    protected:

    //Identity is a string.  If implementations NEED a numeric id for indexing,
    //they are responsible for prodcing it.
    std::string id;

    private:
    /*
    * identifies a hydrologic feature which realizes the hydro nexus.
    * A topological nexus realization is of lower dimension than the realization
    * of the corresponding catchment.
    * Example: an outflow node realizing the nexus would be of lower dimension
    * than the flowpath edge realizing the contributing catchment.
    */
    HydroLocation realization;

    /*
    * identifies the catchment that receives flow from this hydro nexus.
    * This allows connection of a catchment's inflow to an identified outflow
    * and to determine its position through referencing the outflow.
    */
    Catchments receiving_catchments;

    /*
    * identifies the catchment that contributes flow to this hydro nexus.
    * This allows connection of a catchment's outflow to an identified inflow
    * and to determine its position through referencing the inflow.
    */
    Catchments contributing_catchments;

    //TODO remove this?
    int number_of_downstream_catchments;
};

#endif // HY_HYDRONEXUS_H
