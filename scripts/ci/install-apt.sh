#!/usr/bin/env bash
# Installs groups of Ubuntu packages that ngen's CI needs. Run as root.
#
# Usage: install-apt.sh <group>...
set -euo pipefail

packages=()
for group in "$@"; do
    case "$group" in
        build) packages+=(build-essential cmake ninja-build) ;;
        openmpi) packages+=(libopenmpi-dev openmpi-bin openmpi-common) ;;
        netcdf) packages+=(libnetcdf-dev libnetcdff-dev libnetcdf-c++4-1 libnetcdf-c++4-dev) ;;
        udunits) packages+=(libudunits2-dev) ;;
        *) echo "$0: unknown package group '$group'" >&2; exit 2 ;;
    esac
done

export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends "${packages[@]}"
