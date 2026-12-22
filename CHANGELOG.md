All notable changes to this project will be documented in this file.
We follow the [Semantic Versioning 2.0.0](http://semver.org/) format.


## x.y.z - YYYY-MM-DD

### Added

- An `output` configuration block for realization configs: `root`, per-domain (`catchment`/`nexus`) `enable`/`format`/`grouping`/`rank_subdir`, and a global value `precision`. See [Realization Configuration](doc/REALIZATION_CONFIGURATION.md#output).
- Catchment output routed through a pluggable output manager (CSV backend), with an optional `grouping: per_formulation` that aggregates a formulation's catchments into one file with a leading `catchment_id` column (columns uniform per file by construction).
- Per-domain `rank_subdir` option placing each MPI rank's CSV output under a `rank_<N>/` subdirectory (applied automatically for `per_formulation` under MPI).
- NetCDF catchment output, for `output.catchment.format: netcdf`. Each layer's catchments are written to one file, shared by every MPI rank, holding a configured list of variables in the units given for them. For a variable that holds an array, `array_element` selects which of its elements to write. See [Realization Configuration](doc/REALIZATION_CONFIGURATION.md#catchment-netcdf-output).
- `outputConfigGenerator`, which writes an `output` block for NetCDF catchment output listing every variable that a realization's formulations can provide.
- Initial hydrofabric v4.0 support, alongside the existing v2.2 and v4.0beta1 schemas.
- A `HydrofabricReader` abstraction covering both supported hydrofabric formats, with GeoJSON and GeoPackage implementations selected by `make_hydrofabric_reader()`. Both drivers now obtain their catchment and nexus features through it instead of dispatching on the file extension themselves.
- Automatic partitioning under MPI. Given no partition config path, or `--auto-partition` in its place, `ngen` partitions the hydrofabric itself during initialization: rank 0 reads which nexus each divide drains to, assigns each nexus and every catchment that drains to it to one rank, balancing the ranks' loads, and sends each rank its part. No partition file or separate partitioning step is needed. See [Distributed Processing](doc/DISTRIBUTED_PROCESSING.md#automatic-partitioning).
- An optional `auxiliary_hydrofabric_attributes` realization config key, declaring GeoPackage attribute tables whose columns are joined onto the catchments at startup so `model_params` can read them like divides-layer properties. See [Realization Configuration](doc/REALIZATION_CONFIGURATION.md#auxiliary_hydrofabric_attributes).

### Changed

- `partitionGenerator` partitions as automatic partitioning does, by nexus, writing partitions with no remote connections. Its nexus subset argument is ignored.
- A GeoPackage with no `nexus` layer is no longer read as a hydrofabric. It was previously treated as v2.2 and read anyway; it is now reported as not a hydrofabric. Reading such a file as a plain GeoPackage of arbitrary layers is still supported, through `ngen::geopackage::GeoPackageReader`, which carries no hydrofabric knowledge at all.
- Catchment and nexus data paths must name the same format. Passing a GeoPackage for one and a GeoJSON file for the other is now an error rather than being honored per path.
- Hydrofabric data files are recognized by their contents rather than their file names. A GeoPackage is identified by the SQLite header it begins with, so it is read as one whatever it is called, and anything else is read as GeoJSON. The previous test required a name ending in a lowercase `gpkg`, which missed `.GPKG`, matched unrelated names ending in those letters, and — because loading a subdivided hydrofabric under MPI appends a rank suffix to both data paths — missed every GeoPackage in that mode.
- The `INFO: hydrofabric detected: ...` line now reports for either format and fires exactly once per run. GeoJSON hydrofabrics previously reported nothing, and a single-file GeoPackage hydrofabric reported twice, once per file opened.
- Python 3.12 is the minimum Python version for builds with Python enabled (`NGEN_WITH_PYTHON`), up from 3.6.8, matching what CI tests. Configuring with an older Python now fails.
- Progress is reported at every 100th time step of each layer, along with the time being simulated. This replaces separate messages at every 100th output interval and every 1000th time step.
- A layer's output for a time step is written once all of its catchments have run it, rather than as each one does, so a simulation that fails partway through a time step leaves no output from it.
- Mass balance checks and saves of model states are done once all of a layer's catchments have run a time step, rather than as each one does, with all of the checks coming before any of the saves.

### Changed

- Models referenced as git submodules under extern/ are now built in the CMake binary tree under extern-libs/, not in the source tree as cmake_build/ directories under their respective source roots

### Deprecated

- Top-level realization config keys `output_root`, `disable_catchment_output`, and `per_formulation_nexus_files`, superseded by the `output` block (still honored when no `output` block is present).

### Removed

- The `output_precision` formulation parameter in realization configs. It has had no effect since catchment output moved to the output manager; text precision is the `output` block's `precision` value.
- Support for remote nexus connections between MPI ranks. Each partition must now hold every catchment that drains to each of its nexuses, as automatic partitioning ensures, so ranks no longer exchange flows during a simulation. A partition config whose partitions list remote connections is rejected.
- Support for subdivided hydrofabrics: the generation and distribution of per-rank hydrofabric files, and the optional `dmod.subsetservice` dependency it used. Each rank reads only its partition's features from a GeoPackage hydrofabric. The `--subdivided-hydrofabric` flag is still accepted, but ignored with a warning.

### Fixed

- Layers whose time steps differ from the output interval, or from each other, now run every one of their time steps. Some steps at the end of a simulation could previously be missed, and a layer whose time step didn't divide the length of the simulation failed once it reached the end.
- Layers whose catchments flow to nexuses must now have the same time step as the surface layer, which is checked before a simulation starts. With a different one, nexuses previously passed on flows from the wrong time and lost others, or made the simulation fail partway through. Layers whose catchments don't flow to a nexus can still have any time step.
- A layer can now have several catchments that don't flow to a nexus. That previously failed at startup.
- A layer configured with ID 0 is now run once per time step. It was previously run, and its output written, twice.
- Domain layers now have their mass balance checked and their states saved, as configured. Previously only catchments did, so a simulation with a domain layer couldn't be restored from its saved states.
- NetCDF nexus output now works with an output interval other than the surface layer's time step. Previously, a longer one made the simulation fail partway through, and a shorter one left the end of the file unfilled.
- Under MPI, a process with no nexuses in its partition no longer reads all of them, and writes to the other processes' nexus output files.
- With `NGEN_WITH_ROUTING_TROUTE_BMI`, t-route is now given the nexus flows from each of the surface layer's time steps. They were previously added up over each output interval, so when that was longer than the time step, t-route was given several times the actual flows.

- Hydrofabric schema detection now reads each layer's columns from the file that holds it. A v4.0 hydrofabric split across a catchment file and a nexus file was previously detected as v4.0beta1, because `divides.flowpath_toid` -- the column that separates the two -- is absent from the nexus file; its divides were then joined through a `flowpaths` table that need not be there, leaving them with no downstream reference.

- `TestBmiCpp::read_init_config` (test_bmi_cpp) now reads its config with `std::getline` instead of `fgets`/`strsep`, so a config line with no `=` no longer passes a null pointer to `strtol`, and a final line without a trailing newline is no longer cut short.
