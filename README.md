# Rabbittus

Rabbittus is a general-purpose engine library: the building blocks a
design program and a game both need. It draws lit 3D scenes, does
geometry, reads and writes archives, mixes sound, lays out text and keeps
programs in step over a network. It runs on Windows, Linux, macOS, iPadOS
and iOS, over Vulkan, Direct3D 12 and Metal.

Rabbittus knows nothing about the program above it. An archive doesn't
know what it holds, the geometry doesn't know what a mesh is for, and
sync doesn't know what it keeps in step. The program's ids and data pass
through untouched; what they mean is the program's business.

```
Your program            ← what things mean
     ↓
Rabbittus               ← drawing, geometry, archives, sound, text, sync
     ↓
Carrottus               ← the GPU, files, memory, network, sound
     ↓
Vulkan, Direct3D 12, Metal
```

Rabbittus is free and open source under the Apache License 2.0, made by
Endqueue Labs. It is written in C++ and used through a plain C interface,
on top of [Carrottus](https://github.com/endqueue/carrottus).

## What's in it

| Part | What it does |
|---|---|
| Rend | The renderer: lit scenes, shadows, post-processing, atmosphere, fog, volumetric clouds, particles, ray tracing |
| Math | Precise geometry on the CPU: ray casts and collision against meshes, exact 2D polygon operations, noise, and functions that give the same result on every machine |
| Archive | Reading and writing ZIP files, through the program's own file calls |
| Audio | A mixer with cues and sound banks; WAV, FLAC, Ogg Vorbis and Opus; spatial sound |
| Text | Fonts, shaping, right-to-left text, line breaking and a glyph atlas for drawing |
| Jobs | Splitting work across threads, through a scheduler the program supplies |
| Sync | Sessions and snapshots that keep programs in step over the network |

## Where it stands

Version 0.3. Before 1.0 a minor version may change the API.

- Rend has run a full renderer on all three graphics APIs. It is the
  oldest part and mid-overhaul, so its API is the least settled.
- The other parts have tests that run without a graphics card.
- Input (device drivers for game controllers, over Carrottus's) is
  planned, not started.

What each part has run on, and what is left, is in its `RBT<PART>_TODO.md`
at the repository's root.

## The headers

| Part | Header | Prefix |
|---|---|---|
| Rend | `rbtrend.h` (includes every header in `render/`) | `rbtrend_` |
| Math | `rbtmath.h`, `math/rbtmath*.h` | `rbtmath_`, `Rbt*` types |
| Archive | `archive/rbtarchive.h` | `rbtarchive_` |
| Audio | `audio/rbtaudio.h`, `audio/rbtaudiocues.h` | `rbtaudio_` |
| Text | `text/rbttext.h` | `rbttext_` |
| Jobs | `jobs/rbtjobs.h` | `rbtjobs_` |
| Sync | `sync/rbtsyncnet.h` | `rbtsync_` |
| Core | `rbtcore.h` | `rbt_`, `RBT_RESULT` |

Include the header for the part you use; no header includes all of
Rabbittus.

Some rules hold across every part:
- Every call that can fail returns an `RBT_RESULT`, and most take an error
  struct that receives a message saying what went wrong.
- Each header says which calls may be used from which threads. Rabbittus
  starts no threads of its own, except the reference thread pool in Jobs,
  which only a program creates.
- Rend is handed a Carrottus GPU device; the program creates it and chooses
  the graphics card.
- The contract is in the headers' Doxygen comments; `Doxyfile` builds the
  API reference from them.

## Building

You need CMake 3.30 or later, a C++23 compiler (C++26 for Direct3D 12),
and the shader tools: `slangc` and `spirv-val` from the Vulkan SDK
everywhere, `dxc` on Windows, and Xcode's `metal` tools on Apple
platforms. The built-in shaders are compiled once, at build time; nothing
compiles while running.

Rabbittus needs [Carrottus](https://github.com/endqueue/carrottus)
checked out beside it (`../carrottus`). Its other libraries come from a
`.deps/` folder beside the checkouts when one is there, and are otherwise
fetched at a pinned version.

```sh
cmake --preset rabbittus-linux-vulkan      # or -macos-metal, -windows-d3d12, -windows-vulkan
cmake --build --preset rabbittus-linux-vulkan-debug
ctest --test-dir build-linux-vulkan -C Debug
```

Every preset is multi-config: choose the configuration when building.
Presets ending in `-asan` and `-tsan` build and test under the
sanitizers, and `-fuzz` builds the fuzz targets.

## Tests

`tests/` holds tests that run without a graphics card: geometry,
archives, audio, text, jobs, sync, and the parts of Rend that need no
device. Results that must be identical everywhere are checked bit for
bit, and algorithms against a slow, obvious version of themselves. One
test calls every public function with bad arguments and destroyed
handles; another checks the steady state allocates nothing.

The readers of outside bytes (archives, fonts, sound files) have libFuzzer
targets in `tests/fuzz/`, and each also runs as an ordinary test over its
saved inputs. Tests that draw on a real graphics card and compare the
pixels are kept in a separate repository.

## Contributing

Read [`CLAUDE.md`](CLAUDE.md) first: it holds the rules every change
follows, including how to tell Rend's older code style from the newer
parts'.

## License

[Apache License 2.0](LICENSE).
