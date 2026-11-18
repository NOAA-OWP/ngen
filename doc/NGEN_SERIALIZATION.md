# ngen Serialization

> **Status**: version 0.2 — both save (`NgenSerializationProtocol`) and restore (`NgenDeserializationProtocol`) are implemented and tested in `test_bmi_protocols` and `test_serialization`. v0.2 introduces the engine-agnostic `ngen::serialization` library and routes both protocols through an abstract `RecordBackend` (default: `FileBackend`); the on-disk `wire_version=1` format is unchanged.

This document covers ngen's **internals** for checkpoint/restore: the wire
format the engine writes, how the protocol is configured in a realization,
how it plugs into the simulation loop, and how it scales.

For the protocol spec itself — reserved BMI variables, unit conventions,
and what a model implementer needs to provide — see
[`BMI_SERIALIZATION_PROTOCOL.md`](BMI_SERIALIZATION_PROTOCOL.md).

For backend implementation details, see
[`include/utilities/serialization/README.md`](../include/utilities/serialization/README.md).

---

## Engine behavior with non-conforming models

How ngen handles a model that does not implement the protocol is fully
determined by the realization config:

- **No `serialization` block configured.** The engine's
  `checkpoint_state` and create-time restore calls still fire but
  short-circuit immediately on the protocol's "not configured" path.
  No warning, no error — non-conforming models run exactly as they
  did before the protocol existed.
- **`serialization` configured with `fatal: false`.** The engine
  emits a warning on stderr and silently disables checkpointing for
  that module. The rest of the simulation proceeds.
- **`serialization` configured with `fatal: true`** (the default).
  The engine fails fast: `check_support()`'s `INTEGRATION_ERROR` —
  the signal for "the model is loaded but its declared units don't
  match the protocol's reserved variables" — escalates to a
  `PROTOCOL_ERROR` that propagates out of `initialize()` so the
  driver surfaces the misconfiguration rather than silently
  disabling. Other probe failures (such as a null or uninitialized
  model) always stay on the warn-and-disable path and surface at
  the first real `run()` call as an `UNITIALIZED_MODEL` error — the
  escalation is scoped specifically to the conformance check.

The practical implication: a non-conforming model is still usable in
every other mode of operation; the only cost is that any user
requesting checkpoints from that model has to either disable the
protocol (`save.check: false` / `restore.check: false`) or clear
`fatal` to fall back to the warn-and-disable path.

---

## Wire Format

A checkpoint file is a concatenation of records, each laid out as a
fixed-size prefix followed by raw id bytes and raw payload bytes:

```
[ 39-byte prefix ][ id_length bytes of raw id ][ payload_length bytes of opaque payload ]
[ 39-byte prefix ][ id_length bytes of raw id ][ payload_length bytes of opaque payload ]
...
```

External tooling can identify a checkpoint file by inspection: every
record begins with the four ASCII bytes `N`, `G`, `S`, `R`. A hex dump
or `file(1)` matcher needs nothing else to recognize the format.

The prefix layout for `wire_version = 1` (39 bytes, little-endian,
no compiler padding):

```
offset    size  field                  type    notes
--------  ----  ---------------------  ------  --------------------------------
[0..4)      4   magic                  uint32  'NGSR' bytes-on-disk (N,G,S,R)
[4..5)      1   wire_version           uint8   prefix-layout version (= 1)
[5..13)     8   time_step              int64   simulation step counter
[13..21)    8   simulation_timestamp   int64   simulated time, signed seconds
                                                since the Unix epoch (1970-01-01 UTC)
[21..29)    8   checkpoint_epoch       int64   wall-clock time of the save event,
                                                signed seconds since Unix epoch
[29..31)    2   id_length              uint16  bytes of id that follow
[31..39)    8   payload_length         uint64  bytes of payload that follow
```

The in-memory record value type mirrors the wire fields:

```cpp
struct SerializationRecord {
    std::string       id;                       // Context::id (e.g. catchment compound id)
    int64_t           time_step            = 0; // simulation step counter
    int64_t           simulation_timestamp = 0; // sim time, signed seconds since Unix epoch
    int64_t           checkpoint_epoch     = 0; // wall-clock time of the save event
    std::vector<char> payload;                  // bytes from GetValue(ngen::serialization_state)
};
```

### Two timestamps, not one

`simulation_timestamp` is the moment in the model's universe being
captured. `checkpoint_epoch` is the wall-clock time at which the
operator triggered the save event. The two values diverge in every
nontrivial run: a reanalysis modeling 1950 saved in 2026 has
`simulation_timestamp` in the past and `checkpoint_epoch` in the
present; a forecast run sees the reverse; a restart re-run shares
`simulation_timestamp` with the original records but carries a later
`checkpoint_epoch`. Storing both per-record makes any single record
self-describing — it can answer both "what simulated moment is this?"
and "when did the operator save this?" without consulting the
surrounding filesystem layout (which not every backend preserves
identically across copy, concatenation, or format migration).

ngen stamps `simulation_timestamp` with the step's output time `T`,
the same time as that step's row in the output files. A record holds
the state shown in output row `T`, valid from `T` until the next
output; a run continuing from it starts at `T + output_interval`.
`time_step` is that step's index within the saving run. For a run
ending at 12:00 with hourly output, the record saved after the last
step has a `simulation_timestamp` of 11:00.

### Wire-format version

The prefix carries exactly one version field, `wire_version`, covering
the prefix-layout itself. Any change to the prefix's fields, widths,
or field semantics (e.g. switching `simulation_timestamp` from seconds
to milliseconds) bumps `wire_version` and readers branch on it to
select the appropriate parser. Currently `wire_version == 1`.

The wire format does **not** carry a payload-schema version. The
payload is opaque to the protocol library — the library never
interprets the bytes, so it cannot enforce or detect a payload-schema
mismatch on behalf of the model. Model authors who want payload
versioning embed their own header inside the payload bytes; see the
"Recommended: defensive payload format" section of
`BMI_SERIALIZATION_PROTOCOL.md`.

### Key properties

- **Single shared file, multiple writers.** All protocol instances
  pointed at the same `path` append to the same file. Cross-instance
  coordination (threads or MPI ranks writing to one file) is not the
  protocol's responsibility — see the Thread and Process Safety
  discussion in the Scaling Considerations section.
- **Self-contained records.** Each `write_record()` call produces
  one prefix + id + payload sequence. The prefix's length fields
  tell a reader exactly how many bytes belong to this record, so the
  next record's prefix is always at a known offset from the current
  one.
- **Truncation tolerance.** A partially-written trailing record —
  from a crashed writer or a torn filesystem append — is detected via
  a short read at any field boundary (anywhere inside the prefix, the
  id bytes, or the payload bytes) and surfaces as a clean
  end-of-stream, not as an exception. Every complete record preceding
  the tear is readable.
- **Magic-byte file identification.** The four bytes "NGSR" at offset 0
  of every prefix make checkpoint files identifiable by external
  tooling without any library dependency. A reader encountering a
  non-NGSR magic at a record boundary throws with a clear "this is not
  a v0.2 record stream" diagnostic — corruption is distinguished from
  truncation.
- **Cross-host portability.** The prefix's integer fields are written
  in little-endian order, so the bytes on disk are identical
  regardless of host endianness or word size. The signed fields
  assume two's-complement representation; canary tests in
  `test_bmi_protocols` verify this at run time on each deployment
  host. Payload portability is the model's responsibility — see
  `BMI_SERIALIZATION_PROTOCOL.md`.
- **Uniqueness is a caller convention, not a protocol guarantee.** The
  save protocol does not check for, or prevent, duplicate
  `(id, time_step)` records — callers that fire `run()` twice at the
  same step for the same id will write two records. Well-behaved
  drivers produce exactly one record per `(id, time_step)` pair;
  restore tooling that encounters duplicates returns the first match
  found (for fixed-step and timestamp modes) or the highest step seen
  (for "latest" mode).
- **Timestamp matching.** Restore may key on `simulation_timestamp`
  instead of `time_step`; the match is numeric (not string), done
  against the `int64_t` value parsed from `Context::timestamp`. The
  save and restore sides both parse their respective `timestamp`
  configuration strings through the same rule (`std::stoll`, with
  unparseable strings mapping to 0), so as long as the caller emits
  the same encoding on both sides, the round-trip is exact.

See `include/utilities/bmi/serialization_record.hpp` for the
`SerializationRecord` definition and the `write_record` /
`read_next_record` / `read_record_length` / `read_record_metadata`
helpers. The prefix layout itself lives in the library-internal
header `src/utilities/bmi/wire_format.hpp`.

---

## Save Protocol: `NgenSerializationProtocol`

### Configuration

```json
"serialization": {
    "path": "/path/to/shared.ckpt",
    "save": {
        "check":     true,
        "frequency": 1,
        "fatal":     true
    }
}
```

Keys:

- `path` — *string, shared at the top level; optional.* Default output
  file into which all protocol instances append their records. Used
  when `save.path` is not set. Required (either here or under `save`)
  when `save.check` is true.
- `save.path` — *string, optional.* Overrides the top-level `path` for
  the save direction. Lets a run restore from one file and save to
  another (see [Split save/restore paths](#split-saverestore-paths)).
- `save.check` — *bool, default true when the `save` block is present.*
  Master enable for the save-side protocol.
- `save.frequency` — *int, default 1.*
    - `> 0` : checkpoint every N time steps (step % N == 0 fires).
    - `< 0` : checkpoint only at the final time step.
    - `0`   : disabled (equivalent to `check: false`).
- `save.fatal` — *bool, default true.* On a non-conforming model at
  load time, or an I/O or BMI failure during `run()`, `true` raises a
  `PROTOCOL_ERROR` (fatal); `false` logs a `PROTOCOL_WARNING` and
  disables the protocol for that module.

Absent `serialization` block, or absent `save` sub-block, disables the
save protocol silently.

### Support detection

`check_support()` is a **metadata-only** probe that validates, for each
of the four reserved names:

1. The model recognizes the name (`GetVarUnits(name)` succeeds).
2. The returned unit string matches the expected value above exactly.

Either failure is reported as `INTEGRATION_ERROR` naming the specific
variable that failed and the mode of failure (unknown vs
wrong-unit). The probe does **not** invoke any `SetValue` or
`GetValue(state)` — it performs no mutation or state read on the model.
This honors the principle that the ngen engine is the sole coordinator
of BMI state mutation.

### Operation

Each `run()` call gated by the configured frequency drives the capture
sequence against the model:

```
int64_t size = 0;
SetValue(ngen::serialization_create, &trigger)
GetValue(ngen::serialization_size,   &size)       // expect size > 0
GetValue(ngen::serialization_state,  buffer)      // buffer.size() == size
--- append SerializationRecord{ctx.id, ctx.current_time_step, buffer} to `path` ---
SetValue(ngen::serialization_free,   &trigger)
```

The `id` and `time_step` come from the `Context` provided by the engine,
so multiple entities driving the same protocol instance write records
keyed by their respective feature ids.

On any BMI or I/O failure, control returns early with the appropriate
`PROTOCOL_ERROR` / `PROTOCOL_WARNING`. A best-effort `SetValue(free)` is
attempted to avoid leaking the internal buffer even in error paths.

### Size variable width — how the engine composes with narrower models

The engine always reads and writes `ngen::serialization_size` into an
`int64_t`, regardless of what the model reports for `GetVarType`.
The protocol spec's ["Width of the size variable"](BMI_SERIALIZATION_PROTOCOL.md#width-of-the-size-variable)
section lists the per-language declarations model authors *should* use; However, in any of the supported language adapters, a model *could* use either 32 bit or 64 bit ints, and the zero initialization of the framework's `int64_t size` variable, and little endian systems, means the 32 bit int case still works correctly, up to the point the *model* code potentially overflows the 32 bit int value. 

- **`int64`-typed models (C, C++, Python).** The adapter marshals
  the full `sizeof(int64_t)` bytes verbatim in both directions.

- **`integer`-typed Fortran models (simple path).** The
  Bmi_Fortran_Adapter dispatches to `set_value_int` / `get_value_int`,
  which move `c_int`-typed arrays across the language boundary. On
  save, the engine's `int64_t size = 0` starts fully zeroed; the
  shim writes exactly `sizeof(c_int)` bytes into the low end of
  that slot. On little-endian systems those low bytes ARE the low
  half of the int64, and the untouched high half stays zero — the
  engine reads the correct int64 for any value the model could
  express in its own `integer` type (i.e. up to `INT32_MAX`). On
  restore the shim reads back the same low bytes of the engine's
  int64, which is correct for any value the model could have
  produced. The zero-init on the engine's side and the LE byte
  layout on the system are required for this to work correctly.

- **Wide-path Fortran models (launder).** Models should report the pair
  `(GetVarItemsize = c_sizeof(0_c_int), GetVarNbytes = c_sizeof(0_c_int64_t))`,
  which drives the shim to marshal two `c_int`s — the full 8 bytes
  of the int64 across the boundary. See the protocol spec for the
  `transfer` idiom on the model side.

If a future BMI Fortran binding gains a `set_value_int64`
method, the wide-path launder becomes unnecessary — Fortran models
could then declare the size as `integer(kind=c_int64_t)` directly.

---

## Restore Protocol: `NgenDeserializationProtocol`

### Configuration

```json
"serialization": {
    "path": "/path/to/shared.ckpt",
    "restore": {
        "check":     true,
        "step":      "latest",
        "timestamp": "1448928000",
        "fatal":     true
    }
}
```

Keys:

- `path` — *string, shared at the top level; optional.* Default input
  file (typically the same file the save protocol writes into). Used
  when `restore.path` is not set. Required (either here or under
  `restore`) when `restore.check` is true.
- `restore.path` — *string, optional.* Overrides the top-level `path`
  for the restore direction. Lets a run read a prior checkpoint from
  one file and write its own to another (see
  [Split save/restore paths](#split-saverestore-paths)).
- `restore.check` — *bool, default true when the `restore` block is
  present.* Master enable for the restore-side protocol.
- `restore.step` — *string, default `"latest"`.* Either the literal
  sentinel `"latest"` (the highest step present for the entity's id in
  the file, chosen per formulation; see
  [Restart semantics](#restart-semantics-hot-start-and-resume)) or a
  numeric step string (e.g. `"5"`). An integer is also accepted.
- `restore.timestamp` — *string, optional.* If set, restore selects the
  record whose `simulation_timestamp` equals this time (instead of
  matching `time_step`). Accepts seconds since the Unix epoch or
  `"YYYY-MM-DD HH:MM:SS"` (UTC). An unparseable value disables restore,
  or raises an error when `fatal` is true. **If both `timestamp` and
  `step` are specified, `timestamp` wins.**
- `restore.fatal` — *bool, default true.* On a non-conforming model at
  load time, or a missing record, missing file, or BMI failure during
  `run()`, `true` raises a `PROTOCOL_ERROR` (fatal); `false` logs a
  `PROTOCOL_WARNING` and disables the protocol for that module.

Both `save` and `restore` sub-blocks may appear together; by default
they share the top-level `path`. Either sub-block may be absent to
disable that direction. When the two directions need different files,
use per-direction `path` overrides — see below.

### Split save/restore paths

The top-level `path` is a shared default. A `path` inside either
sub-block overrides it for that direction only:

```json
"serialization": {
    "save":    { "check": true, "path": "/scratch/run_042.ckpt" },
    "restore": { "check": true, "path": "/warm_starts/run_041.ckpt", "step": "latest" }
}
```

Because `FileBackend::create` is a path-keyed get-or-create (see
[Key properties](#key-properties)), split paths resolve to two
independent `FileBackend` instances — the restore-side in-memory
index reads the source file, and save-side appends land in the
destination. Neither direction sees the other's file.

If the top-level `path` is present *and* a sub-block also declares
`path`, the sub-block value wins for that direction. A configuration
may set only the top-level `path`, only one or both sub-block `path`s,
or any combination — an enabled direction that ends up with no
resolved path warns and disables (matching the pre-split behavior).

### Support detection

`check_support()` uses the same **metadata-only** probe as the save
protocol: for each reserved name, confirm the model recognizes it and
reports the exact expected unit string. No `SetValue` or `GetValue`
is performed against the model during support detection.

In particular, `SetValue(ngen::serialization_state, ...)` — the one
operation the restore protocol actually drives at `run()` time — is
*not* probed. Doing so would mutate the model's computed state at init,
which is the engine's responsibility, not a support probe's. The
trade-off is that a model whose state-write implementation is broken
will only surface the failure at the first real `run()` call.

### Operation

Each `run()` scans `path` for a `SerializationRecord` matching the
entity's `ctx.id` and the configured match mode:

- **Timestamp** (if `restore.timestamp` is set): the record whose
  `simulation_timestamp` equals the parsed value of the
  `restore.timestamp` configuration string. Wins over `step` if both
  are configured.
- **`"latest"`** (default when only `step` is set, or neither key is
  specified): the record with the highest `time_step` for that id.
- **Fixed step** (when `step` is a numeric value): the record whose
  `time_step` exactly equals the value.

On a match, the protocol calls the restore-side ordered functions:

```
int64_t nbytes = record.payload.size();
SetValue(ngen::serialization_size,  &nbytes)                   // provide byte count
SetValue(ngen::serialization_state, record.payload.data())     // deliver the bytes
```

The `SetValue(ngen::serialization_size)` step gives the model the incoming byte count
before it has to accept the payload — see the save/restore
symmetry described in the protocol spec's step 5. The model then
reads the bytes and restores its own computed state.
`ctx.current_time_step` is not used by this protocol; the step that
matters is the one embedded in the record, controlled by
`restore.step`.

Missing-id, missing-step, and missing-file are all reported via
`PROTOCOL_{ERROR,WARNING}` depending on `fatal`, with a message naming
the id (and step if pinned).

---

## Combined save + restore example

A realization configuration for an ensemble that both checkpoints
every step and restores from the latest record at start:

```json
"serialization": {
    "path": "/var/run/ngen/checkpoint.ckpt",
    "save": {
        "check":     true,
        "frequency": 1,
        "fatal":     true
    },
    "restore": {
        "check": true,
        "step":  "latest",
        "fatal": true
    }
}
```

Because both directions share `path`, records appended by save are the
same ones that restore reads back. Per-entity isolation is maintained
by tagging each record with `ctx.id` (an engine-level *compound
identity*, described below); multiple entities sharing one file
round-trip independently.

---

## Restart semantics: hot start and resume

A restore uses the record's state as the model's initial condition at
the run's `start_time`. This is a **hot start**: the record may come
from any simulated time, and the run's forcings follow the run's own
clock from `start_time`. After restoring, ngen re-anchors its mapping
from model time to forcing time, so this holds whether or not a
model's serialized state includes the model's own clock.

What a model does with a restored clock internally (calendar,
day-of-year, step counters) is up to the model. Under the hot start and
resume mechanics described here, ngen re-anchors forcings but doesn't
change the model's clock, so a model that restores its clock sees the
saving run's time, which may not match this run's `start_time` (see
[Not supported yet](#not-supported-yet)).

Records carry the output time of the step that produced them (see
[Two timestamps, not one](#two-timestamps-not-one)), so choosing a
state means choosing an output row: restoring `T` gives the state
shown in output row `T`.

### Hot start

Start a run at `S` from the state in output row `T`:

```json
"time":          { "start_time": "S", "end_time": "...", "output_interval": 3600 },
"serialization": { "path": "/runs/source.ckpt", "restore": { "timestamp": "T" } }
```

`S` can be any time. `S = T + output_interval` continues exactly where
that state left off.

### Resume

To continue a run that ended at `E`, start the new run at `E` and
restore the previous run's last output row, `E - output_interval`:

```json
// Run 1: saves once, after its last step (the 11:00 output row).
"time":          { "start_time": "2015-12-01 00:00:00", "end_time": "2015-12-01 12:00:00", "output_interval": 3600 },
"serialization": { "path": "/runs/day1.ckpt", "save": { "frequency": -1 } }

// Run 2: starts where run 1 ended, from run 1's last output row.
"time":          { "start_time": "2015-12-01 12:00:00", "end_time": "2015-12-02 00:00:00", "output_interval": 3600 },
"serialization": { "path": "/runs/day1.ckpt", "restore": { "timestamp": "2015-12-01 11:00:00" } }
```

Run 2's first output is the 12:00 step, computed from run 1's final
state.

### Guaranteed consistent restore

To make sure every formulation starts from the same saved time, or the
run doesn't start at all:

```json
// Top level of the realization config, not inside a formulation.
"serialization": {
    "path": "/runs/day1.ckpt",
    "restore": { "timestamp": "2015-12-01 11:00:00", "fatal": true }
}
```

- **Realization level.** Every formulation, including multi-formulation
  submodules, inherits this block. Don't override `restore` per
  formulation, except to switch it off for modules with no state (see
  [Modules with no state](#modules-with-no-state)).
- **Explicit `timestamp`, not `"latest"`.** Each formulation restores
  the record at exactly that time.
- **`fatal: true`** (the default). A formulation with no record at that
  time, or whose model doesn't support the protocol, stops the run at
  startup instead of starting from its initial state.
- **One source run per file.** If several runs saved the same time into
  one file, each formulation takes its most recently written record.
  Restoring from a file written by a single run (for example with
  [split save/restore paths](#split-saverestore-paths)) avoids mixing
  runs.

### Modules with no state

A module with nothing to restore (e.g. SLoTH, or a module that only
supplies forcings) usually doesn't implement the protocol, so under
`fatal: true` it would stop the run. Give it its own `serialization`
block with restore switched off:

```json
"modules": [
    {
        "name": "bmi_c++",
        "params": {
            "model_type_name": "bmi_c++_sloth",
            "serialization": { "restore": { "check": false } }
        }
    },
    { "name": "bmi_c", "params": { "model_type_name": "bmi_c_cfe" } }
]
```

A formulation's or submodule's own `serialization` block replaces the
inherited one entirely, so this module neither saves nor restores, and
with `check` false its support isn't probed. The other modules still
inherit the realization-level block. Only do this for modules with no
state: on a stateful module it skips the restore silently, and that
module starts from its initial state.

### `"latest"`

`"latest"` picks the highest-step record for each formulation
independently. When the file comes from one run that finished and
saved its last step, every formulation gets that run's final record,
and `"latest"` behaves like the resume recipe. If the file holds
records from an interrupted run or from several runs, formulations can
be restored from different times. Use the
[guaranteed consistent restore](#guaranteed-consistent-restore) recipe
when the result needs to be guaranteed.

### Not supported yet

- Resuming mid-simulation with the original `start_time` (e.g. crash
  recovery at step *k*). Restart from the last saved time with the
  resume recipe instead.
- Telling the model what time it is at restore, or whether to keep a
  restored clock.
- State outside BMI formulations (e.g. routing) is not saved or
  restored.

---

## Identity Convention: `compound_id()`

Every BMI formulation has a `compound_id()` accessor (defined on
`Bmi_Formulation`) that yields a string the engine uses to tag
protocol records. The convention:

| Formulation shape | `compound_id()` format | Example |
|---|---|---|
| Single-BMI formulation | `<feature-id>@<instance-name>:<model_type_name>` | `cat-1@baseline:bmi_c_cfe` |
| Multi-BMI submodule    | `<composing-compound>/<instance-name>:<submodule-mtn>` | `cat-1@ensemble:noahowp_cfe/cfe-A:bmi_c_cfe` |

Where:

- **feature-id** — the catchment / feature identifier (e.g. `cat-1`),
  separated from the formulation by `@`. Everything after the `@` is
  the formulation identity, which has the same shape at every depth.
- **composing-compound** — the `compound_id()` of the formulation
  that builds this submodule. A submodule's compound is its
  composer's with one segment appended, which is what lets the
  convention recurse to any depth.
- **instance-name** — which instance of a model this is, where
  `model_type_name` says which model. Three rules settle it, in order:

  1. A formulation that gives itself an `instance_name` is called
     that, wherever it sits.
  2. One that gives itself none and is composed takes its own
     `model_type_name`. A composition names every module it builds,
     and names it by what it runs where the module said nothing.
  3. One that gives itself none and is composed by nothing is called
     `unnamed-instance`. That is the entry in the realization's
     `formulations` block, and it is the only formulation this rule
     can reach: a composition always names what it builds, so no
     composed module arrives here unnamed.

  What kind of formulation it is never enters. A `bmi_multi` and a
  direct module are settled by the same three rules, and either can be
  the one the realization names.

  None of the three is a position, which is deliberate. A position
  moves when the `modules` list is reordered or a sibling is removed,
  so a module would look for its saved state under a key that by then
  names a different module. A name does not move, which is what lets a
  later run reproduce the path to one member and pick its state back up.
- **submodule-mtn** — the submodule's own `model_type_name` from its
  `params` block.

Structural notes:

- The key reads outermost first, and each `/`-introduced segment is
  one level of nesting: no `/` means a formulation run directly for
  a feature, one means a submodule of a multi, two a submodule of a
  multi nested inside another, and so on. The separator is `/` and
  not `.` because a `model_type_name` may itself contain a `.` — a
  `bmi_python` formulation's `model_type_name` conventionally mirrors
  the dotted module path of its class — which would otherwise read as another level.
- Every `model_type_name` in the key is user-controlled in the
  realization JSON, so the key naturally distinguishes different
  formulation setups without the protocol having to derive a
  signature. Rename a multi and its submodule records become
  unreachable — intentional composition safety.
- The key is written verbatim into records and matched exactly on
  restore, so how it is spelled is itself a compatibility surface. This
  spelling is new, for composed and direct formulations alike: no
  record written by an earlier ngen can be restored.
- An `instance_name` may contain none of `@`, `/` or `:`, refused when the
  formulation is built. The same holds for a `model_type_name` configured
  under a multi. A top-level `model_type_name` and the feature id are not
  checked for `/` or `:`.

### How the compound gets set

`Bmi_Multi_Formulation::init_nested_module` reads each submodule's
`model_type_name` from its config map and calls
`set_compound_id(<own-compound>/<instance-name>:<sub-mtn>)` on the
submodule **before** `create_formulation()` runs. That ordering
matters — the restore hook at the end of `create_model()` (see
below) needs the compound already in place.

Single-BMI formulations don't call `set_compound_id`; the default
composition wins inside `compound_id()` — the feature, then the one
level the formulation is on it, named by its `instance_name` or by
`unnamed-instance` where it gave none. That stand-in is only ever
reached this way: a submodule is named by the composition that builds
it, which never leaves the name empty.

`this->id` is not rewritten by any of this. It remains the feature
identifier used by non-protocol code paths (output file naming,
forcing lookup, logs). The compound is a derived view.

---

## Engine Integration

The protocol plugs into two well-defined ngen lifecycle points.

### Save — per-timestep from `Layer`

`Catchment_Formulation` grows a virtual `checkpoint_state(iteration,
total_steps, timestamp)` alongside `check_mass_balance`, overridden
on:

- `Bmi_Module_Formulation` — builds a `Context` with
  `ctx.id = compound_id()` and runs
  `Protocol::SERIALIZATION`.
- `Bmi_Multi_Formulation` — `final` override that iterates its
  submodules and forwards the call. The enclosing multi has no state
  of its own to checkpoint.

The simulation driver — `ngen::Layer::update_models` defined in
`src/core/Layer.cpp` (the declaration lives in
`include/core/Layer.hpp`) — invokes it once per timestep, immediately
after `check_mass_balance`:

```cpp
response = r_c->get_response(output_time_index,
                             simulation_time.get_output_interval_seconds());
r_c->check_mass_balance(output_time_index,
                        simulation_time.get_total_output_times(),
                        current_timestamp);
r_c->checkpoint_state(output_time_index,
                      simulation_time.get_total_output_times(),
                      current_timestamp);
```

`current_timestamp` is the step's output time, so a record carries
the same time as the output row for the state it holds.

When `serialization.save` is unconfigured or disabled, the protocol's
`run()` short-circuits; the steady-state cost is one virtual dispatch
per formulation per timestep.

### Restore — once at the end of `create_model`

Restore is not a per-timestep hook — it fires exactly once, inside
`Bmi_Module_Formulation::inner_create_formulation`, right after the
`NgenBmiProtocols` container is constructed:

```cpp
bmi_protocols = models::bmi::protocols::NgenBmiProtocols(
    get_bmi_model(), properties);

// Engine-driven restore.
models::bmi::protocols::Context restore_ctx{
    /*current_time_step*/ 0,
    /*total_steps*/       0,
    /*timestamp*/         "create_model",
    /*id*/                compound_id()
};
bmi_protocols.run(
    models::bmi::protocols::Protocol::DESERIALIZATION,
    restore_ctx);
```

No additional virtual on the formulation base is needed — the engine
drives restore implicitly as part of the formulation's own
construction. Multi submodules inherit this behavior: each
submodule's `inner_create_formulation` is called from
`init_nested_module`, and by that point `compound_id()` already
returns the injected key, one level deeper than the composing
formulation's own.

`ctx.current_time_step`, `ctx.total_steps`, and `ctx.timestamp` are
not used for record matching — the record to restore is selected by
`serialization.restore.step` or `serialization.restore.timestamp`
from config. The placeholder values here exist only for error-message
context should restore fail.

Immediately after the restore, if the model's current time no longer
equals its start time (its serialized state included its clock), the
formulation re-anchors its forcing offset so the restored model time
maps to the run's `start_time`. Without this, forcing reads would be
shifted by the time elapsed in the saving run. See
[Restart semantics](#restart-semantics-hot-start-and-resume).

### Lifecycle summary

```
Formulation_Manager config parsing
  │
  ├─ for each formulation (catchment or multi):
  │    │
  │    ├─ Bmi_Module_Formulation::create_formulation
  │    │    ├─ BMI model Initialize()
  │    │    ├─ NgenBmiProtocols constructed (parses serialization cfg)
  │    │    └─ Protocol::DESERIALIZATION run()       ← restore here
  │    │
  │    └─ (Bmi_Multi_Formulation: above runs once per submodule)
  │
  └─ Layer::update_models per timestep:
       │
       └─ for each catchment:
            ├─ get_response()
            ├─ check_mass_balance()
            └─ checkpoint_state()                     ← save here
                 └─ Protocol::SERIALIZATION run()
```

---

## Worked Example — multi-BMI formulation with save + restore

```json
{
    "catchments": {
        "cat-1": {
            "formulations": [
                {
                    "name": "bmi_multi",
                    "params": {
                        "model_type_name": "bmi_multi_noahowp_cfe",
                        "modules": [
                            { "name": "bmi_fortran",
                              "params": { "model_type_name": "bmi_fortran_noahowp",
                                          /* ... */ } },
                            { "name": "bmi_c",
                              "params": { "model_type_name": "bmi_c_cfe",
                                          /* ... */ } }
                        ],
                        "serialization": {
                            "path": "/var/run/ngen/cat-1.ckpt",
                            "save":    { "check": true, "frequency": 1, "fatal": true },
                            "restore": { "check": true, "step": "latest", "fatal": true }
                        }
                    }
                }
            ]
        }
    }
}
```

Running this realization will produce checkpoint records keyed:

- `cat-1@unnamed-instance:bmi_multi_noahowp_cfe/bmi_fortran_noahowp:bmi_fortran_noahowp`
- `cat-1@unnamed-instance:bmi_multi_noahowp_cfe/bmi_c_cfe:bmi_c_cfe`

Neither submodule gave itself an `instance_name`, so each is called by
what it runs and both halves of its level read the same. Giving one an
`instance_name` changes only that half — `.../gauged:bmi_c_cfe`.

Each submodule of `cat-1` saves every timestep and, on restart from
the same file, restores the latest record matching its compound id.

If the same realization contained a second catchment `cat-2` with a
different formulation lineup, its records would use its own
model_type_name(s) — so `cat-1.ckpt` and `cat-2.ckpt` may either be
separate files or share a single path; tagging by compound id keeps
them disambiguated either way.

---

## Realization-Level (Global) Configuration

The `serialization` block in the example above lives inside a single
catchment's formulation params, which is legal but noisy — a
hydrofabric with hundreds or thousands of catchments shouldn't need
that many copies of the same checkpoint settings, because nothing
about serialization is actually per-feature (file path, frequency,
save/restore semantics are all realization-wide decisions).

### Top-level placement

Lift the `serialization` block to the **top of the realization JSON**,
as a sibling to `global`, `time`, and `catchments`:

```json
{
    "global":  { "formulations": [ /* ... */ ], "forcing": { /* ... */ } },
    "time":    { "start_time": "2015-12-01 00:00:00",
                 "end_time":   "2015-12-31 23:00:00",
                 "output_interval": 3600 },

    "serialization": {
        "path": "/var/run/ngen/checkpoint.ckpt",
        "save":    { "check": true, "frequency": 1, "fatal": true },
        "restore": { "check": true, "step": "latest", "fatal": true }
    },

    "catchments": {
        "cat-1": { "formulations": [ /* no serialization block needed */ ] },
        "cat-2": { "formulations": [ /* ... */ ] },
        "cat-3": { "formulations": [ /* ... */ ] }
    }
}
```

`Formulation_Manager` parses this top-level block once at startup.
For every catchment it constructs — whether through a per-catchment
formulation config or the global-fallback path — the block is
injected into that formulation's params right before
`create_formulation()` runs. `Bmi_Multi_Formulation` then propagates
it into each submodule's params during submodule setup (each submodule
owns its own `NgenBmiProtocols` and therefore needs the config
locally).

### Precedence

Per-formulation entries always win. If a catchment explicitly sets
`params.serialization`, the realization-level block is ignored for
that catchment — useful for one-off overrides (e.g. a debugging path,
or disabling checkpoint for a single problematic module).

```json
{
    "serialization": {
        "path": "/var/run/ngen/global.ckpt",
        "save": { "check": true, "frequency": 1, "fatal": true }
    },
    "catchments": {
        "cat-noisy": {
            "formulations": [{
                "name": "bmi_c",
                "params": {
                    "model_type_name": "bmi_c_cfe",
                    "serialization": { "save": { "check": false } }
                }
            }]
        }
    }
}
```

Here `cat-noisy` opts out of checkpointing while every other catchment
inherits the realization default.

### Absent block

If no `serialization` block is present at the top level and no
catchment supplies one in its params, no serialization happens —
identical to the pre-feature behavior of ngen. The engine's
`checkpoint_state` and `create_model` restore calls still fire, but
the protocols inside are silently disabled and return immediately.

### Path templating

The realization-level `serialization.path` is passed through
`utilities::resolve_path_tokens` before being injected into any
formulation's params. The following tokens, written with exact
double-brace syntax and no whitespace, are expanded at config-load
time:

| Token       | Resolves to                                         |
| ----------- | --------------------------------------------------- |
| `{{rank}}`  | MPI rank (0 for non-MPI builds or uninitialized MPI)|
| `{{pid}}`   | POSIX process id                                    |
| `{{host}}`  | First label of the host name (max 63 chars)         |
| `{{date}}`  | Local date at startup, `YYYYMMDD`                   |

Unknown `{{...}}` tokens are left untouched so a typo doesn't silently
vanish.

Example — per-rank, per-day checkpoint file:

```json
{
    "serialization": {
        "path": "/scratch/run_{{date}}/ckpt.rank_{{rank}}.bin",
        "save":    { "check": true, "frequency": 1 },
        "restore": { "check": true, "step": "latest" }
    }
}
```

Templating happens on the **realization layer**, not inside the
protocol. The protocol is deliberately MPI-agnostic: it sees only the
concrete resolved string and neither knows nor cares that `{{rank}}`
was involved.

---

## Scaling Considerations

The protocol is designed to handle a checkpoint file shared by up to
the low millions of features per simulation. This section documents
where the ceiling is, what wins at each scale tier, and what is
explicitly not solved in-protocol.

### On-disk format

Each record is a fixed-size prefix followed by raw id and payload
bytes (see *Wire Format* above for the field-level layout):

```
[ 39-byte prefix ][ id_length bytes ][ payload_length bytes ]
```

The fixed-prefix layout exists for three reasons:

1. **Truncation tolerance.** A crashed writer can leave a torn
   trailing record; the reader detects the short tail at any field
   boundary (prefix, id, or payload) and stops cleanly at the last
   intact record rather than throwing. Checkpoint files remain
   usable after an unclean shutdown.
2. **Fast index skipping.** The restore-side backend's index builder
   reads only the prefix and id per record and seeks past the
   payload — per-record cost is O(prefix + id_size), independent of
   payload size.
3. **Append-only safety.** Records are individually complete, so
   multiple save protocol instances can append to the same file
   without format-level coordination. Writer-level coordination (for
   intra-process threads or inter-process MPI ranks) is not the
   protocol's responsibility — see *Thread and process safety*.

Both timestamps on disk (`simulation_timestamp` and
`checkpoint_epoch`) are stored as `int64_t` signed seconds since the
Unix epoch. The fixed 8-byte width keeps record headers predictable
and makes backend-side index entries compact.

Every field is written in little-endian order, keeping the bytes
on disk identical across hosts regardless of native endianness or
word size. Two's-complement representation for the three signed
fields is verified at run time by canary tests in
`test_bmi_protocols`. See `src/utilities/bmi/wire_format.hpp` for
the design rationale.

### Save cost model

Per call to `NgenSerializationProtocol::run()` at steady state:

- One `SetValue(create)` → one `GetValue(size)` → one `GetValue(state)`
  → one record write → one `SetValue(free)`.
- The payload buffer is reused across calls; no heap allocations after
  the buffer has grown to steady state.
- The output file handle is opened lazily on first fire and held open
  for the life of the protocol instance. Writes are flushed per record
  so the file is tailable in real time and a crash between records
  loses at most the current in-flight record.
- An explicit per-instance stream buffer (64 KB default) reduces the
  OS write syscall rate under dense checkpointing.

At 1 M features × 24 checkpoints/day with ~100 KB per record, that's
~240 GB/day of write throughput and ~24 M records/day on disk —
within the budget of a single shared NFS volume for most workloads.

### Restore cost model

`FileBackend` is **shared per path** via a process-static
registry. The first protocol that calls
`FileBackend::create(path, ...)` for a given path allocates the
backend and registers the resulting `shared_ptr` under a
`weak_ptr` slot; subsequent protocols on the same realization
(all configured against the same `serialization.path` by
realization-level inheritance) receive the same `shared_ptr`.
Each `create()` call also registers its scope with the shared
backend; the in-memory index
`id → [(time_step, simulation_timestamp, checkpoint_epoch, file_offset)]`
is built lazily on the first `reader()` request from the union
of every non-empty registered scope. When the last protocol
drops its handle, the backend is destroyed and the registry slot
is opportunistically pruned.

Two-layer scope filtering applies:

1. **Index scope** — passed to `FileBackend::create(path,
   scope)`. Each caller's `id_subset` (or its auto-derived
   equivalent — see `id_subset` for memory-bounded restores
   below) is unioned into the backend's index scope. Records
   outside the union are never indexed; backend memory is
   proportional to the union of every caller's requested subset,
   not the whole file. Save-side protocols pass `{}` and drop
   out of the union — the save side has no read-scope opinion.

2. **Read scope** — per-Reader, set per `run()` call to
   `exact_id(ctx.id)`. Each `run()` opens a Reader scoped to the
   single feature it's restoring. A Reader cannot return any
   other id's record even if accidentally asked — defense in
   depth against bugs where the wrong id flows to a find call.

For N catchments restored from one file:

- Index walks per path: **1** (at first `reader()`).
- Per-`run()` cost: O(log records-for-this-id) lookup on the
  shared index + `seek+read` on a private ifstream + per-Reader
  predicate check.
- Total restore-phase walks across all N protocols: **1**, not
  N — the file is scanned once when the first Reader is opened,
  then per-`run()` calls hit the in-memory index.

Payload bytes are not cached in memory: the index stores
`(offset, record_metadata)` entries and Readers issue a `seek +
read` per feature on their own private `ifstream`. That keeps
the index size proportional to records-in-scope rather than
total payload bytes.

No process-global cache or explicit eviction hook is needed —
backend lifetime is governed by `weak_ptr` reference counting in
the registry. When all protocols on a realization drop their
backends (typically end of run), the backend dies and its file
descriptor is closed automatically.

**Multi-phase restore (different target, not a rewind).** Calling
`run()` twice on the *same* `NgenDeserializationProtocol` instance
re-applies the same record — the match-mode (step / timestamp /
latest) is set once in `initialize()` and the second call rewinds
the model to the original restore point rather than progressing
to a later checkpoint. To restore from a *different* record later
in the run, construct a separate `NgenDeserializationProtocol`
instance configured for the new target. Each instance carries its
own match-mode state and its own backend handle and is
independent of the others, so a multi-phase driver can hold
multiple instances pointed at different (step/timestamp) targets
and fire them in sequence. Reusing one instance with a different
config in mind is not supported — there is no public API to
re-configure a protocol after `initialize()`.

### `id_subset` for memory-bounded restores

When a run only intends to restore a known subset of the features
present in the checkpoint file, set
`serialization.restore.id_subset` to the list of feature ids:

```json
{
    "serialization": {
        "path": "run_042.ckpt",
        "restore": {
            "id_subset": ["cat-1", "cat-2", "cat-17"]
        }
    }
}
```

The backend's index builder drops records whose id is not in the
subset (the protocol forwards `id_subset` to the backend as an
`IdPredicate` that filters at index-build time), keeping the index
size proportional to the subset size rather than the file size.
For a run restoring 10 k features from a 10 M feature checkpoint,
the subset cuts index memory by ~1000×.

**Auto-derivation from the hydrofabric.** When `id_subset` is not
supplied but a realization-level `serialization.restore` block *is*
configured, `Formulation_Manager` populates `id_subset` with the
catchment ids present in the hydrofabric before any formulation is
constructed. This means a partitioned run (e.g. one MPI rank operating
on a subset of features) gets the memory-optimal index for free — no
need to enumerate features by hand. A caller-supplied `id_subset`
always wins over the derived default.

If the key is omitted *and* no catchments are known (e.g. a lone
protocol instance outside the realization manager), the index covers
all ids in the file.

### Thread and process safety

The protocol draws three boundaries, each documented inline in the
source:

- **Per-instance I/O** (save-side `ofstream` and payload buffer): guarded
  by an `io_mutex_` on the protocol instance. A future threaded driver
  calling `run()` for different feature ids on the *same* protocol
  instance is safe. See `include/utilities/bmi/serialization.hpp`,
  region (1).
- **Per-call BMI capture scope** (`SetValue(create) ... SetValue(free)`):
  managed by an RAII guard so an exception partway through still
  releases the model's capture. See region (2).
- **Cross-instance coordination** (multiple protocol instances pointed at
  the same `path`): *not* coordinated by this protocol. If a driver
  fans out writes across threads or processes to one file, that
  driver owns the coordination. See region (3).

For MPI runs, the common pattern is per-rank file naming rather than
a shared file — this sidesteps cross-process coordination entirely.
See the path templating section in *Configuration* for the
`{{rank}}`-style tokens the realization layer supports.

### When the protocol is *not* the right tool

- **More features than can be indexed in memory.** At ~80 bytes per
  index entry (id string + metadata), 100 M records ≈ 8 GB of index.
  Above that, callers want a tiered or on-disk index — not something
  the current protocol attempts.
- **Concurrent writers to one file across hosts.** POSIX append-mode
  semantics on shared filesystems (NFS, Lustre) do not guarantee
  atomicity for large writes. Either use per-rank files or layer a
  durable object store in front.
- **Per-record compression or encryption.** Not addressed by the
  current protocol. The payload bytes written are the bytes the
  model's BMI adapter handed back from `GetValue(state)`; any
  transformation is the adapter's responsibility.
