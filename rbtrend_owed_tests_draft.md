# Rend's owed GPU tests, T1 to T16: a test plan

- **Card:** A91 (the workspace's `DECISIONS.md`), decided 2026-12-01: sixteen
  `rabbittustests` additions for Rend commands and passes not yet covered,
  each against values worked out in C, seen failing first; `RBTREND_TODO.md`
  item 76.
- **DRAFT, not approved.** Version 5 (2026-12-22). A test plan, not a header:
  no public item is added, changed or removed, so it has no ABI section and
  nothing in it compiles.
- **Read against:** rabbittus 0.3.0 (untagged) at `ece30c6`, dirty as read
  (`RBTMATH_TODO.md` and `RBTREND_TODO.md` modified, three other drafts
  untracked; none touches what is tested here); rabbittustests at `2a6f845`,
  clean as read. `tests/rbtrend_gpu_tests.c` was 35,321 lines with **220**
  `RUN(test_` lines on 2026-12-22 (other work may add to it meanwhile; every
  line number below is as read that day).
- **Why:** a caller leaning on Rend for lit surfaces, shadows, occlusion,
  the sky, bloom, read-backs, timers, scale, the tracer and float targets
  needs each checked by value, at the sizes it renders, not only by presence
  or at 64x64. Each test below says what a broken implementation looks like
  and shows the test catching it, so a pass means something.
- **Nothing here is built.** Each test is written by a Rend session after
  approval; a fault a test finds is a card at that build, never a loosened
  tolerance.

## 1. What is built since 2026-12-01, and what is missing

`F:` is `rabbittustests/tests/rbtrend_gpu_tests.c`; "def" its definition
line, "RUN" its line in `main` (35040; the loop over the two devices 35072 to 35312).

| T | Built since, or there before | What it compares | Missing |
|---|---|---|---|
| T1 | `test_lit_surface` (def 7299, RUN 35132) | 64x64 RGBA8, eye at (0,0,5), two texels per case against hand-worked constants (128 head-on, 188 sRGB, point and spot values), +-2 | all of it: no 1,024-square target, no eye 500 from the origin, no positions relative to the eye, no texel-by-texel reference computed in C. The cascades' anchor (`rbtrendlit.h` 1637 to 1660, the fit 1663 to 1704) is tested headless already (`rabbittus/tests/rbtrend_contract_tests.c` 835 on), not here |
| T2 | `test_lit_mesh_shadow` (7739 / 35133), `test_lit_cascades` (8660 / 35136), `test_lit_spot_and_cutout_shadows` (9085 / 35137), `test_lit_two_directional` (9210 / 35140), `test_lit_atlas_rects` (9305 / 35141), `test_lit_point_shadows` (8838 / 35138) | wholly lit and wholly shadowed texels (16 and 48 of row 32), +-2; `_atlas_rects` softness 1 and 4 only for the rectangle's clamp | the penumbra's values for `_softness` 1 to 4 |
| T3 | `test_rt_shadow_mask` (14491 / 35257), `_placed` (23813 / 35245) | lit ground through the mask, +-2; the penumbra only by its width (texels between 10 and 118: 4 to 10 wide at 64 rays, F:14566) | values against the disc's integral; ray counts 1 and 8; filter radius 0 against 4; 256x256; an R16_FLOAT mask (never used in the file) |
| T4 | `test_lit_ambient_occlusion` (10679 / 35255), `test_lit_occlusion_projections` (20836 / 35155) | 64x64 against `gtao_raw()`/`gtao_expected()` in C (F:10620 to 10676), +-2 of 255 at texels 20 to 27, 30 to 33 | any non-square or large target (1,920x1,080) |
| T5 | `test_lit_sky` (10112 / 35146, the analytic skies), `test_atmosphere_sky` (20425 / 35149), `test_atmosphere_sun_through_air` (20522 / 35148), `test_atmosphere_environment` (21350 / 35150), shell tests (35228 to 35237) | analytic skies against C; the atmosphere qualitatively (zenith bluer than red, a red sunset) and its transmittance against Rabbittus Math within 0.03 | the atmosphere's radiance at zenith and horizon for three sun elevations against a reference in C. Since the card, the atmosphere tests run on Vulkan (RADV, every nightly since 2026-11-29); D3D12 still owed |
| T6 | `test_bloom` (4470 / 35105), `test_bloom_mask_and_dirt` (4669 / 35106) | qualitative (brighter at the square, fainter out, symmetric); ratios to the unmasked reading, +-1.5 | the chain's response by value against its filters' weights |
| T7 | `test_tone_map` (8094 / 35134) | an RGBA16F source onto RGBA8, every curve against C | an HDR target: Rend has only `RBTREND_COLOR_ENCODING_LINEAR` and `_SRGB` (`rbtrendcommands.h` 184 to 187). Listed, not planned (section 4) |
| T8 | `test_readback_held` (34442 / 35301), `_replaced` (34576 / 35302), `_region` (34622 / 35303), `_formats` (34719 / 35304), `_destroyed_in_flight` (34795 / 35305), `_refusals` (34863 / 35306), `_device_lost` (34961 / 35307); one 16x16 read-back a frame in `test_frame_allocations` (F:19652) | bytes against `rbtrend_texture2d_get_data()` at 16x16 and 13x7; every format including RGBA16F. Since the card they run on Vulkan (RADV) every night | 4,096 square; a ring of three over consecutive frames, each frame's values checked |
| T9 | `test_gpu_timer` (11645 / 35289) | 256 full-target draws at 64x64: unreadable in its frame, above 0 and below 1,000 ms after it | time proportional to work (N against 2N); a target of real size. (Its comment at F:11643 starts mid-sentence: fixed with T9) |
| T10 | `test_draw_list` (6689 / 35130), `test_draw_list_order` (6854 / 35131); through DRAW_INDIRECT, `test_draw_indirect_stride` (1327 / 35086), `test_draw_indexed_indirect_count` (1388 / 35087) | colours and order of 3 or 4 draws; 2 indirect entries | 150,000 instances through one draw list and through `RBTREND_COMMAND_DRAW_INDIRECT`, every instance's texel present |
| T11 | `test_rt_measure` (15941 / 35266), under `RABBITTUSTESTS_MEASURE` | 100,000 instances written and built, times printed; the calls' results only | 150,000; a trace; a pass or fail on what the rays hit |
| T12 | `test_rt_path_trace` (14779 / 35258), `test_rt_path_trace_placed` (23897 / 35246), `test_rt_path_trace_projections` (20956 / 35156) | furnace within 1%, an emitter against Lambert's polygon within 3%, determinism, at 64x64 RGBA32F; `test_rt_measure` times 1,920x1,080 at 4 samples, printed | a 4,096 square in tiles of 4 samples a step, each step's time bounded |
| T13 | `make_lit_kit_half` (F:23066), `test_lit_placed_inverse_square` (23351 / 35241), `_matches_directional` (23200 / 35239), `_sides` (23247 / 35240) | RGBA16F lit draws read as halves (`read_halves`, F:16783), compared as ratios between GPU readings within 1/1024 | an absolute half-float lit value against C; a checked tone map of that target |
| T14 | `test_readback_device_lost` (34961 / 35307), Metal Debug only, through `crgpumetal___testing_fail_next_commit` (Carrottus, `src/gpu/backends/metal/crgpumetal.h` 162 to 167, card S85) | a read-back's NOT_FOUND then DEVICE_LOST within 10 s, persisting | a faulted submission reported with its frame (waits on card A87); DEVICE_LOST on D3D12 and Vulkan (no seam: section 3, T14) |
| T15 | none | | waits on card A85: its draft's own tests |
| T16 | `test_two_targets` (10954 / 35284), `test_pipeline_must_match_pass` (11009 / 35285); three targets (RGBA16F, RGBA16F, RGBA8) in `make_reflect_kit` (F:16424), used by `test_lit_ssr` (17026 / 35278) at half size, and the layered kit (F:25941) | values at chosen texels; a 1-target pipeline in a 2-target pass and back refused | RG16F and R32F targets; eight targets; exact counts at 1, 2 and 8 with one too few and one too many; a half-size pair sampled by a full-size pass outside the reflections' kit |

`test_frame_allocations` (def 19248, RUN 35310) holds, today: the lit frame
with bloom and tone map, the traced frame with LIT_SHADOW_MASK and a path
trace step, reflections, level uploads, shells, fog, clouds, particles and
one 16x16 read-back a frame. No ambient occlusion, no ring of read-backs.

**Found while reading, for every planned test:** the suite's two "devices"
are one adapter run twice, with Rend's optional features and with none
(F:35067 to 35077, `create_context(..., bare)` F:650); a run without
`--device` uses adapter 0, here RADV, so the nightly never runs llvmpipe
(adapter 1), which sessions ran by hand 2026-12-17 and 18 (the README's
rows 58 and 93 to 95; its Linux status row, 406, is older). Vulkan's validation is on in
Debug (Carrottus, `crgpuvulkancontext.c` 941 to 960) but nothing makes a
message fatal: no messenger, no `VK_LAYER_REPORT_FLAGS` (CONVENTIONS.md's
"How it is checked" asks for both, card S37). Both shape section 2.

## 2. What every planned test keeps

- **Through the public API**, in C, `CHECK`, `test_*`, one `RUN` each in
  `main`'s loop (rabbittustests' `CLAUDE.md`); no caller named in a test,
  a comment or a message.
- **The expected value from a formula in C, never from the GPU.** Each
  reference function is written in the test, in `double`, from the source
  named beside it (a shader's lines, a paper's equation). Where it copies a
  shader's arithmetic (a "replica"), the test also checks it first against
  an independent value (an integral, a hand-worked constant already in the
  suite), so a shared mistake isn't confirmed.
- **Its discriminating power checked in C, every run.** Each named broken
  implementation is also a C function beside the reference; before the GPU
  is touched the test asserts that, at the texels it reads, the broken
  variant breaks a clause of the comparison by three times its margin
  (a value past three times its tolerance, or three times the share of
  texels a counting clause allows), at the case each variant names (its
  ray count, its level count); a failed self-check is a setup failure,
  exit 2. The
  broken variant is then put into Rend once at the build (a working-tree
  patch to the shader or source named, its diff kept in the build's
  record, then reverted, `git diff` empty after), the test seen failing on
  RADV, and taken out. Exempt from the C self-check, having no C model, and
  seen failing on RADV only: T8 (b), T9's variants, T11 (b), T12 (b) and
  T14. The card asked for Metal first; by the one build machine and Windows
  at the user's call (cards X64, X65, after it), each is built and seen
  failing on Vulkan, Metal and D3D12 at their passes.
- **Inputs fixed:** scenes in code, seeds written as constants, no clock
  (but T9's draw count, chosen by its first timings: no bits of it are
  compared), no file. Rend's samplers are deterministic per texel (the traced mask's
  R2 points and interleaved gradient noise, the path tracer's `_seed`), so
  two runs give the same bits; the test checks it where a run is cheap
  (memcmp of two runs). `ctest -j` changes nothing but timing (section 5).
- **Tolerance:** stated with where it comes from: 8-bit rounding (0.5 of
  255, so +-1 after the GPU's own rounding), half-float rounding (2^-11
  relative; Vulkan leaves a conversion to fp16 rounding either way, and
  Mesa's compiler is recalled to pack colour exports toward zero, so each
  test writing halves first finds the device's mode by one draw of k/255
  into RGBA16F, read back, classified nearest or toward zero or failed, and
  its C model rounds the same way at every stored stage; a stage that
  blends (bloom's adds) or filters an fp16 texture is rounded again by the
  blend unit, whose precision is the implementation's, and some GPUs filter
  fp16 below float precision, so those stages carry 2 ulps each, not one), the device's sub-texel precision (Vulkan's minimum 4 bits,
  `subTexelPrecisionBits`; RADV and llvmpipe report 8; D3D12 8 by its
  functional spec; Metal not stated), float against double in a replica.
  Where a scene can be placed so a quantity lands exactly (texel corners,
  multiples of 1/16 texel), it is, so the 4-bit floor costs nothing.
- **Devices:** both passes of every adapter. A test needing a feature reads
  `ctx->features` and skips in the suite's form (`"  %s: skipped, the
  device has no <feature>\n"`, F:11650), and a test short of a limit
  (eight colour targets) the same with the limit's name and value. At each build the new tests are run
  on RADV and on llvmpipe (`--device 1`; a CPU device is known by Carrottus'
  adapter type), and validation's output is read
  for every message, warnings and performance warnings included, until S37's
  messenger makes them fatal.
- **Size:** each states its time and memory on RADV (the RX 7800 XT,
  16 GiB of its own) and llvmpipe (one 31 GiB host heap), estimated from
  the tests like it (the suite: 220 tests twice in 20.2 s Debug on RADV,
  the nightly's 2026-12-22 log; 4.8 s Release).
- **Not verified yet** on Metal (the Mac's pass) and D3D12 (at the user's
  call, card X65), each test's own row adding what only one backend can
  show.

## 3. The tests

### T1. `test_lit_surface_far` (1,024 x 1,024, the eye 500 from the origin)

- **Scene:** an RGBA8 sRGB target and RGBA16F twin (the same draw, read as
  halves), 1,024 square, perspective 60 degrees, the eye at (500, 0, 5)
  looking at (500, 0, 0); a 4 x 4 quad at z = 0 under the eye, normal +z,
  base colour 0.8, roughness 0.5, metalness 0; one directional light 30
  degrees from the vertical in the xz plane, at the radiance that reads 128
  head-on (`test_lit_surface`'s), one point light at (501, 1, 1), radiance
  2, range 10. Compared: the read texels whose centre falls on the quad
  more than a texel inside its edge. Drawn twice:
  vertex positions relative to the eye (world minus eye, subtracted in
  `double` on the CPU, the lit scene's eye at the origin), and in world
  coordinates (the scene's eye at 500). Then the same with one cascaded
  directional shadow, a caster 0.5 above the quad's left half, its views
  fitted by `rbtrend_lit_fit_cascades()` with RBTREND_LIT_CASCADE_ANCHOR
  chained (the matrices in the positions' frame).
- **Compares:** every 4th texel in both directions (65,536 texels) of both
  draws against a C replica of the lit fragment's evaluation (the functions
  of `shaders/rbtrend_lit_lighting.slang` it calls, each named by line in the
  replica's comment), evaluated in `double` at the texel centre's
  interpolated position; the replica is first checked against
  `test_lit_surface`'s hand-worked constants (128 head-on, the point and
  spot values). The shadowed half against the cascade replica of A92's
  draft section 5 where that is built, else wholly-lit and wholly-shadowed
  texels only.
- **Tolerance:** +-2 of 255 (8-bit rounding, the sRGB encode's float
  error); 2^-10 relative on the halves (one fp16 rounding, 2^-11, plus the
  fragment's float arithmetic, some fifty operations at 2^-24, under
  2^-18).
  Relative-to-eye positions keep float error near the eye about 2^-24 of 5:
  invisible. World positions at 500 carry about 3e-5 (500's float ulp), so
  both draws pass at 500; the point of the second draw is the scene's eye
  taken in the same frame as the positions.
- **Broken, caught:** (a) the lit scene's eye position ignored by the view
  vector (the eye taken at the origin while positions are world): the
  specular term at 500 is wrong by far more than 2 (the self-check states
  the worst); (b) the fit returning its matrices in the anchor's fixed
  space rather than the positions' (the shadow 500 away: wholly lit), put
  into `rbtrend_lit_fit_cascades()`. (A caller's own eye offset is the
  caller's to apply: Rend has none to break, `rbtrendlit.h` 1641 to 1659.)
  Each put in once on RADV.
- **Devices:** every device, both passes; the cascaded half skips on a
  device without a shadow format's comparison (none on record).
- **Cost:** 4 MiB RGBA8 and 8 MiB RGBA16F targets, their read-backs; the C
  replica over 65,536 texels: well under a second in Debug. llvmpipe: a
  second or two.
- **Not verified yet:** Metal, D3D12.

### T2. `test_lit_shadow_softness` (PCF's penumbra by value)

- **Scene:** a 256-wide, 8-row RGBA8 linear target, an orthographic view
  straight down over [-1, 1] in x; a ground quad at z = 0, white, Lambert;
  a directional light straight down at the radiance that reads 128 head-on
  (`test_lit_surface`'s), strength 1, its shadow kind CASCADES with
  `_view_count` 1 and `_split_depths[0]` well past the ground's depth (the
  last cascade fades over its last tenth, `rbtrendlit.h` 1498 to 1504); its
  shadow view orthographic over the
  same [-1, 1] at 64 shadow texels; an occluder half-plane x < 0 at z = 0.5,
  drawn into the shadow view only (in the main view it would hide half the
  penumbra),
  so the depth step falls exactly on the boundary between shadow texels 31
  and 32. `_softness` 1, 2, 3 and 4; depth bias and normal offset as
  `test_lit_mesh_shadow`'s (light straight down: the offset moves along z only).
- **Compares:** all 256 texels of row 4 against 128 V(s): screen texel t
  reads shadow position s = (t + 0.5) / 4 (a multiple of 1/8, exact under
  RADV's 8 sub-texel bits; at Vulkan's minimum of 4 a position one ulp short
  of an eighth could cost 1/16 of a weight, 2.7 of 128: a device with 4
  bits is Not verified yet); one tap reads the bilinear
  comparison of four texels, which across a step on a boundary is the ramp
  r(s) = clamp(s - 31.5, 0, 1); nine taps `_softness` texels apart in x and
  y (`shadow_visibility()`, `rbtrend_lit_lighting.slang` 153 to 184: equal
  weights, each clamped half a texel inside the view's rectangle, reached
  only near the row's ends, where r is constant), and the rows of taps alike for an edge along y, so
  V(s) = (r(s - k) + r(s) + r(s + k)) / 3, k the softness. Source: the
  shader's lines and the comparison sampler's linear filter
  (`rbtrendlit.cpp` 321 to 336; Vulkan's spec, "Texel Filtering", depth
  comparison before filtering).
- **Tolerance:** +-2 of 255 (8-bit and the light's float arithmetic; the
  ramp's own positions exact).
- **Broken, caught** (worked out in a scratch program: the worst texel's
  difference, out of 128): taps at half the softness, 21 to 43; one tap
  where nine belong, 37 to 43; the centre column of taps weighted twice, (r(s - k) + 2 r(s) + r(s + k)) / 4,
  9 to 11 (the centre tap alone doubled is only 3.7 to 4.3: not named); a
  nearest comparison sampler (no ramp), 16. Each far past 2. Put in by
  editing `shadow_visibility()`'s loop or the sampler's filter once on RADV.
- **Devices:** every device, both passes (no feature).
- **Cost:** tiny: four draws at 256 x 8, a 64-square shadow view.
- **Not verified yet:** Metal (its comparison filter's precision is not in
  Apple's tables: the 1/8 positions make that moot), D3D12.

### T3. `test_rt_shadow_mask_values` (the traced penumbra against the disc)

- **Scene:** 256 x 256, an orthographic view straight down over [-1, 1]^2;
  the ground quad drawn into the depth only; the TLAS holds an occluder
  half-plane x < 0 at height H = 2 (not drawn, so the whole penumbra is in
  view); the sun straight down, angular radius A = 0.1 rad (versine
  1 - cos A); `_normal_offset` O = 0.001, `_max_distance` 10, `_cull_mask`
  0xff; the scene's eye 5 above the ground (the filter's depth term
  exp(-|dw| / (0.05 |w|)) is 1 only with |w| well off 0). Ray counts 1, 8, 64 and 1,024 at `_filter_radius` 0; 1, 8 and 64 at
  radius 4. The mask R8_UNORM, then R16_FLOAT at 8 and 64 rays, radius 0
  and 4. The card's "1,024-ray reference" is the replica at 1,024 rays and
  the integral, never the GPU's own output (the plan's rule); at 1 ray,
  where (i)'s k / N lets anything pass, only (ii) checks.
- **Expected, two ways:**
  1. *The integral.* A ray at angle t from the vertical and azimuth p is
     blocked iff x + (H - O) tan t cos p < 0. Rays are uniform over the
     cone's solid angle (`rt_cone()`, `rbtrend_rt_trace.slang` 69 to 76:
     cos t uniform on [cos A, 1]), so with u = (1 - cos t)/(1 - cos A),
     V(x) = 1 - integral over u in [0, 1] of acos(clamp(a / tan t, -1, 1)) / pi,
     a = x / (H - O): a one-dimensional integral, by the midpoint rule over
     20,000 points in `double`. The penumbra is 2 (H - O) tan A / (2/256),
     about 51 texels wide (52 by the scratch program).
  2. *The replica.* The shader's own estimate at each texel: point i of
     Roberts' R2, `frac(0.5 + alpha i)` (`rt_r2()`, 62 to 65), turned by
     interleaved gradient noise at the texel (`rt_interleaved_gradient()`,
     56 to 58), both values of it, at p and at p + (5.588238, 5.588238), p
     the integer texel (`rbtrend_rt_shadow_mask.slang` 100), through `rt_cone()`,
     counted against the same occluder in `double`. At radius 4 the replica
     is filtered as the shader filters (`shadow_mask_texel()`, 115 to 151:
     Gaussian sigma = 0.5 r + 0.5 over the (2r + 1)^2 tile, the normal
     term pow(n.n', 8) and the depth term exp(-|dw| / (0.05 |w|)) both 1 on
     flat ground under an orthographic view, texels clamped to the target).
- **Compares:** every texel of rows 96 to 159 (16,384): (i) the GPU against
  the replica, each texel within k / N plus the format's step (1/255 for
  R8, 2^-11 relative for R16F), k = 1 at 8 and 64 rays and 2 at 1,024 (the
  noise's float rounding, about 10^-4 in the turn, moves a grazing ray: up
  to 2 rays at 1,024 in lens 2's float replica); and at 8 and 64 rays at
  most 1% of texels more than the format's step apart (a rounding tie,
  v = 0.5 exactly, doesn't count); (ii) the root-mean-square error over the
  penumbra against the integral, at most the replica's own RMSE plus
  1/255. The scratch program's replica RMSEs: 0.397 (1 ray), 0.088 (8),
  0.017 (64), 0.002 (1,024; worst texel 0.006 to 0.010).
- **Broken, caught:** (a) rays uniform in angle rather than in solid
  angle: RMSE 0.060 at 1,024 rays (bias up to 0.089) against (ii)'s 0.006
  (at 64 rays its 0.062 is only at three times 0.021: not the case named); (b) no per-texel turn (every texel the same
  points): (i)'s count at 64 rays (its value at 8, 0.375 against 0.129, is
  short of three times: not the case named), though its RMSE (0.019 at 64) hides it, which is why both are
  compared; (c) the filter's weights a box instead of a Gaussian: (i)'s
  count at radius 4 (14% of texels at 8 rays, 8% at 64). The store's
  rounding is the hardware's, not Rend's, so it is no variant; the normal
  and depth terms are 1 in this scene, so dropping them is invisible here
  (a scene with a depth step would see them: not planned). Put into the
  two shader files once on RADV.
- **Devices:** CRGPU_FEATURE_RAY_QUERY (skips on the bare pass, the suite's
  ray-query form, F:14077 to 14087); llvmpipe: whatever it reports.
- **Cost:** 256^2 x 1,024 rays is 67 million rays: milliseconds on RADV;
  the replica in C at 1,024 rays over 64 rows (16.8 million samples) about
  a second in Debug (each ray a handful of multiplies), the integral at 256
  x positions trivial. llvmpipe: seconds, if it traces.
- **Not verified yet:** D3D12, Metal (the mask on Metal is owed anyway).

### T4. `test_lit_ambient_occlusion_full` (1,920 x 1,080)

- **Scene:** the occlusion command (`_radius` 0.5 and 1.0, `_intensity` 1)
  at 1,920 x 1,080 under a 60-degree vertical field of view (312 texels a
  metre at 3 m: the four steps reach 39 to 156 texels at radius 0.5, 78
  to 312 at 1.0), near plane 0.1, far plane at infinity; the eye at (0, 1.6,
  0) looking level along -z; a floor y = 0 and a wall z = -3 meeting it
  at a right angle, drawn into a D32 depth; the target RGBA8 (occlusion in
  red, the bent normal in the rest). Read: every 15th texel whose depth is
  a surface (the sky, at the far plane, left out; the planes meet with no
  depth step).
- **Compares:** every 15th texel in x and y (about 9,200) against a new C
  replica of the whole shader: `gtao_raw()` (F:10615 to 10660) holds only
  an identity orthographic view with the normal along the view vector, so
  the replica adds, each by line of `rbtrend_lit_occlusion_frag.slang`: the
  homogeneous view ray (73 to 78), the normal from neighbouring positions
  (79), the footprint from the projected radius and its early-out below a
  texel (83 to 89), width and height apart (`target_size.xy`, 25), the
  slice's tangent through `unproject()` at the texel's depth (103 to 108),
  the projected normal, its angle, the hemisphere's clamp and the general
  arc weighted by the projected normal's length (109 to 147), the turn's
  4x4 pattern, SLICES = STEPS = 4 (35, 36), the fade's share 0.615
  (`rbtrendcommands.cpp` 4172), and the blur's scale
  (`rbtrend_lit_occlusion_blur_frag.slang` 20, 21). It is checked first
  against `gtao_expected()` (F:10669) on the existing step case.
- **Tolerance:** each read texel depends on 512 positions truncated to a
  texel (32 a raw texel, 16 raw texels in the blur), and lens 2 found 37 to
  39% of texels within 10^-3 of a boundary somewhere, where float and
  `double` (and the GPU's trigonometry, 2^-11 absolute by Vulkan's minimum)
  may land apart; one flip moves one position's horizon. So: at least 95%
  of read texels within +-2 of 255, none past +-16, and the mean over each
  of 24 blocks of 320 x 270 within 1 of 255 of the replica's.
- **Broken, caught:** (a) the footprint from the width alone (the
  square-target assumption): wrong at every non-square size; (b) the step
  positions in a fraction of the footprint not reaching it (s / STEPS for
  (s + 1) / STEPS); (c) the radius fade from the wrong end; each put into
  `rbtrend_lit_occlusion_frag.slang` once on RADV. The self-check states
  each's worst at the read texels.
- **Devices:** every device, both passes.
- **Cost:** a 1,920 x 1,080 RGBA8 target and a D32 depth, about 16
  MiB; the replica over 9,200 texels of 16 raw texels each, 36 positions
  and 40 unprojections a raw texel: about a second in Debug.
- **Not verified yet:** Metal, D3D12.

### T5. `test_atmosphere_radiance` (zenith and horizon, three suns)

- **Scene:** the atmosphere's earth-like medium the suite already uses
  (`test_atmosphere_sky`), tables at the paper's sizes, the card's "real
  sizes" (`transmittance_width` 256, `_height` 64,
  `multiple_scattering_size` 32, `transmittance_steps` 40,
  `multiple_scattering_steps` 20); the eye at `test_atmosphere_sky`'s height
  in its units; the sun at 60, 20 and 2
  degrees of elevation, radiance 1; the sky behind
  (RBTREND_LIT_SHADER_SKY_FRAGMENT) into RGBA16F, 128 x 128, `_sky_disc`
  false (`rbtrendlit.h` 1333) so the 2-degree sun's disc isn't read, three
  views of 60 degrees: straight up (the zenith at the centre), level along
  the sun's azimuth and level along its opposite (the horizon on the
  centre row); read at texel centres near the centre, each direction worked
  out in C from the texel's centre and given to the reference exactly: the
  zenith, and 1 degree above the horizon toward the sun and away.
- **Expected:** Hillaire's model (EGSR 2020, equations 1 to 10) marched in
  C in `double` over Rabbittus Math's `rbtmath_shell_medium_compute_density`,
  `_transmittance` and `_phase` (`rbtmathmedium.h` 128, 161, 188; float in
  and out: about 2^-14 relative in a height near the ground, far below the
  tolerance): single
  scattering marched along the view ray with transmittance to the sun, plus
  the multiple-scattering term Psi_ms from its 64-direction integral at the
  same point, times the scattering coefficient and the sun's illuminance,
  its ground bounce included, as Rend's shaders take it, at 4 times the
  tables' steps. Math has no sky radiance of its
  own; the reference is the test's, its convergence shown in C by halving
  the steps (the change between the two is printed and must be under a
  tenth of the tolerance).
- **Tolerance:** 3% per channel at the zenith, 6% at the horizon: the
  tables' resolution, not float error (the sky-view table's non-linear
  parameterization puts texels at the horizon, where the gradient is
  steepest; the sky-view table's size, read at the build, decides the
  horizon's: plausible, unverified). Both measured against the reference on RADV at the build and
  stated; if the measured error is far below, the tolerance is not
  tightened by this plan (Q6).
- **Broken, caught:** (a) the multiple-scattering term left out (the zenith
  at 60 degrees drops by tens of percent); (b) the phase function's
  asymmetry sign flipped (toward-sun and away-sun horizons swap); (c) the
  transmittance to the sun from the eye's height for every sample; each put
  into the atmosphere's sky-view and multiple-scattering shaders once on
  RADV. The self-check computes each in C.
- **Devices:** every device, both passes (no feature).
- **Cost:** the tables' builds; the C reference, three suns, three
  directions, a few hundred thousand medium evaluations: under a second.
- **Not verified yet:** D3D12, Metal (the existing atmosphere tests ran
  there 2026-11-17; this one not).

### T6. `test_bloom_response` (the chain by value)

- **Scene:** a 256 x 256 RGBA16F source, black but one 2 x 2 block of 1.0
  at texels 127 and 128 (centred on a texel corner of every level);
  `_threshold` 0, `_knee` 0, `_radius` 1, `_intensity` 1, `_levels` 1 and 4,
  onto a cleared RGBA16F target, read as halves.
- **Expected:** the chain in C (`rbtrendcommands.h`, BLOOM's steps 1 to 4):
  the 13-tap down filter (`rbtrend_bloom_downsample_frag.slang` 27 to 40;
  the prefilter's the same taps, `rbtrend_bloom_prefilter_frag.slang` 52 to
  64: centre 0.125, the four inner diagonals 0.125, the four edge taps
  0.0625, the four corners 0.03125; the prefilter's weight at threshold and
  knee 0, max(0, b) / max(b, 1e-5), 65 to 71, so a tap below 1e-5 is
  scaled by b / 1e-5, carried by the model), each tap a bilinear read at a texel
  corner (exactly the mean of four texels), clamped at the edge as the
  sampler is; then the 3 x 3 tent up (`rbtrend_bloom_upsample_frag.slang` 41
  to 46: 4/16, 2/16, 1/16) at quarter-texel positions, added; then the
  composite through the same tent onto the target. Each level stored as fp16
  in C in the device's rounding mode (section 2), as the chain's RGBA16F
  levels are.
- **Compares:** every texel of row 127 and column 127 (the response at
  every distance, both axes), and the sum over the target against the C
  sum (energy) within the per-texel tolerance's relative part.
- **Tolerance:** 2 ulps of fp16 a stage (section 2: the stored rounding in
  the device's mode, and the blend's and the filter's own), about 10 stages
  at 4 levels: 2^-7 relative plus 2^-13 absolute per texel, the C model
  rounding at the same places; sub-texel positions exact (corners and
  quarters). Broken (a) and (b) are 121 to 343 times the old one-ulp
  tolerance (lens 2), so still far past this.
- **Broken, caught:** (a) a 2 x 2 box down filter for the 13 taps; (b) the
  tent's taps at the target's texels rather than the read level's (`radius /
  source_size` taken from the wrong level); (c) the upsample replacing
  rather than adding; (d) the composite reading level 1 instead of 0. The
  self-check computes each in C on the 4-level case ((c) and (d) are
  invisible at 1 level).
- **Devices:** every device, both passes.
- **Cost:** a 256-square chain: tiny.
- **Not verified yet:** Metal, D3D12.

### T7. Tone map with an HDR target: listed, not planned

Rend has no HDR encoding to write (`RBTREND_COLOR_ENCODING_LINEAR`, `_SRGB`
only). A test waits on an encoding (PQ, scRGB, or linear extended range into
a float swap chain), which is a public change of its own: a question
(section 7, Q3).

### T8. `test_readback_large` and `test_readback_ring`

- **Scene:** (large) a 4,096-square RGBA8 target and an RGBA16F one, each
  filled by one full-target draw of a fixed function of the texel
  (r = x mod 256, g = y mod 256, b = (x + y) mod 256, a = 255; the halves
  the same over 255), read back by `rbtrend_readback_*` with a request
  in one frame and the read in a later one. (ring) three readbacks of a
  1,024-square RGBA8 target used in turn over 12 consecutive frames, on an
  instance of its own with `frames_in_flight` 3 (the suite's is 1, F:733,
  under which every earlier frame has finished before the next), frame
  f drawing the value f + 1 in red and reading the readback of frame f - 2,
  which must hold f - 1.
- **Compares:** every byte against the function in C (not against
  `get_data()`: an independent value, so a shared pitch fault is seen);
  in the ring, NOT_FOUND only where the copy's serial is not complete, OK
  with frame f - 2's value otherwise, never a later or earlier frame's; each
  frame also reads its own request before its fence (NOT_FOUND, always:
  the serial isn't complete until the submission's fence is).
- **Tolerance:** exact: bytes, and halves of k / 255 in the device's
  rounding mode (section 2; the modes differ for 123 of the 256 values).
- **Broken, caught:** (a) a pitch of the row's tight size where the copy's
  pitch is padded (D3D12's 256: at 4,096 RGBA8 the tight pitch is padded
  already, so the test also reads a 4,093-wide region, whose tight pitch
  isn't): caught on D3D12, the patch at its port pass; on Vulkan the same
  fault put into Rend's copy-to-buffer row length; (b) the ring's readback
  reused before its copy completed (the serial check dropped): a frame's
  value early; (c) a missing invalidate on non-coherent memory: Not verified
  yet (RADV's read-back heap is coherent; a device that isn't, at a port
  pass).
- **Devices:** every device, both passes.
- **Memory:** 64 MiB RGBA8 and 128 MiB RGBA16F targets, their readbacks
  alike, one at a time: peak about 260 MiB of GPU memory and 128 MiB of
  host memory for the read. The smallest device on record by memory is the
  RTX A2000, 8 GB (the Iris Xe's and WARP's shared memory is not recorded:
  unknown).
- **Cost:** two 4,096 copies and their compare: about a second in Debug on
  RADV; llvmpipe several seconds.
- **Not verified yet:** D3D12's pitch (the case it exists for), Metal.

### T9. `test_gpu_timer_proportional`

- **Scene:** on an instance of its own with `frames_in_flight` 2 (so a
  slot has two copies to confuse), one pass of N full-target draws into a
  1,024-square RGBA8 target, N chosen at the start so the pass takes about
  2 ms: doubling N from 256 (the existing test's) until the least of three
  readings passes 1 ms, stopping when a pass's wall time passes 20 ms or N
  reaches 2^14 (so a broken timer reading 0 never submits a long pass);
  then passes of N and 2N alternated, one a frame, 9 of each.
- **Compares:** in the plain suite: every reading readable a frame later
  and never in its own; each reading at most the CPU's time from that
  frame's submission to its fence's completion (a GPU time can't exceed the
  wall time around it, contention or not: sound on a shared GPU); the
  median of the 2N readings over the median of the N readings between 1.5
  and 2.5. Under `RABBITTUSTESTS_MEASURE` (section 5): between 1.75 and 2.25
  (the card's 25%), and each N reading at least half the wall time of a
  submission of that pass alone minus that of an empty one (catches a unit
  error).
- **Broken, caught:** (a) the end timestamp written at the start (0 ms):
  already caught by `ms > 0`; (b) the slot read from the other frame's copy
  (the previous frame's, with two in flight): the alternating N and 2N
  then give a ratio near 1/2; (c) Vulkan's
  `timestampPeriod` ignored (RADV's is 10 ns): ratio unchanged, the plain
  checks pass, caught only by the measured lower bound; said so; (d) the
  start read twice (the card's own example): 0 ms or the previous pass's
  start, caught by (b)'s check. Each put into `rbtrendtimer.cpp` once on
  RADV.
- **Devices:** CRGPU_FEATURE_PASS_TIMESTAMPS (skips on the bare pass);
  llvmpipe reports a period of 1 and runs it.
- **Cost:** 2 ms passes, 18 frames: under 0.1 s on RADV; llvmpipe: N at
  its floor of 256, its passes tens of ms, about a second.
- **Not verified yet:** Metal (timestamps at stage boundaries only:
  `rbtrendtimer.h`), D3D12.

### T10. `test_draw_list_scale` (150,000 instances)

- **Scene:** a 512 x 512 RGBA8 target (262,144 texels), orthographic;
  150,000 instances of a 1-texel quad, instance i at texel (i mod 512,
  i / 512), its colour its index + 1 in 24 bits (r, g, b); through one draw
  list (`rbtrend_draw_list_add()`, one draw of 150,000 instances: 2.4 MB of
  instance bytes, past the suite's 1 MiB transient chunk, so the span takes
  a chunk of its own, `rbtrendcontext.h` 280 to 282), then through one
  DRAW_INDIRECT of one entry of 150,000 instances, then one DRAW_INDIRECT of
  150 entries of 1,000, each entry's block chosen by its `first_vertex`
  into a vertex buffer of 150 quads whose every vertex carries its block's
  number as an attribute (attribute fetch honours the first vertex on every
  backend; the vertex and instance indices don't, `crgpu.h` 6496 to 6500:
  D3D12 counts from the draw's first), the shader's index the block x 1,000
  plus the instance index (each entry's first instance 0, so defined). On the bare pass Rend splits that command into a call
  per entry itself (`max_draw_indirect_count` 1, `rbtrendcontext.cpp` 481,
  `rbtrendcommands.cpp` 7293, 7308): the path tested there. A fourth draw
  uses `first_instance` i x 1,000 with the index in an instance-rate
  attribute (fetched from the first instance everywhere), only with
  CRGPU_FEATURE_DRAW_INDIRECT_FIRST_INSTANCE (`crgpu.h` 606 to 613; added to
  the suite's TEST_FEATURES, F:641; RADV and llvmpipe have it), skipped
  aloud on the bare pass.
- **Compares:** every texel: texel i holds i + 1 for i below 150,000, the
  clear value beyond (a coverage count: 150,000 distinct values, none
  missing or twice).
- **Tolerance:** exact.
- **Broken, caught:** (a) a draw list splitting a draw at 65,536 instances
  and dropping the rest (a 16-bit count, `rbtrenddrawlist.cpp`); (b) Rend's
  split on the bare pass issuing the first entry only
  (`rbtrendcommands.cpp`); (c) a span past the chunk clipped to the chunk's
  size (`rbtrendtransient.cpp`). Each put in once on RADV.
- **Devices:** every device, both passes, the `first_instance` draw only
  with its feature.
- **Memory:** instance data 150,000 x 16 bytes (a position and a colour):
  2.4 MB; a 1 MiB target.
- **Cost:** a draw list of 150,000 built in Debug: tens of ms; the draw:
  ms; llvmpipe: about a second.
- **Not verified yet:** Metal, D3D12.

### T11. `test_rt_tlas_scale` (150,000 instances, traced)

- **Scene:** one BLAS of a unit square; 150,000 instances on a grid of 388 x
  388 (150,544 cells, the last 544 empty), each 0.8 of a cell, at z = 1,
  built (BUILD_TLAS), then every 10th rewritten (moved half a cell in +x) and
  built again; traced by LIT_SHADOW_MASK (a caller's shader can't bind a
  TLAS, `rabbittus/CLAUDE.md`, "Ray tracing": the mask and the path trace
  are the public traces) from a 388 x 388
  orthographic ground (one texel a cell, read a quarter of a cell off the
  centre in y so no ray lands on the diagonal the square's two triangles
  share) with the sun straight down, angular
  radius 0, 1 ray: every texel under an instance is shadowed, under an
  empty cell lit.
- **Compares:** every texel: 0 under each of the 150,000 instances, 255 at
  the 544 empty cells; after the rewrite, each moved instance's own texel
  lit (its square now [0.6, 1.4] of the cell in x, the read point at 0.5; the next
  cell's centre stays under its own square).
- **Tolerance:** exact (texel centres at least 0.1 of a cell from every
  square's edge, moved or not).
- **Broken, caught:** (a) a TLAS build capped at 65,536 or 131,072
  instances (the rest unhit); (b) a rewrite not uploaded before the second
  build (the old places traced); (c) the translation's x and y swapped
  (the squares mirrored about the grid's diagonal: seen at the empty cells
  and the moved ones). Put into
  `rbtrendraytracing.cpp` once on RADV.
- **Devices:** CRGPU_FEATURE_RAY_QUERY (skips on the bare pass).
- **Memory:** 150,000 instances x 64 bytes of instance data, about 9.6 MB,
  and the TLAS (on the A2000, 100,000 instances' build was measured, not
  its size: estimated under 30 MB at 150,000); a 388-square mask.
- **Cost:** a few ms (whole frames at 100,000 instances, written, compiled,
  submitted and built, took 2.16 to 3.04 ms on the A2000, `RBTREND_TODO.md`
  3648 to 3653); the trace under a ms. llvmpipe: seconds
  if it traces.
- **Not verified yet:** Metal, D3D12.

### T12. `test_rt_path_trace_tiles` (a 4,096 square in tiles, each step bounded)

- **Scene:** `test_rt_path_trace`'s emitter scene; a 4,096-square still
  made as 16 tiles of 1,024 square, each its own RGBA32F target with an
  off-centre projection (the tiles' frusta abutting), 4 samples a step
  (`_samples` 4, `_seed` the tile's index, `_max_bounces` 4).
- **Compares:** (1) the tiles' placement: each tile's `_albedo` output (the
  first hit's, no noise but at geometric edges) against a C ray cast of the
  scene's planes at every 16th texel centre, exact where the texel is more
  than a texel from any plane's edge; the irradiance itself is not compared
  at 4 samples (the existing 3% check is at 1,024 samples, F:14850 to
  14878); (2)
  each step's time (by the CPU's clock: Rend's GPU timer times passes, not
  compute dispatches, `rbtrendtimer.h`): the CPU's time from the step's submission to its
  fence (nothing else submitted by the test meanwhile) at most the bound
  (section 5); (3) determinism: one tile traced twice, memcmp.
- **Tolerance:** exact for the albedo (its value is the material's); the
  time, the bound.
- **Broken, caught:** (a) the projection's offset dropped (every tile the
  same view: the albedo wrong wherever the tiles' scenes differ); (b) the
  step's `_samples` ignored (16 taken): about 26 ms, under every bound, so
  caught only under `RABBITTUSTESTS_MEASURE`, where a step of 4 samples
  over a step of 1, both by the wall time, is between 2 and 5 (a fixed cost a step, the first
  hit and the albedo and normal writes, can pull a correct ratio below 4:
  the bound's low end is measured on RADV at the build and stated; a
  64-sample step, about 100 ms, is the run seen failing there); (c) the seed ignored: one tile traced with
  two seeds must differ (memcmp), with one seed twice must not.
- **Devices:** CRGPU_FEATURE_RAY_QUERY (skips on the bare pass); on a CPU
  adapter (llvmpipe) one tile at 256 square only, said aloud ("a CPU device:
  one tile, no time bound").
- **Memory:** a 1,024-square RGBA32F tile and its albedo and normal: about
  48 MiB; the still assembled on the CPU at 4,096 RGBA32F: 256 MiB of host
  memory, or read and checked tile by tile (preferred: 16 MiB).
- **Cost:** 1,920 x 1,080 at 4 samples took 12.2 to 13.2 ms a step on the
  A2000 over two instances; a 1,024 square is half that pixel count, so
  about 7 ms there and likely less on RADV: 16 steps, well under a second.
- **Not verified yet:** Metal (the card asks its run recorded: the Mac's
  pass), D3D12.

### T13. `test_lit_half_float` (a lit draw into RGBA16F, then tone mapped)

- **Scene:** T1's quad at the origin (eye at (0, 0, 5)), 64 x 64, into
  RGBA16F, the directional light at radiances 0.5, 4 and 40 (values past 1
  that an 8-bit target would clip), the lit scene's exposure 0.5 (its
  default 1 would hide an exposure applied twice); then TONE_MAP, its own
  `_exposure` 1, with ACES and with Khronos
  PBR Neutral from that target onto RGBA8.
- **Compares:** the halves at texels 16 and 48 of row 32 against T1's C
  replica (absolute values, not ratios); the tone-mapped texels against
  the curve in C (`test_tone_map`'s functions) applied to the replica's
  value.
- **Tolerance:** 2^-10 relative on the halves, as T1's (fp16 rounding plus
  the fragment's float); +-2 of 255 after the curve.
- **Broken, caught:** (a) the lit output clamped to 1 before the store (the
  40 case reads 1, put into `rbtrend_lit_lighting.slang`); (b) the exposure
  applied twice (lit and tone map, put into the tone map's source). The
  half's rounding is the hardware's (compared in the device's mode,
  section 2), not a variant.
- **Devices:** every device, both passes.
- **Cost:** tiny.
- **Not verified yet:** Metal, D3D12.

### T14. A faulted submission and a lost device

- **Metal's half** waits on card A87 (a failed submission reported to its
  caller; after Carrottus' S99): its tests are A87's draft's, built with it.
- **D3D12 and Vulkan: DEVICE_LOST.** This GPU drives the live desktop, so
  nothing faults it but a Debug seam: Carrottus has one on Metal only
  (`crgpumetal___testing_fail_next_commit`, S85), none on D3D12 or Vulkan.
  Planned on a seam per backend Carrottus would add (proposed as a card,
  not filed: Q5): Debug only, in no public header, making the next
  submission's completion report the device lost without touching the real
  device. The test then extends `test_readback_device_lost` (F:34961) to
  every backend, and adds `rbtrend_instance_next_frame()` and
  `rbtrend_instance_wait_idle()` returning RBT_RESULT_REND_DEVICE_LOST after
  the seam (`rbtrendcontext.h` 409, 495), every later call the same, and the
  instance's destroy clean (no leak under validation). The submission's own
  code is recorded, not asserted: `rbtrend_command_list_submit()` promises
  no DEVICE_LOST (`rbtrendcommands.h` 2405 to 2419; Q7).
- **Broken, caught:** the instance carrying on after a lost device (a
  later submit OK); a read-back reporting NOT_FOUND forever.
- **Devices:** every device, both passes, where the seam is built (Debug
  only; otherwise the suite's "not run" line, F:35016).
- **Cost:** a bare context and one copy: under a second.
- **Not verified yet:** everything but Metal's existing half until the seam
  exists.

### T15. Clip planes on lit surfaces

Waits on card A85. Its tests are that draft's (`rabbittus/rbtrend_lit_clip_planes_draft.h`,
section 9: `test_lit_clip_one` to `test_lit_clip_measure`, with
`test_frame_allocations`' scenario), built with it; nothing more is planned
here.

### T16. `test_targets_mixed`, `test_targets_counts`, `test_targets_half_size`

- **Scene:** (mixed) a caller's fragment shader writing RGBA8, RGBA16F,
  RG16F and R32F at once, 64 x 64, two quads (left, right) of fixed values
  per target (e.g. RGBA8 (64, 128, 192, 255) / 255, RGBA16F (3.5, -2, 1/3, 1),
  RG16F (1000, 2^-10), R32F (pi as a float)); then eight targets where
  `maxColorAttachments` allows (RADV and llvmpipe report 8), each a
  different value. (counts) pipelines whose fragment writes exactly 1, 2
  and 8 targets, made and drawn in passes of 1, 2 and 8; each refused at
  the compile in a pass with one target fewer, and at 1 and 2 one more (at
  8 one more is past the device's limit, Carrottus' to refuse) (Rend's output
  check, `test_pipeline_must_match_pass`'s refusal). (half size) a
  full-screen pass writing two targets, R16F and RG16F, at half the 64
  square (32), each texel (x / 32, y / 32) so the blend isn't trivial,
  then a full-size pass sampling both linearly into RGBA16F.
- **Compares:** each target read back in its format (R32F as floats, the
  halves through `from_half`) against the written value in C, at texels 16
  and 48 of row 32. The mixed set bound in another order is refused at the
  compile (formats compared by index, `rbtrendcommands.cpp` 2768 to 2772;
  the fragment's outputs at the pipeline's creation, `rbtrendpipeline.cpp`
  358 to 364), so that is a refusal checked; the order itself is checked
  with the eight RGBA8 targets, each a different value, whose swap the
  checks can't see.
  Half size: the full-size texels against a bilinear upsample in C of the
  half-size values (positions at quarter texels: exact).
- **Tolerance:** exact: R32F, k / 255 in RGBA8, values representable in
  fp16 (1/3 is not, and rounds to 0x3555 either way); the half-size blend
  within 2 ulps of fp16 (section 2).
- **Broken, caught:** (a) attachments bound in the pipeline's order but
  written in the pass's (the targets swap); (b) an eighth target dropped
  (a 7-entry blend array); (c) the count check off by one (a pipeline
  writing 2 accepted in a pass of 3). Put into `rbtrendpipeline.cpp` once.
- **Devices:** every device, both passes; eight targets need the
  independent blend feature only if blending differs (it doesn't here).
- **Cost:** tiny.
- **Not verified yet:** Metal, D3D12.

## 4. Beyond the card's list, planned for the user to choose

- **T17, `test_package_other_reflection`** (asked after the card was
  decided): three fragment sources compiled at the test's build as Rend's
  own are (`cmake/rbtrend_slang.cmake`, each a package of Rend's versioned
  reflection table and code, `rbtrendshader.h` 101 to 106): A (a uniform
  block at binding 0 and a texture at 1, writing the texture times the
  block's colour), B (the same layout, writing half that) and C (binding 1
  a storage buffer). The test makes a package of A's table and B's code,
  makes and draws it through `rbtrend_graphics_pipeline_create()` into a
  64-square RGBA8 target, a 2 x 2 texture of k / 255 and a colour of 1:
  texels exactly B's function in C; then C's table with B's code against
  A's layout, refused at creation. Broken: the check comparing binding
  counts only (C accepted), put into `rbtrendpipeline.cpp` once. Every
  device, both passes; tiny. Compiling at run time (DXC) isn't needed to
  test what Rend does with a package and would put a compiler in the
  test; DXIL's signing is D3D12's. Not verified yet: Metal, D3D12. Q1.
- **Allocation in a settled frame:** `test_frame_allocations` gains an
  ambient occlusion scenario (T4's command at 256 square) and the ring of
  three read-backs (T8's, on its own instance), 8 frames uncounted, 100
  counted, zero of Rend's; the traced mask and bloom are there already.
  Broken: an allocation a compile in the occlusion's set lookup
  (`rbtrendcommands.cpp`), seen failing on RADV once. Both passes; under a
  second; Metal and D3D12 Not verified yet. Q2.
- **T7** (HDR): waits on a public encoding. Q3.

## 5. Settled: timing, watchdogs, memory, executables, order

- **T9's and T12's timing on a shared GPU.** The GPU here also runs other
  sessions' builds' tests and the nightly's `ctest -C Debug -j 8`. A time
  measured there can be inflated, never deflated, by others' work. So:
  - the plain suite checks only what contention can't break: a GPU time at
    most the wall time around it (T9), a step under a bound set far above
    the device's typical time (T12, below), ratios with wide bounds (T9's
    1.5 to 2.5);
  - the strict checks (T9's 25%, its lower bound) run only under
    `RABBITTUSTESTS_MEASURE`, the suite's existing gate (14 tests use it),
    in Release, by a session that has checked nothing else builds or uses
    the GPU (the workspace's rule for timing runs), never in the nightly;
  - no retries: a retried timing test hides a real fault one run in three;
  - in CMake, every rabbittustests ctest gets `RESOURCE_LOCK gpu` (so the
    executables don't share the GPU inside one ctest run) and the new
    executable below `RUN_SERIAL`; neither reaches another process (other
    chains, a bot workspace, other repos' suites), which is why the plain
    checks are built to be robust to contention (medians of nine, wide
    bounds, a 35-fold margin on T12's), not immune to it.
- **A bound under each watchdog.** Windows' TDR resets a GPU whose
  submission runs past `TdrDelay`, 2 seconds by default (Microsoft's
  "Timeout Detection and Recovery (TDR)"); Linux's amdgpu driver times a job
  out after `lockup_timeout` (empty here, so the default, which `modinfo
  amdgpu` on this kernel, 7.0.8, gives as 2,000 ms);
  Apple documents no figure (MTLCommandBufferError has a timeout code):
  taken as Windows' 2 s. This GPU drives the live desktop, so the bound is
  the desktop's, not the driver's: **no submission of a new test is planned past
  50 ms on RADV** (a seen-failing run may reach about 100 ms, T12's), and
  T12's step bound, checked by the wall time, is 250 ms on any GPU (an
  eighth of 2 s); a CPU device (llvmpipe) has no
  watchdog and runs one small tile. Nothing faults the GPU but a Debug seam
  (T14).
- **Memory:** T8's 4,096 RGBA16F is the largest (about 260 MiB of GPU
  memory at its peak), T12's tiles 48 MiB, T10's and T11's under 50 MiB.
  The smallest device on record is the RTX A2000 (8 GB); the Iris Xe's and
  WARP's shares of system memory are not recorded (unknown). Nothing
  planned nears either.
- **Time and memory, per device and pass** (estimates from the tests like
  them; "bare" is the pass with no optional features):

  | T | RADV, features | RADV, bare | llvmpipe | GPU memory |
  |---|---|---|---|---|
  | 1, 13 | < 1 s | the same | 1 to 2 s | 12 MiB |
  | 2, 6, 16 | < 0.1 s | the same | < 1 s | < 2 MiB |
  | 3 | about 1 s (the replica) | skipped | seconds | < 1 MiB |
  | 4 | about 1 s (the replica) | the same | 2 to 5 s | 16 MiB |
  | 5 | < 1 s | the same | 1 to 2 s | < 4 MiB (tables) |
  | 8 | about 1 s | the same | several s | 260 MiB peak |
  | 9 | < 0.1 s | skipped | about 1 s | 4 MiB |
  | 10 | < 0.5 s | 150 calls, the same | about 1 s | 4 MiB |
  | 11 | a few ms | skipped | seconds | < 40 MiB |
  | 12 | < 1 s | skipped | one 256 tile, seconds | 48 MiB |

- **Executables:** T1 to T6, T13 and T16 join `rbtrend_gpu_tests` (small
  and fast), with T8's ring and the frame allocations' scenarios. T8's
  large half, T9, T10, T11 and T12 go into a new
  `rbtrend_gpu_scale_tests` (`tests/rbtrend_gpu_scale_tests.c`, its own
  `add_executable` and `add_test`, `RUN_SERIAL`, `RESOURCE_LOCK gpu`, a
  `TIMEOUT` of 600 s, sharing a header split from `rbtrend_gpu_tests.c`: the
  context and `CHECK`, the read-back helpers, and the kits the scale tests
  use, which sit far into the file (`make_target` 1229, `make_lit_kit` 7132,
  `make_rt_kit` 14327, `rt_mask_draw` 14439, `rt_trace` and `rt_step` 14705
  and 14721, `quad_irradiance` 14746)), so the 220 quick tests keep
  their 20 s and the heavy ones run alone. Q4.
- **Order to build, and sessions:**
  1. the shared C helpers (the self-check, `from_half` and a `to_half` that
     rounds to nearest, the harness header), T2, T3, T6, T4: the filters;
  2. T1, T13, T16, T5: values at real sizes and float targets;
  3. the scale executable (T8's large half, T9, T10, T11, T12), T8's ring,
     and in `rbtrend_gpu_tests` the frame allocations' scenarios if Q2 is
     yes;
  then T15 with A85's build, T14's Metal half with A87's, its other halves
  with the seam (Q5), T17 if Q1 is yes, T7 with an HDR encoding. Three
  sessions on the Fedora desktop, each seeing its tests fail first on RADV.
- **On another maker,** an error past a tolerance measured on RADV (T1's
  halves, T5, T12's ratio) is a card at that port pass, with the
  measurement; a tolerance is changed only by that card, with its source.
- **A fault a test finds** is a card at the build, the test left failing
  until it is fixed in Rend or Carrottus (rabbittustests' `CLAUDE.md`: never
  worked around), never a loosened tolerance.

## 6. Not verified yet

Every test on Metal (the Mac's port pass) and on D3D12 (at the user's call),
including what only they can show: D3D12's padded pitch (T8), Metal's timer
at stage boundaries (T9), Metal's comparison filter precision (T2, moot by
design), a non-coherent read-back heap (T8). llvmpipe reports ray query
(`vulkaninfo`), so T3, T11 and T12 run there; its largest allocation is
2^31 bytes (`prompts/fedora_nightly_triage_2026-11-29_record.md`), above
anything planned. Vulkan's validation messages are read, not
fatal, until card S37's messenger.

## 7. What was compared

- **The sources:** each shader and file named by line above, read at
  rabbittus `ece30c6`; the suite's tests by line at rabbittustests
  `2a6f845`; Carrottus' seams (`crgpumetal.h`, the Vulkan and D3D12
  backends' DEVICE_LOST paths) and features (`crgpu.h` 550, 563).
- **The APIs:** Vulkan's spec (texel filtering and depth comparison,
  `subTexelPrecisionBits`, `timestampPeriod`, `multiDrawIndirect`), read
  from memory and from `vulkaninfo` on this machine (RADV: period 10,
  8 sub-texel bits, 8 attachments; llvmpipe: period 1); D3D12's functional
  spec (8 sub-texel bits) and TDR documentation, recalled, not fetched;
  Metal's feature tables, recalled.
- **Methods:** Hillaire (EGSR 2020) for T5; Jimenez's bloom (2014) and
  interleaved gradient noise; Roberts' R2 sequence; GTAO (Jimenez et al.
  2016) as the suite's replica has it.
- **Hazel:** `.refs/` is missing on this machine.

## 8. Questions for the user

- **Q1, T17:** (a) plan it as above, both sources compiled at the test's
  build; (b) at run time through DXC as first asked; (c) leave it. Recommended
  (a).
- **Q2, the settled frame's scenarios:** (a) add ambient occlusion and the
  ring; (b) leave them. Recommended (a).
- **Q3, T7:** (a) wait for an HDR encoding of Rend's, its own card when a
  caller needs HDR output; (b) a card now. Recommended (a).
- **Q4, executables:** (a) the heavy tests in `rbtrend_gpu_scale_tests`,
  `RUN_SERIAL`; (b) all in `rbtrend_gpu_tests`. Recommended (a).
- **Q5, the seam:** (a) a Carrottus card for a Debug-only lost-device seam
  on Vulkan and D3D12, as Metal's; (b) T14's other halves left. Recommended
  (a).
- **Q6, T5's tolerance:** (a) 3% and 6% as planned, the measured error
  recorded; (b) set from the measurement at the build. Recommended (a).
- **Q7, the submission's code after a lost device:** (a) record it in T14
  and leave the submit's contract; (b) a card for the submit to promise
  RBT_RESULT_REND_DEVICE_LOST (a contract change, tier 1). Recommended (a).
