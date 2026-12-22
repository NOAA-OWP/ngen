add_library(ngen_tasks
        SimulationTasks.cpp
)
add_library(NGen::tasks ALIAS ngen_tasks)

target_include_directories(ngen_tasks PUBLIC ${PROJECT_SOURCE_DIR}/include)

# Output goes through the managers' abstract interfaces, which are only headers, so this doesn't link NGen::output.
# Whatever makes the managers does.
target_link_libraries(ngen_tasks
  PUBLIC
    NGen::core
    NGen::realizations_catchment
)
