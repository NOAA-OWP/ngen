# The image for ngen's CI: everything the Linux jobs in .github/workflows install or otherwise expect of
# GitHub's ubuntu-24.04 runner. It holds dependencies only, not ngen itself. .github/workflows/ci_image.yml
# builds it, checks it with docker/ci-image-check.sh, and publishes it to the GitHub container registry.
#
# To build it locally (x86-64 only, as is Intel oneAPI), with the versions pinned in
# .github/actions/setup-oneapi/action.yaml:
#
#   docker build --file docker/ci.dockerfile --tag ngen-ci \
#     --build-arg ONEAPI_VERSION=<version> --build-arg ONEAPI_MPI_VERSION=<mpi-version> docker

# The same release as the runners the jobs use
FROM ubuntu:24.04

# For the installs below
ENV DEBIAN_FRONTEND=noninteractive

# In order: tools for the workflows and actions, and for oneAPI's setvars.sh; compilers and build tools (clang needs
# libclang-rt-dev for AddressSanitizer); MPI; ngen's and t-route's libraries (libgdal-dev is for t-route's fiona,
# where pip has no prebuilt wheel of it); Python; documentation.
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        ca-certificates curl gnupg git file procps bzip2 xz-utils zstd unzip \
        build-essential gfortran clang libclang-rt-dev cmake pkg-config \
        libopenmpi-dev openmpi-bin openmpi-common \
        libnetcdf-dev libnetcdff-dev libnetcdf-c++4-1 libnetcdf-c++4-dev \
        libudunits2-dev libsqlite3-dev libgdal-dev \
        python3 python3-dev python3-pip python3-venv \
        doxygen graphviz \
    && rm -rf /var/lib/apt/lists/*

# Intel oneAPI: icx, icpx, ifx and Intel MPI, as .github/actions/setup-oneapi installs them. No defaults for the
# versions, because that action pins them. The oneAPI environment is deliberately not set here: it would put
# Intel MPI ahead of Open MPI for gcc and clang builds. Source /opt/intel/oneapi/setvars.sh to use it.
#
# Intel's package index can have several blank lines between entries, which this release's apt fails to parse
# ("Encountered a section with no Package: header"). So let apt download the index and verify its signature,
# ignore the parse error, and squeeze the blank lines. If the download or the signature is bad, there is no index
# for sed to edit, and the build stops. The repository is removed afterwards, so that apt works in the image.
ARG ONEAPI_VERSION
ARG ONEAPI_MPI_VERSION
RUN : "${ONEAPI_VERSION:?set it with --build-arg}" "${ONEAPI_MPI_VERSION:?set it with --build-arg}" \
    && keyring=/usr/share/keyrings/oneapi-archive-keyring.gpg \
    && list=/etc/apt/sources.list.d/oneAPI.list \
    && apt-get update \
    && curl -fsSL -o /tmp/oneapi.pub \
        https://apt.repos.intel.com/intel-gpg-keys/GPG-PUB-KEY-INTEL-SW-PRODUCTS.PUB \
    && gpg --dearmor --output "$keyring" /tmp/oneapi.pub \
    && echo "deb [signed-by=$keyring] https://apt.repos.intel.com/oneapi all main" \
        > "$list" \
    && { apt-get update \
            -o Dir::Etc::sourcelist="$list" -o Dir::Etc::sourceparts=- -o APT::Get::List-Cleanup=false \
            -o Acquire::GzipIndexes=false \
        || true; } \
    && sed -i '/^$/N;/^\n$/D' /var/lib/apt/lists/apt.repos.intel.com_*_Packages \
    && apt-get install -y --no-install-recommends \
        "intel-oneapi-compiler-dpcpp-cpp-$ONEAPI_VERSION" \
        "intel-oneapi-compiler-fortran-$ONEAPI_VERSION" \
        "intel-oneapi-mpi-devel-$ONEAPI_MPI_VERSION" \
    && chmod -R a+rX /opt/intel \
    && rm -rf "$list" /tmp/oneapi.pub /root/.gnupg /var/lib/apt/lists/*

# Boost, headers only, which is all that ngen uses
ARG BOOST_VERSION=1.86.0
ARG BOOST_SHA256=1bed88e40401b2cb7a1f76d4bab499e352fa4d0c5f31c0dbae64e24d34d7513b
RUN name="boost_$(echo "$BOOST_VERSION" | tr . _)" \
    && curl -fsSL -o /tmp/boost.tar.bz2 \
        "https://archives.boost.io/release/$BOOST_VERSION/source/$name.tar.bz2" \
    && echo "$BOOST_SHA256  /tmp/boost.tar.bz2" | sha256sum --check \
    && mkdir /opt/boost \
    && tar -xjf /tmp/boost.tar.bz2 --no-same-owner --no-same-permissions --strip-components=1 -C /opt/boost "$name/boost" \
    && rm /tmp/boost.tar.bz2
ENV BOOST_ROOT=/opt/boost

# Jobs run as this user, without root access. GitHub mounts the checkout, the home directory and its own files into
# the container from the runner, where they belong to the user with this ID, so another user couldn't write to them.
RUN useradd --uid 1001 --create-home --shell /bin/bash runner
USER runner

CMD ["/bin/bash"]
