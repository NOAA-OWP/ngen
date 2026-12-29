add_library(forcing)
add_library(NGen::forcing ALIAS forcing)


find_package(Threads REQUIRED)

target_include_directories(forcing PUBLIC
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/include/core
        ${PROJECT_SOURCE_DIR}/include/core/mediator
        ${PROJECT_SOURCE_DIR}/include/utilities
        ${PROJECT_SOURCE_DIR}/include/forcing
        )

target_link_libraries(forcing PUBLIC
        NGen::config_header
        NGen::core_mediator
        NGen::logging
        NGen::multithreading
        Boost::boost                # Headers-only Boost
        Threads::Threads
)

target_sources(forcing PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/NullForcingProvider.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/ForcingTime.cpp"
)

if(NGEN_WITH_NETCDF)
    target_sources(forcing PRIVATE "${CMAKE_CURRENT_LIST_DIR}/NetCDFPerFeatureDataProvider.cpp")
    target_link_libraries(forcing PUBLIC NetCDF)
endif()

if(NGEN_WITH_PYTHON)
    target_sources(forcing
      PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/ForcingsEngineDataProvider.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/ForcingsEngineLumpedDataProvider.cpp"
    )
    target_link_libraries(forcing PUBLIC NGen::ngen_bmi)
endif()
