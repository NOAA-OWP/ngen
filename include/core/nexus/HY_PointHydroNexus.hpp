#ifndef HY_POINTHYDRONEXUS_H
#define HY_POINTHYDRONEXUS_H

#include <HY_HydroNexus.hpp>

#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class HY_PointHydroNexus : public HY_HydroNexus
{
    public:
        HY_PointHydroNexus(std::string nexus_id, Catchments receiving_catchments);
        HY_PointHydroNexus(std::string nexus_id, Catchments receiving_catchments, Catchments contributing_catchments);
        virtual ~HY_PointHydroNexus();

        /** get the request percentage of downstream flow through this nexus at timestep t. */
        double get_downstream_flow(std::string catchment_id, time_step_t t, double percent_flow) override;

        /** add flow to this nexus for timestep t. */
        void add_upstream_flow(double val, std::string catchment_id, time_step_t t) override;

        /**
         * Contribute @p val to one formulation of this nexus for @p t.
         *
         * @param val The flow contributed.
         * @param catchment_id The contributing catchment.
         * @param t The time step.
         * @param formulation Which formulation it belongs to.
         */
        void add_upstream_flow(double val, std::string catchment_id, time_step_t t,
                               ngen::FormulationNameRegistry::Id formulation) override;

        /**
         * The requested percentage of one formulation's downstream flow through this nexus at @p t.
         *
         * @param catchment_id The catchment asking.
         * @param t The time step.
         * @param percent_flow How much of that formulation to release, as a percentage.
         * @param formulation Which formulation to release.
         */
        double get_downstream_flow(std::string catchment_id, time_step_t t, double percent_flow,
                                   ngen::FormulationNameRegistry::Id formulation) override;


        /**
         * The formulation this nexus holds contributions for at @p t, in a fixed order.
         *
         * A nexus fed only by catchments running a single formulation holds exactly one, the
         * unnamed formulation. Empty where nothing has been contributed for the step.
         */
        std::vector<ngen::FormulationNameRegistry::Id> get_formulations(
                time_step_t t) const override;

        /** inspect a nexus to see what flows are recorded at a time step. */
        std::pair<double, int> inspect_upstream_flows(time_step_t t) override;

        /** inspect a nexus to see what requests are recorded at a time step. */
        virtual std::pair<double, int> inspect_downstream_requests(time_step_t t) override;

        /** One named formulation's upstream flows. @see HY_HydroNexus */
        std::pair<double, int> inspect_upstream_flows(
                time_step_t t, ngen::FormulationNameRegistry::Id formulation) override;

        /** One named formulation's downstream requests. @see HY_HydroNexus */
        std::pair<double, int> inspect_downstream_requests(
                time_step_t t, ngen::FormulationNameRegistry::Id formulation) override;

        /** get the units that flows are represented in. */
        std::string get_flow_units() override;

        /** @brief Release accumulated per-timestep nexus state (see HY_HydroNexus::flush). */
        void flush(bool clear_completed = false) override;

    protected:
    using flows = std::pair<std::string, double>;
    using flow_vector = std::vector< flows >;

    /**
     * One step's contributions, per formulation: `[formulation]` is a list of (catchment, flow).
     *
     * Indexed by @ref ngen::FormulationNameRegistry::Id rather than keyed by the path it stands
     * for, because this is touched for every nexus on every step.
     */
    using contributions_by_formulation = std::vector<flow_vector>;

    /** What the upstream catchments contributed: `[t][formulation]`. */
    std::unordered_map<time_step_t, contributions_by_formulation > upstream_flows;
    /** What was requested downstream: `[t][formulation]`. */
    std::unordered_map<time_step_t, contributions_by_formulation > downstream_requests;
    /** Per formulation, its summed contributions, or empty where it has not been read yet. */
    std::unordered_map<time_step_t, std::vector<std::optional<double>>> summed_flows;
    /** Per formulation, the percentage of it already released. */
    std::unordered_map<time_step_t, std::vector<double>> total_requests;

    /**
     * Whatever @p map keeps for step @p t, made on first use with a slot per formulation.
     *
     * `Map::mapped_type` is whichever sequence the map in hand keeps. Registry ids are dense
     * and handed out from zero, so `count()` slots cover every formulation and the id is
     * itself the position -- which is what lets every caller write
     * `slots_for(map, t)[formulation]` with no lookup of its own.
     *
     * Found before it is built, so only a new step asks the registry for its count -- a
     * shared lock -- and allocates the slots. `try_emplace` would evaluate the count on
     * every call, on a path touched for every nexus on every step.
     *
     * The count is read when the step is first touched, which is sound only because every
     * name is registered while the formulations are built: `register_name` has one caller,
     * in `Bmi_Formulation::place`. A name registered mid-run would leave every step touched
     * before it short, and the callers index `[formulation]` unchecked.
     */
    template <typename Map>
    static typename Map::mapped_type &slots_for(Map &map, time_step_t t) {
        auto found = map.find(t);
        if (found == map.end())
            found = map.emplace(t, typename Map::mapped_type(
                                            ngen::FormulationNameRegistry::count()))
                            .first;
        return found->second;
    }

    /**
     * Whether every formulation that contributed at @p t has had all of its water requested.
     *
     * Asked while releasing, to decide whether @p t's bookkeeping can go.
     */
    bool is_fully_released(time_step_t t) const;

    std::unordered_set<time_step_t> completed;

    std::mutex contribution_mutex;
};

#endif // HY_POINTHYDRONEXUS_H
