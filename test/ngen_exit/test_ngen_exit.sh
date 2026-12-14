#!/usr/bin/env bash
# Test how the ngen executable handles its command line and how it exits: exit codes, that errors
# are reported, and the shutdown order of BMI models, Python and MPI, after success and after failure.
# The wording of ngen's own messages is left to ngen.
#
# Usage: test_ngen_exit.sh [options] <path/to/ngen>
#
# Options:
#   --mpi                In an MPI build, also run the cases that use MPI: on 2 processes under the MPI
#                        launcher, and with Python atexit handlers that use mpi4py
#   --keep               Keep the working directory, with each case's log, even when all cases pass
#   -h, --help           Show this help
#
# Environment:
#   MPIRUN         MPI launcher, with --mpi (default: mpirun)
#   MPIRUN_ARGS    Extra launcher arguments (default for Open MPI: --oversubscribe)
#   NGEN_EXIT_TIMEOUT        Seconds before a case counts as hung (default: 120)
#
# The cases run depend on how ngen was built, which is read from the CMakeCache.txt next to the
# executable, or else from `ngen --info`:
# - Any build: usage, --info, missing arguments and unreadable inputs; with a model to run, features
#   of no known type in the hydrofabric.
# - Python builds: a Python BMI model (failbmi, in this directory) that succeeds, or fails in
#   initialize or update. These need the Python environment ngen was built for to be active, as for
#   running ngen, with the packages failbmi's base model needs, from
#   extern/test_bmi_py/requirements.txt. The script stops at the start if failbmi can't be imported.
# - Builds without Python: the C++ test BMI model, when <build dir>/test-libs/test_bmi_cpp has it.
# - MPI builds: the argument handling particular to MPI builds; with --mpi, also the cases above on 2
#   processes, with a partition config and with automatic partitioning. A failure on any of the
#   processes ends the whole run, without waiting on the others.
# - MPI and Python builds with --mpi and mpi4py installed: Python atexit handlers that use MPI, which
#   must not keep a failed run from ending.
#
# Output is TAP. The exit status is 0 when every case passes.

set -u

usage() {
    sed -n '2,/^$/{s/^# \{0,1\}//;p}' "$0"
}

run_mpi=0
keep=0
ngen=""
while [ $# -gt 0 ]; do
    case "$1" in
        --mpi) run_mpi=1 ;;
        --keep) keep=1 ;;
        -h|--help) usage; exit 0 ;;
        -*) echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
        *) ngen=$1 ;;
    esac
    shift
done
if [ -z "$ngen" ] || [ ! -x "$ngen" ]; then
    echo "No ngen executable given" >&2
    usage >&2
    exit 2
fi

script_dir=$(cd "$(dirname "$0")" && pwd)
src_dir=$(cd "$script_dir/../.." && pwd)
ngen=$(cd "$(dirname "$ngen")" && pwd)/$(basename "$ngen")
build_dir=$(dirname "$ngen")
case_timeout=${NGEN_EXIT_TIMEOUT:-120}
mpirun=${MPIRUN:-mpirun}

timeout_cmd=$(command -v timeout || command -v gtimeout || true)
if [ -z "$timeout_cmd" ]; then
    echo "Needs timeout (GNU coreutils) to detect hangs" >&2
    exit 2
fi

# A failed run should not leave a core file behind
ulimit -c 0

work_dir=$(mktemp -d "${TMPDIR:-/tmp}/ngen_exit.XXXXXX")
mkdir -p "$work_dir/logs" "$work_dir/out" "$work_dir/output_dir"

# --- Build features ---------------------------------------------------------

build_flag() {
    local name=$1 value=""
    if [ -f "$build_dir/CMakeCache.txt" ]; then
        value=$(sed -n "s/^$name:[A-Z]*=//p" "$build_dir/CMakeCache.txt" | head -n 1)
    else
        value=$("$ngen" --info 2>/dev/null | sed -n "s/^ *$name: //p" | head -n 1)
    fi
    case "$value" in
        ON|on|TRUE|true|1|YES|yes) echo 1 ;;
        *) echo 0 ;;
    esac
}

with_mpi=$(build_flag NGEN_WITH_MPI)
with_python=$(build_flag NGEN_WITH_PYTHON)
[ "$with_mpi" = 1 ] || run_mpi=0

python=$(command -v python3 || command -v python || true)
have_mpi4py=0
if [ "$run_mpi" = 1 ] && [ "$with_python" = 1 ] && [ -n "$python" ] \
        && "$python" -c 'import mpi4py' 2>/dev/null; then
    have_mpi4py=1
fi

cpp_lib=""
for lib in "$build_dir"/test-libs/test_bmi_cpp/libtestbmicppmodel.{so,dylib}; do
    [ -f "$lib" ] && cpp_lib=$lib && break
done

open_mpi=0
mpirun_args=()
if [ "$run_mpi" = 1 ]; then
    if ! command -v "$mpirun" > /dev/null; then
        echo "No MPI launcher '$mpirun' for --mpi; set MPIRUN" >&2
        exit 2
    fi
    if command -v ompi_info > /dev/null || "$mpirun" --version 2>&1 | grep -q 'Open MPI'; then
        open_mpi=1
    fi
    if [ -n "${MPIRUN_ARGS+set}" ]; then
        read -r -a mpirun_args <<< "$MPIRUN_ARGS"
    elif [ "$open_mpi" = 1 ]; then
        mpirun_args=(--oversubscribe)
    fi
fi

# --- Inputs ------------------------------------------------------------------

catchments=$src_dir/data/catchment_data.geojson
nexuses=$src_dir/data/nexus_data.geojson

# The Python model runs on all three catchments in data/, writing into the working directory
python_realization=$work_dir/failbmi_realization.json
cat > "$python_realization" <<EOF
{
  "global": {
    "formulations": [{
      "name": "bmi_python",
      "params": {
        "model_type_name": "failbmi",
        "python_type": "failbmi.FailBmi",
        "init_config": "$src_dir/test/data/bmi/test_bmi_python/test_bmi_python_config_0.yml",
        "main_output_variable": "OUTPUT_VAR_1",
        "variables_names_map": {"INPUT_VAR_1": "precip_rate", "INPUT_VAR_2": "precip_rate"},
        "uses_forcing_file": false
      }
    }],
    "forcing": {"file_pattern": ".*{{id}}.*.csv", "path": "$src_dir/data/forcing/"}
  },
  "time": {"start_time": "2015-12-01 00:00:00", "end_time": "2015-12-01 06:00:00", "output_interval": 3600},
  "output_root": "$work_dir/out/"
}
EOF

# The C++ model runs the example realization, which uses paths relative to the working directory
ln -s "$src_dir/data" "$work_dir/data"
ln -s "$build_dir/test-libs" "$work_dir/test-libs"
cpp_realization=data/example_realization_config.json
sed 's#\./test-libs/test_bmi_cpp/libtestbmicppmodel\.so#./test-libs/missing/libmissing.so#' \
    "$src_dir/$cpp_realization" > "$work_dir/missing_library_realization.json"

# A nexus file with a feature of no known type, which nothing refers to
unused_untyped_nexuses=$work_dir/nexus_unused_untyped.geojson
sed '/"id": "nex-26"/i\
{"type": "Feature", "id": "gage-1", "properties": {}, "geometry": {"type": "Point", "coordinates": [-80.72, 35.17]}},
' "$nexuses" > "$unused_untyped_nexuses"
# A hydrofabric in which cat-67 flows to a nexus whose id has no type
untyped_catchments=$work_dir/catchment_untyped.geojson
untyped_nexuses=$work_dir/nexus_untyped.geojson
sed 's/"nex-68"/"nex68"/' "$catchments" > "$untyped_catchments"
sed 's/"nex-68"/"nex68"/' "$nexuses" > "$untyped_nexuses"

partition2=$work_dir/partition2.json
cat > "$partition2" <<'EOF'
{"partitions":[
 {"id":0,"cat-ids":["cat-27"],"nex-ids":["nex-26"],"remote-connections":[]},
 {"id":1,"cat-ids":["cat-52","cat-67"],"nex-ids":["nex-34","nex-68"],"remote-connections":[]}
]}
EOF
partition3=$work_dir/partition3.json
cat > "$partition3" <<'EOF'
{"partitions":[
 {"id":0,"cat-ids":["cat-27"],"nex-ids":["nex-26"],"remote-connections":[]},
 {"id":1,"cat-ids":["cat-52"],"nex-ids":["nex-34"],"remote-connections":[]},
 {"id":2,"cat-ids":["cat-67"],"nex-ids":["nex-68"],"remote-connections":[]}
]}
EOF

export PYTHONPATH=$script_dir:$src_dir/extern${PYTHONPATH:+:$PYTHONPATH}

# Without the packages the Python model needs, every run that uses it would fail for that reason alone
if [ "$with_python" = 1 ]; then
    if [ -z "$python" ]; then
        echo "Bail out! Python build, but no python3 to check the Python environment with"
        rm -rf "$work_dir"
        exit 1
    fi
    if ! import_error=$("$python" -c 'import failbmi' 2>&1); then
        echo "Bail out! The Python test model (failbmi) can't be imported; install" \
             "$src_dir/extern/test_bmi_py/requirements.txt in the Python environment ngen uses"
        printf '%s\n' "$import_error" | tail -n 1 | sed 's/^/# /'
        rm -rf "$work_dir"
        exit 1
    fi
fi

# A numpy package that fails to import, to hide the real one when put first on PYTHONPATH
hidden_numpy_message="numpy is hidden by test_ngen_exit.sh"
mkdir -p "$work_dir/hide_numpy/numpy"
echo "raise ImportError('$hidden_numpy_message')" > "$work_dir/hide_numpy/numpy/__init__.py"
hide_numpy="PYTHONPATH=$work_dir/hide_numpy:$PYTHONPATH"

# --- Running cases -----------------------------------------------------------

case_number=0
failures=0
log=""
rc=0
problems=()
# Set by run when the case needs --mpi, which wasn't given
skipping=0

# run <name> <processes> [VAR=value ...] -- <ngen arguments ...>
# processes 0 runs ngen directly, otherwise under the MPI launcher. Sets log and rc.
run() {
    local name=$1 np=$2
    shift 2
    local env_vars=()
    while [ $# -gt 0 ] && [ "$1" != "--" ]; do
        env_vars+=("$1")
        shift
    done
    shift
    log=$work_dir/logs/$name.log
    problems=()
    skipping=0
    if [ "$np" != 0 ] && [ "$run_mpi" = 0 ]; then
        skipping=1
        rc=0
        return
    fi
    local limit=$case_timeout
    if [ "$np" = 0 ]; then
        # Exiting explicitly keeps the shell from reporting a case that ends in abort() as a job that aborted
        (cd "$work_dir" && env ${env_vars[@]+"${env_vars[@]}"} \
            "$timeout_cmd" "$limit" "$ngen" "$@"; exit $?) > "$log" 2>&1
    else
        local exports=()
        if [ "$open_mpi" = 1 ]; then
            local var
            for var in PYTHONPATH PATH ${VIRTUAL_ENV:+VIRTUAL_ENV} ${env_vars[@]+"${env_vars[@]%%=*}"}; do
                exports+=(-x "$var")
            done
        fi
        (cd "$work_dir" && env ${env_vars[@]+"${env_vars[@]}"} \
            "$timeout_cmd" "$limit" "$mpirun" -np "$np" ${mpirun_args[@]+"${mpirun_args[@]}"} \
            ${exports[@]+"${exports[@]}"} "$ngen" "$@"; exit $?) > "$log" 2>&1
    fi
    rc=$?
}

problem() { [ "$skipping" = 1 ] || problems+=("$1"); }

expect_exit() {
    [ "$rc" = "$1" ] || problem "exit status $rc, expected $1"
}

# A failed run must end, with a non-zero status of its own, rather than hang or be killed by a signal
expect_failure_exit() {
    if [ "$rc" = 124 ]; then
        problem "timed out (hung)"
    elif [ "$rc" = 0 ]; then
        problem "exit status 0, expected a failure"
    elif [ "$rc" -gt 128 ]; then
        problem "exit status $rc, from a signal, rather than a failure ngen reported"
    fi
}

count() { [ "$skipping" = 1 ] && return; grep -a -c -E -e "$1" "$log"; }

expect_count() {
    local n
    n=$(count "$1")
    [ "$n" = "$2" ] || problem "found '$1' $n times, expected $2"
}

expect_line() {
    [ "$skipping" = 1 ] && return
    grep -a -q -E -e "$1" "$log" || problem "no line matching '$1'"
}

# After a timeout, name each rank given that entered its atexit handler's MPI barrier and never left it
expect_no_atexit_mpi_hang() {
    [ "$skipping" = 1 ] && return
    [ "$rc" = 124 ] || return
    local rank
    for rank in "$@"; do
        if grep -a -q -E "atexit on rank $rank entering MPI barrier\$" "$log" \
            && ! grep -a -q -E "atexit on rank $rank finished MPI allreduce" "$log"; then
            problem "rank $rank hung in its atexit handler's MPI barrier after the failure"
        fi
    done
}

# On each rank given, every BMI model is finalized before the Python atexit handlers run
expect_finalize_before_atexit() {
    [ "$skipping" = 1 ] && return
    local rank last_finalize first_atexit
    for rank in "$@"; do
        last_finalize=$(grep -a -n -E "finalize called on rank $rank\$" "$log" | tail -n 1 | cut -d: -f1)
        first_atexit=$(grep -a -n -E "atexit handler ran on rank $rank\$" "$log" | head -n 1 | cut -d: -f1)
        if [ -z "$last_finalize" ] || [ -z "$first_atexit" ]; then
            problem "rank $rank: missing finalize or atexit report"
        elif [ "$last_finalize" -gt "$first_atexit" ]; then
            problem "rank $rank: a model was finalized after the atexit handlers ran"
        fi
    done
}

report() {
    local description=$1 status="ok"
    if [ "$skipping" = 1 ]; then
        skip "$description" "uses MPI; needs --mpi"
        return
    fi
    case_number=$((case_number + 1))
    [ ${#problems[@]} -gt 0 ] && status="not ok"
    echo "$status $case_number - $description"
    if [ ${#problems[@]} -gt 0 ]; then
        local p
        for p in "${problems[@]}"; do
            echo "#   $p"
        done
        echo "#   log: $log (exit status $rc)"
        failures=$((failures + 1))
        # The log's end, which usually says what went wrong, for where the log itself can't be read
        tail -n 20 "$log" | tr -d '\000' | sed 's/^/#   | /'
    fi
}

skip() {
    case_number=$((case_number + 1))
    echo "ok $case_number - $1 # SKIP $2"
}

echo "# ngen: $ngen"
echo "# MPI: $with_mpi (cases using MPI: $run_mpi), Python: $with_python, mpi4py: $have_mpi4py, C++ test model: ${cpp_lib:-none}"
echo "# working directory: $work_dir"

# --- Any build -------------------------------------------------------------------

run usage 0 --
expect_exit 0
expect_line '^Usage:'
report "no arguments prints usage and exits 0"

run info 0 -- --info
expect_exit 0
expect_line '^Build configuration summary:'
expect_line '^Runtime configuration summary:'
report "--info prints the configuration summaries and exits 0"

run too_few_args 0 -- a b c d
expect_failure_exit
report "fewer than five arguments fails"

run missing_input 0 -- "$work_dir/no_such_file.geojson" all "$nexuses" all "$src_dir/$cpp_realization"
expect_failure_exit
report "an unreadable input file fails"

# A realization this build can run
any_realization=""
if [ "$with_python" = 1 ]; then
    any_realization=$python_realization
elif [ -n "$cpp_lib" ]; then
    any_realization=$cpp_realization
fi
if [ -n "$any_realization" ]; then
    run unused_untyped_feature 0 -- "$catchments" all "$unused_untyped_nexuses" all "$any_realization"
    expect_exit 0
    report "a feature of no known type that nothing refers to doesn't fail the run"

    run untyped_destination 0 -- "$untyped_catchments" all "$untyped_nexuses" all "$any_realization"
    expect_failure_exit
    report "a catchment flowing to a feature of no type fails the run"
else
    skip "a feature of no known type that nothing refers to doesn't fail the run" "no model to run"
    skip "a catchment flowing to a feature of no type fails the run" "no model to run"
fi

if [ "$with_mpi" = 1 ]; then
    run serial_missing_partition 0 -- "$catchments" all "$nexuses" all "$src_dir/$cpp_realization" "$work_dir/no_such_partition.json"
    expect_failure_exit
    report "MPI build: an unreadable partition config fails, even on one process"
else
    if [ -n "$cpp_lib" ]; then
        run ignores_partition_arg 0 -- "$catchments" all "$nexuses" all "$cpp_realization" "$work_dir/no_such_partition.json"
        expect_exit 0
        expect_line '^Finished [0-9]+ timesteps'
        report "build without MPI: a partition config argument is ignored"
    else
        skip "build without MPI: a partition config argument is ignored" "no C++ test model"
    fi
fi

# --- C++ model (builds without Python) ---------------------------------------------

if [ "$with_python" = 0 ]; then
    if [ -n "$cpp_lib" ]; then
        run cpp_example 0 -- "$catchments" '' "$nexuses" '' "$cpp_realization"
        expect_exit 0
        expect_line '^Finished [0-9]+ timesteps'
        report "C++ model: the example realization runs and exits 0"

        run cpp_missing_library 0 -- "$catchments" '' "$nexuses" '' missing_library_realization.json
        expect_failure_exit
        report "C++ model: an unloadable BMI library ends the run with a failure"

        if [ "$with_mpi" = 1 ]; then
            run cpp_mpi2_partition 2 -- "$catchments" all "$nexuses" all "$cpp_realization" "$partition2"
            expect_exit 0
            expect_line '^Finished [0-9]+ timesteps'
            report "C++ model, 2 processes: runs with a partition config"

            run cpp_mpi2_auto 2 -- "$catchments" all "$nexuses" all "$cpp_realization"
            expect_exit 0
            expect_line '^Finished [0-9]+ timesteps'
            report "C++ model, 2 processes: runs with automatic partitioning"

            run cpp_mpi2_missing_library 2 -- "$catchments" all "$nexuses" all missing_library_realization.json "$partition2"
            expect_failure_exit
            report "C++ model, 2 processes: an unloadable BMI library ends the run with a failure"
        fi
    else
        skip "C++ model cases" "no C++ test model in $build_dir/test-libs"
    fi
fi

# --- Python model ------------------------------------------------------------------

if [ "$with_python" = 1 ]; then
    run py_ok 0 -- "$catchments" all "$nexuses" all "$python_realization"
    expect_exit 0
    expect_line '^Finished [0-9]+ timesteps'
    expect_count 'finalize called on rank 0$' 3
    expect_count 'atexit handler ran on rank 0$' 1
    expect_finalize_before_atexit 0
    report "Python model: a run finalizes every model, then runs the atexit handlers, and exits 0"

    run py_subset_one 0 -- "$catchments" cat-27 "$nexuses" all "$python_realization"
    expect_exit 0
    expect_count 'finalize called' 1
    report "a one-catchment subset runs one catchment"

    run py_subset_two 0 -- "$catchments" cat-27,cat-52 "$nexuses" all "$python_realization"
    expect_exit 0
    expect_count 'finalize called' 2
    report "a two-catchment subset runs two catchments"

    run py_subset_empty 0 -- "$catchments" '' "$nexuses" '' "$python_realization"
    expect_exit 0
    expect_count 'finalize called' 3
    report "empty subsets run every catchment"

    run py_init_failure 0 FAILBMI_WHERE=init -- "$catchments" all "$nexuses" all "$python_realization"
    expect_failure_exit
    expect_line 'failbmi: deliberate failure in initialize'
    expect_count 'atexit handler ran on rank 0$' 1
    report "Python model: a failure in initialize runs the atexit handlers and ends the run with a failure"

    run py_update_failure 0 FAILBMI_WHERE=update FAILBMI_STEP=3 -- "$catchments" all "$nexuses" all "$python_realization"
    expect_failure_exit
    expect_line 'failbmi: deliberate failure in update 3'
    expect_count 'finalize called on rank 0$' 3
    expect_finalize_before_atexit 0
    report "Python model: a failure in update finalizes every model, runs the atexit handlers, and ends the run with a failure"

    # Where InterpreterUtil puts the virtual environment ahead of PYTHONPATH (macOS), the stub can't hide numpy
    run info_without_numpy 0 "$hide_numpy" -- --info
    if grep -a -q "$hidden_numpy_message" "$log"; then
        expect_exit 0
        expect_line '^Runtime configuration summary:'
        report "--info without numpy reports the error, along with the rest of the summary, and exits 0"

        run usage_without_numpy 0 "$hide_numpy" --
        expect_exit 0
        expect_line '^Usage:'
        report "usage without numpy exits 0"

        run py_without_numpy 0 "$hide_numpy" -- "$catchments" all "$nexuses" all "$python_realization"
        expect_failure_exit
        expect_line "$hidden_numpy_message"
        report "a run without numpy reports the error and fails"
    else
        skip "cases without numpy" "a stub numpy package earlier on PYTHONPATH did not hide numpy"
    fi
fi

# --- MPI argument handling ----------------------------------------------------------

if [ "$with_mpi" = 1 ]; then
    if [ "$with_python" = 1 ]; then
        realization=$python_realization
    else
        realization=$cpp_realization
    fi
    if [ "$with_python" = 1 ] || [ -n "$cpp_lib" ]; then
        run mpi2_partition_count 2 -- "$catchments" all "$nexuses" all "$realization" "$partition3"
        expect_failure_exit
        report "2 processes: a partition config for 3 processes fails"

        run mpi2_missing_partition 2 -- "$catchments" all "$nexuses" all "$realization" "$work_dir/no_such_partition.json"
        expect_failure_exit
        report "2 processes: an unreadable partition config fails"

        run mpi2_empty_partition 2 -- "$catchments" all "$nexuses" all "$realization" ''
        expect_failure_exit
        report "2 processes: an empty partition config argument fails"

        run mpi2_unexpected_arg 2 -- "$catchments" all "$nexuses" all "$realization" "$partition2" bogus
        expect_failure_exit
        report "2 processes: an unexpected eighth argument fails"

        run mpi2_subdivided_flag 2 -- "$catchments" all "$nexuses" all "$realization" "$partition2" --subdivided-hydrofabric
        expect_exit 0
        expect_line '^Finished [0-9]+ timesteps'
        report "2 processes: --subdivided-hydrofabric is ignored"

        run serial_unexpected_arg 0 -- "$catchments" all "$nexuses" all "$realization" "$partition2" bogus
        expect_exit 0
        expect_line '^Finished [0-9]+ timesteps'
        report "1 process: an unexpected eighth argument is ignored"
    else
        skip "MPI argument handling" "no model to run"
    fi
fi

# --- Python model under MPI -----------------------------------------------------------

if [ "$with_mpi" = 1 ] && [ "$with_python" = 1 ]; then
    run mpi2_py_partition 2 -- "$catchments" all "$nexuses" all "$python_realization" "$partition2"
    expect_exit 0
    expect_count 'finalize called on rank 0$' 1
    expect_count 'finalize called on rank 1$' 2
    expect_finalize_before_atexit 0 1
    report "Python model, 2 processes: runs with a partition config, finalizing models before atexit on each rank"

    run mpi2_py_auto 2 -- "$catchments" all "$nexuses" all "$python_realization"
    expect_exit 0
    expect_count 'finalize called' 3
    expect_finalize_before_atexit 0 1
    report "Python model, 2 processes: runs with automatic partitioning"

    run mpi2_py_explicit_auto 2 -- "$catchments" all "$nexuses" all "$python_realization" --auto-partition
    expect_exit 0
    expect_count 'finalize called' 3
    report "Python model, 2 processes: runs given --auto-partition"

    run mpi2_py_auto_subset 2 -- "$catchments" cat-27,cat-52 "$nexuses" nex-26 "$python_realization"
    expect_exit 0
    expect_count 'finalize called' 2
    report "Python model, 2 processes: automatic partitioning uses the catchment subset and ignores the nexus subset"

    run mpi2_py_partition_subset 2 -- "$catchments" cat-27 "$nexuses" all "$python_realization" "$partition2"
    expect_exit 0
    expect_count 'finalize called' 3
    report "Python model, 2 processes: a partition config overrides the catchment subset"

    # With more than one process, a failure ends the whole job at once, without finalizing the models or
    # running the atexit handlers, which might wait on the other processes
    run mpi2_py_init_failure_all 2 FAILBMI_WHERE=init -- "$catchments" all "$nexuses" all "$python_realization" "$partition2"
    expect_failure_exit
    expect_line 'failbmi: deliberate failure in initialize on rank [01]'
    report "Python model, 2 processes: a failure in initialize on every rank ends the run with a failure"

    run mpi2_py_init_failure_rank1 2 FAILBMI_WHERE=init FAILBMI_RANK=1 -- "$catchments" all "$nexuses" all "$python_realization" "$partition2"
    expect_failure_exit
    expect_line 'failbmi: deliberate failure in initialize on rank 1'
    report "Python model, 2 processes: a failure in initialize on rank 1 ends the run with a failure"

    run mpi2_py_update_failure_rank1 2 FAILBMI_WHERE=update FAILBMI_RANK=1 FAILBMI_STEP=3 -- "$catchments" all "$nexuses" all "$python_realization" "$partition2"
    expect_failure_exit
    expect_line 'failbmi: deliberate failure in update 3 on rank 1'
    report "Python model, 2 processes: a failure in update on rank 1 ends the run with a failure"

    run mpi2_py_update_failure_rank0 2 FAILBMI_WHERE=update FAILBMI_RANK=0 FAILBMI_STEP=3 -- "$catchments" all "$nexuses" all "$python_realization" "$partition2"
    expect_failure_exit
    expect_line 'failbmi: deliberate failure in update 3 on rank 0'
    report "Python model, 2 processes: a failure in update on rank 0 ends the run with a failure"

    if [ "$have_mpi4py" = 1 ]; then
        run mpi2_py_atexit_mpi 2 FAILBMI_ATEXIT_MPI=1 -- "$catchments" all "$nexuses" all "$python_realization" "$partition2"
        expect_exit 0
        expect_count 'finished MPI allreduce over 2 ranks; MPI finalized=False' 2
        report "Python model, 2 processes: atexit handlers can use MPI before MPI_Finalize"

        run serial_py_atexit_mpi 0 FAILBMI_ATEXIT_MPI=1 -- "$catchments" all "$nexuses" all "$python_realization"
        expect_exit 0
        expect_count 'finished MPI allreduce over 1 ranks; MPI finalized=False' 1
        report "Python model, 1 process: atexit handlers can use MPI before MPI_Finalize"

        # The atexit handler's MPI barrier would wait forever on a process that's elsewhere
        run mpi2_py_atexit_mpi_init_failure_all 2 FAILBMI_ATEXIT_MPI=1 FAILBMI_WHERE=init -- "$catchments" all "$nexuses" all "$python_realization" "$partition2"
        expect_failure_exit
        expect_line 'failbmi: deliberate failure in initialize on rank [01]'
        expect_no_atexit_mpi_hang 0 1
        report "Python model, 2 processes: with atexit handlers using MPI, a failure in initialize on every rank ends the run with a failure"

        run mpi2_py_atexit_mpi_init_failure_rank1 2 FAILBMI_ATEXIT_MPI=1 FAILBMI_WHERE=init FAILBMI_RANK=1 -- "$catchments" all "$nexuses" all "$python_realization" "$partition2"
        expect_failure_exit
        expect_line 'failbmi: deliberate failure in initialize on rank 1'
        expect_no_atexit_mpi_hang 1
        report "Python model, 2 processes: with atexit handlers using MPI, a failure in initialize on rank 1 ends the run with a failure"

        run mpi2_py_atexit_mpi_update_failure_rank1 2 FAILBMI_ATEXIT_MPI=1 FAILBMI_WHERE=update FAILBMI_RANK=1 FAILBMI_STEP=3 -- "$catchments" all "$nexuses" all "$python_realization" "$partition2"
        expect_failure_exit
        expect_line 'failbmi: deliberate failure in update 3 on rank 1'
        expect_no_atexit_mpi_hang 1
        report "Python model, 2 processes: with atexit handlers using MPI, a failure in update on rank 1 ends the run with a failure"

        run mpi2_py_atexit_mpi_update_failure_rank0 2 FAILBMI_ATEXIT_MPI=1 FAILBMI_WHERE=update FAILBMI_RANK=0 FAILBMI_STEP=3 -- "$catchments" all "$nexuses" all "$python_realization" "$partition2"
        expect_failure_exit
        expect_line 'failbmi: deliberate failure in update 3 on rank 0'
        expect_no_atexit_mpi_hang 0
        report "Python model, 2 processes: with atexit handlers using MPI, a failure in update on rank 0 ends the run with a failure"
    elif [ "$run_mpi" = 0 ]; then
        skip "atexit handlers using MPI" "uses MPI; needs --mpi"
    else
        skip "atexit handlers using MPI" "mpi4py is not installed"
    fi
fi

echo "1..$case_number"

if [ "$failures" -gt 0 ] || [ "$keep" = 1 ]; then
    echo "# $failures failed; logs kept in $work_dir"
else
    rm -rf "$work_dir"
fi
[ "$failures" -eq 0 ]
