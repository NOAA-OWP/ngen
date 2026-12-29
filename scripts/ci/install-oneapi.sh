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
export DEBIAN_FRONTEND=noninteractive
apt-get update

# Intel's package index can have several blank lines between entries, which Ubuntu 24.04's apt fails to parse
# ("Encountered a section with no Package: header"). So let apt download the index and verify its signature,
# ignore the parse error, and squeeze the blank lines. If the download or the signature is bad, there is no index
# for sed to edit, and the script stops. Remove the repository afterwards, so that apt keeps working.
list=/etc/apt/sources.list.d/oneAPI.list
echo "deb [signed-by=$keyring] https://apt.repos.intel.com/oneapi all main" > "$list"
apt-get update -o Dir::Etc::sourcelist="$list" -o Dir::Etc::sourceparts=- -o APT::Get::List-Cleanup=false \
    -o Acquire::GzipIndexes=false || true
sed -i '/^$/N;/^\n$/D' /var/lib/apt/lists/apt.repos.intel.com_*_Packages
apt-get install -y --no-install-recommends "${packages[@]}"
rm "$list"

# Make sure that users other than root can read and use all of it
chmod -R a+rX /opt/intel/oneapi
