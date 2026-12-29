#!/usr/bin/env bash
# Installs Intel oneAPI components in /opt/intel/oneapi, from Intel's apt repository. Run as root, on Ubuntu.
#
# Usage: install-oneapi.sh <component>...
#   cpp      C/C++ compilers (icx, icpx)
#   fortran  Fortran compiler (ifx)
#   mpi      Intel MPI, with its development files and the mpiicx, mpiicpx and mpiifx wrappers
set -euo pipefail

# The pinned oneAPI compiler release, and the Intel MPI release shipped with it, as the suffixes of the packages'
# names. apt installs the newest patch of each release. The 2024.2 Fortran package also depends on Intel MPI
# 2021.13's development package, so installing fortran includes it.
version=2024.2
mpi_version=2021.13

packages=()
for component in "$@"; do
    case "$component" in
        cpp) packages+=("intel-oneapi-compiler-dpcpp-cpp-$version") ;;
        fortran) packages+=("intel-oneapi-compiler-fortran-$version") ;;
        mpi) packages+=("intel-oneapi-mpi-devel-$mpi_version") ;;
        *) echo "$0: unknown oneAPI component '$component'" >&2; exit 2 ;;
    esac
done

keyring=/usr/share/keyrings/oneapi-archive-keyring.gpg
curl -fsSL https://apt.repos.intel.com/intel-gpg-keys/GPG-PUB-KEY-INTEL-SW-PRODUCTS.PUB \
    | gpg --dearmor > "$keyring"
echo "deb [signed-by=$keyring] https://apt.repos.intel.com/oneapi all main" \
    > /etc/apt/sources.list.d/oneAPI.list

export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends "${packages[@]}"

# Make sure that users other than root can read and use all of it
chmod -R a+rX /opt/intel/oneapi
