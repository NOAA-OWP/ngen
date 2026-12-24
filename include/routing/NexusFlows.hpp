#ifndef NGEN_ROUTING_NEXUS_FLOWS_HPP
#define NGEN_ROUTING_NEXUS_FLOWS_HPP

#include <cstddef>
#include <string>
#include <vector>

namespace ngen
{
    /**
     * The flow through each nexus over the course of a simulation, kept to be routed once it's done
     */
    struct NexusFlows
    {
        std::vector<std::string> nexus_ids;
        std::size_t simulation_timesteps;  //!< How many timesteps there are in the whole simulation
        std::vector<double> m3_s;          //!< For each timestep, the flow through every nexus, in the order of nexus_ids
    };
}

#endif // NGEN_ROUTING_NEXUS_FLOWS_HPP
