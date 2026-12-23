/*
 * rbtrend_cascade_mask_draft.h - Rend: a directional light's cascaded
 * shadow written as a screen-space mask, by one appended command, so a
 * caller's own pass reads the shadow term Rend's lit surfaces read (card
 * A92 in the workspace's DECISIONS.md).
 *
 * DRAFT, not approved. Version 5 (2026-12-22; version 1, then lenses 1 to 4),
 * for the user's approval
 * (card X21: a new public item in Rabbittus). Card A92 decided 2026-12-01
 * with the user, as recommended: "a draft of an appended command writing a
 * directional light's shadow cascades into a screen-space mask a caller's
 * own pass can read, tested against the lit shader's own shadow term"
 * (RBTREND_TODO.md item 77). Not built. Written unattended on the Fedora
 * desktop (AMD, Vulkan on RADV).
 *
 * Written over card A75's layout. A75 (the lit scene block's split,
 * rbtrend_scene_block_draft.h version 3, approved 2026-11-20, Q1 to Q4 as
 * recommended) is built before this, as decided 2026-12-22. After A75 the
 * shadow views (every cascade included) are in the scene's storage buffer,
 * set 0 binding 1 (bytes 10,240 to 15,360, read through lit_shadow_view()),
 * and the directional records (kind, first view, count, splits, the
 * shadow's bias, offset, softness and strength) stay in the uniform block,
 * binding 0. A75's Q1 (a) merges binding 1; it frees no binding of set 0.
 * This command binds neither set 0 of the lit surfaces nor any of its free
 * room: it has a set 0 of its own (section 4). It is not built as this is
 * read (shaders/rbtrend_lit_scene.slang still holds the three arrays).
 *
 * Read against include/render/rbtrendcommands.h (RBTREND_COMMAND_TYPE, the
 * last value COPY_TO_READBACK = 56; RBTREND_COMMAND_LIT_SHADOW_MASK = 43,
 * 955 to 992, its member of the union 1786 to 1807 and its refusals at the
 * send, 2169 to 2174, and at the compile, 2313 to 2327; `_params`' 120
 * bytes, 1999 to 2003), include/render/rbtrendlit.h
 * (rbtrend_lit_scene_set_shadow_atlas() 1376 to 1408;
 * RBTREND_LIT_SHADOW_KIND 1413; RBTREND_LIT_LIGHT_SHADOW 1436, its
 * strength and mask; RBTREND_LIT_SHADOW_MAPS 1482, the cascades' blend;
 * rbtrend_lit_scene_set_light_shadow() 1564; RBTREND_LIT_VIEW 1198; the
 * blended surface's unshadowed MASK, 461), include/render/rbtrendimages.h
 * (texture views; sample_count), ../carrottus/include/crgpu.h
 * (CRGPU_FORMAT_CAPABILITY_STORAGE, 1239),
 * shaders/rbtrend_lit_lighting.slang (shadow_visibility() 153 to 183,
 * directional_visibility() 196 to 230, the directional loop 486 to 494:
 * the offset is along s.geometric; lit_frame() 421), rbtrend_lit_bindings.slang
 * (set 0's sixteen bindings; directional_mask()), rbtrend_lit_scene.slang
 * (RbtrendLitDirectional), rbtrend_rt_trace.slang (rt_clip(), rt_unproject(),
 * beside the TLAS's set 1), rbtrend_rt_shadow_mask.slang (mask_position(),
 * nearer_step(), mask_normal() 67 to 86), src/render/rbtrendcommands.cpp
 * (rbtrend_cmd_rt_shadow_mask(), 4996), src/render/rbtrendraytracing.cpp
 * (rbtrend_rt_mask_pipeline() 1833, made at first use;
 * rbtrend_rt_output_set() 1900, kept by the target), abi.txt, and
 * RBTREND_TODO.md items 77 to 80. rabbittus ece30c6, 0.3.0, untagged.
 *
 * Every declaration below is marked [ADDED], [CHANGED] or [REMOVED];
 * nothing unmarked changes. It compiles after today's rbtrend.h: the
 * [ADDED] command type is a second anonymous enum here (in the real header,
 * the same enum's next value), and the [ADDED] member of RBTREND_COMMAND's
 * union is a struct of its own here, its size checked against `_params`
 * (in the real header, a member of the union); text that changes without a
 * declaration is a comment marked [CHANGED]. Checked with
 *   clang -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -I include -I ../carrottus/include -x c
 *   clang -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -I include -I ../carrottus/include -x c++
 * and the same with gcc, after rbtrend.h, with Rend's headers' own macro
 * set (none defined beyond the compiler's).
 *
 * ---------------------------------------------------------------------------
 * 1. Why
 * ---------------------------------------------------------------------------
 *
 * A caller's own full-screen or surface shader can read the traced mask
 * RBTREND_COMMAND_LIT_SHADOW_MASK writes, but has no way to read a
 * directional light's cascades: they live in Rend's atlas and Rend's lit
 * fragment shaders, which a caller's pipeline takes whole. So the shadow a
 * caller's own pass reads would exist only on devices with ray queries, and
 * would differ from what Rend's lit surfaces beside it show. One command
 * writes the cascades' term into a texture, at each texel of a depth
 * buffer, through the same shader function the lit surfaces call, so the
 * two agree and no device needs ray queries for it.
 *
 * ---------------------------------------------------------------------------
 * 2. The design, in one paragraph
 * ---------------------------------------------------------------------------
 *
 * RBTREND_COMMAND_LIT_CASCADE_MASK (57), outside a pass, one compute
 * dispatch: for directional light `_light` of `_scene`, whose shadow is
 * RBTREND_LIT_SHADOW_KIND_CASCADES, each texel of `_depth` is brought back
 * into the scene's space through the inverse of the scene's
 * view_projection, its normal read from `_normal` (or, when NULL, taken
 * from the depth's slopes as LIT_SHADOW_MASK takes it), and the cascades'
 * visibility at that point, before the light's strength, is written into
 * `_target`'s red: 1 lit, 0 in shadow. The lit surfaces and this command
 * call one function for it, moved out of rbtrend_lit_lighting.slang into a
 * module that declares no binding (section 4), so it is never copied. The
 * light's strength stays out of the mask (Q1): the term the lit surface
 * multiplies the light by is 1 - `_strength` x (1 - m), exactly the term
 * it takes from a traced mask, so a mask from either command is read the
 * same way and never darkened twice.
 *
 * ---------------------------------------------------------------------------
 * 3. The public items
 * ---------------------------------------------------------------------------
 */

#include <rbtrend.h>

#if __cplusplus
extern "C" {
#endif // __cplusplus

/*
 * [ADDED] RBTREND_COMMAND_TYPE's next value, after COPY_TO_READBACK (56).
 * Why it earns its place: the one way for a caller's own shader to read the
 * shadow Rend's cascades cast, on every device, the lit surface's term
 * within section 5's bound. No other command or call
 * reads the atlas for a caller.
 *
 * In the real header, inside RBTREND_COMMAND_TYPE's enum, after
 * RBTREND_COMMAND_COPY_TO_READBACK:
 */
enum {
	/**
	 * Writes the shadow of directional light `_light` of `_scene`
	 * (rbtrendlit.h; its place in the scene's lights), from its cascades,
	 * over a depth buffer into a mask, outside a pass, in one dispatch. No
	 * feature is needed: any device that writes R8_UNORM or R16_FLOAT from a
	 * shader (below).
	 *
	 * The light's shadow is RBTREND_LIT_SHADOW_KIND_CASCADES
	 * (rbtrend_lit_scene_set_light_shadow()), and the scene's atlas holds its
	 * views (rbtrend_lit_scene_set_shadow_atlas()), rendered earlier in the
	 * list or before it. Each texel of `_depth` is brought back into the
	 * scene's space through the inverse of the scene's view_projection, at
	 * the texel's centre, and its visibility is worked out as Rend's lit
	 * surface works out a fragment's there: the cascade its distance along
	 * the scene's view direction falls in, blended into the next over the
	 * last tenth of the cascade's stretch, the last faded out to lit, lit
	 * past the last split (RBTREND_LIT_SHADOW_MAPS); looked up after moving
	 * the point the shadow's `_normal_offset` along the surface's normal,
	 * with its `_depth_bias` and `_softness`. The surface's normal is
	 * `_normal`'s at the texel, or, where `_normal` is NULL, the one the
	 * depth's slopes give (as LIT_SHADOW_MASK's, the step to the nearer
	 * neighbour on each axis); either is turned to face the eye. It is
	 * written into `_target`'s red, 1 lit and 0 in shadow, before the
	 * light's `_strength`: the light at a texel is multiplied by
	 * 1 - `_strength` x (1 - m), m the mask's red, exactly as the lit surface
	 * reads a mask (RBTREND_LIT_SHADOW_KIND_MASK) and as its cascades come
	 * to. A scene with no atlas writes 1, as its lit surfaces read every map
	 * shadow then. Either directional type: a placed light's cascades are
	 * read alike.
	 *
	 * Agreement: 1 - `_strength` x (1 - m) equals the lit surface's term
	 * where every comparison is wholly lit or wholly shadowed; in a
	 * penumbra it is within a bound (about 3 / 255 near the eye with a
	 * reversed float depth and `_normal` given), which grows far from the
	 * eye or from the scene's origin and with a depth of 24 or 16 bits, and
	 * fails where a caster touches its receiver. Not the same bits as the
	 * lit surface's, nor on every GPU.
	 *
	 * Rend's lit surface moves its point along its interpolated vertex
	 * normal (in the scene's space, turned to the eye), not along a normal
	 * map's: `_normal` holds that normal for the term to be the lit
	 * surface's on a curved face. The depth's slopes give each triangle's
	 * own plane instead, which agrees on a flat face only.
	 *
	 * `_scene`'s view has a target size and a view_projection that can be
	 * inverted. `_depth` is a SHADER_RESOURCE view, DEPTH aspect, 2D, of a
	 * depth texture of one sample, rendered through the view's
	 * view_projection at its target size, written earlier in the list or
	 * before it, near at 0 or at 1 (reversed): both are read alike. `_normal`
	 * is NULL or a SHADER_RESOURCE 2D view of one mip of an
	 * R16G16B16A16_FLOAT or R32G32B32A32_FLOAT texture of the same size: rgb
	 * the surface's normal in the scene's space, any length above 0, a not
	 * read; a texel whose rgb is 0 has no surface and is written 1 (the
	 * caller's encoding: the lit surface itself shades a vertex normal of 0
	 * as facing the eye, so such a mesh is outside the agreement).
	 * `_target` is an UNORDERED_ACCESS 2D view of one mip of an
	 * CRGPU_FORMAT_R8_UNORM or CRGPU_FORMAT_R16_FLOAT texture of the same
	 * size, which the device writes from a shader
	 * (CRGPU_FORMAT_CAPABILITY_STORAGE). A texel of `_depth` that comes back
	 * as no finite point (a far plane at infinity: w at most 0, or a value
	 * not finite) is written 1, and is no neighbour of the depth's slopes;
	 * any other
	 * texel, the far plane's of a finite projection included, is read as a
	 * surface there. The target's write is ordered before any later read of
	 * it, the scene's own, a mask shadow's included.
	 *
	 * It binds a pipeline and sets of its own: a compute pipeline is set
	 * again after it before a dispatch. Its pipeline, one per target
	 * format, is made at the first compile that meets it. It reads the
	 * scene's values as the list's other users of the scene do: the list
	 * counts as one (the scene's block and buffer brought up to date at its
	 * submission); which light is read is fixed at the compile, and a light
	 * whose shadow is no longer CASCADES at the submission writes 1. The
	 * depth is read as a shader resource, so a depth
	 * attachment is moved out of its attachment layout and back for a later
	 * depth test.
	 *
	 * Cost, per texel: one depth load, and four more with their
	 * unprojections where `_normal` is NULL (one normal load otherwise);
	 * nine filtered comparisons of four texels each (one at a `_softness` of
	 * 0), eighteen in a split's blend. At 1920 x 1080 about 19 million
	 * comparisons, at 3840 x 2160 about 75 million. One dispatch for each
	 * light's mask.
	 */
	RBTREND_COMMAND_LIT_CASCADE_MASK = 57
};

/*
 * [ADDED] RBTREND_COMMAND's union gains `_lit_cascade_mask`, its member for
 * RBTREND_COMMAND_LIT_CASCADE_MASK, inside the 120 bytes `_params` is
 * padded to (40 bytes on a 64-bit target: no layout of the command
 * changes). Why each field: `_scene` names the view, the light, the atlas
 * and the cascades' records; `_light` which light, by the index every
 * light call takes; `_depth` where the surfaces are; `_normal` the one
 * input the depth can't give (the normal the lit surface offsets along);
 * `_target` the mask. Nothing of the shadow's own (bias, offset, softness,
 * strength) is repeated: it is the light's, read from the scene, so the
 * mask can't drift from the lit surface by a value given twice.
 *
 * In the real header, inside RBTREND_COMMAND's `_params` union, after
 * `_copy_to_readback`:
 *
 *		struct {
 *			(the five fields below, each with its comment)
 *		} _lit_cascade_mask; (RBTREND_COMMAND_LIT_CASCADE_MASK.)
 */
typedef struct rbtrend_draft_lit_cascade_mask {
	/** The scene whose view the depth was rendered through, and whose light's cascades are read. */
	rbtrend_lit_scene _scene;
	/** Which directional light of the scene: its place in the scene's
	 * lights (rbtrend_lit_scene_set_lights()); its shadow is CASCADES. */
	uint32_t _light;
	/** The depth buffer. */
	rbtrend_texture_view _depth;
	/** NULL, or the surfaces' normals in the scene's space, rgb. */
	rbtrend_texture_view _normal;
	/** The mask, in red: 1 lit, 0 in shadow, before the light's strength. */
	rbtrend_texture_view _target;
} rbtrend_draft_lit_cascade_mask;

#if __cplusplus
static_assert(sizeof(rbtrend_draft_lit_cascade_mask) <= sizeof(((RBTREND_COMMAND *)0)->_params),
              "the member fits the command's padded union");
#else
_Static_assert(sizeof(rbtrend_draft_lit_cascade_mask) <= sizeof(((RBTREND_COMMAND *)0)->_params),
               "the member fits the command's padded union");
#endif

/*
 * [CHANGED] rbtrend_command_list_send()'s refusals (rbtrendcommands.h, the
 * list after "is refused, nothing sent"), one item added after
 * LIT_PATH_TRACE's, each condition its own check and message, in this
 * order:
 *
 * - a LIT_CASCADE_MASK with a NULL scene, depth or target, one of another
 *   instance, a `_light` that names no directional light of the scene or
 *   one whose shadow is not CASCADES (refused at the compile too if the
 *   scene's lights or the light's shadow changed in between), a depth that
 *   is not a SHADER_RESOURCE 2D view of depth of a texture of one sample, a
 *   `_normal` that is not NULL or a SHADER_RESOURCE 2D view of one mip of
 *   R16G16B16A16_FLOAT or R32G32B32A32_FLOAT, a target that is not an
 *   UNORDERED_ACCESS 2D view of one mip of R8_UNORM or R16_FLOAT, or the
 *   three (two with no normal) of different sizes; and with
 *   RBT_RESULT_UNSUPPORTED, a target whose format the device's adapter
 *   doesn't report CRGPU_FORMAT_CAPABILITY_STORAGE for (last, not first as
 *   the feature refusals: it reads the target's format; the capability
 *   also asks for a write without a declared format, which these shaders
 *   don't need, so it refuses more devices than it must: Q5).
 *
 * [CHANGED] rbtrend_command_list_compile()'s "Compiling changes two things
 * outside the list" becomes three: a LIT_CASCADE_MASK's scene keeps a set
 * of its own (5 descriptors, 2 samplers, one a scene), made at the first
 * such compile and made again when the atlas or A75's buffer it holds is
 * replaced, the old one released only after every list that binds it has
 * completed.
 *
 * No pair of the views can be one texture: the depth is a depth format, the
 * normal four channels and the target one. The depth may be a view of the
 * scene's atlas (both are only read). A target that is another light's
 * mask shadow (RBTREND_LIT_LIGHT_SHADOW's `_mask`) is taken: its write is
 * ordered before the lit surface's read, as LIT_SHADOW_MASK's is (Q2).
 *
 * [CHANGED] rbtrend_command_list_compile()'s RBT_RESULT_INVALID_ARGUMENT
 * list, one item added after LIT_PATH_TRACE's:
 *
 *         - a LIT_CASCADE_MASK inside a pass; whose depth, or normal, has
 *           nothing in it; whose scene's view has no target size of the
 *           depth's or a view_projection that can't be inverted; whose
 *           depth, normal and target are no longer one size (resized);
 *           whose `_light` no longer names a directional light of the scene, or
 *           names one whose shadow is no longer CASCADES; or whose
 *           pipeline, views or sets can't be made;
 *
 * [CHANGED] RBTREND_LIT_SHADOW_KIND_CASCADES's comment (rbtrendlit.h) adds:
 * "RBTREND_COMMAND_LIT_CASCADE_MASK (rbtrendcommands.h) writes its term
 * into a texture for a caller's own pass."
 *
 * [CHANGED] rbtrend_lit_scene_set_light_shadow()'s paragraph on masks adds:
 * "A mask written by RBTREND_COMMAND_LIT_CASCADE_MASK from another light's
 * cascades is read the same way; a light's own cascades can't be its mask,
 * since it has one shadow."
 */

#if __cplusplus
}
#endif // __cplusplus

/*
 * ---------------------------------------------------------------------------
 * 4. Inside (not public; what building it changes)
 * ---------------------------------------------------------------------------
 *
 * One function, never a copy. shaders/rbtrend_lit_cascades.slang [ADDED],
 * in RABBITTUS_SHADER_MODULES, declares no binding: every resource it reads
 * is a parameter, so the lit surfaces pass set 0's and this command its
 * own, and a module lit shading is split into (card A93, RBTREND_TODO.md
 * item 78: the lighting apart from its bindings) keeps it as it is. It
 * holds, moved from rbtrend_lit_lighting.slang:
 *  - shadow_visibility() as lit_shadow_view_visibility(atlas, view, params,
 *    position, n), returning the share of the filtered comparisons that
 *    pass, before the strength: spot and point shadows apply their
 *    strength where they call it, lerp(1, v, strength), as now;
 *  - the cascade part of directional_visibility() as
 *    lit_cascade_visibility(atlas, record, eye, view_direction, position,
 *    n): the split, the blend, the last cascade's fade, of the raw values,
 *    so the strength is applied once, after the blend:
 *    1 - strength x (1 - lerp(v_i, v_next, b)), which equals today's
 *    lerp(lerp(1, v_i, s), lerp(1, v_next, s), b) and differs from it only
 *    in its last bits (Rend's GPU results are not promised to the bit,
 *    CONVENTIONS.md, "Portability");
 *  - the atlas argument a struct of the atlas, its two comparison
 *    samplers, its size, the scene's flags and the shadow views' storage
 *    buffer (A75's binding 1), read through a twin of A75's
 *    lit_shadow_view(i) taking the buffer, which A75's form calls, so A75's
 *    approved accessor and its users stay as they are.
 * rbtrend_lit_lighting.slang's directional_visibility() keeps the mask
 * branch and calls lit_cascade_visibility() with set 0's resources, then
 * applies the strength. rbtrend_rt_shadow_mask.slang's mask_position(),
 * nearer_step() and mask_normal() move, with rt_clip() and rt_unproject()
 * (today in rbtrend_rt_trace.slang, beside the TLAS's set 1, which a shader
 * for any device can't import), into shaders/rbtrend_lit_depth_normal.slang
 * [ADDED] (no binding: the depth texture, the inverse view_projection and
 * the eye are parameters), imported by rbtrend_rt_trace (which keeps
 * offering the two to the traced shaders) and by the new shader. The new
 * shader counts a neighbour whose point is not finite (w at most 0, a sky
 * texel under a far plane at infinity) as missing, by a parameter of
 * nearer_step() that LIT_SHADOW_MASK passes off, so its bits stay as they
 * are (where today such a neighbour can give a normal that is not a number:
 * Q6). The new shader tests its own texel for a finite point first and
 * writes 1 if not.
 *
 * The shader: shaders/rbtrend_lit_cascade_mask_r8_comp.slang and
 * _r16f_comp.slang [ADDED] (two entry points differing only in the storage
 * image's declared format, as the traced mask's), 8 x 8 texels a group, a
 * thread a texel, those outside the target writing nothing. No group
 * memory, no barrier: the filter is the comparisons' own. Its sets:
 *  - set 0, the scene's cascade set: binding 0 the scene's uniform block
 *    (the view's inverse, eye and direction; the directional records), 1
 *    the scene's storage buffer (A75: the shadow views), 2 the atlas (or
 *    Rend's placeholder depth), 3 and 4 the two comparison samplers, the
 *    numbers set 0 of the lit surfaces gives them; declared through
 *    rbtrend_lit_scene, A75's rbtrend_lit_storage and a module of bindings
 *    2 to 4 [ADDED, rbtrend_lit_shadow_atlas.slang], which
 *    rbtrend_lit_bindings imports in place of its own three, so the lit
 *    surfaces' set 0 is unchanged. Made by the scene at the first compile
 *    that needs it and kept, keyed at each compile on what it holds (the
 *    atlas view and its serial, A75's buffer), so setting the same atlas
 *    again makes nothing. The compile marks the scene's material used by
 *    the list (rbtrend_cmd_use_material(), as LIT_SHADOW_MASK's
 *    rbtrend_cmd_rt_trace_ready() does), so the block and A75's arrays are
 *    current at its submission and A75's copy waits on it as a reader;
 *  - set 1, the command's: binding 0 the depth, 1 the normal (Rend's
 *    placeholder when NULL), 2 the target; kept by the target view, made
 *    again only when the depth or normal it holds changes (the traced
 *    mask's rbtrend_rt_output_set(), two entries of its own beside the
 *    traces', so neither a view that is the target of both nor two depths
 *    alternating frame by frame remakes one);
 *  - push constants: the size, the light's place among the directional
 *    lights, whether a normal is read (16 bytes).
 * So a settled frame (the same views, atlas and lights) makes nothing. The
 * build also moves rbtrend_internal.hpp's static_assert of the last command
 * (1103) to 57, adds the member's size assert (rbtrendcommands.cpp 21), a
 * case to rbtrend_cmd_use_command_views() and to the pass-scope switch.
 * The member keeps LIT_SHADOW_MASK's order (a 4-byte hole after `_light`)
 * so the two read alike.
 *
 * Barriers, as Rend issues every dispatch's today
 * (rbtrend_cmd_ready_set_resources()): one image barrier call per range
 * (the depth to a shader read, the normal, the target to a storage write;
 * the atlas already read after its shadow passes), and a buffer barrier
 * on A75's buffer at its first use in a list, though only read. Not the
 * one call at each point "The GPU's own costs" asks for: Carrottus GPU has
 * no array of subresource barriers (crgpu_image_barrier is whole images),
 * a gap shared with every Rend dispatch (the record's "For the user"). The
 * depth's round trip out of its attachment layout may decompress it
 * (AMD's HTILE, D3D12's compressed depth), and on a tiled GPU the prepass
 * stores its depth; reading it in DEPTH_STENCIL_READ_ONLY is the same
 * question. One dispatch, no pass, no submission of its own; a group
 * straddling a blend pays its eighteen taps on every lane. Limits: 2 sets,
 * 16 bytes of push constants, 3 sampled images, 2 samplers, 1 storage
 * image, each under every API's floor.
 *
 * The pipeline at first use: one compute pipeline per target format, made
 * at the first compile that meets it, as every Rend command's is today, a
 * hitch of a driver's compile in that frame against "The GPU's own costs"
 * (CONVENTIONS.md). Card A95 (RBTREND_TODO.md item 80, decided, not
 * drafted) makes a command's pipelines ahead of first use. [CHANGED]
 * RBTREND_TODO.md item 80's list adds "the cascade mask (R8_UNORM,
 * R16_FLOAT)" at this draft's approval, so the debt is held there. The
 * first compile also makes its shader module and two binding layouts.
 *
 * ---------------------------------------------------------------------------
 * 5. Agreement with the lit surface, and its bound
 * ---------------------------------------------------------------------------
 *
 * The lit surface's term at a fragment is T = 1 - w (1 - V(p, n)), w the
 * shadow's strength, V the function above at the fragment's interpolated
 * position p and its interpolated normal n turned to the eye, at the
 * pixel's centre (Rend's lit surfaces don't shade per sample). The mask
 * holds m = round(V(p', n')), p' the depth texel's point at the same
 * centre and n' its normal. They differ only by:
 *  - the target's rounding r: 0.5 / 255 for R8_UNORM; for R16_FLOAT half
 *    an ulp of half precision below 1, 2^-12;
 *  - the position, dp = |p - p'|: the depth's step at the texel (near n
 *    and distance z: D32_FLOAT reversed z x 2^-24; D32_FLOAT not reversed
 *    about z^2 / n x 2^-24; D24 and D16, either way, whose step is even in
 *    depth, about z^2 / n x 2^-24 and x 2^-16), and both sides' float
 *    rounding, a few ulps of |p| (assumed about 2^-21 |p|, the inverse being
 *    a float inverse of the view_projection whose error grows with its
 *    conditioning: test 8 measures it): the lit surface's interpolation and
 *    this command's unprojection;
 *  - the normal, through the offset: dn = `_normal_offset` x |n - n'|; with
 *    `_normal` holding the lit surface's normal in R16G16B16A16_FLOAT about
 *    2^-10 x `_normal_offset` (within budget while `_normal_offset` is at
 *    most about a cascade texel; past that, R32G32B32A32_FLOAT); from the
 *    depth's slopes, `_normal_offset` x
 *    the angle between the face's plane and the interpolated normal (on a
 *    sphere of k segments a turn, up to pi / k).
 * V is continuous in its point but at two places: a view's edge (where a
 * cascade's view ends, which rbtrend_lit_fit_cascades() keeps inside the
 * blend), and a comparison whose depths are equal (a surface on its own
 * stored depth, which the bias is for, or a contact with its caster).
 * (A third: where ndc.z leaves 0 to 1, a point before a cascade's near or
 * past its far plane, which the cascades' fitting keeps away from the
 * casters it frames.) Elsewhere each hardware comparison is a bilinear
 * weight over four texels, so its slope across the receiver is at most
 * sqrt(2) / t, t the shorter side of a cascade texel in the scene's units at
 * the point (a rectangle's texels need not be square); the nine taps
 * average, so V's slope across is at most sqrt(2) / t too. The weights
 * themselves are quantized: a device filters with b bits of sub-texel
 * fraction (Vulkan's subTexelPrecisionBits, at least 4; RADV's 8; D3D12's
 * functional spec 8; Metal's not stated: Not verified yet), so V moves in
 * steps of up to 2^-b where it is fractional,
 * and a dp of any size can cross one. Along the view the blend's
 * smoothstep adds at most 15 / (the cascade's stretch). At a split: none
 * besides; the blend is continuous there (each cascade's weight reaches 0
 * or 1 at its ends), so a split is no worse than its neighbours.
 *
 *   |T - (1 - w (1 - m))| <= r + w (q + sqrt(2) (dp + dn) / t
 *                                     + 15 dp / stretch) + e,
 *
 * q about 2 x 2^-b where V is fractional (both axes' weights quantized; 0
 * where every tap is wholly lit or wholly shadowed; b is reported by
 * neither Carrottus GPU nor Rend, so the tests measure q), e the two shaders'
 * own rounding (a few ulps of 1). So "equal
 * within 1 in 255" holds, with R8, wherever V is 0 or 1, or where
 * q + sqrt(2) (dp + dn) / t <= 0.5 / 255: never in a penumbra on a device of
 * 8 bits (q alone is 1 / 128), so there the promise is the bound, about
 * 3 / 255 near the eye with a reversed float depth and a normal given. It
 * grows at a penumbra far from the origin of the scene's space (|p| large
 * against t), far from the eye with a depth not reversed or of 24 or 16
 * bits (dp growing as z^2), and fails at a contact, where V itself jumps.
 * The header promises the formula's equality and this bound, not 1 in 255
 * everywhere; the tests hold both (section 7).
 *
 * The light's two types: a placed directional light
 * (RBTREND_LIT_LIGHT_TYPE_DIRECTIONAL_PLACED) is shadowed by its cascades
 * exactly as one from one direction (directional_visibility() reads the
 * record alone, not where the light comes from): the command treats both
 * alike, and its tests run both.
 *
 * ---------------------------------------------------------------------------
 * 6. ABI
 * ---------------------------------------------------------------------------
 *
 * Read against abi.txt (3,195 lines): RBTREND_COMMAND_TYPE is a uint32_t
 * (abi.txt 2990), so a value is added inside it, no layout changes;
 * RBTREND_COMMAND._params (abi.txt 1734) gains `_lit_cascade_mask` at
 * offset 8 and its five fields (abi.txt's `field` lines), inside the 120
 * bytes the padding fixes, so sizeof(RBTREND_COMMAND) stays 128. No
 * declaration changes, no function, struct type or result code is added.
 * Additions only; no break. abi.txt gains `const
 * RBTREND_COMMAND_LIT_CASCADE_MASK = 57` and the member's `field` lines,
 * `_scene` @8, `_light` @16, `_depth` @24, `_normal` @32, `_target` @40.
 * Behaviour: the lit surface's cascades' term in its last bits; nothing
 * else (Q6 would change LIT_SHADOW_MASK's undefined texels). Rabbittus
 * stays 0.3.0 while it is untagged (card X2); `./check.sh --update-abi` at
 * the build (Rend's misuse harness, rabbittustests' make_destroyed_tests.py,
 * gains nothing: no function is added). A binding mapping `_params` with
 * explicit offsets (card A79) adds the member. From 1.0 the value and the
 * member are frozen as every
 * command's.
 *
 * ---------------------------------------------------------------------------
 * 7. Tests (none runs now; each seen failing first at the build)
 * ---------------------------------------------------------------------------
 *
 * In rabbittustests' GPU suite, every adapter under every validation mode,
 * warnings fatal (Vulkan's perf messages too). Each seen failing first on
 * Vulkan (RADV), as its line says; D3D12 and Metal "Not verified yet"
 * until their port passes.
 *
 * The lit term, read out: a lit material of base color 1, metalness 0,
 * roughness 1, specular 0, the light along the receiver's normal, no
 * ambient (hemisphere zero), environment, occlusion, fog, atmosphere, coat,
 * sheen or transmission, an R32G32B32A32_FLOAT target, exposure 1, a linear
 * encoding, the eye off the light's axis. T is the shadowed draw's red
 * divided by the same scene's with the shadow taken away: shade() is linear
 * in its radiance and the visibility only scales it (line 494), so the
 * ratio is the visibility within an ulp whatever the BRDF leaves (not pure
 * Lambert: Schlick's f with f0 0 stays), read only where the unshadowed draw
 * is above 0.2 of the light. Q, the comparison's step, measured once per
 * device: a ramp of sub-texel offsets across one edge of a known atlas,
 * read back. Texels are told "V 0 or 1" from test 2's CPU visibility (every
 * tap wholly in or out, more than a texel plus the bound from an edge),
 * never from T. The mask and the atlas are read back with
 * COPY_TO_READBACK (the atlas's D32_FLOAT, if it refuses depth, through a
 * caller's copy shader into R32_FLOAT).
 *  1. Agreement, a plane under a box's shadow, fitted cascades, w 1 and
 *     0.5, R8 and R16F, reversed and plain D32 near the eye: within e where
 *     V is 0 or 1 (0 and 1 are stored exactly), within section 5's bound
 *     with the measured q elsewhere. Fails first against a command writing
 *     0.5 everywhere.
 *  2. Against C: V on the CPU from the read-back atlas at the penumbra's
 *     centre and either side, in each cascade and each blend, within q.
 *     Fails first as 1.
 *  3. A split: the caster drawn into one cascade's layer only (as
 *     test_lit_cascades does), so v_i is 0 and v_next 1, compared across
 *     the blend's last tenth. Broken versions built for a run and seen
 *     caught: no blend, the next cascade one early, an off-by-one cascade,
 *     radial distance for distance along the view.
 *  4. The normal: a cylinder under another caster's penumbra, the light
 *     oblique; with the lit surface's normal given (R16G16B16A16_FLOAT and
 *     R32G32B32A32_FLOAT) within the bound; with NULL, the face's plane off
 *     by up to pi / k, past it. A version reading the depth's normal when
 *     one is given is caught.
 *  5. The strength twice: a version writing 1 - w (1 - V) caught at w 0.5.
 *  6. Past the last cascade, 1, as T. Fails first as 1.
 *  7. A far plane at infinity: its texels 1; with `_normal` NULL the surface
 *     texels beside them finite and within the bound (a version taking a
 *     sky neighbour's step caught). A finite far plane's texels read as a
 *     surface (Q4 a); a normal texel of rgb 0 written 1.
 *  8. D32 not reversed, D24 and D16 either way, far texels: the bound on V
 *     checked, dp bounded analytically as section 5 (neither shader's
 *     points are observable; a caller's pass writing its interpolated
 *     position against a CPU unprojection through the same float inverse
 *     measures it, and the number is recorded).
 *  9. No atlas: 1 everywhere, as T. Fails first as 1.
 * 10. A placed directional light: as 1 (its falloff divides out).
 * 11. A mask handed to another light as its MASK, in the same list, the
 *     plane drawn reading screen-space inputs: that light's term equals
 *     the cascades', read with the cascades' light at radiance 0, its
 *     shadow pass still drawn; no validation hazard. A depth that is a view
 *     of the scene's atlas accepted.
 * 12. Each refusal at the send, nothing sent, its message; at the compile:
 *     the light's shadow changed to MASK, the light removed, the depth or
 *     normal never written, the view, target or normal resized, a
 *     view_projection that can't be inverted, inside a pass; nothing
 *     recorded; the light's shadow changed after the compile: 1 written.
 *     Seen failing against a
 *     stub without the checks. UNSUPPORTED (no storage format) can't be
 *     reached on RADV: Not verified yet.
 * 13. Allocation: test_frame_allocations' scenario (its 8 frames of
 *     warm-up, then 100 counted, zero), the command each frame, the frame
 *     kit's depth with SHADER_RESOURCE usage; two depths alternating; the
 *     same atlas set again each frame. Seen failing against a build that
 *     makes its set each frame. A replaced view's one set, a scenario of
 *     its own counting it by name.
 * 14. The lit surfaces' own term after the move: the existing cascade
 *     tests pass within their tolerances, and a picture before and after
 *     within 1 / 255 (a guard, not seen failing).
 * 15. The mask as the list's only reader of the scene, its cascades
 *     refitted each frame: the frame's own views read, against T. Fails
 *     first against a compile that doesn't mark the scene used.
 * 16. Timing (a measurement), GPU timestamps, Release, RADV: 1080p and 4K,
 *     softness 0 and 2, `_normal` given and NULL, the median, minimum and
 *     maximum after a warm-up, and the first compile's time, into
 *     RBTREND_TODO.md beside LIT_SHADOW_MASK's.
 * 17. Layout, headless (rabbittus/tests/rbtrend_contract_tests.c, beside
 *     every command's): the value 57, sizeof(RBTREND_COMMAND) 128, the
 *     member within `_padding`, on 64-bit 40 bytes at offsets 0, 8, 16,
 *     24, 32. Seen failing first against a value of 56.
 *
 * ---------------------------------------------------------------------------
 * 8. What was compared
 * ---------------------------------------------------------------------------
 *
 *  - Rend's own: LIT_SHADOW_MASK (its shape, refusals, the target's
 *    formats, its write's order, the normal from depth), the lit
 *    surface's two shadow terms.
 *  - Other engines' screen-space shadow masks: Unity's Universal Render
 *    Pipeline's "Screen Space Shadows" renderer feature (its documentation
 *    read by lens 2: the main directional light only, after a depth
 *    prepass, an extra render target, transparent objects still sampling
 *    the maps, as blended surfaces keep the cascades here); Unreal's
 *    per-light screen shadow mask texture (RenderDeferredShadowProjections,
 *    known from third-party sources only); Godot's Forward+ and Filament
 *    sample cascades in the surface and have none (recalled).
 *  - The graphics APIs, through Carrottus GPU: a storage write of R8_UNORM
 *    and R16_FLOAT (Vulkan: STORAGE_IMAGE, mandatory for neither, recalled;
 *    D3D12: a typed UAV store, recalled; Metal: "Write" on every family
 *    from Apple2, its Feature Set Tables read by lens 2), checked by
 *    CRGPU_FORMAT_CAPABILITY_STORAGE; comparison sampling from compute
 *    (every backend; Vulkan's SampleCmpLevelZero is
 *    OpImageSampleDrefExplicitLod).
 *    D3D12 and Metal Not verified yet.
 *  - Hazel: `.refs/` missing on this machine.
 *
 * ---------------------------------------------------------------------------
 * 9. Questions (each with options and a recommendation)
 * ---------------------------------------------------------------------------
 *
 * Q1. THE STRENGTH.
 *     (a) RECOMMENDED. Out of the mask: m is the visibility before the
 *         strength, read as 1 - w (1 - m), as a traced mask is. A mask from
 *         either command is read alike, and handing one to a light as its
 *         MASK shadow darkens it once. Cost: the caller's own pass applies
 *         the strength it set (one multiply-add); and every lit surface's
 *         cascaded term moves in its last bits (section 4), the one change
 *         existing callers see.
 *     (b) In: m is the term itself. The caller's pass multiplies by m
 *         alone; a mask handed to a light as its MASK must then be given a
 *         strength of 1 there, or it is darkened twice.
 * Q2. A LIGHT'S MASK AS THE TARGET.
 *     (a) RECOMMENDED. Ordered, as LIT_SHADOW_MASK's is: another light's
 *         mask may be written here. The light whose cascades are read can't
 *         take its own mask, having one shadow; making it a MASK takes its
 *         cascades away at the next submission, and then leaves its blended
 *         surfaces unshadowed (rbtrendlit.h, the MASK kind).
 *     (b) Refused: no target that is any light's bound mask.
 * Q3. THE NORMAL'S ENCODINGS.
 *     (a) RECOMMENDED. Four channels of float (R16G16B16A16_FLOAT or
 *         R32G32B32A32_FLOAT), rgb the normal, nothing to name.
 *     (b) Also two channels, octahedral (R16G16_FLOAT, R16G16_SNORM), named
 *         by a field: half the bytes read, a field and a decode more. Under
 *         (a) a later two-channel normal is, from 1.0, a new command.
 * Q4. A TEXEL WITH NO SURFACE, WITHOUT A NORMAL.
 *     (a) RECOMMENDED. No field: a texel that comes back as no finite point
 *         is 1; the far plane of a finite projection is read as a surface
 *         (a caller reads the mask only where it drew).
 *     (b) A `_reversed_depth` field, so the far end's value is written 1.
 * Q5. A THIRD TARGET FORMAT.
 *     (a) RECOMMENDED. None now: R8_UNORM and R16_FLOAT, as the traced
 *         mask's, refused with UNSUPPORTED where neither is written.
 *     (b) R32_FLOAT too, which Vulkan requires for storage everywhere, so
 *         the command runs on every device (four times R8's bytes).
  * Q6. LIT_SHADOW_MASK'S SKY NEIGHBOUR.
 *     (a) RECOMMENDED. Its own card: today a surface texel beside a sky
 *         texel can take a normal that is not a number (nearer_step()), and
 *         the same parameter turned on fixes it; a change to an existing
 *         command's results, outside A92.
 *     (b) Fixed here, with this command.
 */
