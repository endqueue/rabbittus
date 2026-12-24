# Rabbittus

The general-purpose engine layer of Apricot: rendering (Rend), math, archives,
audio, sync. See `../CLAUDE.md` (the `eqdev` workspace root) for how this repo fits
into the larger architecture; this file covers conventions specific to working
inside `Rabbittus` itself.

**Conventions:** @../CONVENTIONS.md (imported whole: this repository's
public API is tier 1 work; the workspace `CLAUDE.md`, "Tooling", says how
it is enforced).

## The one rule everything else follows

**General purpose: a module knows nothing about what its caller is doing with it.**
Rabbittus Archive doesn't know what an archive holds, Rabbittus Sync doesn't know what is being kept
in step, Rabbittus Math doesn't know what a mesh is or why a ray is cast. Every header says
so in its opening comment, along with what the module deliberately does *not* do.

- No application-domain concept, name or assumption in here - CAD, BIM or any
  other. If a change needs to know what the application is, it belongs above this
  layer.
- **Rabbittus doesn't know who calls it.** Nothing here - code, comments,
  headers, docs - names a caller or assumes which one it is. Write "the caller".
- What the bytes, ids, masks and keys *mean* is the caller's. Take them as opaque
  values and hand them back unchanged.
- A new capability that only one caller wants is still written for any caller, or
  it goes in that caller instead.

## Module map

| Module | Header | Prefix | What |
|---|---|---|---|
| Core | `rbtcore.h` | `RBT_RESULT`, `RBT_`, `rbt_`, `RABBITTUS_VERSION` | The version, the shared result enum, struct bases and debug names |
| Rend | `render/rbtrend*.h` | `rbtrend_` / `RBTREND_` | Renderer over Carrottus GPU; older code, mid-overhaul. Beside the core (buffers, images, pipelines, command lists, the lit draw list, post-processing): atmospheres round a sphere (`rbtrendatmosphere.h`), height fog and a froxel grid (`rbtrendlit.h`, `rbtrendfog.h`), a scene's cover of snow and wetness, layered lit surfaces and alpha modes (`rbtrendlit.h`), volumetric clouds (`rbtrendclouds.h`), GPU particles (`rbtrendparticles.h`), read-back by request (`rbtrendimages.h`), ray tracing (`rbtrendraytracing.h`) |
| Rabbittus Math | `rbtmath.h`, `math/rbtmath*.h` | `Rbt*` types, `rbtmath_` / `RBTMATH_` | Double-precision CPU ray casting, convex-volume tests and shapes overlapped and swept (one GJK) against meshes and instance BVHs (`rbtmathbvh.h`); exact plane polygons on an integer grid (`rbtmathpoly.h`); layered media in a spherical shell (`rbtmathmedium.h`), coherent noise (`rbtmathnoise.h`), fog (`rbtmathfog.h`) and cloud layers (`rbtmathclouds.h`); elementary functions with the same bits everywhere (`rbtmathfunctions.h`); the sun's position from a place at an instant (`rbtmathsolar.h`). The bit-exact sources build with contraction off (`cmake/rabbittus_no_contract.cmake`, card A63). Unrelated to Rend's drawing |
| Rabbittus Archive | `archive/rbtarchive.h` | `rbtarchive_` / `RBTARCHIVE_` | ZIP through caller callbacks; no I/O of its own. Entries whole or streamed, raw entries, updating, strict reading |
| Rabbittus Audio | `audio/rbtaudio.h`, `audio/rbtaudiocues.h` | `rbtaudio_` / `RBTAUDIO_` | Mixer (lookahead limiter, dithered 16-bit output), cues and sound banks; WAV, FLAC, Ogg Vorbis and Opus decoding; offline resampling and Opus encoding; streamed sounds through a caller's source on the caller's scheduler; spatial audio over the caller's listeners |
| Rabbittus Sync | `sync/rbtsyncnet.h` | `rbtsync_` / `RBTSYNC_` | Sessions, channels, snapshots over Carrottus Net |
| Rabbittus Jobs | `jobs/rbtjobs.h` | `rbtjobs_` / `RBTJOBS_` | A scheduler interface the caller implements (a function over a range of items, a wait; groups chained on), and a reference pool of threads a caller may create: the one place Rabbittus starts threads on request |
| Rabbittus Text | `text/rbttext.h` | `rbttext_` / `RBTTEXT_` | Faces, fallback chains, shaping and line layout, MTSDF atlas, single-stroke faces; no file I/O, no GPU. Over HarfBuzz, msdfgen, SheenBidi and libunibreak |

`rbtrend.h` is Rend's umbrella: it includes every header in `render/` and
nothing of the other modules, and no header includes all of Rabbittus (card
A27). `check.sh umbrella` checks it. Callers include the module header they need.

Each module keeps its unfinished work, and what has been built and run on which
platform, in `RBT<MODULE>_TODO.md` at the repo root. Read the module's TODO
before changing it, and update it in the same change when you finish or add an
item.

## Two generations of code - match the one you're in

Rend is older and written differently from the newer modules. Don't carry
one style into the other. Its contract is the newer modules' (`RBTREND_TODO.md`,
"The contract conversion", cards A2, A10, A14): every call that can fail
returns `RBT_RESULT`, a creation hands its handle through `out_`, and the
reason goes into a per-call `RBTREND_ERROR`; nothing prints but the Debug
build's check of overlapping calls. Its layout and allocation are still its own.

| | Rend (`src/render/`) | Rabbittus Archive, Audio, Sync, Math, Text and Jobs |
|---|---|---|
| Indentation, braces | tabs, attached braces | 4 spaces, Allman braces |
| Creating a handle | returns `RBT_RESULT`, handle through an `out_` parameter (set to null on failure) | the same |
| Allocation | `malloc` + in-place construction, `goto` cleanup | `malloc` + in-place construction, then a `try` block ("Code conventions"); Archive's codecs and reader, Audio's cues and Sync's sessions, listeners and peers still allocate with `new` and `delete` (`../check.baseline`, `new-delete`) |
| Failure detail | per-call `RBTREND_ERROR` (`rbtrend_fail`, `rbtrend_fail_cr`; a compile's and a submit's through `rbtrend_cmd_report` / `rbtrend_report`) | per-call `RBT<MODULE>_ERROR` message struct |

Public headers use tabs in both generations. `.clang-format` describes the
Rend style; never run it over a newer-module file (CONVENTIONS.md, "Code
layout and structure").

## Writing a new module, or a new call in a newer module

Follow `rbtarchive.h` and `rbtsyncnet.h`, which state these rules in a "Conventions"
block near the top. A new header gets the same block.

- **Results.** Use the general codes first; add an `RBT_RESULT_<MODULE>_*`
  code to `rbtcore.h` only for a failure the caller would branch on, in the
  module's own numbered block (Rabbittus Archive 1001+, Rabbittus Sync 2001+,
  Rabbittus Text 6001+; struct types Rabbittus Jobs 7000+). Never renumber an
  existing code.
- **Error messages.** A call that can fail for a reason worth a sentence takes an
  `RBT<MODULE>_ERROR *` (NULL to skip). It is per call, not stored on the object, so
  reads a header allows to overlap (an archive reader's) stay safe.
- **Struct bases.** Every public struct that may grow starts with an
  `RBT_STRUCT_BASE base` (`RBT_STRUCT_BASE_OUT` for one Rabbittus fills in),
  with its own `RBT_STRUCT_TYPE_*` in `rbtcore.h`, in the module's block; every
  other public struct, Rend and `rbtmath.h` included, has a
  `/* Frozen: <why> ... */` line above its `typedef`. `rbtcore.h`, "Struct
  bases", has the rules (`rbtrendcontext.h`, "Struct bases", how Rend applies
  them). A released layout never changes: a new field is a new struct chained
  on. A call checks a based argument with `rbt_struct_check` /
  `rbt_struct_out_check` (`src/rbtstructbase.hpp`) right after its null check,
  and returns what it gives. `check.sh struct-bases` checks the headers' side.
- **No defaults in a desc.** A limit or a time left at 0 is refused with
  `RBT_RESULT_INVALID_ARGUMENT` unless the field's comment says what 0 means.
- **Validate every argument before allocating anything**, then allocate (per
  "Code conventions"), then fill in inside a `try`. `rbtmath_mesh_bvh_create`
  shows the order.
- **No C++ exception leaves a C entry point.** Internal helpers may throw
  `std::bad_alloc` (they say so in a comment); every `extern "C"` function that can
  reach one catches it and returns `RBT_RESULT_OUT_OF_MEMORY`, freeing what it built.
- **Destroy accepts null.** Value getters on a null handle return 0.
- **Threads.** `rbtcore.h`, "Threads", states the rule once for the library
  (CONVENTIONS.md, "Thread rules"). It is serialization, not thread identity:
  an object is used by one caller at a time, from any thread; never write "the
  thread that created it". A header's `@par Threads` holds only what is
  particular to that module. Don't add a callback that runs on a module's own
  thread; Rabbittus Sync delivers events by polling for that reason.
- **A new call on an object opens with the Debug overlap check**
  (`RBT_ENTER`, `src/rbtoverlap.hpp`; Rend's `RBTREND_ENTER`), right
  after its handle's null check, on the object or the unit its header
  names - unless it is a destroy or marked `Thread:`. The object's struct
  holds an `rbt_overlap`. Nothing is checked in Release.
- **A destroyed handle is refused in Debug** (card X16; `src/rbtstale.hpp`).
  Every handle struct holds `RBT_STALE_TAG` after its `debug_name` (live from
  construction, dead from its destructor), a destroy that defers its free
  through the release queue writes it dead with `RBT_KILL` at the call, and
  every public call checks each handle right after its null check, its own
  `if`, refusing as the null check does: `if (RBT_STALE(x, "call", "x"))
  return <the null check's result>;`, which prints one line. Release has no
  field and no check. A new handle type gets the tag and a factory in
  `tests/misuse/misuse_factories.h` (Rend's in `../rabbittustests`). A Debug
  destroy of a handle with an owner ends in `RBT_RETIRE(owner, obj, T)` in
  place of the destructor and `free` (card X27): the block is kept in the
  owner's `RBT_QUARANTINE` until the owner is destroyed, so no new object
  lands on the dead tag. The owner is the Rend instance for every Rend handle,
  the reader for a Rabbittus Archive entry reader; every other handle is a
  root and is freed at once, as is a block a create frees on failure
  (`rbtstale.hpp` has the rule). A deferred destroy still waits for the GPU
  first: the release function retires. Release frees at once.
- **Platform gaps come from Carrottus's `CR*_EXT_*` macros**, never from a
  platform's name, and surface as `RBT_RESULT_UNSUPPORTED`.

## Containers: eqstd

New containers and strings in `src/` come from `eqstd` (`../eqstd`, linked
PRIVATE): `eq::array` for plain data, `eq::vector` and `eq::string` for the
rest, never in a public header. Old code converts as it is changed. Whether
every desc takes a caller's allocator waits for the 1.0 room check (card X15:
here, a chained struct then); until then they use the system heap.

## Code conventions

The rules are CONVENTIONS.md's ("Performance and data-oriented design",
"Error handling"); this is how Rabbittus writes them.

- **Argument checks: one `if`, one condition, one return**, each with its own
  `RBT_RESULT` and, where the call takes an `RBT<MODULE>_ERROR`, its own
  message (`return fail(error, RBT_RESULT_INVALID_ARGUMENT, "max_backlog_size
  is 0");`). Two arguments that would return the same code today still get a
  line each. Where the `return` goes and the brace style follow the file's
  generation. About half of the existing checks are joined (`if (!instance ||
  !desc)`), mostly in Rend: split one only when you are already changing that
  function.
- **No allocating `new` and no `delete`: allocate and free by hand**
  (`./check.sh conventions` counts them in `src/`; the old ones are in
  `check.baseline`). Which allocator depends on whether the type has a
  constructor - which includes a type whose members do (a `std::vector`,
  `std::string` or `std::thread` member): every handle struct in both
  generations. The public C structs (descs, `RBTREND_UNIFORM`, the `Rbt*`
  math types) are plain.
  - **With a constructor:** `malloc`, check, construct in place (`<new>`);
    destroy with the destructor called explicitly, then `free`. Not `calloc`:
    the constructor initialises it.

    ```cpp
    rbtrend_buffer_t *object = (rbtrend_buffer_t *)malloc(sizeof(rbtrend_buffer_t));
    if (!object)
        return nullptr;
    object = new (object) rbtrend_buffer_t();
    // ...
    object->~rbtrend_buffer_t();
    free(object);
    ```
  - **Without one:** `calloc`, check, and that is all; destroyed with `free`.
  - A function returning `RBT_RESULT` returns `RBT_RESULT_OUT_OF_MEMORY` for
    the null pointer. The `try` stays: filling the object in can still throw
    `std::bad_alloc`, and the `catch` calls the destructor, then `free`.
  - Rend already does this, by hand or through `RBTREND_MALLOC__T` /
    `RBTREND_CONSTRUCT__T` / `RBTREND_DESTRUCT__T`
    (`src/render/rbtrend_internal.hpp`); a few of its plain arrays use `malloc`
    where this says `calloc`. Rabbittus Archive's codecs and reader, Audio's
    cues and Sync's sessions, listeners and peers still use `new` and `delete`
    (`../check.baseline`, `new-delete`): convert an allocation only when you are
    already changing that function, and both ends together - memory from an
    allocating `new` must never reach `free`, nor `malloc` memory `delete`.
- **Plain data in arrays.** The element of an array a frame iterates (Rend's
  commands, a draw list's draws and batches, the pools' range tables) carries
  `RBT_PLAIN_DATA(T)` (`src/rbtplaindata.hpp`), and a record a per-frame loop
  reads `RBT_HOT_RECORD(T, bytes)`, so a field added to it is a decision
  (`./check.sh plain-data`). Existing code is converted only when it is
  changed for another reason.

## Public headers

- Plain C (CONVENTIONS.md, "A clean, industry-standard C API"): glm, glaze,
  libdeflate and the standard library never appear in `include/`. A named enum
  is `typedef enum NAME RBT_ENUM_BASE {` (`rbtcore.h` says why).
- Opaque handles are `typedef struct <name>_t *<name>;`. The struct is defined only
  in the module's `src/<module>/*_internal.hpp`, which nothing outside that
  directory includes.
- Lower-case for handles and functions (`rbtsync_session`), upper-case for value
  structs, enums and constants (`RBTSYNC_SESSION_DESC`, `RBTSYNC_CHANNEL_ORDERED`).
- Header comments are the contract; implementation notes are `//` comments in
  the `.cpp`. Every public header is Javadoc-style Doxygen: a `@file` block with
  the header's `@par Threads` where it has a threading rule, then `/** */` on
  every declaration, struct member and enumerator, with `@brief`,
  `@param[in]`/`[out]`, `@return`, `@warning` and `@see`. A parameter is
  `@p name` in prose, a function `name()`, a member of the same struct
  `#member`, and a field or command member in backticks. `rbtrendimages.h` is
  the model. `/* Frozen: ... */` lines and section banners stay plain comments.
  `./check.sh doxygen` runs the `Doxyfile`, which reports no warnings.
- Math types crossing the API are the `Rbt*` structs from `rbtmath.h`. They are
  laid out identically to their GLM counterparts so `to_glm()` can reinterpret them
  in place; changing a member's order or type breaks that silently.
- Rend's descs and lit scene settings start with an `RBT_STRUCT_BASE base`;
  its calls refuse a wrong base with `rbt_struct_check`'s code and a message,
  through `rbtrend_base_check()` in `src/render/rbtrend_internal.hpp`. A desc
  Rend builds for its own calls sets its base like any caller's. A getter that
  returns a desc sets the base itself. `RBTREND_COMMAND`'s `_params` is padded
  to a fixed 120 bytes, so the command stays 128 bytes as commands are added.
- A Rend handle struct's first member is its `debug_name` pointer
  (`rbtcore.h` explains why). Keep it first. It, and every desc's
  `debug_name`, exist in every build: no build switch changes a public
  struct's layout or which functions exist.

## Rend

- Rend calls Carrottus GPU's backend-agnostic C API only. It never includes a Vulkan,
  D3D12 or Metal header and never branches on the backend at runtime.
- Rend is handed its `crgpu_device` in `RBTREND_INSTANCE_DESC`. It doesn't
  create the Carrottus GPU instance, list adapters, choose one or create the device.
- A Carrottus GPU device has only the features it was created with, so Rend reads
  features from the device (`rbtrend_instance_t::features`), never the
  adapter's `supported_features`, and reads properties and limits from the
  device's adapter. A feature only Rend's own code uses, with a path
  without it, goes in `rbtrend_get_optional_gpu_features()` for the caller to
  ask for. A feature one call needs is named in that call's header comment
  and checked by the call, which refuses in Rend's way rather than passing
  Carrottus GPU's refusal on. `RBTREND_TODO.md` item 39 has the list.
- A choice Carrottus GPU leaves open is either a rendering matter, made in Rend
  explicitly, or one Rend takes from its own caller through a desc. It is never
  pushed back down into Carrottus as a default and never left implicit.
- Carrottus GPU's path for devices without dynamic rendering is two
  caller-owned objects, a render-pass layout and a framebuffer, required only
  on such a device (card S78, decided 2026-11-30: `carrottus/CLAUDE.md`; not
  drafted or built yet). Rend is their owner: its render graph creates them
  when it compiles and rebuilds them on a resize, so the rest of Rend makes
  one begin/end call either way. Nothing in Rend does this yet.
- Picking is not Rend's job. GPU pick-ID buffers were removed on purpose.
- `rbtrendbuffers.h` is one `rbtrend_buffer` for every use (card A14): a usage
  mask, `RBTREND_BUFFER_WRITES`, and per-frame copies in place of buffer sets.
  Mesh types are a caller's, never Rend's.
- The rule by bytes (card A62, `RBTREND_TODO.md` item 61):
  `rbtrend_buffer_write_after()` writes bytes of a `MANY` buffer while
  submitted work reads others, naming the serial of the last submission that
  may read them (`rbtrend_instance_get_last_submission()`), and is refused in
  every build with `RBT_RESULT_REND_IN_USE`, nothing written, while that
  submission hasn't finished (`rbtrend_instance_get_completed_submission()`,
  the fence clamped to the last serial taken, `rbtrend_instance_read_completed()`).
  Rend's own copies never refuse it (card A81): on a staged store a write over
  bytes a copy in flight still reads (`copies_in_flight`,
  `src/render/rbtrendcopies_internal.hpp`, its room reserved by the write so a
  submission never allocates for it) is staged apart, in an upload buffer of
  its own, and the store's waiting uploads, of the two sources, share no byte,
  so the order they are copied in never matters.
- Textures in block-compressed formats (BC1 to BC7, ASTC LDR; card A54,
  `rbtrendimages.h`): `rbtrend_texture2d_create()` checks the format's feature
  on the device (`CRGPU_FEATURE_TEXTURE_COMPRESSION_BC`, `_ASTC_LDR`), a
  sampled usage alone and level 0 whole blocks, each with Rend's own message;
  their levels are written, never generated (`generate_mips` refuses them).
  Every update and readback works in Carrottus GPU's texel block
  (`crgpu_format_get_texel_block()`: a region on the block, data in tight
  rows of blocks), staged at a pitch from
  `crgpu_image_get_buffer_copy_row_pitch_alignment()`, each copy's
  `CR_RESULT` read; Rend keeps no table of formats but which feature a
  format needs. `rbtrend_texture2d_update_levels()` writes whole levels of
  a range of layers in any format with one staging and one barrier per
  run of subresources in one layout (`rbtrend_immediate_on_texture_range`).
- Ray tracing (`rbtrendraytracing.h`, the approved `rbtrend_raytracing_draft.h`,
  `RBTREND_TODO.md` item 24): BLASes and TLASes are resources, named in
  instances by slot; the four commands record the builds and the traced
  passes. The acceleration structure is a descriptor type of Rend's own traced
  layouts and sets only (`rbtrend_shader_create_own()`,
  `rbtrend_binding_set_create_traced()`): a caller's shader, layout or set
  still refuses it. Its state is `rbtrend_rt_state`
  (`src/render/rbtrendraytracing_internal.hpp`, which says who writes each
  GPU-visible buffer and when); its shaders are `shaders/rbtrend_rt_*.slang`,
  the traced ones built for shader model 6.5 and SPIR-V's ray queries
  (`RABBITTUS_TRACE_SHADERS`).

## Reference: Hazel

Hazel (2025 renderer; Yan Chernikov / Studio Cherno) is the bar for what
Rabbittus should be able to do (`../CLAUDE.md`, "References", has where it is
and its limits). It is a C++ engine; its source is under
`../.refs/HazelRenderer2025/Hazel/Hazel/src/Hazel/`.

**It is a relative reference: Hazel answers "how has this been solved", this file
answers "how is it written here".** Read Hazel for the technique, then write it
under this repo's rules. Where the two disagree, this file wins, every time.
"Hazel does it this way" is never a reason to break a rule here, and nothing is
copied across in Hazel's shape to be converted later.

Where it maps: `Hazel/Renderer` onto Rend most directly (pipelines and their
specifications, render and compute passes, framebuffers, command buffers, uniform
and storage buffer sets, shaders, materials, the scene renderer).

**Carrottus GPU, not NVRHI.** Hazel renders through NVRHI; this repo renders through
Carrottus GPU's C API and nothing else. Read Hazel's `nvrhi::` calls and its
`Hazel/Platform` code for what they achieve, then do it with what Carrottus GPU
exposes. NVRHI is never added as a dependency, and a capability NVRHI has that
Carrottus GPU lacks is not a reason to change Carrottus GPU to resemble it: the comparison
with Hazel is made at this layer only.

What a Hazel idiom becomes here:

| In Hazel | Here |
|---|---|
| `class Pipeline : public RefCounted`, held as `Ref<Pipeline>` | An opaque handle, `typedef struct <name>_t *<name>;`, with a create and a destroy call and one owner. No reference count crosses the API |
| `static Ref<X> Create(const XSpecification &)` | `<prefix>_x_create(...)` taking a desc pointer; how the handle comes back follows the generation of code you're in |
| `XSpecification` holding `std::string`, `Ref<>` members and default member values | A plain C desc: `<stdint.h>` types, handles, `const char *`. A struct base first in the newer modules, and no defaults |
| `static` state and getters on `Renderer` | State lives on the instance handle the caller passes in. No globals |
| `Renderer::Submit` lambdas and `RT_` functions | No closure crosses the API. Which calls may overlap is written in the header (`rbtcore.h`, "Threads") |
| `HZ_CORE_ASSERT(false, ...)` on a bad input | Argument checks line by line, each returning its own result |
| `Ref<X>::Create`, `new` | `malloc` and in-place construction, or `calloc`, per "Code conventions" |
| `namespace Hazel`, `PascalCase` methods, `m_` members | The module prefix; lower-case handles and functions, upper-case value structs and enums |
| `glm::` and `std::` types in a header | `Rbt*` structs and C types; no C++ type in `include/` |
| A renderer that knows its scene, assets and editor | No application-domain concept. The caller hands over what to draw |

A Hazel idiom not in the table is handled the same way: find the rule it meets
("Writing a new module...", "Code conventions", "Public headers") and follow it.

## Tests

Headless, no GPU, no window: `tests/rbt<module>*_tests.*` (`rbtmathnoise_tests.c`, `rbtrendcopies_tests.cpp`), one or more executables per module,
registered with `add_test` behind `RABBITTUS_BUILD_TESTS`. Their shape is
CONVENTIONS.md's ("Code layout and structure", Tests).

- Tests for a C header are written in C on purpose, to prove the header compiles
  and links as C. Keep them `.c`. A test is C++ only for one of two reasons,
  and a new one says which at its top:
  - **It needs threads** (`std::thread`, `std::atomic`: C has no portable form
    of them on every compiler the workspace builds with) and calls the C API
    only: `rbtarchive_tests.cpp` (its concurrent reads; `std::vector` for its
    archives in memory), `rbtjobs_groups_tests.cpp`,
    `rbttext_threads_tests.cpp`. Each header keeps a C test
    beside it (`rbtarchive_allocfail_tests.c`, `rbtjobs_tests.c`), and
    `rbt_misuse_tests.c` includes every public header as C.
  - **It tests an internal C++ header** in `src/`, which it includes on
    purpose: `rbthashindex_tests.cpp`, `rbtmathsolar_internal_tests.cpp`,
    `rbtoverlap_tests.cpp` (with threads),
    `rbtrendcopies_tests.cpp`, `rbtrendhistory_tests.cpp`,
    `rbtrendranges_tests.cpp`, `rbtrendreflect_tests.cpp` (the reflection
    tool's `rbtrend_reflect_tool.hpp`), `rbtrendviewsets_tests.cpp`.

  Also C++, and not tests: the libFuzzer targets in `tests/fuzz/`, and
  `rbtmathnoise_scale_search.cpp`, a search run by hand, built but not
  registered.
- A contract written before its implementation (`../ROADMAP.md`, section 1)
  ships its behavioural tests with it: a test whose call returns
  `RBT_RESULT_NOT_IMPLEMENTED` reports itself pending and stops, so the
  implementation turns it on without editing it (`tests/rbttext_tests.c`).
- A new module ships with its tests file; a new call ships with a test in the
  existing one.
- `tests/rbt_misuse_tests.c` calls every public function with zeroes, and
  in Debug (not under a sanitizer) every one taking a handle first with
  that handle destroyed (X16): it is generated from `abi.txt`
  (`python3 tests/misuse/make_misuse_tests.py` after
  `./check.sh --update-abi`; the factories are `tests/misuse/misuse_factories.h`),
  never edited by hand.
- `tests/rbtnoalloc_tests.c` holds each module's steady state to no heap
  allocation of ours, counted by `tests/alloctrace.h` (identical in every
  library, `check.sh alloc-trace-copies`); a new per-frame path gets a scenario
  there, and Rend's frame is `../rabbittustests`' `test_frame_allocations`.
- Brute-force comparison against a slow obvious implementation is the
  preferred check for anything algorithmic (`test_mesh_against_brute_force`).

When asked to verify, configure, build and test with the build machine's
presets (the workspace's "How work is done", card X64):
- **Linux (Fedora):** `cmake --preset rabbittus-linux-vulkan`, `cmake --build
  --preset rabbittus-linux-vulkan-debug`, then `ctest --test-dir
  build-linux-vulkan -C Debug`.
- **macOS:** `cmake --preset rabbittus-macos-metal`, `cmake --build --preset
  rabbittus-macos-metal-debug`, then `ctest --test-dir build-macos-metal -C
  Debug`.

**Fuzzing.** `tests/fuzz/` holds a libFuzzer target per reader of bytes the
caller can't vouch for (`rbtarchive_fuzz`, which also writes back what it read
and reads that again; `rbttext_fuzz`; `rbtaudio_fuzz`). `tests/fuzz/rbtfuzz.hpp`
says how they are built. A new module that reads outside bytes gets a target.

- Every normal build runs each as a ctest, `<target>_regressions`, replaying
  `tests/fuzz/corpus/<target>/` and `tests/fuzz/regressions/<target>/`. An
  input the fuzzer crashes on is fixed, then kept in the regressions folder,
  as small as it can be made.
- To fuzz, on macOS: `cmake --preset rabbittus-macos-metal-fuzz` and
  `cmake --build --preset rabbittus-macos-metal-fuzz-debug` (Homebrew's
  LLVM; Apple's Clang has no libFuzzer; on Linux
  `rabbittus-linux-vulkan-fuzz` with the system Clang), then from a
  scratch folder `build-macos-fuzz/Debug/<target> <scratch corpus>
  tests/fuzz/corpus/<target> -max_total_time=900`. New seeds go in with
  `<target> -merge=1 tests/fuzz/corpus/<target> <folder>`.
- On Windows: `rabbittus-windows-d3d12-fuzz` (LLVM's clang through its
  GNU-style driver, RelWithDebInfo; `../claude_made_decisions.md`,
  2026-10-29). Build and run it from a Visual Studio developer prompt with
  `C:\Program Files\LLVM\bin` on `PATH`, and LLVM's
  `lib\clang\<version>\lib\windows` too to run a target.

## Build

- Third-party code (CONVENTIONS.md, "Third-party code") is listed in
  `CMakeLists.txt`. Here:
  - A vendored file that writes a global or has a bug a fuzzer found is
    changed in a copy in the build directory (stb_vorbis and dr_flac, as
    Hosek and Wilkie's data).
  - Rabbittus Text's four dependencies are built here as static libraries of
    their own (`rbttext_*`), pinned by tag (`RBTTEXT_TODO.md`,
    "Dependencies"). Clipper2 and earcut.hpp are used as sources only,
    through `declare_vendored_or_fetch_sources` (Clipper2 as
    `rbtmath_clipper2`, earcut.hpp a header). Both, Text's four and
    `src/math/rbtmathpoly.cpp` build with contraction off: Rabbittus Math's
    polygons must be the same bits on every platform.
  - SPIRV-Cross is not in the library (card X18): Rend's reflection is made
    at build time by `tools/rbtrend_reflect`, a program of its own for the
    build machine (built by `cmake/rbtrend_slang.cmake` through
    ExternalProject), which only it and `rbtrendreflect_tests` link.
  - libdeflate is pinned on purpose: its DEFLATE output is part of what
    makes an archive byte-identical. glaze is pinned to the commit of its
    release v9.0.0, and `../.deps/glaze` is checked out at that tag; to
    upgrade, move the two together, to a release.
  - A fetch fallback clones a tag shallow and a commit whole
    (`declare_vendored_or_fetch_sources`: a shallow clone holds only the tip
    of what it names, so a pinned commit is lost once its branch moves on),
    and never clones a submodule.
- Rend's own shaders are Slang in `shaders/` (card A29; `<stem>_vert.slang`,
  `_frag`, `_comp`, its entry point named `<stem>`, never `main`), compiled
  at build time by Carrottus's shader step (`cr_add_shader()`, card X18),
  which `cmake/rbtrend_slang.cmake` wraps to add only the package, and
  embedded as one `RBTREND_SHADER_PACKAGE` each (`<stem>.package.inc`, into
  `rbtrend_shaders/` in the build directory): the shader's reflection table,
  written from its SPIR-V by `tools/rbtrend_reflect` and checked whole by
  Rend before it is read (`src/render/rbtrendreflect_table.hpp`, its layout
  versioned on both sides at once), and the code in the format the build's
  device takes. A new shader is added to `RABBITTUS_SHADERS` (a module it
  imports to `RABBITTUS_SHADER_MODULES`) and made with
  `rbtrend_shader_create()` from its package by the source that uses it, on
  first use.
  - Clip space is +Y up on every backend (card S19): a matrix Rend builds
    into clip space says so.
  - A shader declares each set it reads exactly as its layout holds it, read
    or not (Carrottus GPU's "Every binding of a set", card S27): through the
    set's shared bindings module where it has one
    (`rbtrend_lit_bindings.slang`, `rbtrend_lit_material.slang`,
    `rbtrend_batch_inputs.slang`), and with no binding no shader of the
    layout reads, where the layout is made from the shaders. Metal refuses a
    module that doesn't.

## Saying what has and hasn't run

Much of this repo was written on one platform. The TODO files record exactly which
platforms have compiled and run each module. When you write or change code, update
that record truthfully: "written, not compiled" and "builds on macOS, Windows and
Linux never built" are useful; an unqualified "done" is not.
