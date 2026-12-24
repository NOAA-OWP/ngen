#ifndef NGEN_ROUTING_BMI_HPP
#define NGEN_ROUTING_BMI_HPP

#include "NexusFlows.hpp"

#include <string>

namespace ngen
{
    /**
     * Run t-route via BMI on nexus outflow values for the full configured duration of the simulation
     *
     * With MPI, every process must call this with the flows through its own nexuses. They're gathered on the first
     * process, which runs t-route.
     *
     * @throws std::runtime_error If @p nexus_flows only cover part of the simulation
     */
    void run_routing_bmi(std::string const& t_route_config_file_with_path, NexusFlows const& nexus_flows);
}

#endif // NGEN_ROUTING_BMI_HPP
