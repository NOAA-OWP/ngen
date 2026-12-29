#!/usr/bin/env bash
# Checks that the CI image (docker/ci.dockerfile) has what ngen's CI needs, by building ngen in it with one
# compiler and the options of the build_mpi_all job, plus routing, and then running that job's tests.
#
# Usage, from an ngen checkout with its submodules:
#   docker run --rm --shm-size=1g --volume "$PWD:/ngen" --workdir /ngen \
#     --user "$(id -u):$(id -g)" --env HOME=/tmp <image> docker/ci-image-check.sh gcc|clang|intel
# The --user and --env options are for a checkout that belongs to another user ID than the image's default user's.
# .github/workflows/ci_image.yml leaves them out, so as to check that user too.
set -euo pipefail

compiler=${1:-}
src=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

cmake_args=()
case "$compiler" in
    gcc)
        # t-route's Fortran uses the netcdf module, which must come from this same gfortran
        printf 'program check\n  use netcdf\n  print *, nf90_inq_libvers()\nend program\n' > "$work/check.f90"
        # shellcheck disable=SC2046 # separate flags
        gfortran -I"$(nf-config --includedir)" "$work/check.f90" -o "$work/check" $(nf-config --flibs)
        "$work/check"
        # For the documentation workflow
        doxygen --version
        dot -V
        ;;
    clang)
        export CC=clang CXX=clang++
        ;;
    intel)
        # setvars.sh isn't written for errexit or nounset, and its status also reflects optional components
        set +eu
        # shellcheck disable=SC1091
        source /opt/intel/oneapi/setvars.sh --force
        set -eu
        export CC=icx CXX=icpx FC=ifx
        # As .github/actions/setup-oneapi sets them
        export I_MPI_CC=icx I_MPI_CXX=icpx I_MPI_FC=ifx I_MPI_F90=ifx I_MPI_F77=ifx I_MPI_FABRICS=shm
        cmake_args+=("-DMPI_CXX_COMPILER=$(command -v mpiicpx)")
        ;;
    *)
        echo "Usage: $0 gcc|clang|intel" >&2
        exit 2
        ;;
esac

echo "pandas<3" > "$work/constraints.txt" # as in .github/actions/ngen-build
export PIP_CONSTRAINT="$work/constraints.txt"
python3 -m venv "$work/venv"
# shellcheck disable=SC1091
source "$work/venv/bin/activate"
pip install --quiet 'numpy~=2.0' -r "$src/test/ngen_exit/requirements.txt"

export ASAN_OPTIONS=detect_leaks=false
export CFLAGS="-fsanitize=address -g -fno-omit-frame-pointer -O1"
export CXXFLAGS="$CFLAGS"
cmake -S "$src" -B "$work/build" \
    -DNGEN_WITH_BMI_C:BOOL=ON \
    -DNGEN_WITH_BMI_FORTRAN:BOOL=ON \
    -DNGEN_WITH_PYTHON:BOOL=ON \
    -DNGEN_WITH_ROUTING:BOOL=ON \
    -DNGEN_WITH_UDUNITS:BOOL=ON \
    -DNGEN_WITH_NETCDF:BOOL=ON \
    -DNGEN_WITH_SQLITE:BOOL=ON \
    -DNGEN_WITH_MPI:BOOL=ON \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    "${cmake_args[@]}"
cmake --build "$work/build" --target ngen --parallel "$(nproc)"
"$src/test/ngen_exit/test_ngen_exit.sh" --mpi "$work/build/ngen"
