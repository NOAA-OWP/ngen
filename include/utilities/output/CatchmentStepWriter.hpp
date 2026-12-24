#ifndef NGEN_CATCHMENTSTEPWRITER_HPP
#define NGEN_CATCHMENTSTEPWRITER_HPP

#include <ctime>

namespace utils
{
    /**
     * Writes catchment output for one time step at a time, pulling the values it writes from a data provider.
     *
     * Unlike @ref CatchmentOutputsMgr, which receives values pushed by each catchment, a step writer asks for the
     * values itself once every catchment it covers has been advanced through the step.
     */
    class CatchmentStepWriter
    {
      public:
        virtual ~CatchmentStepWriter() = default;

        /**
         * Write the values for the given step.
         *
         * @param time_index The index of the step within the writer's time span.
         * @param epoch_time The start of the step, as a seconds-based epoch time.
         */
        virtual void update(long time_index, time_t epoch_time) = 0;

        /** Finish writing. Further calls to @ref update throw. Closing an already closed writer does nothing. */
        virtual void close() = 0;
    };
}

#endif // NGEN_CATCHMENTSTEPWRITER_HPP
