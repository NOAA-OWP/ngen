# BMI External Models

- [BMI External Models](#bmi-external-models)
  - [Summary](#summary)
  - [Formulation Config](#formulation-config)
    - [Required Parameters](#required-parameters)
        - [Parameter Details:](#parameter-details)
    - [Semi-Optional Parameters](#semi-optional-parameters)
    - [Optional Parameters](#optional-parameters)
  - [BMI Models Written in C](#bmi-models-written-in-c)
    - [BMI C Model As Shared Library](#bmi-c-model-as-shared-library)
      - [Dynamic Loading](#dynamic-loading)
    - [BMI C CFE Example](#bmi-c-cfe-example)
    - [BMI C Caveats](#bmi-c-caveats)
      - [BMI C Activate/Deactivation Required in CMake Build](#bmi-c-activatedeactivation-required-in-cmake-build)
      - [Additional Bootstrapping Function Needed](#additional-bootstrapping-function-needed)
        - [Why?](#why)
  - [BMI Models Written in C++](#bmi-models-written-in-c-1)
    - [BMI C++ Model As Shared Library](#bmi-c-model-as-shared-library-1)
      - [Dynamic Loading](#dynamic-loading-1)
      - [Additional Bootstrapping Functions Needed](#additional-bootstrapping-functions-needed)
        - [Why?](#why-1)
    - [BMI C++ Example](#bmi-c-example)
  - [BMI Models Written in Fortran](#bmi-models-written-in-fortran)
    - [Enabling Fortran Integration](#enabling-fortran-integration)
    - [ISO C Binding Middleware](#iso-c-binding-middleware)
    - [A Compiled Shared Library](#a-compiled-shared-library)
      - [Required Additional Fortran Registration Function](#required-additional-fortran-registration-function)
  - [BMI Models Written in Python](#bmi-models-written-in-python)
    - [Enabling Python Integration](#enabling-python-integration)
    - [BMI Python Model as Package Class](#bmi-python-model-as-package-class)
    - [BMI Python Example](#bmi-python-example)
  - [Multi-Module BMI Formulations](#multi-module-bmi-formulations)
    - [Passing Variables Between Nested Formulations](#passing-variables-between-nested-formulations)
      - [How Values Are Orchestrated](#how-values-are-orchestrated)
      - [Look-back and Initial Values](#look-back-and-initial-values)
        - [Example Look-Back Config](#example-look-back-config)
    - [Setting Module Parameters](#setting-module-parameters)
      - [A Parameter Read From Another Module](#a-parameter-read-from-another-module)
      - [A Parameter Written On the Composition](#a-parameter-written-on-the-composition)
    - [Routing Runoff Per Formulation](#routing-runoff-per-formulation)
    - [Stating What a Slot Reads](#stating-what-a-slot-reads)

## Summary

The basic outline of steps needed to work with an external BMI model is:
* Configure the main formulation/realization config properly for the catchments that will use the generalized BMI realization(s)
* Make sure all the necessary model-specific BMI initialization files are valid and in place
* Take appropriate steps to make model source files accessible as needed (e.g., making sure shared library files are in a known location)
* Be aware of any model-language-specific caveats
  * [Caveats for C language models](#bmi-c-caveats)

[//]: # (TODO: what does the realization config need to look like?)

[//]: # (TODO: Python )

## Formulation Config

The catchment entry in the formulation/realization config must be set to used the appropriate type for the associated BMI realization, via the formulation's `name` JSON element.  E.g.:

```javascript
      //...
      "cat-87": {
           "formulations": [
               {
                   "name": "bmi_c",
                   "params": { ... }
               }
           }
      //...
```

Valid name values for the currently implemented BMI formulation types are:

* `bmi_c++`
* `bmi_c`
* `bmi_fortran`
* `bmi_python`
* `bmi_multi`

Because of the generalization of the interface to the model, the required and optional parameters for all the BMI formulation types are the same.

### Required Parameters
Certain parameters are strictly required in the formulation/realization JSON config for a catchment entry using a BMI formulation type.  Note that there is a distinction in "required" between single-module (e.g., `bmi_c`) and multi-module formulations (i.e., `bmi_multi`).  These are summarized in the following table, with the details of the parameters list below.

| Param | Single-Module | Multi-Module |
| ----- | ------------- | ------------ |
| `model_type_name` | :heavy_check_mark: | :heavy_check_mark: |
| `init_config` | :heavy_check_mark: | :x: refused |
| `uses_forcing_file` | :heavy_check_mark: | :x: refused |
| `main_output_variable` | :heavy_check_mark: | :heavy_check_mark: |
| `modules` | | :heavy_check_mark: |

> [!IMPORTANT]
> The two marked :x: are **refused** on a `bmi_multi`. They belong to a larger set of model-specific keys; see [Semi-Optional Parameters](#semi-optional-parameters) for the full list, and for what a composition takes instead.

##### Parameter Details:

* `model_type_name`
  * string name for the particular backing model type
  * may not be utilized in all cases, but still required
* `init_config`
  * the string path to the BMI initialization config file for the catchment
* `uses_forcing_file`
  * boolean indicating whether the backing BMI model is written to read input forcing data from a forcing file (as opposed to receiving it via getters calls made by the framework)
* `main_output_variable`
  * the name of the BMI variable returned by the catchment formulation's `get_response()` function
  * this is colloquially referred to as the "main" output from the formulation, but is not directly related to catchment output files
    * see details on the [optional](#optional-parameters) `output_variables` config parameter for configuring output
  * the string must match an item return by the relevant variant of the BMI `get_output_var_names()` function
* `modules`
  * a list of individual formulation configs for component modules of a BMI multi-module formulation
  * each item in the list will be another nested JSON config object for a BMI formulation

### Semi-Optional Parameters
These are required in some circumstances and meaningless in others, so they behave neither as *Required* nor as *Optional* params.  What makes each one conditional is the model at the module -- which backend it is written against, or what another key states about how it runs.  Where one applies it is de facto required, and its absence is an error.

These keys are model specific, and not applicable to the `bmi_multi`:

| what it names | keys |
| ------------- | ---- |
| which model to load | `init_config`, `library_file`, `registration_function`, `create_function`, `destroy_function`, `python_type`, `module_path` |
| how that one model is run | `uses_forcing_file`, `forcing_file`, `cache_input_variable_metadata` |

A composition has no model of its own, so setting any of them on a `bmi_multi` is an error.  Remove them and set them on the module that holds the model.

What a composition *does* take: `main_output_variable`, naming the one routable value that level declares (see [Routing Runoff Per Formulation](#routing-runoff-per-formulation)).  `allow_exceed_end_time` and `fixed_time_step` are accepted too, but a composition answers for both from the modules beneath it -- it may exceed its end time only if every module may, and its step is fixed only if every module's is -- so writing either on a `bmi_multi` has no effect.

The four below are the model-specific keys that are *conditionally* required, and are detailed here because when they apply is not obvious:

* `forcing_file`
  * string path to the forcing data file for the catchment
  * must be set whenever a model needs to read its own forcings directly
    * this is set/indicated using `uses_forcing_file` as described above
  * the BMI model's initialization config (i.e., `init_config` above) may define an analogous property, and the two should properly correspond in such cases
* `library_file`
  * Path to the library file for the BMI library
  * Required for C-based BMI model formulations
* `registration_function`
  * Name of the [bootstrapping pointer registration function](#additional-bootstrapping-function-needed) in the external module 
  * required for C-based BMI modules if the module's implemented function is not named `register_bmi` as discussed [here](#additional-bootstrapping-function-needed)
  * only needed for C-based BMI modules
* `python_type`
  * Name of the Python class that represents a BMI model, including the package name as appropriate.
  * Required for Python-based BMI modules
  * Only needed for Python-based modules

### Optional Parameters
* `variables_names_map`
  * **Deprecated**, in favour of the directed [`inputs` and `outputs`](#stating-what-a-slot-reads) keys.  It is still read, and a run using it prints a deprecation warning once, naming the level that carried it.
  * can specify a mapping of one or more model variable names (input or output) to aliases used as a recognizable identifiers for those variables within the framework
    * e.g.,  `"variables_names_map": {"bmi_var_name_1": "framework_alias_1", "bmi_var_name_2": "framework_alias_2"}`
  * commonly, this is used to map a module's BMI variable names to standard names
    * this kind of mapping is often necessary to inform the framework how to provide an input - e.g., a forcings value - that a BMI module needs for execution
    * the [AorcForcing.hpp](../include/forcing/AorcForcing.hpp) file has a section where several supported standard names are defined and notes  
    * these typically conform to [CSDMS Standard Names](https://csdms.colorado.edu/wiki/CSDMS_Standard_Names)
* `model_params`
  * can specify static or dynamic parameters passed to models as model variables.
  * static parameters are defined inline in the realization config.
  * dynamic parameters are derived from a given source, such as hydrofabric data.
  * if specified, must be within the **params** config level, i.e. within a `"formulations": [..., {..., "params": {..., "model_params": {...}, ...}, ...}, ...]` object.
  * if specified for multi-BMI, may be written either in the **params** config level for a given **module**, where it names that module's own variables, or in the **params** config level of the `bmi_multi` itself, where it is applied to every module beneath that has such a variable - see [Setting Module Parameters](#setting-module-parameters).
  * the variable named may be any variable the model answers for that is not one of its BMI **inputs**.  An input is refilled from whatever provides it before every update, so a value set once before the run is overwritten on the first step; the framework says so and carries on (see [`parameter_policy`](REALIZATION_CONFIGURATION.md#parameter_policy)).  A published (output) variable *may* be named, which is how a model that publishes its state is given that state's starting value.
  * e.g.,
    ```jsonc
    // Format: { <variable_name>: <value> }
    "model_params": {
      // Static parameter
      "APCP_Surface": 3.0,

      // Static parameter of several values, for a variable the model declares as an array
      "soil_layer_depths": [0.1, 0.3, 1.0],

      // Dynamic parameter, read from the hydrofabric
      "areasqkm": {
        // where this variable is deriving from
        "source": "hydrofabric",
        // the property name of this value,
        // i.e. what property (area_sqkm) in the source (hydrofabric) maps to our variable (areasqkm)?
        "from": "area_sqkm"
      },

      // Dynamic parameter, read from another module of the same bmi_multi.
      // Only available within a bmi_multi; see Setting Module Parameters.
      "smcmax": {
        "source": "module",
        // the variable to read, by its alias or by the model's own name for it
        "from": "SMCMAX"
      }
    }
    ```
  * a single value given for a variable the model declares as an array fills every item of it, and the framework says it did so.
  * a parameter the model will not take - a name it does not have, a count it did not declare - is reported and passed over, leaving the model with whatever it had.  Set [`parameter_policy`](REALIZATION_CONFIGURATION.md#parameter_policy) to `"strict"` to make that stop the run instead.
* `output_variables`
  * can specify the particular set and order of the fields written to the catchment output file
  * JSON structure should be a list of strings
  * if not present, defaults to whatever it returned by the model's BMI `get_output_var_names()` function *the first time* it is invoked
  * if specified, must be at the **root** level of a formulation object.
  * if specified for multi-BMI, it should be within the **formulation-root** config level, i.e. in the **root** config level for a given **formulation**.
  * e.g.,
    ```jsonc
    // Example for CFE, which has 13 output variables
    "output_variables": ["RAIN_RATE", "Q_OUT"]
    ```
* `output_header_fields`
  * can specify the header strings to use for the catchment output file's labels
  * JSON structure should be a list of strings
  * when not present, the literal variable names are used
  * when present, does not do any checking for ordering/correspondence compared to the output ordering of the variable values, so users must take care that ordering is consistent
  * if specified, must be at the **root** level of a formulation object.
  * if specified for multi-BMI, it should be within the **formulation-root** config level, i.e. in the **root** config level for a given **formulation**.
  * e.g.,
  ```jsonc
  // Same as `output_variables` example with CFE, but we want to change the formatting
  "output_header_fields": ["rain_rate", "Q"]
  ```
* `allow_exceed_end_time`
  * boolean value to specify whether a model is allowed to execute `Update` calls that go beyond its end time (or the max forcing data entry)
  * implied to be `false` by default
* `fixed_time_step`
  * boolean value to indicate whether this model has a fixed time step size
  * implied to be `true` by default
* `cache_input_variable_metadata`
  * boolean value, `false` by default
  * indicates whether BMI input variable metadata should be saved in memory on first look-up and reused, thus optimizing execution
    * BMI input variables have values set at each time step
    * certain metadata is required when performing those set operations:
      * name and mapped alias (if set)
      * units
      * memory size and type of individual items (e.g., `int`, `float`, `double`, etc.)
      * whether the variable is an array, and if so, the number of individual items
    * for BMI modules that will not change applicable metadata throughout a simulation, this can be saved in memory and reused
  * the BMI specification does not expressly guarantee metadata values will not change, so configuration must consider the particular BMI module in use
  * also, these optimizations do result in additional memory usage
    * while relatively small, can scale significantly for larger simulations, so this may not be usable for situations when memory is constrained
  * for a multi-BMI formulation, this option is configured on the individual nested modules (i.e., within each nested module's `params`) so it can be enabled or disabled per nested module.  It is **refused** at the top level of a `bmi_multi`
  
## BMI Models Written in C

* [Model As Shared Library](#bmi-c-model-as-shared-library)
* [Example](#bmi-c-cfe-example)
* [Caveats](#bmi-c-caveats)

### BMI C Model As Shared Library

For **C** models, the model must be packaged as a pre-compiled shared library.  A CMake cache variables can be configured for controlling whether the framework functionality for working with BMI C libraries is activated.  This is found in, or must be added to, the _CMakeCache.txt_ file in the build system directory:

* `NGEN_WITH_BMI_C`
  * type: `BOOL`
  * must be set to `ON` (or equivalent in CMake) for BMI C shared library functionality to be compiled and active

The CMake build system may need to be [regenerated](BUILDS_AND_CMAKE.md#regenerating) after changing these settings.

See the CMake documentation on the *[set](https://cmake.org/cmake/help/latest/command/set.html)* function or [variables](https://cmake.org/cmake/help/latest/manual/cmake-language.7.html#cmake-language-variables) for more information on working with CMake variables.

When CMake is able to find the library for the given name, it will automatically set up [the dependent, internal, static library](../src/realizations/catchment/CMakeLists.txt) to dynamically link to the external shared library at runtime.

#### Dynamic Loading

Additionally, as noted [above](#semi-optional-parameters), the path to the shared library must be provided in the configuration. This is because C libraries must be loaded dynamically within the execution of the NextGen framework, or else certain limitations of C would prevent using more than one such external C BMI model library at a time.

### BMI C CFE Example

An example implementation for an appropriate BMI model as a **C** shared library is provided in the project [here](../extern/cfe).

### BMI C Caveats

* [Activation/Deactivation in CMake Required](#bmi-c-activatedeactivation-required-in-cmake-build)
* [Additional Bootstrapping Function Needed](#additional-bootstrapping-function-needed)

#### BMI C Activate/Deactivation Required in CMake Build

BMI C functionality will not work (i.e., will not be compiled or executable) unless set to be active in the CMake build.  This requires setting the `NGEN_WITH_BMI_C` CMake cache variable to `ON`.

Conversely, built executables (and perhaps certain build targets) may not function as expected if `NGEN_WITH_BMI_C` is `ON` but the configured shared library is not available.

#### Additional Bootstrapping Function Needed

BMI models written in **C** should implement an extra "registration" function in order to be compatible with NextGen.  By default, this registration function is expected to be:

    Bmi* register_bmi(Bmi *model);

It is possible to configure a different name for the function within the NGen realization config, but the return type and parameter list must be as noted here.

The implemented function must set the member pointers of the passed `Bmi` struct to the appropriate analogous functions inside the model.  E.g., the `initialize` member of the struct: 

    int (*initialize)(struct Bmi *self, const char *bmi_init_config)

needs to be set to the module's function the performs the BMI initialization.  This will probably be something like:

    static int Initialize (Bmi *self, const char *file)

So the registration function may look something like:

    Bmi* register_bmi_cfe(Bmi *model) {
        if (model) {
            ...
            model->initialize = Initialize;
            ...

Full examples for how to write this registration function can be found in the local CFE BMI implementation, specifically in [extern/cfe/cfe/src/bmi_cfe.c](../extern/cfe/cfe/src/bmi_cfe.c), or in the official CSDMS *bmi-example-c* repo near the bottom of the [bmi-heat.c](https://github.com/csdms/bmi-example-c/blob/master/heat/bmi_heat.c) file.

##### Why?
This is needed both due to the design of the **C** language variant of BMI, and the limitations of C regarding duplication of function names.  The latter becomes significant when more than one BMI C library is used at once.  Even if that is actively the case, NextGen is designed to accomodate that case, so this requirement is in place.

Future versions of NextGen will provide alternative ways to declaratively configure function names from a BMI C library so they can individually be dynamically loaded.

## BMI Models Written in C++

- [BMI C++ Model As Shared Library](#bmi-c-model-as-shared-library-1)
  - [Dynamic Loading](#dynamic-loading-1)
  - [Additional Bootstrapping Functions Needed](#additional-bootstrapping-functions-needed)
    - [Why?](#why-1)
- [BMI C++ Example](#bmi-c-example)

You can implement a model in C++ by writing an object which implements the [BMI C++ interface](https://github.com/csdms/bmi-cxx).

### BMI C++ Model As Shared Library

For **C++** models, the model should be packaged as a pre-compiled shared library. Support for loading of C++ modules/libraries is always enabled, so no build system flags are required. 
#### Dynamic Loading

As noted [above](#semi-optional-parameters), the path to the shared library must be provided in the configuration so that the module can be loaded at runtime.

#### Additional Bootstrapping Functions Needed

BMI models written in **C++** should implement two **C** functions declared with `extern "C"`. These functions instantiate and destroy a **C++** BMI model object. By default, these functions are expected to be named `bmi_model_create` and `bmi_model_destroy`, and have signatures like the following:

```c++
    extern "C"
    {
      /**
      * @brief Construct this BMI instance as a normal C++ object, to be returned to the framework.
      * @return A pointer to the newly allocated instance.
      */
      MyBmiModelClass *bmi_model_create()
      {
        /* You can do anything necessary to set up a model instance here, but do NOT call `Initialize()`. */
        return new MyBmiModelClass(/* e.g. any applicable constructor parameters */);
      }

      /**
        * @brief Destroy/free an instance created with @see bmi_model_create
        * @param ptr 
        */
      void bmi_model_destroy(MyBmiModelClass *ptr)
      {
        /* You can do anything necessary to dispose of a model instance here, but note that `Finalize()` 
         * will already have been called!
        delete ptr;
      }
    }
```

It is possible to configure different *names* for the functions within the NGen realization config by using the keys `create_function` and `destroy_function`, but the return types and parameters must be as shown above.

An example of implementing these functions can be found in the test harness implementation at [/extern/test_bmi_cpp/include/test_bmi_cpp.hpp](../extern/test_bmi_cpp/include/test_bmi_cpp.hpp).
##### Why?

Counterintuitively, loading C++ shared libraries into a C++ executable (such as the NextGen framework) requires the use of standard C functions. This is because all C++ compilers "mangle" the names of C++ functions and classes in order to support polymorphism and other scenarios where C++ symbols are allowed to have the same name (which is not possible in standard C). This "mangling" algorithm is not specified or defined so different compilers may use different methods--and even different versions of the same compiler can vary--such that it is not possible to predict the symbol name for any C++ class or function in a compiled shared library. Only by using `extern "C"` will the compiler produce a library with a predictable symbol name (and no two functions having the `extern "C"` declaration may have the same name!), so this mechanism is used whenever dynamic loading of C++ library classes is needed. 

Similarly, different compilers (or different compiler versions) may implement `delete` differently, or layout private memory of an object differently. This is why the `bmi_model_destroy` function should be implemented in the library where the object was instantiated: to prevent compiler behavior differences from potentially freeing memory incorrectly.

### BMI C++ Example

An example implementation for an appropriate BMI model as a **C++** shared library is provided in the project [here](../extern/test_bmi_cpp).

## BMI Models Written in Python

  - [Enabling Python Integration](#enabling-python-integration)
  - [BMI Python Model as Package Class](#bmi-python-model-as-package-class)
  - [BMI Python Example](#bmi-python-example)

### Enabling Python Integration

Python integration is controlled with the CMake build flag `NGEN_WITH_PYTHON`, however this currently defaults to "On"--you would need to turn this off if Python is not available in your environment. See [the Dependencies documentation](DEPENDENCIES.md#python-3-libraries) for specifics on Python requirements, but in summary you will need a working Python environment with NumPy installed. You can set up a Python environment anywhere with the usual environment variables. The appropriate Python environment should be active in the shell when ngen is run.

For Python BMI models specifically, you will also need to install the [bmipy](https://github.com/csdms/bmi-python) package, which provides a base class for Python BMI models.

### BMI Python Model as Package Class

To use a Python BMI model, the model needs to be installed as a package in the Python environment and the package must have a class that extends bmipy, like so

```python
from bmipy import Bmi
class bmi_model(Bmi):
    ...
```

**TIP:** If you are actively developing a Python BMI model, you may want to [install your package with the `-e` flag](https://pip.pypa.io/en/stable/topics/local-project-installs/#editable-installs).

As noted above, Python modules require the package and class name to be specified in the realization config via the `python_class` key, such as:

```javascript
{
  "global": {
    "formulations": [
        { 
            "name": "bmi_python",
            "params": {
                "python_type": "mypackage.bmi_model",
                "model_type_name": "bmi_model",
                //...
```

### BMI Python Example

An example implementation for an appropriate BMI model as a **Python** class is [provided in the project](../extern/test_bmi_py), or you can examine the CSDMS-provided [example Python model](https://github.com/csdms/bmi-example-python).

## BMI Models Written in Fortran

* [Enabling Fortran Integration](#enabling-fortran-integration)
* [ISO_C_BINDING Middleware](#iso-c-binding-middleware)
* [A Compiled Shared Library](#a-compiled-shared-library)
  * [Required Additional Fortran Registration Function](#required-additional-fortran-registration-function)

### Enabling Fortran Integration

To enable Fortran integration functionality, the CMake build system has to be [generated](BUILDS_AND_CMAKE.md#generating-a-build-system) with the `NGEN_WITH_BMI_FORTRAN` CMake variable set to `ON`.

### ISO C Binding Middleware
Nextgen takes advantage of the Fortran `iso_c_binding` module to achieve interoperability with Fortran modules.  In short, this works through use of an intermediate middleware module maintained within Nextgen.  This module handles the ([majority of the](#required-additional-fortran-registration-function)) binding through proxy functions that make use of the actual external BMI Fortran module.  

The middleware module source is located in _extern/iso_c_fortran_bmi/_.

The proxy functions require an opaque handle to a created BMI Fortran object to be provided as an argument, so such an object and its opaque handle must be setup and returned via a
[`register_bmi` function](#required-additional-fortran-registration-function).

### A Compiled Shared Library
Because of the use of `iso_c_bindings`, integrating with a Fortran BMI module works very similarly to integrating with a C BMI module, where a [shared library](#bmi-c-model-as-shared-library) is [dynamically loaded](#dynamic-loading).  An extra [bootstrapping registration function](#required-additional-fortran-registration-function) is also, again, required.

#### Required Additional Fortran Registration Function
[As with C](#additional-bootstrapping-function-needed), a registration function must be provided by the module, beyond what is implemented for BMI.  It should look very similar to the example below.  In fact, it is likely sufficient to simply modify the `use bminoahowp` and `type(bmi_noahowp), target, save :: bmi_model` lines to suit the module in question.

This function should receive an opaque pointer and set it to point to a created BMI object of the appropriate type for the module.  Note that while `save` is being used in a way that persists only the initial object, since this will be used within the scope of a dynamic library loaded specifically for working with a particular catchment formulation, it should not cause issues.

```fortran
function register_bmi(this) result(bmi_status) bind(C, name="register_bmi")
      use, intrinsic:: iso_c_binding, only: c_ptr, c_loc, c_int
      use bminoahowp
      implicit none
      type(c_ptr) :: this ! If not value, then from the C perspective `this` is a void**
      integer(kind=c_int) :: bmi_status
      !Create the momdel instance to use
      type(bmi_noahowp), target, save :: bmi_model !should be safe, since this will only be used once within scope of dynamically loaded library
      !Create a simple pointer wrapper
      type(box), pointer :: bmi_box

      !allocate the pointer box
      allocate(bmi_box)
      !allocate(bmi_box%ptr, source=bmi_model)
      bmi_box%foobar = 42 
      !associate the wrapper pointer the created model instance
      bmi_box%ptr => bmi_model
      !Return the pointer to box
      this = c_loc(bmi_box)
      bmi_status = BMI_SUCCESS
    end function register_bmi
```

## Multi-Module BMI Formulations
It is possible to configure a formulation to be a combination of several different individual BMI module components.  This is the `bmi_multi` formulation type.  At each time step, formulations of this type proceed through each nested module _in configured order_ and call either the BMI `update()` or `update_until()` function for each.

<details>
<summary>Click here for `bmi_multi` example</summary>

```json
        "formulations": [
            {
                "name": "bmi_multi",
                "params": {
                    "model_type_name": "bmi_multi_pet_cfe",
                    "allow_exceed_end_time": true,
                    "main_output_variable": "Q_OUT",
                    "modules": [
                        {
                            "name": "bmi_c",
                            "params": {
                                "model_type_name": "PET",
                                "library_file": "bmi_module_libs/libpetbmi.so",
                                "forcing_file": "",
                                "init_config": "config_dir/cat-10_pet_config.txt",
                                "allow_exceed_end_time": true,
                                "main_output_variable": "water_potential_evaporation_flux",
                                "registration_function":"register_bmi_pet",
                                "outputs": {
                                    "water_potential_evaporation_flux": "EVAPOTRANS"
                                },
                                "uses_forcing_file": false
                            }
                        },
                        {
                            "name": "bmi_c",
                            "params": {
                                "model_type_name": "CFE",
                                "library_file": "bmi_module_libs/libcfebmi.so",
                                "forcing_file": "", 
                                "init_config": "config_dir/cat-10_bmi_config_cfe_pass.txt",
                                "allow_exceed_end_time": true,
                                "main_output_variable": "Q_OUT",
                                "registration_function": "register_bmi_cfe",
                                "inputs": {
                                    "atmosphere_water__liquid_equivalent_precipitation_rate": "RAINRATE",
                                    "water_potential_evaporation_flux": "EVAPOTRANS",
                                    "ice_fraction_schaake": "sloth_ice_fraction_schaake",
                                    "ice_fraction_xinan": "sloth_ice_fraction_xinan",
                                    "soil_moisture_profile": "sloth_smp"
                                },  
                                "uses_forcing_file": false
                            }   
                        }, 
                            {
                                "name": "bmi_c++",
                                "params": {
                                    "name": "bmi_c++",
                                    "model_type_name": "SLOTH",
                                    "main_output_variable": "z",
                                    "library_file": "bmi_module_libs/libslothmodel.so",
                                    "init_config": "/dev/null",
                                    "allow_exceed_end_time": true,
                                    "fixed_time_step": false,
                                    "uses_forcing_file": false,
                                    "model_params": {
                                    "sloth_ice_fraction_schaake(1,double,m,node)": 0.0,
                                    "sloth_ice_fraction_xinan(1,double,1,node)": 0.0,
                                    "sloth_smp(1,double,1,node)": 0.0
                                }
                            }
                        }
                    ],
```
</details>

As described in [Required Parameters](#required-parameters), a BMI `init_config` is **refused** on this formulation type. A nested list of sub-formulation configs (in `modules`) is required.  Execution of a formulation time step update proceeds through each module in list order.

### Passing Variables Between Nested Formulations
In addition to using framework-supplied forcings as module inputs, a `bmi_multi` formulation orchestrate the output variable values of one nested module for use as the input variable values of another. This imposes some extra conditions and requirements on the configuration.

#### How Values Are Orchestrated

The `bmi_multi` formulation orchestrates values by pairing all nested module input variables with some nested module or framework-provided output variable.  Paring is done by examining the identifiers for the variables - either a variable's alias configured via `variables_names_map` (see [here](#optional-parameters)) or, if the former wasn't provided, its name - and providing each input with values from an output with a matching identifier.  

E.g., if _module_1_ has an output variable with either a name or configured alias of _et_, and _module_2_ has an input variable with a name or an alias of _et_, then the formulation will know to use _module_1.et_ at each time step to set _module_2.et_.

This imposes several constraints on the configuration:

* an output identifier must be unambiguous *at the level that provides it*, not nessicarily across the whole formulation
  * a variable's name is its default identifier
  * a read is answered by the nearest level offering that name exactly once -- the reading module's own level first, then outward.  So two modules in *different* nestings may share an identifier without contesting it; two in the same level do contest it
  * where a level is contested, three things resolve it: publish one of them under a name of its own with `outputs` on that module (see [Stating What a Slot Reads](#stating-what-a-slot-reads)), configure a mapped alias via the legacy `variables_names_map` (see [here](#optional-parameters)), or name the one meant by the path that reaches it (`cfe/Q_OUT`) -- subject to the reach rule below
  * the same applies when an output name matches a framework-provided forcing value
* each input identifier must be answered by something
  * inputs do not require configured aliases, though an alias or an `inputs` entry may be used to point a slot at the identifier meant (especially for framework-provided forcings)
  * an identifier offered nowhere, or contested everywhere, stops the run and says which modules offered it

#### Look-back and Initial Values

Modules update in the order the configuration lists them.  A module reading an identifier that a module listed *later* produces therefore reads the value that module left at the previous step -- a "look-back".  It is how two modules each needing the other's output are coupled, and it is stated on the reading slot: `"with": "last_step"` (see [Stating What a Slot Reads](#stating-what-a-slot-reads)).  A read running backwards through the configured order is otherwise refused, naming the two modules and the identifier, and offering both remedies: put the producer earlier in that level's `modules`, or declare the read a step behind.  Nothing in the BMI specification restricts when a variable's value may be available, so asking the model cannot tell a deliberate look-back from a module listed in the wrong order; only the configuration can say which was meant.

A look-back leaves the first step with nothing to read, since the producing module has not yet updated.  `initialize` on the reading slot supplies the initial value(s).  **It belongs to the read, not to the variable being read**: two slots reading one identifier may start from different values (one may read the `last_step` and one the current.) A slot whose producer does supply a usable value before its first update needs no `initialize`, it will be read via BMI at initialization.

`initialize` is only meaningful when `"with": "last_step"` is configured; stating it without one is refused.

> [!NOTE]
> `initialize` values are `double`.  A slot holding an array takes a JSON list of them, and the count must match what the model reports for that variable -- a mismatch is refused, naming both sizes.

##### Example Look-Back Config

Below is a partial config example illustrating a look-back setup involving CFE and SoilMoistureProfile (SMP).  CFE is configured first but reads the soil moisture profile SMP produces, so what it reads is SMP's value from the previous time step.  That is stated on the reading slot with `"with": "last_step"`, and because SMP has no value of its own before its first update, `initialize` supplies the value CFE uses on the first step.

```jsonc
{
  "global": {
    "formulations": [
      {
        "name": "bmi_multi",
        "params": {
          "model_type_name": "bmi_multi_cfe_smp",
          "allow_exceed_end_time": true,
          "main_output_variable": "Q_OUT",
          "modules": [
            {
              "name": "bmi_c",
              "params": {
                "model_type_name": "bmi_c_cfe",
                "instance_name": "cfe",
                "library_file": "./ngen/cmake_build/extern-libs/cfe/libcfebmi",
                "init_config": "./configs/cfe/cat-20521.txt",
                "allow_exceed_end_time": true,
                "main_output_variable": "Q_OUT",
                "registration_function": "register_bmi_cfe",
                "uses_forcing_file": false,
                // SMP is configured after this module, so its profile is read a step
                // behind. `initialize` is what CFE reads on the first step.
                "inputs": {
                  "soil_moisture_profile": {
                    "from": "soil_moisture_profile",
                    "with": "last_step",
                    "initialize": 1.2345
                  }
                },
                // what SMP reads, published under names this level chooses
                "outputs": {
                  "SOIL_STORAGE": "soil_storage",
                  "SOIL_STORAGE_CHANGE": "soil_storage_change"
                }
              }
            },
            {
              "name": "bmi_c++",
              "params": {
                "model_type_name": "bmi_smp",
                "instance_name": "smp",
                "library_file": "./ngen/cmake_build/extern-libs/SoilMoistureProfiles/libsmpbmi",
                "init_config": "./configs/smp_cfe/cat-20521.txt",
                "allow_exceed_end_time": true,
                "main_output_variable": "soil_moisture_profile",
                "uses_forcing_file": false,
                "inputs": {
                  "soil_storage": "soil_storage",
                  "soil_storage_change": "soil_storage_change"
                }
              }
            }
          ]
...
```

> [!NOTE]
> `default_output_values` is a legacy entry meaning the same thing, deprecated in favour of the slot form.  It semantically means the same as `"with": "last_step"` and `initialize` for every slot of that level reading the identifier it names. The slot form states the timing where the read is, rather than for every slot at once.

> [!WARNING]  
> Stating the look-back (with no `initialize`) controls *when* the value is taken, but the model may support it. The query to the producer before its first update may fail, and when it does an error says which read could not be answered. Where it quietly hands back whatever it happens to hold, there's no way to determine if that value is a "good" one. So unless the model is explicitly designed to supply a value before its first update, use an explicit `initialize` in the configuration.

### Setting Module Parameters

A `model_params` block written in a module's own `params` sets that module's variables, exactly as it does for a formulation that is not nested.  Within a `bmi_multi`, two further things can be stated.

#### A Parameter Read From Another Module

A parameter may take its value from a variable another module of the same formulation holds, rather than from the configuration:

```jsonc
"model_params": {
  "smcmax": { "source": "module", "from": "SMCMAX" }
}
```

`from` names the variable to read - either an alias given through `outputs` (or the legacy `variables_names_map`), or the model's own name for it.  The name is looked for in the modules of the level holding this one first, then outward through the levels above it, which is the same way an input's `from` is located.  A name offered more than once at the nearest level that offers it is reported as a conflict that the configuration must change.

The value is read **once, before the run begins**, and the reads are ordered among themselves so that a module is read only after every parameter written into it has been written.  A set of parameters that read from each other in a cycle has no such order and is reported.

The variable is queried from the BMI metadata functions and it simply needs to  provide or accept a value for the parameter name after its own `initialize()`. It does not have to be something the model publishes as an output.

#### A Parameter Written On the Composition

A `model_params` block in the `params` of the `bmi_multi` itself has no model of its own to set, so it is applied to **every module beneath it that has a variable of that name** - at any depth, including through nested `bmi_multi` formulations:

```jsonc
{
  "name": "bmi_multi",
  "params": {
    "model_type_name": "example",
    "main_output_variable": "Q_OUT",
    "model_params": {
      // every module beneath that has an "smcmax" gets 0.439
      "smcmax": 0.439,
      // every module beneath that has a "catchment_area" gets the feature's
      "catchment_area": { "source": "hydrofabric", "from": "area_sqkm" },
      // only the module reached by this path
      "cfe/nsubsteps": 3
    },
    "modules": [ /* ... */ ]
  }
}
```

A key may be a bare variable name, which reaches whichever modules have it, or a path through the instance names of the levels, which reaches the one module it names.  Both are read the same way every other name in a `bmi_multi` config is read.

Where more than one level states something about one module's parameter, **the nearest statement wins**: a module's own `model_params` entry overrides one written on the composition holding it, which overrides one written on the composition above that.  Two statements about the same parameter at the *same* distance - writing both `"smcmax"` and `"cfe/smcmax"` on one level are reported as a conflict the configuration much change.

An entry on a composition that reaches no module beneath it changes nothing, and is reported.

Whether any of these reports stops the run is settled by [`parameter_policy`](REALIZATION_CONFIGURATION.md#parameter_policy), and whether a value whose units could not be converted is passed on by [`unit_conversion`](REALIZATION_CONFIGURATION.md#unit_conversion).  Both are written at the top level of the realization config or in the `params` of any formulation or module, and the nearest statement wins.

### Routing Runoff Per Formulation

By default a formulation contributes one runoff to its nexus: its [`main_output_variable`](#required-parameters). `runoff_depth_variables` declares that it contributes several, kept apart all the way to the nexus and to the output written there:

```jsonc
"runoff_depth_variables": ["Q_OUT", "cfe/DIRECT_RUNOFF"]
```

* each entry names a depth produced somewhere beneath the level that states the key, by the model's own name for it, by what a level publishes it as, or by a path that reaches it.
* an entry naming something no module beneath offers stops the run, naming what it could not find.
* each routed value reaches the nexus under its own identity, so a catchment realized as an ensemble contributes one value per member rather than one summed value.
* if specified, it belongs in the **params** config level of the formulation declaring it.

Each routed runoff is written under a directory named for it, rather than all of them sharing one file per nexus. See [nexus output layout](REALIZATION_CONFIGURATION.md#nexus-output-layout-with-multiple-routed-runoffs) for what the run writes and where.

> [!IMPORTANT]
> Handing a runoff to t-route is limited, and the limit differs by how t-route is invoked. Over the **t-route BMI** only what a formulation contributes under *no name of its own* is routed, so declaring `runoff_depth_variables` at all is refused -- name the one to route as the `main_output_variable` of the level producing it instead. Over the **nexus output files** a run declaring more than one is warned about and continues, routing only the directory t-route's own configuration names. See [Routing more than one runoff](PYTHON_ROUTING.md#routing-more-than-one-runoff-per-catchment).

### Stating What a Slot Reads

`variables_names_map` (see [Optional Parameters](#optional-parameters)) gives one map for inputs and outputs alike, so which direction an entry means can only be determined by asking the model. Two directed keys state it explicity, and **replace it**: `variables_names_map` is deprecated and warns once per run, though it is still read.  Within a `bmi_multi`, write the directed keys instead:

```jsonc
"params": {
  "instance_name": "cfe",
  // what each input slot reads, by identifier
  "inputs": {
    "water_potential_evaporation_flux": "potential_evapotranspiration",
    // a slot needing more stated about it takes the row form
    "soil_moisture_profile": {
      "from": "smp_output",
      "with": "last_step",
      "initialize": 1.2345
    }
  },
  // what each of this module's variables is published as
  "outputs": { "Q_OUT": "cfe_runoff" }
}
```

* `inputs` — `{ "<the model's input slot>": "<the identifier it reads>" }`. A value may be a path, which names the module to read from rather than only the variable.
  * **How far a path reaches.** A path is read relative to the level that *wrote* it, and may not step into a composition that level does not hold.  Written on a module, a path may name a sibling module (`prod/Q_OUT`) but **not** reach inside a sibling nesting (`sub/prod/Q_OUT` is refused).  To name something inside a nesting, write the `inputs` entry on a level that holds that nesting -- an entry written there is carried down to every module beneath that declares the slot, and its paths are read from that level.  The same path text is therefore legal at one level and refused at another.
  * a value published *out* of a nesting *is* reachable by its bare name: the search walks outward, so a nesting exposing a name makes it available to its siblings.  Reaching *into* a nesting is what the rule above bounds.
  * `from` — what the slot reads, as the bare form states it.
  * `with` — `"current_step"` (the default) takes the value *after* the producer's update, which is what makes the producer run first. `"last_step"` takes it at the step boundary, which binds no order and is how a read "backwards" through the configured order is stated.
  * `initialize` — the value to stand in with before the first step. Only meaningful with `"with": "last_step"`, and stating it without is refused.
* `outputs` — `{ "<the model's variable>": "<what this level publishes it as>" }`. The published name is what another module's `inputs` asks for, and what `output_variables` selects.
* `instance_name` — what this level calls the module. It is how a path addresses it (`cfe/Q_OUT`), and what a module's identity is composed from. Without one a module answers to its `model_type_name`, so two modules running the same model need names. It may not contain `@`, `/` or `:`, which separate the levels of an identity.

> [!NOTE]
> A read is answered by the nearest level that offers the name exactly once: the module's own level first, then outward. A level where two modules offer one name is passed over rather than guessed at, and the search continues outward; a name offered nowhere, or contested everywhere, stops the run and says which modules offered it.
