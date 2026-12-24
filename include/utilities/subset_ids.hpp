#ifndef NGEN_UTILITIES_SUBSET_IDS_HPP
#define NGEN_UTILITIES_SUBSET_IDS_HPP

#include <optional>
#include <string>
#include <vector>

#include <boost/algorithm/string.hpp>

namespace utils
{
    /**
     * Split a comma separated list of ids from the command line.
     *
     * @return The ids, or nullopt if the argument is "all" or an empty string, meaning all features
     */
    inline std::optional<std::vector<std::string>> parse_subset_ids(char const* arg)
    {
        std::string const list = arg;
        if (list == "all" || list.empty()) {
            return std::nullopt;
        }
        std::vector<std::string> ids;
        boost::split(ids, list, [](char c){return c == ','; } );
        return ids;
    }
}

#endif // NGEN_UTILITIES_SUBSET_IDS_HPP
