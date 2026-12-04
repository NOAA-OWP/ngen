# Installation instructions

At present, there is no supported standard installation process.

---

## Building and running with docker:

The quickest way to build and run NGEN is to follow what we do for our [model run testing](./docker/CENTOS_NGEN_RUN.dockerfile):

First we make a new directory:
`mkdir ngen && cd ngen`

Then clone the github repository:
`git clone https://github.com/NOAA-OWP/ngen.git`

Then we can build with docker:
`docker build . --file ./docker/CENTOS_NGEN_RUN.dockerfile --tag localbuild/ngen:latest`

## Building manually:

**Install the Linux required packages (package names shown for Rocky Linux 8.10):**

```sh
yum install tar git gcc-c++ gcc make cmake python3.12 python3.12-devel python3.12-numpy bzip2 udunits2-devel texinfo
```

**Clone the NGen repository:**

```sh
git clone https://github.com/NOAA-OWP/ngen
cd ngen
```

**Download the Boost Libraries:**

```shell
curl -L -o boost_1_86_0.tar.bz2 https://sourceforge.net/projects/boost/files/boost/1.86.0/boost_1_86_0.tar.bz2/download \
    && tar -xjf boost_1_86_0.tar.bz2 \
    && rm boost_1_86_0.tar.bz2
```

**Set the ENV for Boost and C compiler:**

```shell
set BOOST_ROOT="/boost_1_86_0"
set CXX=/usr/bin/g++
```

**Get the git submodules:**

```shell
git submodule update --init --recursive -- test/googletest 
git submodule update --init --recursive -- extern/pybind11
```

**Configure NGen using cmake:**

In addition to normal CMake options, the following `ngen` configuration options are available:

Option                | Description
--------------------- | -----------
NGEN_WITH_NETCDF      | Include NetCDF support
NGEN_WITH_PARALLEL_NETCDF | Use HDF5-parallel I/O for per-formulation nexus output (requires `NGEN_WITH_NETCDF` and a NetCDF library built with parallel I/O); without this, MPI builds gather per-timestep nexus data to rank 0 for serial writing
NGEN_WITH_SQLITE3     | Include SQLite3 support (GeoPackage support)
NGEN_WITH_UDUNITS     | Include UDUNITS support
NGEN_WITH_MPI         | Include MPI (Parallel Execuation) support
NGEN_WITH_BMI_FORTRAN | Include Fortran BMI support
NGEN_WITH_BMI_C       | Include C BMI support
NGEN_WITH_PYTHON      | Include Python support
NGEN_WITH_ROUTING     | Include `t-route` integration
NGEN_WITH_TESTS       | Include unit and integration tests
NGEN_QUIET            | Include suppressing unwanted message output

> These can be included by adding `-D{Option:BOOL}=[ON/OFF]` to the following CMake command.

> **Note**: if `-DNGEN_WITH_PYTHON:BOOL=ON`, and you are using an *activated* virtual environment, then CMake will bind its Python configuration to your virtual environment. This means, when you run the `ngen` executable, your virtual environment must be activated.

The following CMake command will configure the build:

```shell
cmake -DCMAKE_CXX_COMPILER=/usr/bin/g++ \
      -DBOOST_ROOT=boost_1_86_0 \
      -B /build \
      -S .
```

**Build NGen using cmake:**

```shell
cmake --build build --target ngen
```

If you want to build with multiple jobs (in parallel), then you can run the following instead:

```shell
# replace 2 with number of jobs
cmake --build build --target ngen -- -j 2
```

**Running the Model:**

The example realization configuration uses the testing BMI C++ module, which is built under `build/test-libs/` when `NGEN_WITH_TESTS` is enabled. Its paths are relative to the build directory, where the `data` directory is symlinked, so run it from there:

```shell
cmake --build build --target testbmicppmodel
cd build
./ngen data/catchment_data.geojson all data/nexus_data.geojson all data/example_realization_config.json
```

---

**Further information on each step:**

Make sure all necessary [dependencies](doc/DEPENDENCIES.md) are installed, and then [build the main ngen target with CMake](doc/BUILDS_AND_CMAKE.md).  Then run the executable, as described [here for basic use](README.md#usage) or [here for distributed execution](doc/DISTRIBUTED_PROCESSING.md#examples). A step by step [instruction](https://github.com/NOAA-OWP/ngen/wiki/NGen-Tutorial) and install with more [options](https://github.com/NOAA-OWP/ngen/wiki/Building) are also provided on our wiki page.
