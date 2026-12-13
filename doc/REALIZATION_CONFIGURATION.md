# Realization Configuration

TODO: Link to Doxygen build

# Description and Top-Level Structure

A Realization Configuration needs to be in [JSON format (JavaScript Object Notation)](https://www.json.org/json-en.html)

## Required Top-Level Keys

The Configuration is a key-value object and must contain these three first level object keys:
* `global` 
  * is a key-value object that must include an object key for `formulations` that defines the default formulation(s) and also an object key for `forcing` that defines the default forcing file name pattern, path, and provider for any catchment that is not defined in `catchments`
  * Note: `global` can be omitted only if every catchment is assigned a formulation 
        
* `time`
  * is a key-value object that defines the simulation start and end times and the output interval

* `catchments` 
  *  is a key-value object that must include a list of individual catchments

## Optional Top-Level Keys

### `output`
The configuration may optionally contain an `output` object that controls where and how catchment and nexus output are written. All fields are optional:

* `root` — root output directory for both catchment and nexus output; created if it does not already exist (default: the working directory, `./`).
* `precision` — number of significant digits used when a text (CSV) backend renders values (default: `9`).
* `catchment` and `nexus` — per-domain settings, each an object with:
  * `enable` — whether this domain's output is written (default: `true`; set `catchment.enable` to `false` to skip catchment files).
  * `format` — serialization format, `"csv"` (default) or `"netcdf"`. NetCDF is currently supported for nexus output only.
  * `grouping` — how a domain's records are distributed across files (the file-*granularity* axis):
    * `"per_feature"` (default) — one file per catchment / per nexus.
    * `"per_formulation"` — the catchments of a formulation aggregate into one file with a leading `catchment_id` column (one file per formulation). Fewer, larger files, with columns uniform within each file by construction. (Nexus CSV aggregation is not yet implemented.)
  * `rank_subdir` — whether an MPI rank's files are placed under a `rank_<N>/` subdirectory (the filesystem-*layout* axis, orthogonal to `grouping`; default `false`). Only affects distributed (multi-rank) runs — a no-op in serial — and reduces filesystem contention when many ranks share a directory. For `per_formulation` under MPI it is applied automatically regardless of this setting, since each rank must write its own file to avoid collisions.

```
"output": {
    "root": "/path/to/output/",
    "catchment": { "enable": true, "format": "csv", "grouping": "per_formulation", "rank_subdir": true },
    "nexus":     { "enable": true, "format": "csv", "grouping": "per_feature",     "rank_subdir": true }
}
```

#### Nexus output layout with multiple routed runoffs

**How a runoff gets its name.** A contribution is named by the path, within the formulation, of the module that produced it. A formulation is itself the top of that tree, so its own path is empty and what it contributes has **no name** -- whether it is a single model or a composition of many.

Declaring [`runoff_depth_variables`](BMI_MODELS.md#routing-runoff-per-formulation) names something within (or beneath) the level instead: the path to the module producing each depth, with the variable on the end, such as `CFE-A/Q_OUT`. Named runoffs are kept apart all the way to the files written -- each gets its own directory named for it, beneath `output.root`.

```
<output.root>/CFE-A/Q_OUT/<the files the nexus output manager writes>
<output.root>/CFE-B/Q_OUT/<the files the nexus output manager writes>
```

Each per-runoff directory is the __relative__ output root for that level.

> [!IMPORTANT]
> Runoff variables sharing a name accumulate into one contribution at a nexus.

* **The default runoff.** Where nothing in the run declares `runoff_depth_variables`, there are no per-runoff directories and every nexus file is written directly under `output.root`. What accumulates in each of those files is the formulation's [`main_output_variable`](BMI_MODELS.md#required-parameters), looked up among what the modules beneath it offer. A formulation declaring none falls back to the main output of its **last** module, taken by descending the last module of each level until one running a model is reached. Declaring a `main_output_variable` alone only chooses *which* variable is contributed; it does not give the contribution a name, and each of these unnamed variables will accumulate together at a nexus.
* **Declaring `runoff_depth_variables` replaces a formulation's default runoff, for that formulation only.** A formulation contributing `Q_OUT` unnamed can declare `"runoff_depth_variables": ["cfe/Q_OUT"]` and write the same value named `cfe/Q_OUT/` instead. Any other runoff variable of that same name across all formulations will accumulate together at the nexus.
* a routed name that is registered but never given data still gets a file. An **empty** file therefore means nothing was contributed under that name, while **no** file means the name was never registered.
* **A run holds both layouts when its catchments do not all use the same formulation**. For example: `global` declares a routed depth variable and a `catchments` entry does not (or vice versa). In this case, one has a named entry and the other an unnamed one. Both are built, and **each is complete**: every nexus gets a file under `output.root` *and* one under each routed runoff. A nexus's water appears in whichever matches the name it was contributed under, and its file in the others is empty, which is what an empty nexus file means. Where no formulation in the run contributes unnamed, no file is written at the root at all. (Nexus output only -- catchment files are written per catchment either way.)
* a reader still finds a nexus by the name the output manager gave its file: the directory names which runoff, the file names which nexus.
* `format`, `grouping` and `rank_subdir` stay run-level settings of the [`output`](#output) block. They are not per-formulation and cannot be overridden at a nested level. Only the output root differs, determined automatically.
* catchment output is unaffected by this: still one file per catchment, with a column per contributing formulation.

> [!NOTE]
> The `output` object supersedes the top-level `output_root`, `disable_catchment_output`, and `per_formulation_nexus_files` keys documented below. Those remain supported for backward compatibility and are honored only when no `output` object is present (with a deprecation warning); new configurations should use `output`.

### `output_root`
_Deprecated: prefer `output.root`._ The configuration may optionally contain an `output_root` key with a user-defined root output directory as the key, for nexus and catchment outputs.

### `disable_catchment_output`
_Deprecated: prefer `output.catchment.enable` set to `false`._ The configuration may optionally contain a `disable_catchment_output` key, with a boolean value.  When set to `true`, catchment output data files will not be written (default: `false`).

### `per_formulation_nexus_files`
_Deprecated: prefer `output.nexus.format` set to `"netcdf"`._ The configuration may optionally contain a `per_formulation_nexus_files` key with a boolean value to indicate per-formulation, NetCDF files should be used for writing nexus data, rather than the default of per-nexus CSV files.  Note that if `per_formulation_nexus_files` is set to `true`, the `catchments` cannot be used to define formulations for individual catchments, and the global formulation config must be used for all catchments.

> [!IMPORTANT]
> NetCDF support must be turned on for the ngen build to use this option for per-formulation NetCDF file.  This is done by including the `-DNGEN_WITH_NETCDF=ON` arg to CMake on the command line when generating a build directory.
> 
> In MPI builds (i.e., `-DNGEN_WITH_MPI=ON`), per-formulation NetCDF files are written by gathering each timestep's nexus data to rank 0, which writes the file via the standard NetCDF C API. To instead have every rank write its own slice in parallel via HDF5-parallel I/O, opt in with `-DNGEN_WITH_PARALLEL_NETCDF=ON`; this additionally requires the NetCDF library itself to provide [parallel I/O support](DEPENDENCIES.md#parallel-netcdf).

### `catchments`
The configuration may optionally contain a `catchments` key with a list of individual catchments that define their own formulations.  See [more details below](#catchments).

### `routing`
The configuration may optionally contain a `routing` key with a subobject that defines the path to the t-route config file (`t_route_config_file_with_path`).  It also optionally may contain a path to the t-route source code (`t_route_connection_path`), but this is reserved for advanced usage; generally, t-route should be installed as a package in the normal Python environment.

### `auxiliary_hydrofabric_attributes`
The configuration may optionally contain an `auxiliary_hydrofabric_attributes` key with a list of GeoPackage *attributes* tables whose columns are joined onto the catchment features before the formulations are built. Values that live outside the `divides` layer, such as regionalized parameters, then resolve for `model_params` entries with `"source": "hydrofabric"` like any other layer column.

Each list entry is an object with the following fields:

* `table` — name of the attributes table in the GeoPackage. **Required.**
* `alias` — short stand-in for the table name when namespacing the joined columns (default: none, i.e. the table name is used).
* `file` — path to the GeoPackage holding `table` (default: the catchment data file given on the command line).
* `key_column` — column whose values are matched against catchment feature ids (default: `divide_id`).
* `required` — whether a catchment with no row in `table` is an error rather than a warning (default: `false`).

Joined columns are namespaced: each non-key column of a matched row becomes the feature property `<prefix>.<column>`, where `<prefix>` is the entry's `alias` when declared and otherwise its `table` name, e.g. `donor.real_value`. That is what allows tables sharing column names to be joined together, so prefixes must be unique across entries; two entries resolving to the same prefix is a configuration error. A cell holding SQL `NULL`, or anything else that is not an integer, a real number or text, yields no property, rather than a stand-in valued one.

Strictness is per entry. Catchments with no matching row are left without those properties and reported in a single `WARNING:` line on standard error per entry, naming the first few and counting the rest; a build configured with `-DNGEN_QUIET=ON` silences it along with every other warning. `required` set to `true` makes the same report a fatal error instead. Rows whose key matches no catchment are ignored silently, so a table covering an entire hydrofabric can be used with a subset run. A property missing from a catchment is not fatal downstream either: the `model_params` entry referencing it is reported as a skipped parameter, leaving the model's own default in place.

Entries are applied in declared order, and only to the catchments being simulated, so under MPI each rank joins against its own partition's subset with no additional configuration.

Because the join reads a GeoPackage, the following are errors:

* the GeoPackage to be read cannot be opened, whether because `file` names nothing readable or because what it names is not a database;
* the named `table`, or its `key_column`, does not exist in the GeoPackage being read;
* `table` names one of SQLite's own internal tables (any name beginning `sqlite_`), which are not hydrofabric attributes;
* `table` holds more than one row keyed to a catchment being simulated, since nothing in the table says which of them the catchment's value comes from;
* a joined column's `<prefix>.<column>` name is already a property of the catchment, whether it came from the hydrofabric layer or an earlier entry, since the joined value would otherwise be dropped without a word;
* an entry declares no `file` while the catchment data file given on the command line is not a GeoPackage (an entry that does declare a `file` is fine in that case, and can pull attributes from a GeoPackage alongside a GeoJSON fabric);
* the key is present at all in a build without SQLite support (i.e., built without `-DNGEN_WITH_SQLITE=ON`), rather than the declarations being silently ignored.

A worked example, pairing a declaration with a `model_params` entry that consumes it:

```jsonc
{
    "auxiliary_hydrofabric_attributes": [
        {
            "table": "divide-attributes-regionalized",
            "alias": "reg",
            "file": "./data/hydrofabric/regionalization.gpkg",
            "key_column": "divide_id",
            "required": true
        }
    ],
    "global": {
        "formulations": [
            {
                "name": "bmi_c",
                "params": {
                    "model_type_name": "bmi_c_cfe",
                    // ... remaining formulation params ...
                    "model_params": {
                        // "reg" is the alias declared above, "bexp" a column of that table
                        "b": { "source": "hydrofabric", "from": "reg.bexp" },
                        // a column of the divides layer needs no prefix
                        "areasqkm": { "source": "hydrofabric", "from": "area_sqkm" }
                    }
                }
            }
        ]
    }
}
```

See [`model_params`](BMI_MODELS.md#optional-parameters) for the general form of a dynamic model parameter.

### Inherited formulation blocks

Three blocks may be written at the top level of the realization config, beside `global`. Each is a default that every formulation in the run receives, and each is overridden by any formulation that states it for itself:

* [`parameter_policy`](#parameter_policy) and [`unit_conversion`](#unit_conversion) — see [Policies](#policies) for details.
* [`serialization`](NGEN_SERIALIZATION.md) — the save/restore block consumed by the BMI serialization protocols.

The inheritance rule is **child wins**: a block written at the top level is copied into each formulation's `params` *unless that formulation already declares its own*. A block a formulation declares is never merged with the inherited one — the nearer declaration replaces it outright.

For the two policies this continues all the way down. Within a `bmi_multi` each is carried into every module beneath on the same basis, so a composition may set a policy for everything it holds while any single module beneath still states its own.

> [!IMPORTANT]
> `serialization` is the exception. It is written and inherited exactly as the other two are, but it may not be *restated* further down: a module or composition nested inside a `bmi_multi` that declares a `serialization` key of its own is refused, naming the level that declared it. Serialization describes a formulation as a whole rather than any one module within it, so the outermost formulation is as deep as the key may appear.

Writing one of these inside `global.formulations[].params` instead of at the top level is legal and means the same thing for that formulation and what it holds; the top level is simply the widest place to configure it.

## Examples of Top-Level Structure
Note that these are not exhaustive examples.


```
{
   "global": {},
   "time": {},
   "catchments": {},
   "output": { "root": "/path/to/output/" },
   "parameter_policy": "strict",
   "unit_conversion": "strict"
} 
```
or, using the deprecated top-level keys (still supported when no `output` object is present):
```
{
   "global": {},
   "time": {},
   "output_root": "/path/to/output/",
   "per_formulation_nexus_files": true|false,
   "parameter_policy": "relaxed",
   "unit_conversion": "relaxed"
} 
```

The two [policies](#policies) are optional and default to `"relaxed"`; every formulation in the run inherits whichever is written here unless it states its own.

# Policies

A policy determines what the run does when something cannot be carried out as configured. Each takes `"strict"`, which stops the run, or `"relaxed"`, which reports the problem and carries on. `"relaxed"` is the default for both, and `unit_conversion` takes a third, finer form described below.

A policy may be written at the top level of the realization config, in a formulation's `params`, or in the `params` of any module within a `bmi_multi`. **The nearest statement wins** — see [Inherited formulation blocks](#inherited-formulation-blocks).

```jsonc
{
    "parameter_policy": "strict",
    "unit_conversion": "relaxed",
    "global": { /* ... */ },
    "time": { /* ... */ }
}
```

## `parameter_policy`

What the run does about a [`model_params`](BMI_MODELS.md#optional-parameters) entry it could not apply. It governs every way a parameter can fail to arrive: a name the model does not have, a count the model did not declare, a value of a type BMI cannot support, an entry on a composition that reaches no module, and an entry naming one of the model's BMI inputs.

* `"relaxed"` — the default. Each param is checked and issues reported, but not parameter update is done (the model will use whatever its own internal parameter value is after initialization).
* `"strict"` — each stops the run, naming the parameter and what was wrong with it.

See [Setting Module Parameters](BMI_MODELS.md#setting-module-parameters) for what a parameter is, where one may be written, and the forms it takes.

## `unit_conversion`

What the run does with a value whose units it cannot convert. A conversion fails when the two ends report units [udunits](https://www.unidata.ucar.edu/software/udunits/) cannot relate, which means the framework does not know what the number means — passing it on would feed a model, or contribute to a nexus, in units nobody established.

* `"relaxed"` — the default. Each failure is reported once and the value is used as it stands. It is the default because the water-density family — `kg m-2 s-1` against `mm s-1` — is an unconvertible pair that ordinary forcing configurations already rely on.
* `"strict"` — each failure stops the run.
* a block, naming which conversions may carry on while the rest stop the run.

```jsonc
// Every failure stops the run.
"unit_conversion": "strict"

// Every failure is reported once and the value is used as it stands.
"unit_conversion": "relaxed"

// Only these pairs carry on; every other failure stops the run.
"unit_conversion": {
  "relax": [ { "from": "mm h-1", "to": "m" } ]
}
```

This governs all three places a value crosses between models: an input being filled, a response being read, and a parameter being set.

# The Global Section

The `global` key-value object must contain the following two object keys:
* `formulations` 
  * a list of formulation key-value objects that defines the default required formulation(s), and each formulation object has a key `name` and value of a model that is registered with the ngen framework and includes a key-value subobject for `params` 
  * Note: future versions could support breaking up `params` into additional key-value subobjects for `options` and `initial_conditions`
  * `params` must be a list that holds key-value pairs
* `forcing`
  * key-value object with keys for `file_pattern` and `path` that define the default CSV file pattern and path for the input forcings relative to the executable directory. More recently, `ngen` developed the capability to handle forcing data in different formats. Thus, a `provider` value parameter can be used to explicitly define the format of the forcing data, such as NetCDF format, in the form "provider": "NetCDF".

```
"global": {
  "formulations": [
    {
        "name": "tshirt_c",
        "params": {
            "maxsmc": 0.439,
            "wltsmc": 0.066,
            "satdk": 0.00000338
        ---continued---
    }
  ],
  "forcing": {
      "file_pattern": ".*{{id}}.*.csv",
      "path": "./data/forcing/"
  }
},  
```

# The Time Section

The `time` key-value object must contain the following three keys:
* `start_time`
  * defines the UTC start time of the simulation and must be in the form `yyyy-mm-dd hh:mm:ss`
* `end_time`
  * defines the UTC end time of the simulation and must be in the form `yyyy-mm-dd hh:mm:ss`
* `output_interval`
  * defines the time interval that model outputs are generated in seconds

```
"time": {
    "start_time": "2015-12-01 00:00:00",
    "end_time": "2015-12-30 23:00:00",
    "output_interval": 3600
},
```

# Individual Catchments

The `catchments` key-value object must contain a list of all of the catchment object keys that will have defined formulations, and each catchment key will have the following format:
* `cat-` 
  * followed by the unique integer identifier for the catchment

Each catchment is a key-value object and must have the following two object keys, similar to the `global` section:
* `formulations`
  * a list of formulation key-value objects that defines the required formulation(s), and each formulation object has a key `name` and value of a model that is registered with the ngen framework and includes a key-value subobject for `params`
  * Note: future versions could support breaking up `params` into additional key-value subobjects for `options` and `initial_conditions`
  * `params` must be a list that holds key-value pairs
     
* `forcing`
  * key-value object with a key for `path` that defines the CSV file name and path for the input forcings relative to the executable directory

```
"catchments": {
    "cat-27": {
        "formulations": [
            {
                "name": "bmi_c",
                "params": {
                    "model_type_name": "bmi_c_cfe",
                    "library_file": "./extern-libs/cfe/libcfebmi.so",
                    "forcing_file": "./data/forcing/cat-27_2015-12-01 00_00_00_2015-12-30 23_00_00.csv",
                    "init_config": "./data/bmi/c/cfe/cat_27_bmi_config.txt",
                    "main_output_variable": "Q_OUT",
                    "uses_forcing_file": true
                }
            }
        ],
        "forcing": {
            "path": "./data/forcing/cat-27_2015-12-01 00_00_00_2015-12-30 23_00_00.csv"
        }
    },
    "cat-52": {
      "formulations": [
        {
          "name": "simple_lumped",
          "params": {
              "sr": [
                  1.0,
                  1.0,
                  1.0
              ],
              "storage": 1.0,
              "max_storage": 1000.0,
              "a": 1.0,
              "b": 10.0,
              "Ks": 0.1,
              "Kq": 0.01,
              "n": 3,
              "t": 0
        }
      }
    ],
    "forcing": {
        "path": "./data/forcing/cat-52_2015-12-01 00_00_00_2015-12-30 23_00_00.csv"
      }
    },
```

# The Routing Section

```json
    "routing": {
        "t_route_config_file_with_path": "extern/t-route/test/input/yaml/ngen.yaml"
    }
```

# A Full Example

An [example realization configuration](https://github.com/NOAA-OWP/ngen/blob/master/data/example_realization_config.json).

# A Note on BMI Models

BMI is a commonly used model interface and formulation type used in ngen. [BMI documentation](BMI_MODELS.md) with an example [for both Linux and macOS realizations](../data/example_realization_config_w_bmi_c__lin_mac.json).

