# Rabbittus

Rabbittus is the engine layer of the Apricot stack: the general-purpose
building blocks a CAD program or a game both need. It draws, does geometry,
reads and writes archives, mixes sound, lays out text and keeps two programs
in step over a network. It is written in C++ and used through a plain C
interface, on top of [Carrottus](https://github.com/endqueue/carrottus), so
it runs on Vulkan, Direct3D 12 and Metal.

Rabbittus knows nothing about the program above it. An archive doesn't know
what it holds, the geometry doesn't know what a mesh is for, and sync
doesn't know what it keeps in step. The program's ids and data pass through
untouched; what they mean is the program's business.

```
Your program            ← what things mean
     ↓
Rabbittus               ← drawing, geometry, archives, sound, text, sync
     ↓
Carrottus               ← the GPU, files, memory, network, sound
     ↓
Vulkan, Direct3D 12, Metal
```

## What's in it

| Part | Header | What it does |
|---|---|---|
| Rend | `rbtrend.h` | The renderer: lit scenes, shadows, post-processing, atmosphere, fog, clouds, particles, ray tracing |
| Math | `rbtmath.h`, `math/` | Precise geometry on the CPU: ray casts and collision against meshes, exact 2D polygon operations, noise, and functions that give the same result on every machine |
| Archive | `archive/rbtarchive.h` | Reading and writing ZIP files, through the program's own file calls |
| Audio | `audio/rbtaudio.h` | A mixer with cues and sound banks |
| Text | `text/rbttext.h` | Fonts, shaping, right-to-left text, line breaking and a glyph atlas for drawing |
| Jobs | `jobs/rbtjobs.h` | Splitting work across threads through a scheduler the program supplies |
| Sync | `sync/rbtsyncnet.h` | Sessions and snapshots that keep programs in step over the network |
| Core | `rbtcore.h` | What every part shares: result codes, version, debug names |

Every call that can fail returns an `RBT_RESULT`, and each header says which
calls may be used from which threads.

## Where it stands

Version 0.3 (`rbtcore.h`). Before 1.0 a minor version may change the API.
Rend has run a full renderer on all three graphics APIs and is mid-overhaul;
its API isn't stable yet. The other parts have tests that run without a
graphics card. What each part has run on, and what is left, is in its
`RBT<PART>_TODO.md` at the repository's root.

## Building

You need CMake 3.30 or later, a C++23 compiler (C++26 for Direct3D 12), and
the shader tools: `slangc` and `spirv-val` from the Vulkan SDK everywhere,
`dxc` on Windows, Xcode's `metal` tools on Apple platforms. The built-in
shaders are compiled once, at build time; nothing compiles while running.

Rabbittus expects Carrottus checked out beside it (`../carrottus`), as in the
[eqdev workspace](https://github.com/endqueue/eqdev). Other libraries it
uses come from `../.deps/` when present, and are fetched at a pinned version
otherwise.

```sh
cmake --preset rabbittus-linux-vulkan      # or -macos-metal, -windows-d3d12, -windows-vulkan
cmake --build --preset rabbittus-linux-vulkan-debug
ctest --test-dir build-linux-vulkan -C Debug
```

Presets ending in `-asan` and `-tsan` build and test under the sanitizers.
`Doxyfile` builds the API reference from the headers.

## Tests

`tests/` holds tests that run without a graphics card: geometry, archives,
audio, text, jobs, sync, and the parts of Rend that need no device. Tests
that draw on a real card and check the pixels are in a separate
repository, `rabbittustests`.

## Contributing

Read [`CLAUDE.md`](CLAUDE.md) first. It holds the rules every change
follows, with the workspace's `CONVENTIONS.md`, including how to tell Rend's
older code style from the newer parts'.

## License

[Apache License 2.0](LICENSE).
