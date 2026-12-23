/*
 * rbtrend_lit_clip_planes_draft.h - Rend's clip planes on lit surfaces: up
 * to eight half-spaces chained onto a lit scene's view, which Rend's
 * clipping twins of its lit fragment shaders discard against, beside the
 * near plane (card A85 in the workspace's DECISIONS.md).
 *
 * DRAFT, not approved. Version 5 (2026-12-22; version 1, then lenses 1 to
 * 4), for the user's approval (card X21: a new public item in Rabbittus).
 * Card A85 decided 2026-12-01 with the user, as recommended: a chained
 * clip-plane struct on the lit view, up to 8 half-spaces discarding in
 * Rend's lit surface, depth and cut-out fragment shaders, never the shadow
 * pass; "additions only", with its test. RBTREND_TODO.md item 71: "clip
 * planes a lit surface's fragment discards against, beside the near
 * plane", approved as a draft before it is built. Not built. Written
 * unattended on the Fedora desktop (AMD, Vulkan on RADV).
 *
 * Written over card A75's layout. A75 (the lit scene block's split,
 * rbtrend_scene_block_draft.h version 3, approved 2026-11-20) is built
 * before this, as decided 2026-12-22; it is not built as this is read
 * (shaders/rbtrend_lit_scene.slang still holds the three arrays, 16,384
 * bytes). After A75 the scene's uniform block is 1,024 bytes with 15,360
 * free; the planes take 144 of them at its end (section 5). Built before
 * A75, they don't fit.
 *
 * Read against include/render/rbtrendlit.h (the file comment's "Sets", "A
 * caller's vertex shader" and the one space of positions; RBTREND_LIT_SHADER
 * 183 to 300; RBTREND_LIT_ALPHA_MODE 441; RBTREND_LIT_VIEW 1198 and
 * rbtrend_lit_scene_set_view() 1248), include/rbtcore.h ("Struct bases";
 * RBT_STRUCT_TYPE, the last Rend value 5062), include/render/rbtrendpipeline.h
 * (rbtrend_graphics_pipeline_create()'s reflection checks, 703),
 * shaders/rbtrend_lit_scene.slang (RbtrendLitScene), rbtrend_lit_bindings.slang
 * (set 0's sixteen bindings), rbtrend_lit_surface.slang (lit_shade_as(): the
 * MASK discard after every map's read), rbtrend_lit_lighting.slang
 * (LitFragmentInput, location 0 the position), rbtrend_lit_frag.slang,
 * _surface_reflect_frag, _layered_frag, _layered_reflect_frag,
 * _depth_frag (no input), _depth_cutout_frag (set 1 alone, locations 0 to
 * 4), rbtrend_lit_vert.slang (set 0 declared whole), rbtrend_particles_lit_frag.slang;
 * src/render/rbtrendlit.cpp (the block's static_asserts 63 to 69;
 * rbtrend_lit_get_shader()'s bound 1426; the scene layout from seven shaders
 * 1370; rbtrend_lit_scene_set_view() 2928), rbtrendlit_internal.hpp (the
 * instance's `shaders[11]`, 457), rbtrendparticles.cpp (117: lit particles
 * take the scene layout at slot 0); abi.txt. rabbittus df5bd62, 0.3.0,
 * untagged (ece30c6 since: a draft and its TODO line, no header).
 *
 * Every declaration below is marked [ADDED], [CHANGED] or [REMOVED];
 * nothing unmarked changes. It compiles after today's rbtrendlit.h: the
 * [ADDED] struct type is a macro here only so the file compiles (in the
 * real header it is an enumerator of RBT_STRUCT_TYPE); the [ADDED] shader
 * values are a second anonymous enum here (in the real header, the same
 * enum's next values); text that changes without a declaration is a
 * comment marked [CHANGED]. Checked with
 *   clang -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -I include -I ../carrottus/include -x c
 *   clang -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -I include -I ../carrottus/include -x c++
 * and the same with gcc, after rbtrend.h, with Rend's headers' own macro set
 * (none defined beyond the compiler's).
 *
 * ---------------------------------------------------------------------------
 * 1. Why
 * ---------------------------------------------------------------------------
 *
 * A caller cutting a lit scene open (a section through a model, a box
 * around what is being worked on, a cutaway) has to stop each fragment
 * beyond a plane. Rend's lit fragment shaders are Rend's: a caller's
 * pipeline takes them whole (rbtrend_lit_get_shader()), so no caller can
 * add the discard itself, and a caller whose vertex shader is its own
 * could clip in it only through clip distances, which Carrottus GPU
 * doesn't expose (card S84) and which Rend's own vertex shaders would
 * still lack. So Rend takes the planes and its shaders cut.
 *
 * ---------------------------------------------------------------------------
 * 2. The design, in one paragraph
 * ---------------------------------------------------------------------------
 *
 * RBTREND_LIT_CLIP_PLANES, chained onto RBTREND_LIT_VIEW, sets 0 to 8 planes
 * on the scene. Six new RBTREND_LIT_SHADER values, one clipping twin per
 * lit fragment shader (11 to 16), discard a fragment whose position
 * (location 0) is on any plane's negative side; the existing six values
 * are unchanged, bit for bit, and read no plane. A caller that cuts draws
 * its depth pre-pass with a depth twin and its opaque surfaces with their
 * plain shaders at a depth test of EQUAL, which the cut-away fragments fail
 * (3 g); the surface twins cut what the pre-pass didn't draw (blended or
 * transmitting surfaces) and passes with no pre-pass. One that doesn't cut
 * keeps its shaders and pays nothing. The shadow pass,
 * the sky, lit particles, batches and the traced paths are never cut.
 *
 * ---------------------------------------------------------------------------
 * 3. Settled here, and why
 * ---------------------------------------------------------------------------
 *
 *  a. The side kept: a position p is kept where, for every plane (n, w),
 *     dot(n, p) + w >= 0, and discarded where any is below 0. A position on
 *     a plane (exactly 0) is kept. This is the sign of Vulkan's
 *     ClipDistance, D3D12's SV_ClipDistance and Metal's [[clip_distance]]
 *     (each keeps a distance >= 0) and of OpenGL's user clip planes, so a
 *     caller's planes mean the same if a later card moves to clip
 *     distances. A NaN position (the caller's vertex shader's) is kept or
 *     cut as the GPU's compiler leaves it, which may assume no NaN (Vulkan's
 *     default float controls, Metal's fast math): not promised.
 *
 *  b. The frame: the planes are in the one space of the scene's positions
 *     (rbtrendlit.h's "A caller's vertex shader": location 0, the space
 *     every position the scene is given is in), the space eye_position is
 *     in. Rend never moves them: a caller drawing with the eye at the
 *     origin gives them with the eye at the origin, each plane's w taken
 *     from the eye in its own precision (w' = w + dot(n, eye) in the
 *     caller's world), as it does its positions.
 *
 *  c. Normalized by Rend: each plane is checked (four finite values, a
 *     normal not 0) and scaled by Rend on the CPU, in double, to a unit
 *     normal (n / |n|, w / |n|) before it is kept, so the shader's value is
 *     a distance in the space's units (finite for |p| up to FLT_MAX / 3),
 *     and a later fade or cap reads it as one. A plane whose
 *     w / |n| isn't finite as a float is refused. Two planes that are the
 *     same are allowed (the second changes nothing).
 *
 *  d. The chain's rules: absent, or plane_count 0, sets no planes (the
 *     scene's planes are cleared): a twin then draws the same bits with no
 *     chain as at count 0, and its plain value's picture within rounding
 *     (another shader, which a driver may compile otherwise). The view's
 *     chain takes the struct once and is read whole each call:
 *     a set_view without it clears the planes. Only planes[0] to
 *     planes[plane_count - 1] are read and checked. plane_count above
 *     RBTREND_LIT_MAX_CLIP_PLANES, a value not finite, a normal of length 0
 *     or a w / |n| past a float are refused with nothing changed; the
 *     struct twice in the chain is RBT_RESULT_STRUCT_DUPLICATE_IN_CHAIN.
 *
 *  e. Precision: the shader computes n.x * p.x + n.y * p.y + n.z * p.z + w
 *     in 32-bit floats, in one function every twin imports, compiled as
 *     every Rend shader is: a driver may fuse or reorder it (Slang's
 *     `precise` reaches neither SPIR-V nor Metal, and a float mode would
 *     apply to the whole shader, which Carrottus' shader step doesn't
 *     offer: Q4). No promise rests on the two passes deciding alike (g). A
 *     position x units from the space's origin is cut within a few times
 *     x * 2^-23 of its plane (the position's rounding and interpolation,
 *     the plane's, and the sum's): some millimetres at 10 km, under one at
 *     1 km. A surface lying in a plane (a box's face on a wall) speckles
 *     by that much: a caller offsets such a plane by more than it. A caller far
 *     from its origin draws with the
 *     eye there (b), so the cut is precise where it is seen. Between GPUs
 *     a fragment within that of a plane may fall either way: Rend's GPU
 *     results are not promised to be the same bits on every machine
 *     (CONVENTIONS.md, "Which modules promise it").
 *
 *  f. Where the discard sits: in the surface twins, beside the MASK
 *     discard, after every map's read and before the lighting, for the
 *     reason that one sits there (a discard that ends an invocation leaves
 *     its quad's later implicit derivatives undefined on a backend whose
 *     discard isn't a demotion: Slang emits Vulkan's OpKill without the
 *     demote capability; Metal 2.3's discard_fragment and D3D's discard keep
 *     derivatives defined). A cut fragment pays its material's reads and
 *     none of its lighting. In the layered twins the test comes right after
 *     the blend's gradients are taken (every layer is read with SampleGrad
 *     from them), so a cut fragment skips every layer's reads. In the cut-out
 *     depth twin, before its return for a material not MASK (no read
 *     there), and after the base color's read for MASK.
 *
 *  g. The pre-pass and the colour pass: the cut is decided once, by the
 *     pre-pass's depth twin. A colour pass at EQUAL over it draws opaque
 *     surfaces with their plain shaders: a cut-away fragment's depth is not
 *     in the buffer, so it fails the test, and the colour pass keeps early
 *     depth and hidden-surface removal (AMD's RDNA guide: "use depth test
 *     equal to skip pixels that were discarded in a Z pre-pass, instead of
 *     calling discard"). Were the colour pass to cut again, it could decide
 *     a fragment within rounding of a plane otherwise than the pre-pass:
 *     Vulkan promises the same results only for identical pipelines, and
 *     Rend's lit vertex shaders mark no output invariant (Q4), so slivers
 *     or one-texel holes could line the cut. The surface twins are for
 *     what the pre-pass doesn't hold: blended surfaces, and a colour pass
 *     with no pre-pass. A pre-pass drawn with a plain depth shader under a
 *     cut picture writes the cut-away depth and hides what the cut shows.
 *
 *  h. Multisampling: a discard removes the whole fragment, every sample it
 *     covers, at the position interpolated where the pipeline reads it (the
 *     pixel's centre at pixel rate; each sample's where the pipeline runs
 *     per sample), so a cut edge is aliased at pixel rate, as a MASK
 *     cut-out's edge is. Clip distances would cut per sample (section 7).
 *
 *  i. Alpha modes: every mode is cut. OPAQUE and MASK as above (a MASK
 *     fragment is discarded by either test); a BLEND surface's cut-away
 *     fragments are discarded before they blend; a transmitting surface
 *     reads the scene colour behind it, which is the cut picture where the
 *     caller copied it from a cut pass. The layered twins, opaque, as the
 *     surface's.
 *
 *  j. Never cut, said in the contract: the shadow pass (card A85: a cut
 *     shows what is seen, never changes what casts; the cut-away surfaces
 *     still shadow what is kept, and no light enters through the cut);
 *     the sky (RBTREND_LIT_SHADER_SKY_FRAGMENT, nothing to cut); the
 *     acceleration structures and every traced command (the path trace,
 *     traced reflections, traced shadow masks: they see the whole scene);
 *     Rend's lit particles and batches (Rend's own pipelines, with no twin);
 *     a caller's own fragment shader, which can't read Rend's scene block
 *     (its layout is Rend's own) and cuts against values of its own.
 *
 * ---------------------------------------------------------------------------
 * 4. The cost when unused, and why twins
 * ---------------------------------------------------------------------------
 *
 * A discard anywhere in a fragment shader, even one never reached, can cost
 * a GPU its early depth write for the whole pipeline. Read: on AMD's RDNA,
 * "the implications to Early-Z apply as long as your compiled shader
 * instruction stream contains any discard at all" (MJP, "To Early-Z, or
 * Not To Early-Z", measured on RDNA 3: an early test, a late write and
 * test); AMD's RDNA guide: "avoid discard in long running shaders when
 * there are other paths". NVIDIA (its GDC 2013 slide, through MJP: coarse
 * tests kept, depth writes deferred), Intel, and Apple's tile renderers
 * (which may lose hidden-surface removal for the pipeline's fragments):
 * "Not verified yet". A pipeline's forced early tests write a discarded
 * fragment's depth (MJP: "discard will not affect Z writes"), so they are
 * no remedy. SURFACE, SURFACE_REFLECT and DEPTH_CUTOUT already discard
 * (MASK), so adding the planes there costs a uniform branch; the layered
 * pair and DEPTH have no discard today, and for them a plane test in place
 * would cost every caller, cutting or not, the early depth write and, on
 * Apple's GPUs, hidden-surface removal.
 *
 * Measured: no. The prompt's measurement (a scratch Vulkan program on RADV,
 * an overdraw-heavy shader with and without a discard never taken) runs
 * only while no other plan's lock is held; another plan held one throughout
 * this session (the record names it), so it is test 14's, at the build. Without
 * the number, the choice is the
 * one that holds on every GPU: no discard in a shader that has none
 * without planes. And DEPTH and DEPTH_CUTOUT can't cut in place at all:
 * DEPTH reads no input and pairs with a vertex shader writing no position
 * (a full-screen pass that clears a shadow's depth, say), and DEPTH_CUTOUT
 * runs in the shadow pass, whose set 0 is the shadow layout, with no scene
 * block; giving either an input or a set-0 read breaks those callers, and
 * card A85 is additions only. One rule for all six (a twin each) beats two
 * (the surfaces in place, the rest twins): a caller that cuts swaps every
 * lit fragment shader the same way.
 *
 * No specialization constant: Carrottus GPU has none, so a variant is a
 * shader of its own. One would let Rend keep one shader per kind with the
 * cut compiled out; it is a Carrottus card of its own (question Q3).
 *
 * ---------------------------------------------------------------------------
 * 5. Where the planes live (internal; after card A75)
 * ---------------------------------------------------------------------------
 *
 *  - shaders/rbtrend_lit_scene.slang: RbtrendLitScene gains, at its end
 *    after cover_wet, `uint4 clip_count` (x the count, 0 to 8; yzw 0) and
 *    `float4 clip_planes[8]` (xyz the unit normal, w the offset): 144 bytes,
 *    the block 1,168 after A75's 1,024, every member at a multiple of 16.
 *    The scene's uniform block, not A75's storage buffer: every fragment
 *    reads the same planes, which a uniform read serves best.
 *    rbtrend_lit_scene_block mirrors it; the static_asserts follow (1,168;
 *    the two offsets). Every shader importing rbtrend_lit_scene is rebuilt
 *    and sees the larger block; none but the twins reads it.
 *  - shaders/rbtrend_lit_clip.slang, new (RABBITTUS_SHADER_MODULES):
 *  lit_clipped(float3
 *    position), the precise loop over u_lit_scene.clip_count.x planes,
 *    true where any is below 0.
 *  - Six new fragment shaders, each its plain twin's source with the test:
 *    rbtrend_lit_clip_frag.slang, _surface_reflect_clip_frag, _layered_clip_frag,
 *    _layered_reflect_clip_frag (through a `clip` argument to lit_shade_as()
 *    and lit_layered_shade(), uniform per shader, so the plain shaders
 *    compile as today); rbtrend_lit_depth_clip_frag.slang (location 0 and
 *    set 0, declared whole through rbtrend_lit_bindings, as a module
 *    declares its sets' whole layouts) and
 *    rbtrend_lit_depth_cutout_clip_frag.slang
 *    (sets 0 and 1, locations 0 to 4).
 *  - src/render/rbtrendlit.cpp: set_view's chain walk in place of its base
 *    check (as rbtrend_lit_fit_cascades() walks its chain: WRONG_TYPE, then
 *    UNKNOWN or DUPLICATE_IN_CHAIN), the planes' checks after the target's
 *    and before the tiles buffer is remade, so a refusal changes nothing;
 *    the planes normalized into the block; rbtrend_lit_check_scene_block()
 *    gaining the two members (the scene's, the cull's and SSR's layouts); the
 *    rbtrend_lit_get_shader() bound to 16, `shaders[11]` and s_lit_shaders[]
 *    to 17; rbtrend_particles_lit_frag.slang passing no clip. In
 *    rbtrendpipeline.cpp, the refusal of a twin over another slot-0 layout
 *    (the [CHANGED] at the end). The scene layout is still made from
 *    the seven shaders it is made from: the twins declare the same set 0.
 *
 * Cost when cutting: the block's copy grows 144 bytes a change (twice: the
 * scene's material and the cull's, as A75 keeps; each range rounded to the
 * device's uniform offset alignment, 1,024 to 1,280 where it is 256); a
 * fragment reads one uint4 and up to eight float4 of uniform memory; no
 * allocation, no new binding, no sampled image. Six more shaders made by
 * the instance, each when first asked for, as the others are.
 *
 * ---------------------------------------------------------------------------
 * 6. What reads the cut depth, and what doesn't
 * ---------------------------------------------------------------------------
 *
 * Cut consistently where the pre-pass cuts: the screen-space ambient
 * occlusion and its bent normals, the hierarchical depth, screen-space
 * reflections and the reflection composite (the cut depth, and the normals
 * the reflect shaders write at EQUAL over it, or a twin's), the scene
 * colour copied for transmission, the cull's depth bounds per tile. Not
 * cut, and so mismatched with the cut picture, which the caller is told:
 * traced reflections and the path trace (they hit cut-away surfaces), and
 * a directional light's traced shadow mask (as shadows are: j).
 *
 * ---------------------------------------------------------------------------
 * 7. Compared
 * ---------------------------------------------------------------------------
 *
 *  - Vulkan: ClipDistance (shaderClipDistance feature; maxClipDistances at
 *    least 8 where it is, combined with cull distances in
 *    maxCombinedClipAndCullDistances), written by the last vertex stage,
 *    clipped by the rasterizer per sample, with no discard and so no
 *    early-depth cost. D3D12: SV_ClipDistance, 8 combined with cull
 *    distances (two float4; read from vkd3d's source, Microsoft's page not
 *    found), always present. Metal: [[clip_distance]], a float[n] vertex
 *    output (the MSL spec gives no maximum; 8 "Not verified yet", the
 *    feature tables unread). Each is written by
 *    the vertex stage, often the caller's own, and needs a Carrottus GPU
 *    feature card S84 closed until a measured frame asks; so a discard,
 *    which needs nothing of Carrottus. Question Q2.
 *  - OpenGL's glClipPlane / gl_ClipDistance: the kept side >= 0, as here.
 *  - Hazel: `.refs/` missing on this machine (the workspace's CLAUDE.md
 *    names it the bar for Rabbittus): not compared.
 *  - Unreal's and Unity's section tools (as remembered): a global clip plane
 *    in the base pass's shaders, a permutation compiled in when enabled
 *    (Unreal's r.AllowGlobalClipPlane, which costs every shader when on):
 *    the same reasoning as twins, a permutation rather than a test in every
 *    shader.
 *
 * ---------------------------------------------------------------------------
 * 8. ABI and versions
 * ---------------------------------------------------------------------------
 *
 * Read against abi.txt: additions only. A struct
 * (RBTREND_LIT_CLIP_PLANES), a constant (RBTREND_LIT_MAX_CLIP_PLANES), an
 * RBT_STRUCT_TYPE enumerator (5063, the next after
 * RBT_STRUCT_TYPE_REND_TEXTURE_CLEAR_VALUE's 5062) and six
 * RBTREND_LIT_SHADER values (11 to 16, after LAYERED_SURFACE_REFLECT's
 * 10). RBTREND_LIT_VIEW's layout (120 bytes) and every declaration in
 * abi.txt are unchanged. rbtrend_lit_get_shader() and
 * rbtrend_lit_scene_set_view() take more than before: 11 to 16, and the
 * chained type, go from refused (INVALID_ARGUMENT, UNKNOWN_IN_CHAIN) to
 * OK, so a call passing them as out-of-range values changes result
 * (rabbittustests' test_lit_surface refuses 11: it moves to 17, its
 * message with it). rbtrend_graphics_pipeline_create() refuses one pairing
 * more, of shaders that didn't exist before. No function is added: the
 * misuse and destroyed-handle generators are rerun after --update-abi and
 * expected unchanged. Internal: the scene block's size, which every Rend
 * shader importing it is rebuilt against; no caller's shader
 * declares it. No version raise while 0.3 is untagged (card X2); the new
 * declarations say "Since 0.3.0", as 0.3's other additions do. From 1.0
 * the struct's layout and the values are frozen; a ninth plane or a fade
 * would be a chained struct of its own.
 *
 * ---------------------------------------------------------------------------
 * 9. Tests (none runs now; each with the backend it is first seen failing
 *    on at the build, and how)
 * ---------------------------------------------------------------------------
 *
 * In rabbittustests' GPU suite (its CLAUDE.md: every adapter, both devices
 * where two, every validation mode, warnings fatal; Vulkan's
 * synchronization validation on), first seen failing on Vulkan (RADV) on
 * the Fedora desktop, Metal and D3D12 "Not verified yet" until their port
 * passes. Each "failing first" is a stub of Rend's, the test unchanged. A
 * lit quad, lit flat, over a cleared background, drawn in a world frame
 * whose eye is at (1000, 0, 0) and turned, so world, view and clip axes
 * all differ; texels read at least four texels from every plane's edge on
 * each side, against the C reference (each texel's side worked out on the
 * CPU from the same positions); the depth twins' cut read from their depth
 * target (D32_FLOAT), read back. Each draw twice gives the same bits.
 *  1. test_lit_clip_one: one plane: the right half lit, the left the
 *     background. Fails first against lit_clipped() testing > 0 (the side
 *     flipped): the halves swap.
 *  2. test_lit_clip_eight: eight planes bounding an octagon on the quad,
 *     each cutting one corner; a texel just inside and just outside each.
 *     Fails first against stubs reading count - 1 planes, planes[0] alone,
 *     and the planes at a 32-byte stride.
 *  3. test_lit_clip_prepass: a pre-pass with DEPTH_CLIP, from a caller's
 *     vertex shader of the test's, then LIT_CULL_LIGHTS, then plain SURFACE
 *     at EQUAL, a second quad behind: the cut-away half shows the quad
 *     behind, every kept texel lit (EQUAL met everywhere, not only at the
 *     edge); again with SURFACE_CLIP at EQUAL. Fails first against a
 *     DEPTH_CLIP built without its discard (the pre-pass uncut).
 *  4. test_lit_clip_variants: each of the six twins (the reflect twins'
 *     targets 1 and 2 too, cut texels as the test cleared them;
 *     DEPTH_CUTOUT_CLIP with a MASK material whose holes and cut overlap,
 *     and an OPAQUE one), the same halves. Fails first against each twin
 *     built as its plain shader (a variant uncut).
 *  5. test_lit_clip_frame: planes in the positions' space with the eye far
 *     from the origin (above): the cut at the expected column. Fails first
 *     against stubs that add eye_position to each plane and that test the
 *     clip-space position (the planes in the wrong frame).
 *  6. test_lit_clip_none: count 0 and no chain, each with every twin: the
 *     same bits as each other, the plain shader's within a stated
 *     tolerance.
 *  7. test_lit_clip_plain: one plane set, each of the six plain shaders:
 *     the whole quad lit. Fails first against the plain shaders built
 *     with the clip on.
 *  8. test_lit_clip_cleared: eight planes, then a set_view without the
 *     chain, then a twin: the whole quad. Fails first against a set_view
 *     that keeps the last planes.
 *  9. test_lit_clip_on_plane: a quad in z = 0 (its interpolated z exactly
 *     0) under (0, 0, 1, 0), then (0, 0, -1, 0): every texel kept by each.
 *  10. test_lit_clip_shadow: a cut-away occluder over a kept receiver, its
 *     shadow drawn with the plain shadow shaders: the receiver's shadowed
 *     texels dark. Fails first against a shadow pass drawn with
 *     DEPTH_CUTOUT_CLIP's discard in DEPTH_CUTOUT.
 *  11. test_lit_clip_msaa: 4 samples, resolved, the plane a quarter of a
 *     pixel from the centres: every pixel exactly the background or
 *     exactly lit, never a mix.
 *  12. test_lit_clip_refusals: on a live scene, each refusal with its
 *     message, then a draw showing the planes set before it still cut:
 *     plane_count 9; a NaN and an infinity in each of the four; a normal of
 *     (0, 0, 0); (1e-30, 0, 0) with w 1e10; the struct twice
 *     (DUPLICATE_IN_CHAIN); a refused plane with a new target size leaving
 *     the tiles as they were; a depth twin's pipeline over the shadow
 *     layout refused; rbtrend_lit_get_shader() taking 11 to 16. Each fails
 *     first against today's code, which refuses the chain as
 *     UNKNOWN_IN_CHAIN or takes the pipeline; an unknown chained type and
 *     a shader of 17, already refused today, pass from the start
 *     (test_lit_surface's refusal of 11 moves to 17, its message with it).
 *  13. test_frame_allocations: the twins drawn, the chain on and off
 *     across frames: 0 of ours.
 *  14. test_lit_clip_measure (Release, RABBITTUSTESTS_MEASURE, as
 *     test_layered_measure; no validation; RADV, other GPUs owed): 16
 *     full-target layers drawn front to back at LESS, by Rend's GPU
 *     timestamps, the median, minimum and maximum of runs after a warm-up:
 *     the layered shader against its twin and SURFACE against SURFACE_CLIP
 *     (count 0 and 8), DEPTH against DEPTH_CLIP (count 0). The numbers go
 *     into RBTREND_TODO.md item 71 and decide Q1; not a failing-first test.
 * Lit particles stay uncut by test 7's plane, drawn beside the quad.
 * rabbittus/tests/rbtrend_contract_tests.c (no device) gains what needs
 * none: rbtrend_lit_scene_set_view(NULL, ...) refused; the new values
 * (5063, 11 to 16); RBTREND_LIT_CLIP_PLANES's size and offsets (152 bytes,
 * align 8; plane_count at 16, planes at 20).
 *
 * ---------------------------------------------------------------------------
 * 10. Questions (each with a recommendation)
 * ---------------------------------------------------------------------------
 *
 * Q1. TWINS OR IN PLACE for the three shaders that already discard
 *     (SURFACE, SURFACE_REFLECT, DEPTH_CUTOUT's surface use).
 *     (a) RECOMMENDED. Twins for all six (this draft): one rule, nothing
 *         changes for a caller that doesn't cut, test 14's number decides
 *         nothing it can't later widen. With 3 g's pattern a cutting caller
 *         needs the surface twins only for blended surfaces and passes with
 *         no pre-pass, so twins add few pipelines.
 *     (b) SURFACE and SURFACE_REFLECT cut in place (they already discard;
 *         a uniform branch at count 0), twins for the other four: two fewer
 *         pipelines a material for a cutting caller, two rules.
 * Q2. CLIP DISTANCES. (a) RECOMMENDED: not now; a Carrottus feature and a
 *     vertex-stage contract for when a measured frame shows the discard's
 *     cost (card S84's terms). (b) Now: per-sample edges and no early-depth
 *     cost, but every vertex shader, the caller's included, writes them.
 * Q3. A SPECIALIZATION CONSTANT in Carrottus GPU, so one shader holds both:
 *     (a) RECOMMENDED: no card now; the twins carry no cost one would save.
 *     (b) A Carrottus card.
 * Q4. INVARIANCE AND FAST MATH. Carrottus' Metal step compiles at Metal's
 *     default fast math, without -fpreserve-invariance, and Rend's lit
 *     vertex shaders mark no output invariant, so no two lit pipelines are
 *     promised the same position (the pre-pass at EQUAL already leans on
 *     it, cut or not). (a) RECOMMENDED: a card each, Carrottus (the
 *     caller's choice of a shader's float mode and invariance, Carrottus
 *     deciding nothing) and Rend (its lit vertex shaders' position
 *     invariant), neither gating this draft, whose recommended pattern
 *     (3 g) decides the cut once. (b) Nothing now.
 * Q5. THE SHADOW-LAYOUT CHECK. The pipeline refusal (end of file) names
 *     the twins; a plain SURFACE or DEPTH_CUTOUT over the shadow layout's
 *     64-byte binding 0 passes today's checks too. (a) RECOMMENDED: the
 *     twins' check here, and a card for a general one (a shader's uniform
 *     block larger than its layout's block at that binding refused, from
 *     the sizes layouts made from shaders already carry), which would
 *     replace it. (b) The general check in this draft.
 */

#include <rbtrend.h>

#if __cplusplus
extern "C" {
#endif // __cplusplus

/* [ADDED] In include/rbtcore.h, RBT_STRUCT_TYPE, after
 * RBT_STRUCT_TYPE_REND_TEXTURE_CLEAR_VALUE:
 *   RBT_STRUCT_TYPE_REND_LIT_CLIP_PLANES = 5063, (RBTREND_LIT_CLIP_PLANES,
 *   chained onto RBTREND_LIT_VIEW.)
 * A macro here only so the file compiles. */
#define RBT_STRUCT_TYPE_REND_LIT_CLIP_PLANES ((RBT_STRUCT_TYPE)5063)

/*
 * [ADDED] In RBTREND_LIT_SHADER's enum, after
 * RBTREND_LIT_SHADER_LAYERED_SURFACE_REFLECT_FRAGMENT. Why: a caller's
 * pipeline takes Rend's fragment shaders whole, so a cut needs shaders that
 * cut; twins, so a shader with no discard today gains none (section 4).
 */
enum {
	/**
	 * RBTREND_LIT_SHADER_SURFACE_FRAGMENT, clipped: a fragment whose
	 * position (location 0) is on the negative side of any of the scene's
	 * clip planes (RBTREND_LIT_CLIP_PLANES) is discarded, after its
	 * material's reads, before its lighting. With no planes it draws what
	 * RBTREND_LIT_SHADER_SURFACE_FRAGMENT draws, bit for bit. Since 0.3.0.
	 *
	 * A shader that can discard may cost a GPU its early depth writes and
	 * its hidden-surface removal for the whole pipeline: a caller that
	 * doesn't cut keeps the plain value.
	 */
	RBTREND_LIT_SHADER_SURFACE_CLIP_FRAGMENT = 11,
	/**
	 * RBTREND_LIT_SHADER_DEPTH_FRAGMENT, clipped, for a depth pre-pass under
	 * a clipped colour pass: it reads the position at location 0 and the
	 * scene at set RBTREND_LIT_SCENE_SET (rbtrend_lit_get_scene_layout()),
	 * so its vertex shader writes location 0 as the colour pass's does (the
	 * same vertex shader). The pre-pass then names the scene layout at slot 0
	 * and binds the scene's material, as the colour pass does, and so reads
	 * set 0's textures (tiles, occlusion, scene colour) wherever it is
	 * recorded. Never in a pass that renders a shadow: a pipeline naming
	 * another layout at slot 0 is refused. Since 0.3.0.
	 */
	RBTREND_LIT_SHADER_DEPTH_CLIP_FRAGMENT = 12,
	/**
	 * RBTREND_LIT_SHADER_DEPTH_CUTOUT_FRAGMENT, clipped, for the depth
	 * pre-pass of cut-out materials under a clipped colour pass: reads the
	 * scene at set 0, the lit material at set 1 and locations 0 to 4; a
	 * fragment is discarded by a plane whatever its alpha mode, and a MASK
	 * one by its cutoff too. Never in a pass that renders a shadow, as
	 * RBTREND_LIT_SHADER_DEPTH_CLIP_FRAGMENT. Since 0.3.0.
	 */
	RBTREND_LIT_SHADER_DEPTH_CUTOUT_CLIP_FRAGMENT = 13,
	/**
	 * RBTREND_LIT_SHADER_SURFACE_REFLECT_FRAGMENT, clipped: a cut fragment
	 * writes none of the three targets. Since 0.3.0.
	 */
	RBTREND_LIT_SHADER_SURFACE_REFLECT_CLIP_FRAGMENT = 14,
	/**
	 * RBTREND_LIT_SHADER_LAYERED_SURFACE_FRAGMENT, clipped, the plane test
	 * before the layers' reads. Since 0.3.0.
	 */
	RBTREND_LIT_SHADER_LAYERED_SURFACE_CLIP_FRAGMENT = 15,
	/**
	 * RBTREND_LIT_SHADER_LAYERED_SURFACE_REFLECT_FRAGMENT, clipped. Since
	 * 0.3.0.
	 */
	RBTREND_LIT_SHADER_LAYERED_SURFACE_REFLECT_CLIP_FRAGMENT = 16
};

/*
 * [CHANGED] (comment only) rbtrend_lit_get_shader()'s @return:
 * "@p shader is not an RBTREND_LIT_SHADER" now refuses values above 16.
 */

/**
 * [ADDED] @brief The most clip planes a lit scene cuts with
 * (RBTREND_LIT_CLIP_PLANES::plane_count): 8, what Vulkan's
 * maxClipDistances guarantees where clip distances exist and D3D12's and
 * Metal's clip distances hold, so a later move to them keeps every caller's
 * planes. Since 0.3.0.
 */
#define RBTREND_LIT_MAX_CLIP_PLANES 8u

/**
 * [ADDED] @brief Planes that cut a lit scene's view, chained onto
 * RBTREND_LIT_VIEW (rbtrend_lit_scene_set_view()). Since 0.3.0.
 *
 * Why: a caller cutting its scene open can't add a discard to Rend's
 * fragment shaders; with these, Rend's clipping shaders
 * (RBTREND_LIT_SHADER_SURFACE_CLIP_FRAGMENT to
 * _LAYERED_SURFACE_REFLECT_CLIP_FRAGMENT) cut it.
 *
 * A position p (location 0 of the fragment shader's input) is kept where
 * dot(xyz, p) + w >= 0 for every plane, and discarded where any is below 0;
 * a position on a plane is kept. The planes are in the space of the scene's
 * positions (the file comment's "A caller's vertex shader"): a caller that
 * draws with its eye at the origin gives them so. Rend keeps each scaled to
 * a unit normal; the cut is placed within a few times 2^-23 of the
 * position's distance from the space's origin.
 *
 * Only the clipping shaders read them, every one alike; the other lit
 * shaders draw as though there were none. With a depth pre-pass, the
 * pre-pass cuts (RBTREND_LIT_SHADER_DEPTH_CLIP_FRAGMENT or
 * _DEPTH_CUTOUT_CLIP_FRAGMENT, with the colour pass's vertex shader) and
 * the colour pass draws opaque surfaces with their plain shaders at a
 * depth test of EQUAL, which the cut-away fragments fail; a plain depth
 * pre-pass's depth hides what the cut shows. The clipping surface shaders
 * are for surfaces the pre-pass didn't draw and a colour pass with none.
 * A cut solid shows its inside, and through it what is behind: no cap is
 * drawn.
 * Never cut: shadows (rbtrend_lit_scene_set_light_shadow(): what is cut
 * away still casts), the sky, lit particles, batches, and every traced
 * command (RBTREND_COMMAND_LIT_PATH_TRACE, traced reflections and traced
 * shadow masks see the whole scene). Screen-space occlusion and
 * reflections read the cut depth.
 *
 * The struct is only read during the call; the planes are kept by the
 * scene until its next rbtrend_lit_scene_set_view(), which sets them again
 * from its own chain (none: no planes).
 */
typedef struct RBTREND_LIT_CLIP_PLANES {
	/** RBT_STRUCT_TYPE_REND_LIT_CLIP_PLANES, in RBTREND_LIT_VIEW's chain,
	 * once. */
	RBT_STRUCT_BASE base;
	/** How many of #planes cut: 0 to RBTREND_LIT_MAX_CLIP_PLANES. 0 cuts
	 * nothing, as no chain does. */
	uint32_t plane_count;
	/**
	 * Each plane: xyz its normal, pointing to the side kept, any length but
	 * 0; w its offset (the plane is where dot(xyz, p) + w is 0). The first
	 * #plane_count are read, each four finite values with w / |xyz| finite
	 * as a float; the rest are not read or checked.
	 */
	float planes[RBTREND_LIT_MAX_CLIP_PLANES][4];
} RBTREND_LIT_CLIP_PLANES;

/*
 * [CHANGED] (comment only) RBTREND_LIT_VIEW::base:
 *   "This struct's type, RBT_STRUCT_TYPE_REND_LIT_VIEW, and its chain, which
 *   takes RBTREND_LIT_CLIP_PLANES (rbtcore.h, "Struct bases")."
 *
 * [CHANGED] (comment only) rbtrend_lit_scene_set_view():
 *   - the description gains: "It sets the scene's clip planes from an
 *     RBTREND_LIT_CLIP_PLANES in @p view's chain, or none without one."
 *   - @return gains: "RBT_RESULT_STRUCT_WRONG_TYPE for `view->base.type`;
 *     RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN or RBT_RESULT_STRUCT_DUPLICATE_IN_CHAIN
 *     for its chain; RBT_RESULT_INVALID_ARGUMENT, with nothing changed,
 *     if a chained RBTREND_LIT_CLIP_PLANES's plane_count is above
 *     RBTREND_LIT_MAX_CLIP_PLANES, or a plane it counts has a value not
 *     finite, a normal of length 0, or an offset over the normal's length
 *     past a float."
 *
 * [CHANGED] (comment only) the file comment's "A caller's vertex shader":
 *   its last paragraph gains "The clipping shaders read location 0 as the
 *   position the scene's clip planes cut (RBTREND_LIT_CLIP_PLANES); a
 *   vertex shader in a pass drawn with RBTREND_LIT_SHADER_DEPTH_CLIP_FRAGMENT
 *   writes it, and locations 1 to 4 for
 *   RBTREND_LIT_SHADER_DEPTH_CUTOUT_CLIP_FRAGMENT."
 *
 * [CHANGED] (comment and check) rbtrend_graphics_pipeline_create()'s
 *   @return gains: "RBT_RESULT_INVALID_ARGUMENT if the fragment shader is
 *   one of the clipping lit shaders (RBTREND_LIT_SHADER_SURFACE_CLIP_FRAGMENT
 *   to _LAYERED_SURFACE_REFLECT_CLIP_FRAGMENT) and the binding layout at
 *   slot RBTREND_LIT_SCENE_SET isn't rbtrend_lit_get_scene_layout()'s."
 *   Why: a shadow layout's binding 0 is a uniform block too, so the
 *   reflection checks pass it; Vulkan and D3D12 would then read past its
 *   64 bytes, uncut or garbage, and only Metal refuses.
 */

#if __cplusplus
}
#endif // __cplusplus
