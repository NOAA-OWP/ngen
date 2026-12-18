#ifndef NGEN_BMI_UTILITIES_HPP
#define NGEN_BMI_UTILITIES_HPP

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <boost/numeric/conversion/converter.hpp>
#include <boost/type_index.hpp>
#include "bmi/Bmi_Adapter.hpp"
#include "utilities/bmi_primitive_type.hpp"

/*
 * Typed access to BMI model variables.
 *
 * A BMI adapter reports a variable in three ways the standard does not tie together: a type, as a
 * string; a size, as a count of bytes; and a buffer or pointer carrying no type at all. Reading or
 * writing one therefore means choosing a C++ type, sizing a buffer, and trusting the two agree.
 *
 * A type name is resolved once, to a primitive_type (see bmi_primitive_type.hpp), and that is what
 * is passed around after.
 *
 * Prefer the helpers below to calling Bmi_Adapter::GetValue() or GetValuePtr() and casting the
 * result:
 *
 *   GetValue<T>()         read a variable, or one item of it, converted to T
 *   GetValuePtr<T>()      borrow the model's own storage, typed
 *   get_value_as_type()   build a value in the variable's declared type
 *   get_values_as_type()  build a buffer in the variable's declared type
 *   resolve_var_type()    the primitive_type to address a variable as, checked against its item size
 *
 * The raw adapter calls stay public -- the adapters implement them, and a caller may genuinely want
 * bytes -- but they are not the ordinary way to read or write a variable.
 */

namespace models {
    namespace bmi {


        /**
         * @brief Whether every value in [@p begin, @p end) is already a whole number.
         *
         * What an integer-typed variable can take without truncation.
         */
        template <typename Iterator>
        bool all_whole(Iterator begin, Iterator end)
        {
            return std::all_of(begin, end, [](auto value) {
                const auto as_read = static_cast<double>(value);
                return as_read == std::trunc(as_read);
            });
        }

        /**
         * @brief Whether every value in [@p begin, @p end) is within the valid range @p type holds.
         */
        template <typename Iterator>
        bool all_in_range(primitive_type type, Iterator begin, Iterator end)
        {
            // using boost's numeric converter to ensure the bounds are correctly checked
            // e.g. int64_t's max is not representable as double, and conversion rounds up
            // just let boost handle that complexity.
            return with_primitive_type(type, [&]<typename M>() -> bool {
                using checked = boost::numeric::converter<M, double>;
                return std::all_of(begin, end, [](auto value) {
                    return checked::out_of_range(static_cast<double>(value))
                           == boost::numeric::cInRange;
                });
            });
        }

        /** Which way a conversion would lose a value, or @ref loss_type::none. */
        enum class loss_type {
            none,          //!< converts cleanly
            out_of_range,  //!< outside what the type can hold
            not_whole,     //!< a fraction a whole-number type cannot keep
            precision      //!< in range, but with digits a narrower float drops
        };

        /**
         * @brief What converting [@p begin, @p end) to @p type would lose, if anything.
         *
         * The three ways a value is lost, asked in order:
         *
         *   1. is it in range          @ref all_in_range
         *   2. is it whole, where the type holds whole numbers   @ref all_whole
         *   3. does it survive the round trip, where the type is a narrower floating-point
         *      one -- converted to it and back, is it the same number
         *
         * The range check must occur before the round-trip check, otherwise the round trip
         * is undefined.
         */
        template <typename Iterator>
        loss_type conversion_loss(primitive_type type, Iterator begin, Iterator end)
        {
            if (!all_in_range(type, begin, end)) return loss_type::out_of_range;
            if (is_integral(type)) {
                return all_whole(begin, end) ? loss_type::none
                                             : loss_type::not_whole;
            }
            const bool kept = with_primitive_type(type, [&]<typename M>() -> bool {
                return std::all_of(begin, end, [](auto value) {
                    const auto as_read = static_cast<double>(value);
                    return static_cast<double>(static_cast<M>(as_read)) == as_read;
                });
            });
            return kept ? loss_type::none : loss_type::precision;
        }

        /** @brief Whether every value in [@p begin, @p end) survives becoming @p type. */
        template <typename Iterator>
        bool converts_without_loss(primitive_type type, Iterator begin, Iterator end)
        {
            return conversion_loss(type, begin, end) == loss_type::none;
        }

        /**
         * @brief Resolve the type to address a model's variable as, checked against its item size.
         *
         * The model's own type name is resolved by its adapter's get_primitive_type(), which may need the
         * item size to settle it, and the result must then describe that item size exactly.
         *
         * @param model The adapter holding the variable.
         * @param name The name of the variable.
         * @return The variable's primitive_type, which is as wide as its items.
         * @throw unknown_bmi_type If no C++ type corresponds to the resolved name.
         * @throw std::runtime_error If that type is not as wide as the model says the items are.
         */
        inline primitive_type resolve_var_type(Bmi_Adapter &model, std::string_view name)
        {
            // The adapter calls take the name as a std::string, by value, so make one and hand it on.
            std::string var_name(name);
            const size_t item_size = static_cast<size_t>(model.GetVarItemsize(var_name));
            const std::string reported = model.GetVarType(std::move(var_name));
            const primitive_type type = model.get_primitive_type(reported, item_size);
            // Every buffer is sized from the item size and addressed as the type, so a disagreement reads or
            // writes past the end -- undetectable afterwards, so refuse up front.
            if (size_of(type) != item_size) {
                throw std::runtime_error("Cannot use variable '" + std::string(name) + "' of model '" +
                                         model.get_model_name() + "': its type '" + reported + "' is " +
                                         std::to_string(size_of(type)) +
                                         " bytes, but the model reports an item size of " +
                                         std::to_string(item_size) + " bytes.");
            }
            return type;
        }

        namespace helper {

            /**
             * @brief make a vector of type @tparam TO of size @param count. Copy elements of @tparam FROM type in data into the vector.
             * 
             * This function relies on the std library to cast data approriately during the construction of the vector.
             * 
             * @tparam TO data type to cast elements of the data pointer to
             * @tparam FROM data type of the pointer data is extracted from
             * @param data pointer to @param count number of @tparam FROM type elements
             * @param count number of elements in the @param data pointer
             * @return std::vector<TO> vector filled with @param count number of elements extracted from @param data
             */
            template<typename TO, typename FROM>
            static inline std::vector<TO> make_vector(const FROM* data, const size_t& count){
                //Let Return Value Optimization (move semantics) help here (no copy of vector)
                return std::vector<TO>(data, data+count);
            }

        }

        /**
         * @brief Template function for copying iterator range into contiguous array.
         *
         * This function will iterate the range and cast the iterator value to type T
         * and copy that value into a C-like array of contiguous, dynamically allocated memory.
         * This array is stored in a smart pointer with a custom array deleter.
         *
         * @tparam T
         * @tparam Iterator
         * @param begin
         * @param end
         * @return std::shared_ptr<T>
         */
        template <typename T, typename Iterator>
        std::shared_ptr<T> as_c_array(Iterator begin, Iterator end){
            //Make a shared pointer large enough to hold all elements
            //This is a CONTIGUOUS array of type T
            //Must provide a custom deleter to delete the array
            std::shared_ptr<T> ptr( new T[std::distance(begin, end)], [](T *p) { delete[] p; } );
            std::transform(begin, end, ptr.get(), [](auto const& in){ return static_cast<T>(in); });
            return ptr;
        }

        /**
         * @brief Gets values in iterator range, casted based on @p type then returned as typeless (void) pointer.
         *
         * @tparam Iterator
         * @param type
         * @param begin
         * @param end
         * @return std::shared_ptr<void>
         */
        template <typename Iterator>
        std::shared_ptr<void> get_values_as_type(primitive_type type, Iterator begin, Iterator end)
        {
            return with_primitive_type(type, [&]<typename T>() -> std::shared_ptr<void> {
                return as_c_array<T>(begin, end);
            });
        }

        /**
         * @brief Gets a single value, casted based on @p type then returned as a typeless (void) pointer.
         *
         * @tparam T
         * @param type
         * @param value
         * @return std::shared_ptr<void>
         */
        template<typename T>
        std::shared_ptr<void> get_value_as_type(primitive_type type, T value)
        {
            return with_primitive_type(type, [&]<typename U>() -> std::shared_ptr<void> {
                return std::make_shared<U>(static_cast<U>(value));
            });
        }

        /**
         * @brief Get a pointer to a model variable's own storage, addressed as @tparam T.
         *
         * The sibling of GetValue() for callers that want the model's memory rather than a copy of it.
         * Bmi_Adapter exposes the pointer untyped, because BMI has no way to describe what is behind it;
         * every caller therefore has to supply the type, and nothing in BMI obliges that type to be the
         * width the model allocated. Indexing with the wrong stride walks off the variable, so the item
         * size is checked here rather than at each call site.
         *
         * An adapter whose language cannot hand out pointers says so from GetValuePtr() itself; this
         * does not need to know which those are.
         *
         * @tparam T The type to address the variable's storage as.
         * @param model The adapter holding the variable.
         * @param name The name of the variable.
         * @return A pointer to the model's own storage, which the model continues to own.
         * @throw std::runtime_error If the model's items are not @tparam T wide, or it cannot give a pointer.
         */
        template <typename T>
        T *GetValuePtr(Bmi_Adapter &model, const std::string &name)
        {
            const size_t item_size = static_cast<size_t>(model.GetVarItemsize(name));
            if (item_size != sizeof(T)) {
                throw std::runtime_error("Cannot get pointer to variable " + name + " of model " +
                                         model.get_model_name() + " as a " + std::to_string(sizeof(T)) +
                                         " byte type; its items are " + std::to_string(item_size) + " bytes.");
            }
            return static_cast<T *>(model.GetValuePtr(name));
        }

        /**
         * @brief Copy values from a BMI model adapter and box them into a vector.
         * 
         * @tparam T Type to cast data from the BMI model to
         * @tparam A Bmi model type
         * @param model Bmi model adapter that interfaces to @tparam A bmi
         * @param name Bmi variable name to query the model for
         * @return std::vector<T> Copy of data from the BMI model for variable @param name
         */
        template <typename T>
        std::vector<T> GetValue(Bmi_Adapter& model, const std::string& name) {
            //TODO make model const ref
            int total_mem = model.GetVarNbytes(name);
            int item_size = model.GetVarItemsize(name);
            if( total_mem == 0 || item_size == 0){
                 // Early stop if no items to be returned (also prevents possible divide by 0 computing num_items)
                 // Becuase this function is used by others which assume the return value to have AT LEAST
                 // 1 value, then this is a terminal error.  This happens when the BMI model hasn't properly
                 // initialized/allocated/set the value to something meaningful.  This can happen, for example,
                 // with grid data if the variables themselves are dynamically allocated based on grid properties
                 // but the grid is 0, then we essentially get a sentinal pointer with no data in it.
                 // one possible way to handle this would be to ensure a single element vector with NaN were returned here
                 // but since this function has to deal with both int and floating point types, that isn't possible
                 // because int has not NaN representation.  So the best we can do at this point is raise a runtime exception
                throw std::runtime_error("Unable to get value of variable "+name+". Model "+ model.get_model_name() + 
                                         " reports no valid items (Nbytes = "+std::to_string(total_mem) +
                                         ", Itemsize = "+std::to_string(item_size)+".");
            }
            int num_items = total_mem/item_size;
            //Determine what type we need to cast from, before the model writes into a buffer sized by it
            primitive_type type;
            try {
                type = resolve_var_type(model, name);
            } catch (const unknown_bmi_type& e) {
                // The shared table knows the type name, but not what was being read or as what.
                throw std::runtime_error("Unable to get value of variable " + name + " of model " +
                                         model.get_model_name() + " as " +
                                         boost::typeindex::type_id<T>().pretty_name() +
                                         ": no logic for converting variable type " + e.type_name);
            }

            //C++ form of malloc
            void* data = ::operator new(total_mem); //Possible to allocate 0 bytes...
            // Use smart pointer to ensure cleanup on throw/out of scope...
            // This works, and is relatively cheap since the lambda is stateless, only one instance should be created.
            auto sptr = std::shared_ptr<void>(data, [](void *p) { ::operator delete(p); });
            //Delegate to specific adapter's GetValue()
            //Note, may be able to optimize this furthur using GetValuePtr
            //which would avoid copying in the BMI model and copying again here
            model.GetValue(name, data);

            return with_primitive_type(type, [&]<typename S>() -> std::vector<T> {
                return helper::make_vector<T>(static_cast<const S*>(data), num_items);
            });
        }

        /**
         * @brief Read one item of a variable from a BMI model adapter, converted to @tparam T.
         *
         * The single-item counterpart of the GetValue() above, for callers wanting one value of a
         * variable that may hold many: the model is asked for that item alone, through its adapter's
         * GetValueAtIndices(), rather than for a copy of the whole variable.
         *
         * @tparam T Type to convert the item to
         * @param model Bmi model adapter holding the variable
         * @param name Bmi variable name to query the model for
         * @param index Index of the item within the variable
         * @return T The item of variable @p name at @p index
         * @throw std::out_of_range If @p index is outside the variable.
         */
        template <typename T>
        T GetValue(Bmi_Adapter& model, const std::string& name, int index) {
            const int item_size = model.GetVarItemsize(name);
            const int num_items = item_size > 0 ? model.GetVarNbytes(name) / item_size : 0;
            if (index < 0 || index >= num_items) {
                throw std::out_of_range("Cannot get item " + std::to_string(index) + " of variable " + name +
                                        " of model " + model.get_model_name() + ", which has " +
                                        std::to_string(num_items) + " items.");
            }

            primitive_type type;
            try {
                type = resolve_var_type(model, name);
            } catch (const unknown_bmi_type& e) {
                throw std::runtime_error("Unable to get value of variable " + name + " of model " +
                                         model.get_model_name() + " as " +
                                         boost::typeindex::type_id<T>().pretty_name() +
                                         ": no logic for converting variable type " + e.type_name);
            }

            return with_primitive_type(type, [&]<typename S>() -> T {
                S item;
                model.GetValueAtIndices(name, &item, &index, 1);
                return static_cast<T>(item);
            });
        }
    }
}

#endif //NGEN_BMI_UTILITIES_HPP
