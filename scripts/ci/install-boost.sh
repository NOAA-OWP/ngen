#!/usr/bin/env bash
# Installs Boost's headers, which are all of Boost that ngen uses, for use as BOOST_ROOT. Works on Linux and macOS.
#
# Usage: install-boost.sh <directory>
set -euo pipefail

version=1.86.0
sha256=1bed88e40401b2cb7a1f76d4bab499e352fa4d0c5f31c0dbae64e24d34d7513b

directory=${1:?no directory given}
name=boost_${version//./_}
archive=$(mktemp)
trap 'rm -f "$archive"' EXIT

curl -fsSL -o "$archive" "https://archives.boost.io/release/$version/source/$name.tar.bz2"
echo "$sha256  $archive" | shasum -a 256 -c
mkdir -p "$directory"
tar -xjf "$archive" --no-same-owner --no-same-permissions --strip-components=1 -C "$directory" "$name/boost"
