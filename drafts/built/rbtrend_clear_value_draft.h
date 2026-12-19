/*
 * rbtrend_clear_value_draft.h - Rend: a texture's clear value, chained on
 * RBTREND_TEXTURE2D_DESC and handed to Carrottus GPU as the image's clear
 * value; none chained naming none (card A100, part a, decided 2026-12-16
 * with the user: c; its premise corrected by card S117, answered a the
 * same day).
 *
 * DRAFT, not approved. Not built, not in any target.
 *   Version 1: the first. Version 2, lens 1 (struct bases); 3, lens 2
 *   (the value against the format and usage); 4, lens 3 (the tests); 5,
 *   lens 4 (Rend's own targets, every caller, the whole: the early stop met).
 *   Findings: the workspace's prompts/owed_drafts_08_a100r_record.md.
 * Additions only: one struct, one struct type, a chain rbtrend_texture2d_create()
 * takes, and text (rabbittus 0.3.0, untagged).
 *
 * Written against include/rbtcore.h, include/render/rbtrendimages.h,
 * include/render/rbtrendcontext.h ("Struct bases"), src/rbtstructbase.hpp,
 * src/render/rbtrend_internal.hpp, src/render/rbtrendimages.cpp and the
 * Rend sources that create textures of their own (listed under "Rend's own
 * targets") as read on 2026-12-16 (rabbittus 0.3.0, untagged, commit
 * 88f958a), abi.txt, and Carrottus GPU's half:
 * ../carrottus/crgpu_clear_value_draft.h, version 5 (card S118 in the
 * workspace's DECISIONS.md), whose meaning of a clear value this one hands
 * on.
 *
 * Every item below is marked [ADDED], [CHANGED] or [REMOVED]; nothing
 * unmarked changes. It compiles after rbtrend.h (the form of
 * ../carrottus/drafts/built/crnet_http_address_policy_draft.h, lines 25 to
 * 39): the [ADDED] struct type is a macro here only so the file compiles;
 * the [ADDED] struct is declared; [CHANGED] text on a declaration the
 * headers already make is a comment. Checked with
 *   clang/gcc -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -I include -I ../carrottus/include -x c
 *   clang/g++ -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -I include -I ../carrottus/include -x c++
 * with -DCRGPU_COMPILE_VULKAN_API=1 -DCARROTTUS_PLATFORM_LINUX=1 (the build
 * machine's set).
 *
 * ---------------------------------------------------------------------------
 * Why
 * ---------------------------------------------------------------------------
 *
 * rbtrend_texture2d_create() leaves Carrottus GPU's
 * crgpu_image_desc::clear_value zeroed, and RBTREND_TEXTURE2D_DESC has no
 * field for one. Under Carrottus GPU's half (S118) a zeroed clear value
 * names none; today it is D3D12's optimized (0, 0, 0, 0), or depth 0 and
 * stencil 0. Either way the caller can't say what it clears a target to:
 * a target cleared to anything else is D3D12's ordinary clear and its
 * debug layer's [820] / [821] (96 a run of Rend's GPU suite, hundreds in a
 * caller's draw tests, on 2026-11-29's Windows pass), and under S118 a
 * target cleared to zero is too (expected, Not verified yet: S117). Which
 * value a target is cleared to is the caller's to know, so it is the
 * caller's to name (A100: "the choice is the caller's at each layer").
 *
 * Why chained, not a field: RBTREND_TEXTURE2D_DESC is a based struct, and
 * the card asks for a struct chained on its base (rbtcore.h, "Struct
 * bases": "a new field comes as a new struct with a base of its own").
 * Chaining also gives "none" for free: leaving the struct out means the
 * addition isn't used, which is S118's "none named", with no sentinel in
 * a field.
 *
 * Why separate members, not a CRGPU_CLEAR_VALUE: Carrottus GPU's is a
 * union, one of A79's two named exceptions to "Bindable as written"; a
 * Rend struct holding it would be a third union in a public header, which
 * nothing decided. A colour, a depth and a stencil cost 8 bytes over the
 * union, in a struct read once per create.
 *
 * Rend's call is unchanged for a caller that chains nothing (a zeroed
 * clear value), but under S118 that now names none: a target cleared to
 * zero, which D3D12 optimized for until now, keeps that only by chaining
 * (0, 0, 0, 0), or depth 0.
 *
 * A hint only one backend reads today, which "Real solutions" bars as "a
 * flag only one platform acts on": decided knowingly by A100 c ("verified
 * at a Windows pass, the only backend that reads it"). It is a value with
 * one meaning on every backend (what the target is cleared to), tuning
 * only, never a result, and its text names no platform.
 *
 * ---------------------------------------------------------------------------
 * rbtcore.h
 * ---------------------------------------------------------------------------
 *
 * [ADDED] RBT_STRUCT_TYPE_REND_TEXTURE_CLEAR_VALUE = 5062, after
 * RBT_STRUCT_TYPE_REND_LIT_LAYER_VALUES (5061, the last of Rend's block),
 * its comment "RBTREND_TEXTURE_CLEAR_VALUE, chained onto
 * RBTREND_TEXTURE2D_DESC." Why: a chained struct has its own type in its
 * module's block (rbtcore.h, "Struct bases"); 5062 is the block's next,
 * none at it (5020 and 5021 retired, 5039 a gap: each left, never reused).
 */

#ifndef RBTREND_CLEAR_VALUE_DRAFT_H
#define RBTREND_CLEAR_VALUE_DRAFT_H

#include <rbtrend.h>

#if __cplusplus
extern "C" {
#endif // __cplusplus

/* [ADDED] (a macro here only so the draft compiles; an enumerator of
 * RBT_STRUCT_TYPE in rbtcore.h once built). */
#define RBT_STRUCT_TYPE_REND_TEXTURE_CLEAR_VALUE ((RBT_STRUCT_TYPE)5062)

/*
 * ---------------------------------------------------------------------------
 * rbtrendimages.h
 * ---------------------------------------------------------------------------
 */

/**
 * [ADDED] @brief The value a render or depth target is most often cleared
 * to, chained onto RBTREND_TEXTURE2D_DESC: a hint of speed, never a value
 * any clear uses. Since 0.3.0 (rbtcore.h, "Struct bases": a chained
 * struct names the version that first takes it).
 *
 * What a texture is cleared to is always the clear's own
 * (RBTREND_COLOR_TARGET's `clear_color`, RBTREND_DEPTH_TARGET's
 * `clear_depth` and `clear_stencil`, rbtrend_framebuffer_clear_colors(),
 * rbtrend_framebuffer_clear_depth()), on every backend; this changes no
 * result. Rend hands it to Carrottus GPU as the image's clear value
 * (crgpu_image_desc::clear_value, in the texture's own format), where a
 * backend that takes the hint may clear faster to exactly this value, and
 * a clear to another value, or of a texture with none chained, may be
 * slower and draw that backend's debug warning. Chain the value the
 * texture is cleared to; a texture cleared to more than one value gains
 * nothing from it.
 *
 * Read only for a texture whose usage has
 * RBTREND_TEXTURE_USAGE_BIT_RENDER_TARGET or _DEPTH_STENCIL; chained onto
 * one with neither, it is refused (rbtrend_texture2d_create()). Which
 * members are read is the texture's format, as Carrottus GPU reads its
 * clear value:
 *   - a depth format (CRGPU_FORMAT_D16_UNORM, _D32_FLOAT,
 *     _D24_UNORM_S8_UINT, _D32_FLOAT_S8X24_UINT): #depth, and #stencil
 *     where the format has a stencil;
 *   - any other format: #color.
 * A member not read is not checked.
 *
 * The struct is only read during rbtrend_texture2d_create(); its value is
 * kept for the texture's life, across rbtrend_texture2d_resize(), and not
 * handed back by rbtrend_texture2d_get_desc(), which writes no chain.
 *
 * Why it earns its place: the one way a caller names the value its target
 * is cleared to, so a backend that optimizes for one does so for the
 * right one (card A100).
 */
typedef struct RBTREND_TEXTURE_CLEAR_VALUE {
	/** RBT_STRUCT_TYPE_REND_TEXTURE_CLEAR_VALUE, chained onto RBTREND_TEXTURE2D_DESC. */
	RBT_STRUCT_BASE base;
	/** The color, red, green, blue and alpha, as RBTREND_COLOR_TARGET's
	 *  `clear_color` takes them (the hint helps only where the two are
	 *  equal; for an integer format too, compared as floats); each finite.
	 *  Read for a colour format. */
	float color[4];
	/** The depth, 0 to 1. Read for a depth format. */
	float depth;
	/** The stencil, 0 to 255. Read for a depth format with a
	 *  stencil (CRGPU_FORMAT_D24_UNORM_S8_UINT, _D32_FLOAT_S8X24_UINT). */
	uint32_t stencil;
} RBTREND_TEXTURE_CLEAR_VALUE;

/*
 * Why each check (each one if, one condition, one result, one message,
 * CONVENTIONS.md "Error handling"):
 *   - finite colour: a NaN or an infinity is no value any clear can be
 *     made to; a value outside a UNORM format's 0 to 1 is not refused,
 *     since a clear takes it and the format clamps it on every backend.
 *   - depth 0 to 1: Vulkan's clear depth outside it needs
 *     VK_EXT_depth_range_unrestricted, and D3D12's clears clamp to it, so
 *     a value outside names no clear any backend makes.
 *   - stencil to 255: every stencil format Carrottus GPU has is 8 bits.
 *   - neither usage: the hint is read only for an attachment image
 *     (S118), so one chained on another texture is a caller's mistake,
 *     refused rather than skipped. RBT_RESULT_INVALID_ARGUMENT, not
 *     _STRUCT_UNKNOWN_IN_CHAIN: the call takes the struct; it is the
 *     texture's usage that is wrong for it, as a cover response chained
 *     on a material with none is refused (rbtrendlit.cpp 1727).
 *
 * [CHANGED] RBTREND_TEXTURE2D_DESC::base's comment. Was: "This struct's
 * type, RBT_STRUCT_TYPE_REND_TEXTURE2D_DESC, and its chain (rbtcore.h,
 * "Struct bases")." Now: "... and its chain (rbtcore.h, "Struct bases"):
 * RBTREND_TEXTURE_CLEAR_VALUE may be chained on, once; nothing else."
 * Why: the one struct the desc takes chained, named where a caller looks.
 *
 * [CHANGED] rbtrend_texture2d_create()'s @return. Was: "...; the struct
 * codes for `desc->base`; RBT_RESULT_OUT_OF_MEMORY; ..." in the order
 * read. Now, in the order checked:
 *   - RBT_RESULT_STRUCT_WRONG_TYPE for `desc->base.type` (unchanged, in
 *     its place after @p desc's null check);
 *   - then, walking `desc->base.next`: RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN
 *     for a chained struct other than RBTREND_TEXTURE_CLEAR_VALUE,
 *     RBT_RESULT_STRUCT_DUPLICATE_IN_CHAIN for a second one;
 *   - the desc's own checks as today (width, height, format, a
 *     block-compressed format's, sample count, cube);
 *   - then, a clear value chained: RBT_RESULT_INVALID_ARGUMENT if `usage`
 *     has neither RBTREND_TEXTURE_USAGE_BIT_RENDER_TARGET nor
 *     RBTREND_TEXTURE_USAGE_BIT_DEPTH_STENCIL; for a colour format, if a
 *     `color` component is not finite (each component its own check, 0 to
 *     3); for a depth format,
 *     if `depth` is not finite, is below 0, is above 1 (three checks,
 *     as rbtrendlit.cpp 1657 to 1662's), then, where the format has a
 *     stencil, if `stencil` is above 255;
 *   - then @p out_texture's null check, as today.
 * Messages (RBTREND_ERROR, the form of the one-type chains'
 * rbtrendlit.cpp 1618 to 1624 and 3731 to 3738):
 *   WRONG_TYPE keeps its message, "desc " +
 *    rbt_struct_check_message(RBT_RESULT_STRUCT_WRONG_TYPE);
 *   "desc has a struct chained on other than
 *    RBTREND_TEXTURE_CLEAR_VALUE, the one it takes";
 *   "desc has RBTREND_TEXTURE_CLEAR_VALUE chained on twice";
 *   "desc has RBTREND_TEXTURE_CLEAR_VALUE chained on, and usage %u has
 *    neither RBTREND_TEXTURE_USAGE_BIT_RENDER_TARGET nor
 *    RBTREND_TEXTURE_USAGE_BIT_DEPTH_STENCIL";
 *   "the clear value's color[%u] is not finite";
 *   "the clear value's depth is not finite";
 *   "the clear value's depth, %g, is below 0";
 *   "the clear value's depth, %g, is above 1";
 *   "the clear value's stencil, %u, is above 255".
 * Why the chain before the fields: the order of the one-type chains
 * (rbtrend_lit_response_chain(), rbtrendlit.cpp 1614 to 1627;
 * rbtrend_lit_fit_cascades(), 3729 to 3740), and of rbt_struct_check(),
 * which refuses any chain today, before the desc's fields. Why the
 * value's checks after the desc's: they read `usage` and `format`,
 * checked first.
 *
 * [CHANGED] rbtrend_texture2d_get_desc()'s comment. Was: "The whole struct
 * is written, `base` included." Now: "The whole struct is written, `base`
 * included, with no chain: a clear value chained at creation is not handed
 * back." Why: get_desc writes a value struct; a chain would point at
 * memory the texture would have to own and hand out. Text only: get_desc
 * already writes a fresh base (rbt_struct_base(), rbtrendimages.cpp 815
 * to 816).
 *
 * [CHANGED] rbtrend_texture2d_create()'s @p desc. Was: "Texture
 * configuration. Only read during the call." Now: "Texture configuration,
 * and its chain. Only read during the call."
 *
 * Nothing else in rbtrendimages.h changes: RBTREND_TEXTURE2D_DESC's layout
 * (abi.txt: size 56, align 8), rbtrend_texture2d_resize() (which keeps the
 * value: below), RBTREND_TEXTURE3D_DESC (no chain: a 3D target's clear
 * value is not in A100).
 *
 * ---------------------------------------------------------------------------
 * rbtrendcontext.h
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] "Struct bases", the end of its second sentence and its
 * third. Was: "... the caller sets `base.type` to the struct's own
 * RBT_STRUCT_TYPE_REND_* and `base.next` to NULL, since nothing chains
 * onto any of them yet. A call given a wrong type or a chained struct
 * refuses it with RBT_RESULT_STRUCT_WRONG_TYPE or
 * RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN; ..." Now: "... the caller sets
 * `base.type` to the struct's own RBT_STRUCT_TYPE_REND_* and `base.next`
 * to NULL, or to the first of the structs its comment says may be chained
 * on. A call given a wrong type, a chained struct its comment doesn't
 * name, or one type twice refuses it with RBT_RESULT_STRUCT_WRONG_TYPE,
 * RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN or RBT_RESULT_STRUCT_DUPLICATE_IN_CHAIN;
 * ..." Why: with this draft a desc takes a chain; the sentences were
 * already untrue of RBTREND_PARTICLE_EFFECT, RBTREND_LIT_CASCADE_FIT and
 * RBTREND_LIT_MATERIAL_VALUES, whose chains are older.
 *
 * ---------------------------------------------------------------------------
 * The implementation (the build follows this; no public declaration)
 * ---------------------------------------------------------------------------
 *
 * rbtrend_texture2d_create() (src/render/rbtrendimages.cpp):
 *   - rbtrend_base_check() (which refuses any chain) gives way, for this
 *     call only, to the type's check and the one-type walk of
 *     rbtrend_lit_response_chain() (rbtrendlit.cpp 1614 to 1627; again at
 *     1974 to 1981 and 3729 to 3740): a link of another type refused,
 *     a second clear value refused, the one kept; the messages above.
 *   - the value's checks after the cube checks, before @p out_texture's.
 *   - image_desc.clear_value is left zeroed with none chained (UNKNOWN:
 *     none, S118), and with one chained is
 *     { .format = desc->format, the depth and stencil for a depth format
 *     (rbtrend_texture2d_view_aspect_mask(), rbtrendimages.cpp 22, the
 *     classifier), else the colour }: the texture's own format, so
 *     Carrottus GPU's reading of it (S118: "taken in #format") and a later
 *     refusal of another format (S118's record, Q2) agree.
 *   - result->desc.base = rbt_struct_base(RBT_STRUCT_TYPE_REND_TEXTURE2D_DESC)
 *     after the copy (`result->desc = *desc`), the form of
 *     rbtrendbuffers.cpp 425: the caller's chain is borrowed for the call
 *     only, and the texture keeps no pointer into it.
 *   - src/rbtstructbase.hpp's opening comment ("These refuse any chain:
 *     for every struct but RBTJOBS_SCHEDULER ...") corrected: a call that
 *     takes a chained struct walks its own chain (Rend's particle effect,
 *     cascade fit, material values and now texture desc among them).
 * rbtrend_texture2d_resize(): no change. Its desc comes from
 * crgpu_image_get_desc() (rbtrend_resized_image_desc(), rbtrendimages.cpp
 * 210), which hands back the clear value as created (S118: "the desc as
 * given"), so the new image has the same.
 * No allocation, no new state on the texture: the value lives in Carrottus
 * GPU's image desc.
 *
 * ---------------------------------------------------------------------------
 * Rend's own targets (which take one, and why)
 * ---------------------------------------------------------------------------
 *
 * Every rbtrend_texture2d_create() inside Rend, and whether Rend itself
 * clears it:
 *   - The lit environment's specular and irradiance cubes
 *     (rbtrend_lit_work_texture(), rbtrendlit.cpp 2342 and 2343): cleared
 *     to 0 in every channel where never filled (rbtrendcommands.cpp 6626
 *     to 6639). Chain (0, 0, 0, 0): without it, Carrottus GPU's half turns
 *     those clears (6 a specular mip, and 6) from D3D12's optimized value
 *     to none (Not verified yet: seen only in D3D12's output). The comment
 *     at 6626 ("the clear value every texture is made with ... so D3D12
 *     clears at its fast rate and its debug layer doesn't warn") is
 *     rewritten to say the value is chained for it. rbtrend_lit_work_texture()
 *     gains the value (or NULL) as a parameter; its other callers pass NULL.
 *   - The layered materials' neutral arrays (rbtrendlit.cpp 1894): each
 *     layer cleared to its map's neutral texel
 *     (rbtrend_lit_layered_neutral_texel, rbtrendlit.cpp 1839 to 1844,
 *     cleared at rbtrendcommands.cpp 6603). Chain
 *     that texel, one per map: today each of those clears warns of a
 *     mismatch on D3D12.
 *   - Everything else names none, since Rend never clears it: the
 *     environment's radiance cube, the BRDF table, the atmosphere's tables,
 *     the exposure's textures and the render-target pool's are each
 *     written whole by a pass of Rend's own at CRGPU_LOAD_OP_DONT_CARE
 *     (rbtrendcommands.cpp 3616 to 3634, rbtrendbuiltin.cpp 505), lower
 *     mips by mip generation, DONT_CARE too (rbtrendimages.cpp 1164); the
 *     clouds' textures and the ray tracer's absent guide have no attachment
 *     usage; the lit placeholders and the batch's are never written.
 *   - A framebuffer's created attachments (rbtrendframes.cpp 40, 77) name
 *     none: what they are cleared to is the caller's, given at each
 *     rbtrend_framebuffer_clear_colors() / _clear_depth(), and
 *     RBTREND_FRAMEBUFFER_DESC has no place for it. A caller wanting a
 *     colour attachment's value named makes the texture itself, chained,
 *     and hands it over as `existing_texture`; the depth attachment can't
 *     be. No caller in the workspace creates a framebuffer depth
 *     attachment (2026-12-16); carded when one needs its value named.
 *
 * ---------------------------------------------------------------------------
 * ABI and versions
 * ---------------------------------------------------------------------------
 *
 * Additions only, no break: a new struct (RBTREND_TEXTURE_CLEAR_VALUE,
 * size 40, align 8: the base 16, the colour 16, depth 4, stencil 4) and a
 * new enumerator (5062); no existing struct's size, field or offset
 * changes (RBTREND_TEXTURE2D_DESC stays 56), no function is added or
 * changed in its signature; check.sh --update-abi writes the two
 * additions. A behaviour change: rbtrend_texture2d_create() takes a chain
 * it refused (RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN) before, so a caller
 * that chained one by mistake is now refused only for another type. And,
 * with S118 in the same change: a target with none chained has no
 * optimized value on the backend that reads one, so one cleared to zero
 * goes from D3D12's optimized clear to its ordinary one, expected to warn
 * (Not verified yet), until its caller chains the value. No
 * version raise: 0.3.0 is untagged, and its first tag holds it ("Since
 * 0.3.0"). What 1.0 freezes: the struct's layout and its meaning
 * (a hint, never a value a clear uses). Built in the same change as
 * Carrottus GPU's half (S117 a: "approved and built together"), with
 * Rend's own targets above, so no clear of Rend's starts warning between
 * the two.
 *
 * ---------------------------------------------------------------------------
 * Tests (none runs now; each is built with the draft)
 * ---------------------------------------------------------------------------
 *
 * In rabbittustests' GPU suite (tests/rbtrend_gpu_tests.c), every adapter,
 * every validation mode; each new test with its RUN() line, the file-top
 * entry and a README row:
 * 1. test_texture_clear_value_refused: each refusal above, its result and
 *    message, out_texture NULL after: another struct type chained, the
 *    value chained twice, the value on a SHADER_RESOURCE-only texture,
 *    color[2] NaN on a colour format, depth NaN, -0.5 and 1.5 on D32, a
 *    stencil of 256 on a stencil format the adapter has (D32S8 on RADV,
 *    which lacks D24S8). Accepted: a NaN color on D32 and a stencil of 256
 *    on D32_FLOAT (members not read aren't checked).
 * 2. test_texture_clear_value_handed: an R8G8B8A8_UNORM render target
 *    chained (0.2, 0.4, 0.6, 1), a D32_FLOAT depth target chained 0.5, a
 *    stencil format chained 0.5 and 0x5A: crgpu_image_get_desc() of
 *    rbtrend_texture2d_get_crgpu_image() (every backend copies the desc
 *    whole) gives the texture's format and that value; again after
 *    rbtrend_texture2d_resize(); a texture with none chained gives a zeroed
 *    clear value; get_desc hands back `base.next` NULL. Then each cleared
 *    by a pass's CLEAR to its value: the colour read back, the depth drawn
 *    through a sampled D32 view into RGBA8 (Rend has no depth readback),
 *    0.5 within 1/255. The pixels guard against regression on every
 *    backend; they don't see the hint.
 * 3. [CHANGED] test_struct_bases (rbtrend_gpu_tests.c 11275 to 11279): its
 *    texture desc's chain of another type now refused with the new
 *    message (and its README row, 91).
 * 4. The suite's targets that a test clears to one value, zero included
 *    (under S118 a zero clear with none named is expected to warn too),
 *    chain it: each helper that makes a target (make_texture, make_target,
 *    make_texture_sized, reflect_texture, make_hdr_target,
 *    make_cleared_target, the kits) takes a const RBTREND_TEXTURE_CLEAR_VALUE *
 *    or NULL. A target cleared to several values chains none. The list, by
 *    site: the record, lens 3.
 * Which warnings are whose (inference until a Windows pass breaks the count
 * down by test): the 96 [820]s fit Rend's layered neutral arrays, 2 runs
 * of 3 maps of RBTREND_LIT_LAYERED_MAX_LAYERS (16) layers, each cleared by
 * ClearRenderTargetView to a texel never zero; the suite's own clears go
 * through BeginRenderPass, which warned of no mismatch on 2026-10-17 (the
 * suite's README). So the prompt's "layered targets naming theirs" is read
 * as those arrays (Rend's own, above) first, the suite's targets second.
 * Seen failing first, in this order: the declarations (the struct, 5062)
 * built first so the tests compile; tests 1 and 2 then fail on every
 * backend (each chain refused with UNKNOWN_IN_CHAIN; "another type" passes
 * before and after), on the build machine (Fedora, RADV, Vulkan) first,
 * Metal at the Mac's port pass; then the implementation, and they pass. 3
 * fails at once on the new message. 4 and Rend's own targets change
 * nothing on Vulkan or Metal (the hint is unread there) and can't be seen
 * on the build machine: no getter reaches Rend's arrays or cubes. On
 * D3D12, at a Windows pass at the user's call (X65), with Carrottus GPU's
 * half: the suite registers no message callback and D3D12's backend only
 * prints, so the pass counts the printed [ 820 ] / [ 821 ] lines under
 * each test's name, expected none where a value is named (Not verified
 * yet: S117's condition); any left is a target still unnamed, each named
 * in that pass's record.
 * rabbittus' own tests: rbt_misuse_tests.c is regenerated from abi.txt
 * (no new function, so no new call), and includes every header as C, so
 * the struct compiles as C there; rbtnoalloc_tests needs nothing new (a
 * create, not a frame).
 *
 * ---------------------------------------------------------------------------
 * What was compared
 * ---------------------------------------------------------------------------
 *
 * - Carrottus GPU's half (S118, version 5): the value's meaning, the
 *   format "taken in #format", read only for an attachment image, kept
 *   through crgpu_image_get_desc().
 * - D3D12: D3D12_CLEAR_VALUE (a colour or a D3D12_DEPTH_STENCIL_VALUE,
 *   whose Stencil is a UINT8), pOptimizedClearValue on
 *   CreateCommittedResource and CreatePlacedResource;
 *   ClearDepthStencilView's depth clamped to 0 to 1 (recalled). The
 *   debug layer's message for none: S117's evidence, Not verified yet.
 * - Vulkan: no optimized clear value; VkClearDepthStencilValue's depth
 *   0 to 1 without VK_EXT_depth_range_unrestricted (recalled).
 * - Metal: no optimized clear value; the pass's clearDepth 0 to 1
 *   (recalled).
 * - Hazel: `.refs/` missing on this machine (2026-12-16), not compared.
 */

#if __cplusplus
}
#endif // __cplusplus

#endif /* RBTREND_CLEAR_VALUE_DRAFT_H */
