add_subdirectory(googletest)
add_compile_definitions(NGEN_BMI_CPP_LIB_TESTS_ACTIVE)
# Headers shared by all test sources (e.g. test_temp_paths.hpp)
include_directories(${CMAKE_CURRENT_LIST_DIR}/include)

# =============================================================================

# If ${NGEN_ROOT_DIR} and ${PROJECT_BINARY_DIR} are the same, then we have an in-source build
# and this is not necessary.
if(NOT NGEN_ROOT_DIR STREQUAL PROJECT_BINARY_DIR)
    # Create a symlink between the root data directory in the source tree and the build tree
    file(CREATE_LINK "${NGEN_ROOT_DIR}/data" "${PROJECT_BINARY_DIR}/data" SYMBOLIC)

    # Create a symlink between the test data directory in the source tree and the build tree
    file(CREATE_LINK "${CMAKE_CURRENT_LIST_DIR}/data" "${PROJECT_BINARY_DIR}/test/data" SYMBOLIC)

    # Create a symlink between the extern directory in the source tree and the build tree
    file(CREATE_LINK "${NGEN_ROOT_DIR}/extern" "${PROJECT_BINARY_DIR}/extern" SYMBOLIC)
    file(CREATE_LINK "${NGEN_ROOT_DIR}/extern" "${PROJECT_BINARY_DIR}/test/extern" SYMBOLIC)
endif()

# =============================================================================

git_update_submodule("${NGEN_EXT_DIR}/bmi-cxx")

add_external_subdirectory(
    SOURCE "${NGEN_EXT_DIR}/test_bmi_cpp"
    OUTPUT "${PROJECT_BINARY_DIR}/test-libs/test_bmi_cpp"
    IMPORTS testbmicppmodel
)

if (NGEN_WITH_PYTHON)
    add_compile_definitions(NGEN_BMI_PY_TESTS_ACTIVE)
endif()

if(NGEN_WITH_MPI)
    add_compile_definitions(NGEN_MPI_TESTS_ACTIVE)
endif()

if(NGEN_WITH_NETCDF)
    add_compile_definitions(NGEN_NETCDF_TESTS_ACTIVE)
endif()

if(NGEN_WITH_BMI_C)
    add_compile_definitions(NGEN_BMI_C_LIB_TESTS_ACTIVE)
    add_external_subdirectory(
        SOURCE "${NGEN_EXT_DIR}/test_bmi_c"
        OUTPUT "${PROJECT_BINARY_DIR}/test-libs/test_bmi_c"
        IMPORTS testbmicmodel
    )
endif()

if(NGEN_WITH_BMI_FORTRAN)
    add_compile_definitions(NGEN_BMI_FORTRAN_LIB_TESTS_ACTIVE)
    add_external_subdirectory(
        SOURCE "${NGEN_EXT_DIR}/test_bmi_fortran"
        OUTPUT "${PROJECT_BINARY_DIR}/test-libs/test_bmi_fortran"
        IMPORTS testbmifortranmodel
    )
endif()

if(NGEN_WITH_ROUTING)
    add_compile_definitions(ROUTING_PYBIND_TESTS_ACTIVE)
endif()

# =============================================================================

add_executable(test_all)
target_link_libraries(test_all PRIVATE gtest gtest_main)
set_target_properties(test_all PROPERTIES FOLDER test)
# `test_all` aggregates every test target's object files, including
# `byte_io_Test.cpp` and `wire_format_Test.cpp` which include internal
# headers (`byte_io.hpp`, `wire_format.hpp`) from the BMI library's
# PRIVATE include path. Same rationale as `test_bmi_protocols` below
# — first-party tests need explicit opt-in to compile.
target_include_directories(test_all PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/bmi
    ${CMAKE_CURRENT_LIST_DIR}/realizations
    ${NGEN_ROOT_DIR}/include
    ${PROJECT_SOURCE_DIR}/src/utilities/bmi
)

# =============================================================================

#[==[
ngen_add_test(<test name> OBJECTS <source>...
                          LIBRARIES <library>...
                          [REQUIRES <varname>...]
                          [DEPENDS <dependency>...])

Adds an executable test (i.e. a target) called <test name>.

`OBJECTS`
    Source files containing the test cases/fixtures.

`LIBRARIES`
    Library targets that this test requires linking to.

`REQUIRES`
    Variable names that this test's creation is dependent on.
    If a given variable is not defined or is FALSE/OFF/etc. then
    the corresponding <test name> target is not created.

`DEPENDS`
    Additional targets that a test executable depends on. For each
    dependent target given, add_dependencies(<test name> <dependency>...)
    is called.
#]==]
function(ngen_add_test TESTNAME)
    set(multiValueArgs OBJECTS LIBRARIES REQUIRES DEPENDS)
    cmake_parse_arguments(NGEN_TEST "" "" "${multiValueArgs}" ${ARGN})

    list(REMOVE_DUPLICATES NGEN_TEST_LIBRARIES)

    set(NGEN_TEST_CREATE ON)
    foreach(requirement_var IN LISTS NGEN_TEST_REQUIRES)
        if(NOT ${requirement_var})
            set(NGEN_TEST_CREATE OFF)
            break()
        endif()
    endforeach()

    if(NGEN_TEST_CREATE)
        add_executable(${TESTNAME} ${NGEN_TEST_OBJECTS})
        target_include_directories(${TESTNAME} PRIVATE ${NGEN_ROOT_DIR}/include)
        target_include_directories(${TESTNAME} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/bmi)
        target_include_directories(${TESTNAME} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/realizations)
        target_link_libraries(${TESTNAME} PRIVATE gtest gtest_main ${NGEN_TEST_LIBRARIES})
        set_target_properties(${TESTNAME} PROPERTIES FOLDER test)

        # Iterate over each dependency, and add as a dependency for the test
        # IF the dependency is a target.
        foreach(dependency IN LISTS NGEN_TEST_DEPENDS)
            if(TARGET ${dependency})
                add_dependencies(${TESTNAME} ${dependency})
            endif()
        endforeach()

        gtest_discover_tests(
            ${TESTNAME}
            WORKING_DIRECTORY ${PROJECT_BINARY_DIR}
            PROPERTIES
                VS_DEBUGGER_WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
        )

        # ---------------------------------------------------------------------
        target_sources(test_all PRIVATE ${NGEN_TEST_OBJECTS})
        target_link_libraries(test_all PRIVATE ${NGEN_TEST_LIBRARIES})
        # ---------------------------------------------------------------------
    endif()
endfunction()

########################## Individual tests ##########################

########################## GeoJSON Unit Tests
ngen_add_test(
    test_geojson
    OBJECTS
        geojson/JSONProperty_Test.cpp
        geojson/JSONGeometry_Test.cpp
        geojson/Feature_Test.cpp
        geojson/FeatureCollection_Test.cpp
    LIBRARIES
        NGen::geojson
)

########################## GeoPackage Unit Tests
ngen_add_test(
    test_geopackage
    OBJECTS
        geopackage/WKB_Test.cpp
        geopackage/SQLite_Test.cpp
        geopackage/GeoPackage_Test.cpp
        geopackage/Properties_Test.cpp
        geopackage/AttributeJoin_Test.cpp
        geopackage/aux_fixture_builders.cpp
    LIBRARIES
        NGen::geopackage
        NGen::config_header
    REQUIRES
        NGEN_WITH_SQLITE
)

########################## Hydrofabric Unit Tests
# The GeoJSON implementation needs no SQLite, so it is testable in a build without it -- which is
# also the build where the factory's refusal of GeoPackage paths is the only path available.
ngen_add_test(
    test_hydrofabric
    OBJECTS
        hydrofabric/GeoJSONHydrofabricReader_Test.cpp
    LIBRARIES
        NGen::hydrofabric
)

########################## GeoPackage Hydrofabric Unit Tests
ngen_add_test(
    test_hydrofabric_geopackage
    OBJECTS
        hydrofabric/GeoPackageHydrofabricSchema_Test.cpp
        hydrofabric/GeoPackageHydrofabricReader_Test.cpp
        hydrofabric/HydrofabricReaderFactory_Test.cpp
        hydrofabric/fixture_builders.cpp
    LIBRARIES
        NGen::hydrofabric
        NGen::geopackage
    REQUIRES
        NGEN_WITH_SQLITE
)

# Auxiliary attribute declarations parse into ngen::geopackage types, so the suites covering them
# need that target -- which only exists when SQLite support is enabled. Without it those cases
# compile to nothing, so the suites still build and run, and the fixture builder they would have
# called is left out of the build along with them.
set(NGEN_GEOPACKAGE_WHEN_ENABLED "")
set(NGEN_AUX_FIXTURES_WHEN_ENABLED "")
if(NGEN_WITH_SQLITE)
    set(NGEN_GEOPACKAGE_WHEN_ENABLED NGen::geopackage)
    set(NGEN_AUX_FIXTURES_WHEN_ENABLED geopackage/aux_fixture_builders.cpp)
endif()

########################## Realization Config Unit Tests
ngen_add_test(
    test_realization_config
    OBJECTS
        realizations/Formulation_Manager_Test.cpp
        realizations/config/Composition_Test.cpp
        realizations/config/ModuleTree_Test.cpp
        realizations/config/Resolve_Test.cpp
        realizations/config/Bind_Test.cpp
        realizations/config/Order_Test.cpp
        realizations/config/Select_Test.cpp
        realizations/config/Parameter_Order_Test.cpp
        realizations/config/Output_Test.cpp
        realizations/config/CatchmentOutput_Test.cpp
        realizations/config/Serialization_Helper_Test.cpp
        realizations/config/Properties_Test.cpp
        realizations/config/AuxiliaryAttributes_Test.cpp
        ${NGEN_AUX_FIXTURES_WHEN_ENABLED}
    LIBRARIES
        NGen::core
        NGen::realizations_catchment
        NGen::core_mediator
        NGen::forcing
        NGen::ngen_bmi
        NGen::output
        ${NGEN_GEOPACKAGE_WHEN_ENABLED}
    DEPENDS
        testbmicppmodel
)

ngen_add_test(
    test_gridselector
    OBJECTS
        forcing/GridDataSelector_Test.cpp
    LIBRARIES
        NGen::forcing
        NGen::geojson
)

ngen_add_test(
    test_forcings_engine
    OBJECTS
        forcing/ForcingsEngineDataProvider_Test.cpp
        forcing/ForcingsEngineLumpedDataProvider_Test.cpp
    LIBRARIES
        NGen::forcing
    REQUIRES
        NGEN_WITH_PYTHON
)

if(TARGET test_forcings_engine)
    set(FORCINGS_ENGINE_SCRATCH_DIR "${CMAKE_CURRENT_BINARY_DIR}/forcings_engine_scratch")
    file(MAKE_DIRECTORY "${FORCINGS_ENGINE_SCRATCH_DIR}")
    configure_file(
        "${CMAKE_CURRENT_LIST_DIR}/../data/forcing/forcings-engine/config_aorc.yml.in" # Input
        "${CMAKE_CURRENT_BINARY_DIR}/config_aorc.yml"
    )

    # Use global add instead of target add so that both `test_forcings_engine` and `test_all`
    # receive this compile definition.
    add_compile_definitions(NGEN_LUMPED_CONFIG_PATH="${CMAKE_CURRENT_BINARY_DIR}/config_aorc.yml")

    if(NGEN_WITH_MPI)
        target_link_libraries(test_forcings_engine PRIVATE MPI::MPI_CXX)
    endif()
endif()

########################## Formulation Identity Grammar Tests
# The grammar a compound identity is written in, exercised as plain string
# functions: no model is built, so this needs no BMI backend and no forcing.

ngen_add_test(
    test_formulation_identity
    OBJECTS
        realizations/catchments/Bmi_Formulation_Identity_Test.cpp
    LIBRARIES
        NGen::realizations_catchment
)

########################## ngen_serialization Unit Tests

ngen_add_test(
    test_serialization
    OBJECTS
        utils/serialization/id_predicates_Test.cpp
        utils/serialization/backend_writer_Test.cpp
        utils/serialization/backend_reader_Test.cpp
        utils/serialization/backend_lifetime_Test.cpp
        utils/serialization/file_backend_Test.cpp
        utils/serialization/parse_timestamp_Test.cpp
    LIBRARIES
        NGen::serialization
        NGen::bmi_protocols
)
# The mocks header is shared across the four test files above. It
# lives next to them under test/utils/serialization/; ngen_add_test
# already adds test/utils/bmi to the include path for the BMI tests,
# but our mocks include each other via plain `"mocks.hpp"`, which
# resolves against the per-source directory automatically.
target_include_directories(test_serialization PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/utils/serialization
)

# Non-POSIX-simulated FileBackend test target. Compiles file_backend.cpp
# directly (not via the production ngen_bmi_protocols library) with
# `-DNGEN_HAVE_POSIX_FSYNC=0`, which exercises the same code path a
# Windows / freestanding build would take. The standalone executable
# avoids ODR conflicts with the production library's copy of
# file_backend.cpp (which compiles with the macro set to 1 on POSIX).
add_executable(test_file_backend_no_fsync
    utils/serialization/file_backend_no_fsync_Test.cpp
    ${PROJECT_SOURCE_DIR}/src/utilities/bmi/file_backend.cpp
)
target_compile_definitions(test_file_backend_no_fsync PRIVATE
    NGEN_HAVE_POSIX_FSYNC=0
)
target_include_directories(test_file_backend_no_fsync PRIVATE
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/include/utilities/bmi
    ${PROJECT_SOURCE_DIR}/src/utilities/bmi
)
target_link_libraries(test_file_backend_no_fsync PRIVATE
    NGen::serialization
    Boost::boost
    gtest gtest_main
)
set_target_properties(test_file_backend_no_fsync PROPERTIES FOLDER test)
gtest_discover_tests(test_file_backend_no_fsync
    WORKING_DIRECTORY ${PROJECT_BINARY_DIR}
)

########################## BMI Protocol Unit Tests

ngen_add_test(
    test_bmi_protocols
    OBJECTS
        utils/bmi/mass_balance_Test.cpp
        utils/bmi/byte_io_Test.cpp
        utils/bmi/wire_format_Test.cpp
        utils/bmi/serialization_record_Test.cpp
        utils/bmi/serialization_Test.cpp
        utils/bmi/deserialization_Test.cpp
        utils/bmi/bmi_utilities_Test.cpp
    LIBRARIES
        NGen::bmi_protocols
        NGen::ngen_bmi
        gmock
    DEPENDS
        testbmicppmodel
)
# Internal-headers opt-in for the BMI protocol library. wire_format.hpp
# and any future src/utilities/bmi/*.hpp live next to the .cpp files and
# are intentionally NOT on NGen::bmi_protocols' PUBLIC include path. The
# test target exercises them directly, so it opts in here. External
# consumers of NGen::bmi_protocols do not get this path and therefore
# cannot reach the wire primitives — that's the point.
target_include_directories(test_bmi_protocols PRIVATE
    ${PROJECT_SOURCE_DIR}/src/utilities/bmi
)

########################## Logging Unit Tests
ngen_add_test(
    test_logging
    OBJECTS
        utils/logging_Test.cpp
        utils/Logger_Test.cpp
    LIBRARIES
        NGen::logging

)

########################## Path-Tokens Unit Tests
ngen_add_test(
    test_path_tokens
    OBJECTS
        utils/path_tokens_Test.cpp
    LIBRARIES
        NGen::path_tokens

)

########################## Multithreading Utility Tests
ngen_add_test(
    test_multithreading
    OBJECTS
        utils/multithreading_Test.cpp
    LIBRARIES
        NGen::multithreading
)

# With GCC or Clang, run these tests under ThreadSanitizer. TSan cannot
# be combined with the other sanitizers, so skip it if one of them is
# already in use.
if(TARGET test_multithreading
   AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"
   AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize=(address|leak|memory)|-fno-sanitize")
    target_compile_options(test_multithreading PRIVATE -fsanitize=thread -g)
    target_link_options(test_multithreading PRIVATE -fsanitize=thread)
endif()

########################## Multithreading Utility Benchmarks
add_executable(bench_multithreading utils/multithreading_Bench.cpp)
target_link_libraries(bench_multithreading PRIVATE NGen::multithreading)
set_target_properties(bench_multithreading PROPERTIES FOLDER test)

########################## Nexus Tests
ngen_add_test(
    test_nexus
    OBJECTS
        core/nexus/NexusTests.cpp
    LIBRARIES
        NGen::core_nexus
)

########################## Formulation Name Registry Tests
# The registry is header-only and includes nothing but the standard library; NGen::core is
# here for the include path alone.
ngen_add_test(
    test_formulation_name_registry
    OBJECTS
        core/FormulationNameRegistry_Test.cpp
    LIBRARIES
        NGen::core
)

########################## Nexus CSV Output Manager Tests
ngen_add_test(
    test_nexus_output
    OBJECTS
        utilities/output/PerNexusCsvOutputMgr_Test.cpp
    LIBRARIES
        NGen::output
)

########################## Per-Runoff Nexus Output Manager Tests
ngen_add_test(
    test_per_runoff_nexus_output
    OBJECTS
        utilities/output/PerRunoffNexusOutputMgr_Test.cpp
    LIBRARIES
        NGen::output
)

########################## Catchment CSV Output Manager Tests
ngen_add_test(
    test_catchment_output_mgr
    OBJECTS
        utilities/output/CatchmentCsvOutputMgr_Test.cpp
    LIBRARIES
        NGen::output
)

########################## Specialized MPI Tests
if (NGEN_WITH_MPI)
    find_package(MPI REQUIRED COMPONENTS CXX)
    add_executable(test_mpi_unit
            gtest_mpi_main.cpp                          # Special test main() for use with MPI
            utils/PerFormulationNexusOutputMgr_Test.cpp # Involved test files
            partitioning/Partition_Automatic_Test.cpp
    )
    # TODO: this might need more

    target_include_directories(test_mpi_unit PUBLIC include/utils)
    target_link_libraries(test_mpi_unit PUBLIC gtest NGen::core NGen::core_nexus NGen::geojson NGen::output NGen::parallel NGen::hydrofabric NetCDF MPI::MPI_CXX)
    target_compile_definitions(test_mpi_unit PUBLIC NGEN_WITH_MPI NGEN_MPI_UNIT_TESTS)

    #set_target_properties(test_mpi_unit PROPERTIES CROSSCOMPILING_EMULATOR '${MPIEXEC_EXECUTABLE} ${MPIEXEC_NUMPROC_FLAG} 2')
    set_target_properties(test_mpi_unit PROPERTIES
            CROSSCOMPILING_EMULATOR "mpirun -np 2"
            FOLDER test
    )
    #gtest_discover_tests(test_mpi_unit)


    #set(TEST_MPI_CMD "mpirun" "-np" "2" "test_mpi_unit")
    #set_target_properties(test_mpi_unit PROPERTIES
    #        FOLDER test
    #        VS_DEBUGGER_WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
    #)
    #add_test(
    #        test_mpi_unit
    #        COMMAND ${TEST_MPI_CMD}
    #        #WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    #)
endif ()


########################## Partitioning Tests
ngen_add_test(
    test_partition
    OBJECTS
        utils/Partition_Test.cpp
    LIBRARIES
        gmock
        NGen::core
        NGen::geojson
    # REQUIRES
    #   NGEN_WITH_MPI
)

########################## Partition By Nexus Tests
ngen_add_test(
    test_partition_by_nexus
    OBJECTS
        partitioning/Partition_By_Nexus_Test.cpp
        partitioning/Strategy_Contributing_Catchments_Test.cpp
    LIBRARIES
        NGen::partitioning
        NGen::geojson
)

########################## MultiLayer Tests
ngen_add_test(
    test_multilayer
    OBJECTS
        core/multilayer/MultiLayerParserTest.cpp
    LIBRARIES
        NGen::core
        NGen::geojson
        NGen::realizations_catchment
        NGen::core_mediator
        NGen::forcing
    REQUIRES
        NGEN_WITH_NETCDF
        NGEN_WITH_BMI_FORTRAN
)


########################## BMI C++ Tests
ngen_add_test(
    test_bmi_cpp
    OBJECTS
        bmi/Bmi_Cpp_Adapter_Test.cpp
        realizations/catchments/Bmi_Cpp_Formulation_Test.cpp
    LIBRARIES
        gmock
        NGen::core
        NGen::realizations_catchment
        NGen::core_mediator
        NGen::forcing
        NGen::ngen_bmi
    DEPENDS
        testbmicppmodel
)

########################## BMI C Tests
ngen_add_test(
    test_bmi_c
    OBJECTS
        bmi/Bmi_C_Adapter_Test.cpp
        realizations/catchments/Bmi_C_Formulation_Test.cpp
        utils/bmi/c_serialization_Test.cpp
    LIBRARIES
        gmock
        NGen::core
        NGen::realizations_catchment
        NGen::core_mediator
        NGen::forcing
        NGen::ngen_bmi
        NGen::bmi_protocols
    REQUIRES
        NGEN_WITH_BMI_C
    DEPENDS
        testbmicmodel
)

if(TARGET test_bmi_c)
    target_include_directories(test_bmi_c PRIVATE
        ${PROJECT_SOURCE_DIR}/src/utilities/bmi
    )
endif()

########################## BMI Fortran Tests
ngen_add_test(
    test_bmi_fortran
    OBJECTS
        bmi/Bmi_Fortran_Adapter_Test.cpp
        realizations/catchments/Bmi_Fortran_Formulation_Test.cpp
        utils/bmi/fortran_serialization_Test.cpp
    LIBRARIES
        gmock
        NGen::core
        NGen::realizations_catchment
        NGen::core_mediator
        NGen::forcing
        NGen::ngen_bmi
        NGen::bmi_protocols
    REQUIRES
        NGEN_WITH_BMI_FORTRAN
    DEPENDS
        testbmifortranmodel
)

# `fortran_serialization_Test.cpp` includes `serialization_record.hpp`,
# which transitively pulls in the internal `wire_format.hpp`. The
# BMI library keeps `wire_format.hpp` on its PRIVATE include path so
# external consumers can't bypass the record layer (see comment on
# `test_bmi_protocols` below). First-party tests like this one need
# explicit opt-in to compile.
if(TARGET test_bmi_fortran)
    target_include_directories(test_bmi_fortran PRIVATE
        ${PROJECT_SOURCE_DIR}/src/utilities/bmi
    )
endif()

########################## BMI Python Tests
ngen_add_test(
    test_bmi_python
    OBJECTS
        bmi/Bmi_Py_Adapter_Test.cpp
        realizations/catchments/Bmi_Py_Formulation_Test.cpp
        utils/python/InterpreterUtil_Test.cpp
        utils/bmi/py_serialization_Test.cpp
    LIBRARIES
        gmock
        NGen::core
        NGen::realizations_catchment
        NGen::core_mediator
        NGen::forcing
        NGen::ngen_bmi
        NGen::bmi_protocols
    REQUIRES
        NGEN_WITH_PYTHON
)

# Same rationale as `test_bmi_fortran` above: `py_serialization_Test.cpp`
# includes `serialization_record.hpp` and needs the BMI library's
# PRIVATE include path to resolve the transitively-included
# `wire_format.hpp`.
if(TARGET test_bmi_python)
    target_include_directories(test_bmi_python PRIVATE
        ${PROJECT_SOURCE_DIR}/src/utilities/bmi
    )
endif()

########################## BMI Multi Tests
ngen_add_test(
    test_bmi_multi
    OBJECTS
        realizations/catchments/Bmi_Multi_Formulation_Test.cpp
        realizations/catchments/Bmi_Cpp_Multi_Array_Test.cpp
    LIBRARIES
        gmock
        NGen::core
        NGen::realizations_catchment
        NGen::core_mediator
        NGen::forcing
        NGen::ngen_bmi
    REQUIRES
        NGEN_WITH_BMI_C
        NGEN_WITH_BMI_FORTRAN
        NGEN_WITH_PYTHON
    DEPENDS
        testbmicppmodel
        testbmicmodel
        testbmifortranmodel
)

########################## Nested BMI Multi Tests
# What a composition does with the modules it holds, posed against the C++ test model.
# No REQUIRES: that backend has no feature flag, so these run wherever ngen is built. The
# cases that need a particular pair of backends live in test_bmi_multi instead.
ngen_add_test(
    test_nested_bmi_multi
    OBJECTS
        realizations/catchments/Bmi_Nested_Multi_Test.cpp
    LIBRARIES
        gmock
        NGen::core
        NGen::realizations_catchment
        NGen::core_mediator
        NGen::forcing
        NGen::ngen_bmi
    DEPENDS
        testbmicppmodel
)

########################## All BMI Unit Tests
ngen_add_test(
    test_bmi_unit_all
    OBJECTS
        bmi/Bmi_C_Adapter_Test.cpp
        realizations/catchments/Bmi_C_Formulation_Test.cpp
        bmi/Bmi_Fortran_Adapter_Test.cpp
        realizations/catchments/Bmi_Fortran_Formulation_Test.cpp
        bmi/Bmi_Py_Adapter_Test.cpp
        realizations/catchments/Bmi_Py_Formulation_Test.cpp
        realizations/catchments/Bmi_Multi_Formulation_Test.cpp
    LIBRARIES
        gmock
        NGen::core
        NGen::realizations_catchment
        NGen::core_mediator
        NGen::forcing
        NGen::ngen_bmi
        NGen::output
    REQUIRES
        NGEN_WITH_BMI_C
        NGEN_WITH_BMI_FORTRAN
        NGEN_WITH_PYTHON
)

########################## Comparison tests for the BMI PET implementation
# TODO: this probably needs to be added to integration testing also
ngen_add_test(
    compare_pet
    OBJECTS
        realizations/catchments/Bmi_C_Pet_IT.cpp
    LIBRARIES
        NGen::core
        NGen::realizations_catchment
        NGen::core_mediator
        NGen::forcing
        NGen::ngen_bmi
    DEPENDS
        petbmi
)

########################## Routing Tests
ngen_add_test(
    test_routing_pybind
    OBJECTS
        routing/Routing_Py_Bind_Test.cpp
    LIBRARIES
        NGen::core # for filechecker utility
        NGen::routing
        NGen::output # nexus NetCDF output manager, for the NetCDF forcing test
        pybind11::embed
    REQUIRES
        NGEN_WITH_ROUTING
)

########################## Network Class Tests
ngen_add_test(
    test_network
    OBJECTS
        core/NetworkTests.cpp
    LIBRARIES
        NGen::core
        NGen::geojson
)

########################## NgenSimulation Class Tests
ngen_add_test(
    test_ngen_simulation
    OBJECTS
        core/NgenSimulationTests.cpp
    LIBRARIES
        NGen::core
        NGen::geojson
        NGen::logging
        NGen::core_mediator
        NGen::ngen_bmi
)

########################### Netcdf Forcing Tests
ngen_add_test(
    test_netcdf_forcing
    OBJECTS
        forcing/NetCDFPerFeatureDataProvider_Test.cpp
        forcing/NetCDFPerFeatureDataProvider_Variants_Test.cpp
    LIBRARIES
        NGen::forcing
    REQUIRES
        NGEN_WITH_NETCDF
)

########################### Netcdf Forcing Cache Concurrency Tests
ngen_add_test(
    test_netcdf_forcing_cache
    OBJECTS
        forcing/NetCDFPerFeatureDataProvider_Cache_Test.cpp
    LIBRARIES
        NGen::forcing
    REQUIRES
        NGEN_WITH_NETCDF
)

# With GCC or Clang, run these tests under ThreadSanitizer. The provider
# is compiled into the test itself so that both sides of each shared
# access are instrumented; its object file then takes the place of the
# uninstrumented one in the static forcing library. TSan
# cannot be combined with the other sanitizers, so skip it if one of
# them is already in use.
if(TARGET test_netcdf_forcing_cache
   AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"
   AND NOT BUILD_SHARED_LIBS
   AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize=(address|leak|memory)|-fno-sanitize")
    target_sources(test_netcdf_forcing_cache PRIVATE ${NGEN_ROOT_DIR}/src/forcing/NetCDFPerFeatureDataProvider.cpp)
    target_compile_options(test_netcdf_forcing_cache PRIVATE -fsanitize=thread -g)
    target_link_options(test_netcdf_forcing_cache PRIVATE -fsanitize=thread)
endif()

########################## Primary Combined Unit Test Target
ngen_add_test(
    test_unit
    OBJECTS
        geojson/JSONProperty_Test.cpp
        geojson/JSONGeometry_Test.cpp
        geojson/Feature_Test.cpp
        geojson/FeatureCollection_Test.cpp
        forcing/CsvPerFeatureForcingProvider_Test.cpp
        forcing/OptionalWrappedDataProvider_Test.cpp
        forcing/LookbackProvider_Test.cpp
        forcing/NetCDFPerFeatureDataProvider_Test.cpp
        forcing/NetCDFPerFeatureDataProvider_Variants_Test.cpp
        forcing/GridDataSelector_Test.cpp
        core/mediator/UnitsHelper_Tests.cpp
        simulation_time/Simulation_Time_Test.cpp
        core/NetworkTests.cpp
        core/catchment/HY_CatchmentRealization_Test.cpp
        core/HY_Features_Attributes_Test.cpp
        realizations/Formulation_Manager_Test.cpp
        realizations/config/AuxiliaryAttributes_Test.cpp
        utils/PerFormulationNexusOutputMgr_Test.cpp
        utils/Partition_Test.cpp
        utils/logging_Test.cpp
        utils/Logger_Test.cpp
        utils/path_tokens_Test.cpp
        ${NGEN_AUX_FIXTURES_WHEN_ENABLED}
        core/FormulationNameRegistry_Test.cpp
        realizations/catchments/Bmi_Formulation_Identity_Test.cpp
        utilities/output/PerRunoffNexusOutputMgr_Test.cpp
        realizations/catchments/Bmi_Nested_Multi_Test.cpp
    LIBRARIES
        gmock
        NGen::core
        NGen::core_nexus
        NGen::core_mediator
        NGen::forcing
        NGen::geojson
        NGen::realizations_catchment
        NGen::logging
        NGen::path_tokens
        NGen::ngen_bmi
        NGen::output
        ${NGEN_GEOPACKAGE_WHEN_ENABLED}
        testbmicppmodel
)

# Discover for test_all
gtest_discover_tests(
    test_all
    WORKING_DIRECTORY ${PROJECT_BINARY_DIR}
    PROPERTIES
        VS_DEBUGGER_WORKING_DIRECTORY "${PROJECT_BINARY_DIR}"
)

if(NGEN_WITH_COVERAGE)
    setup_target_for_coverage_gcovr_html(
        NAME
            ngen_coverage_html
        EXECUTABLE
            test/test_all
        DEPENDENCIES
            test_all
        EXCLUDE
            "${BOOST_ROOT}"
            "${CMAKE_CURRENT_LIST_DIR}"
            "${NGEN_EXT_DIR}"
            "${PROJECT_BINARY_DIR}/test-libs/"
    )

    add_custom_command(
        TARGET ngen_coverage_html
        PRE_BUILD
        COMMAND 
    )

    setup_target_for_coverage_gcovr_xml(
        NAME
            ngen_coverage_xml
        EXECUTABLE
            test/test_all
        DEPENDENCIES
            test_all
        EXCLUDE
            "${BOOST_ROOT}"
            "${CMAKE_CURRENT_LIST_DIR}"
            "${NGEN_EXT_DIR}"
            "${PROJECT_BINARY_DIR}/test-libs/"
    )
endif()
