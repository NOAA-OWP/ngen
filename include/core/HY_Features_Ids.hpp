#ifndef HY_FEATURES_IDS_H
#define HY_FEATURES_IDS_H
#include <charconv>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace hy_features {
    namespace identifiers{
      /**
       * Namespace constants, define the string prefixes for various hydrofabric
       * identifier types.
      */
      static const std::string separator = "-";
      static const std::string nexus = "nex";
      static const std::string coastal = "cnx";
      static const std::string terminal = "tnx";
      static const std::string catchment = "cat";
      static const std::string flowpath = "wb";    // v2.2 flowpath (waterbody) prefix
      static const std::string flowpath_v4 = "fp"; // v4.0 flowpath prefix
      static const std::string inland = "inx";

      /**
       * Determine if a provided prefix/type is representative of a Nexus concept
       * 
       * @param type string to test
      */
      inline bool isNexus(std::string_view type){
        return (type == nexus || type == terminal || type == coastal) || type == inland;
      }

      /**
       * Determine if a provided prefix/type is representative of a Catchment concept
       * 
       * @param type string to test
      */
      inline bool isCatchment(std::string_view type){
        //This is a next-gen specific identifier, hiding it here for now
        static const std::string aggregate = "agg";
        return (type == catchment || type == aggregate || type == flowpath || type == flowpath_v4);
      }

      /**
       * Determine if a provided prefix/type is representative of a Flowpath concept
       *
       * @param type string to test
      */
      inline bool isFlowpath(std::string_view type){
        return (type == flowpath || type == flowpath_v4);
      }

      /**
       * The type of a feature id: the text before its first separator, such as "cat" for "cat-27".
       *
       * An id with no separator, or nothing before it, has no type, and gives an empty result, which
       * is neither a nexus nor a catchment type.
       *
       * @param id Feature id
       * @return The type, viewing into @p id, or empty if the id has none
      */
      inline std::string_view id_type(std::string_view id) noexcept {
        const std::size_t end = id.find(separator);
        return end == std::string_view::npos ? std::string_view{} : id.substr(0, end);
      }

      /**
       * The number of a feature id: the text after its first separator, such as 27 for "cat-27",
       * which must be all decimal digits.
       *
       * @param id Feature id
       * @return The number
       * @throws std::invalid_argument naming @p id if it has no type, or if what follows the
       *         separator is not all decimal digits
       * @throws std::out_of_range naming @p id if the number is too large to represent
      */
      inline long long id_number(std::string_view id) {
        if (id_type(id).empty()) {
          throw std::invalid_argument(
            "feature id '" + std::string(id) + "' has no type before a '" + separator + "'"
          );
        }
        const std::string_view digits = id.substr(id.find(separator) + separator.size());
        long long number = 0;
        const char* const last = digits.data() + digits.size();
        const auto [end, error] = std::from_chars(digits.data(), last, number);
        if (digits.empty() || digits.front() == '-' || error == std::errc::invalid_argument || end != last) {
          throw std::invalid_argument(
            "feature id '" + std::string(id) + "' has '" + std::string(digits) +
            "' after its type, rather than a number"
          );
        }
        if (error == std::errc::result_out_of_range) {
          throw std::out_of_range("feature id '" + std::string(id) + "' has a number too large to represent");
        }
        return number;
      }
    }
}

#endif //HY_FEATURES_IDS_H