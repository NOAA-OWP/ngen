cmake_minimum_required(VERSION 3.12...3.26)

# NGen iso_c_fortran_bmi listfile shim
#
# Requires:
# - NGEN_WITH_BMI_FORTRAN=ON
#
# Output Targets:
# - `iso_c_bmi`

project(iso_c_fortran_bmi VERSION 1.0.0 LANGUAGES Fortran)

set(_source_dir "${CMAKE_CURRENT_LIST_DIR}")

add_library(iso_c_bmi SHARED)
file(GLOB _ISO_C_BMI_OBJECTS CONFIGURE_DEPENDS "${_source_dir}/src/*.f90")
get_target_property(_ISO_C_BMI_BINARY_DIR iso_c_bmi BINARY_DIR)
set_target_properties(iso_c_bmi
    PROPERTIES
        Fortran_MODULE_DIRECTORY "${_ISO_C_BMI_BINARY_DIR}/mod")

target_sources(iso_c_bmi PRIVATE ${_ISO_C_BMI_OBJECTS})
# Fortran flags are chosen by compiler ID. gfortran: preprocess the sources (-cpp) and lift the 132-character
# free-form line limit. Intel (ifx, or classic ifort): -fpp preprocesses, longer free-form lines are already
# accepted, and -traceback gives the runtime error backtraces that gfortran prints by default.
if(CMAKE_Fortran_COMPILER_ID MATCHES "^Intel(LLVM)?$")
    target_compile_options(iso_c_bmi PRIVATE -fpp -traceback)
else()
    target_compile_options(iso_c_bmi PRIVATE -cpp -ffree-line-length-none)
endif()
target_include_directories(iso_c_bmi INTERFACE "${_ISO_C_BMI_BINARY_DIR}/mod")

if(NGEN_WITH_OPENMP)
    if(CMAKE_Fortran_COMPILER_ID MATCHES "^Intel(LLVM)?$")
        target_compile_options(iso_c_bmi PRIVATE -qopenmp "SHELL:-assume recursion")
    else()
        target_compile_options(iso_c_bmi PRIVATE -fopenmp -frecursive)
    endif()
endif()

unset(_ISO_C_BMI_BINARY_DIR)
unset(_ISO_C_BMI_OBJECTS)

include(GNUInstallDirs)
install(TARGETS iso_c_bmi
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY ${CMAKE_Fortran_MODULE_DIRECTORY}
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
configure_file(iso_c_bmi.pc.in iso_c_bmi.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/iso_c_bmi.pc
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/pkgconfig)
