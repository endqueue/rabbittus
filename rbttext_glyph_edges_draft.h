/*
 * rbttext_glyph_edges_draft.h - Rabbittus Text: a cap on a glyph's edges,
 * set by the caller in RBTTEXT_GLYPH_GENERATE_DESC and RBTTEXT_ATLAS_DESC
 * and checked while the outline is drawn, before msdfgen runs (card A106,
 * part a, decided 2026-12-21 with the user).
 *
 * DRAFT, not approved. Not built, not in any target.
 *   Version 1: the first. Version 2, lens 1 (security and cost); 3,
 *   lens 2 (where the cap sits, what a refusal leaves); 4, lens 3 (the
 *   tests and the fuzz target); 5, lens 4 (results, determinism, ABI;
 *   the early stop met).
 *   Findings: the workspace's prompts/owed_drafts_14_a106_record.md.
 * One field added to each of two descs, in padding they already have (no
 * size changes), text, and no new call, code or struct type (rabbittus
 * 0.3.0, untagged).
 *
 * Written against include/text/rbttext.h and include/rbtcore.h as read on
 * 2026-12-21 (rabbittus 0.3.0, untagged, commit 8c44bc0, card A99's caps
 * built over it and not yet committed), src/text/rbttext_atlas.cpp (the
 * draw callbacks, rbttext_glyph_render(), check_generate_desc(),
 * check_atlas_desc(), add_glyph(), place_glyph(), rbttext_generate_glyph(),
 * rbttext_atlas_insert(), rbttext_atlas_add_layout(), the saved format),
 * abi.txt, HarfBuzz 14.6.0's hb-limits.hh, OT/glyf/Glyph.hh and
 * hb-cff-interp-cs-common.hh, and msdfgen 1.13's core (Shape::normalize(),
 * edgeColoringSimple(), OverlappingContourCombiner, generateMTSDF()).
 *
 * Every item below is marked [ADDED], [CHANGED] or [REMOVED]; nothing
 * unmarked changes. It compiles after rbttext.h (the form of
 * ../carrottus/drafts/built/crnet_http_address_policy_draft.h, lines 25 to
 * 39): the structs whose fields are [ADDED] are written whole in a
 * comment, as they would read, since rbttext.h already declares them; the
 * layouts are checked by draft-only mirrors at the end (not part of the
 * change); [CHANGED] text on a declaration the header already makes is a
 * comment. Checked with
 *   clang/gcc -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -I include -x c
 *   clang/g++ -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -I include -x c++
 * (no macro set beyond rbttext.h's own).
 *
 * ---------------------------------------------------------------------------
 * Why
 * ---------------------------------------------------------------------------
 *
 * msdfgen's MTSDF costs, per glyph, about the image's pixels times the
 * outline's edges: every pixel measures its distance to every edge (with
 * overlap support, as rbttext_glyph_render() asks, per contour too), and
 * its error correction measures again at the texels it flags. The pixels
 * are the caller's to bound: rbttext_generate_glyph() tells the image's
 * size before it generates (pixels NULL), and an atlas's images are at
 * most a page. The edges are the font's, and no caller sees them before
 * the cost: a font carried with a document can give one glyph as many
 * edges as HarfBuzz will draw, and each is held in memory (an msdfgen
 * EdgeSegment on the heap, about 100 to 140 bytes an edge measured) before
 * anything is generated. HarfBuzz 14.6.0 bounds a glyf glyph at 200,000
 * points and a CFF charstring at 200,000 operators and operands, but a
 * VARC glyph (drawn first, compiled in) reuses such leaves up to 16,384
 * times within one 2^24 budget: about 8 million segments from glyf leaves,
 * 16 million from CFF ones, from a small file. Measured on the build
 * machine (msdfgen at -O3, one thread; the record, lens 1): 15 to 40 ns a
 * pixel an edge, so 200,000 edges at 64 by 64 pixels take 16 s, and 16
 * million about 20 minutes and 1.6 GB. Card A99's face caps bound the
 * file, its tables, glyphs and axes, not one glyph's outline.
 *
 * CONVENTIONS.md's "Limits come from data": the bound is a desc field, not
 * a constant. A caller generating glyphs of fonts it can't vouch for sets
 * the most edges a glyph may have where it says how to generate: the
 * generate desc, for rbttext_generate_glyph() and rbttext_atlas_insert(),
 * and the atlas desc, for the glyphs rbttext_atlas_add_layout() generates.
 * Required (rbttext.h, "Defaults"); a glyph past it is refused with the
 * general RBT_RESULT_LIMIT, naming the glyph and the cap, while it is
 * drawn, before msdfgen runs and before a pixel or a page is touched. A
 * glyph within its cap is generated exactly as today.
 *
 * ---------------------------------------------------------------------------
 * What an edge is
 * ---------------------------------------------------------------------------
 *
 * The edges msdfgen is given: each line, quadratic or cubic segment the
 * font's outline draws (HarfBuzz's draw callbacks, the face's variations
 * applied), but one whose points all equal its start, which is dropped
 * today (it has no direction); and a contour of one or two segments
 * counts 3 a segment, since msdfgen splits each in thirds (one segment in
 * Shape::normalize(), two with one corner in edgeColoringSimple()). So
 * the count is the most edges msdfgen generates over, never fewer, with
 * no geometry but the zero-length test. A contour with no segment counts
 * nothing.
 *
 * [CHANGED] (inside rbttext_atlas.cpp, no text in the header) A contour is
 * added to the shape at its first edge, not at its move_to, so a contour
 * with no edge never reaches msdfgen. Why: msdfgen's overlapping contour
 * combiner keeps a selector per contour and walks them all at every pixel,
 * so 200,000 empty contours beside one square cost more than 200,000 edges
 * would (52 ns a pixel a contour, measured), and an edge cap alone wouldn't
 * bound them; with this, contours are at most the edges. No pixel changes: an empty contour has winding 0 and no
 * distance in any selector, so the combiner never picks it, and
 * edgeColoringSimple() already skips it (its colour sequence unchanged).
 *
 * The count is made by the draw callbacks: each segment adds 1 as it is
 * built, and a contour of one or two closes adding 2 a segment (HarfBuzz
 * calls close_path for every path; the builder also closes at move_to
 * and the draw's end, defensively). A segment that would
 * take the count past the cap isn't built, nor is a contour closed past
 * it: the builder marks the glyph refused and adds no more, so the call
 * holds at most `max_edges` edges. Counted in 64 bits, so UINT32_MAX is
 * never passed. After the draw, out of memory in a callback (today's
 * `failed`, which also stops the count) is answered before the refusal.
 *
 * [CHANGED] (inside rbttext_atlas.cpp) The draw funcs give HarfBuzz the
 * builder's own live budget (hb_draw_funcs_set_get_budget_remaining_func(),
 * since 14.5.0), started at HarfBuzz's own HB_BUDGET_GLYPH (2^24 at the
 * pin): CMakeLists.txt sets it explicitly on rbttext_harfbuzz from one
 * CMake variable and gives the same value to rbttext_atlas.cpp, and
 * configure fails if hb-limits.hh's default no longer reads 1 << 24 (as
 * its HB_EXPERIMENTAL_API check fails), so a glyph within its cap is drawn exactly as today; a refusal sets it to
 * 0, and HarfBuzz skips what is left of a VARC glyph (the glyf glyph,
 * whose points are gathered before its first segment, or the CFF
 * charstring it is in runs on: at most 200,000 points or operators). Never
 * started lower: a budget run out cuts an outline silently.
 *
 * ---------------------------------------------------------------------------
 * RBTTEXT_GLYPH_GENERATE_DESC
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] RBTTEXT_GLYPH_GENERATE_DESC gains one field at its end, in the
 * 4 bytes of padding after `distance_range` (40 bytes on every 64-bit target). As it
 * would read (the fields above it unchanged):
 *
 *   typedef struct RBTTEXT_GLYPH_GENERATE_DESC {
 *   	RBT_STRUCT_BASE base;
 *   	rbttext_face face;
 *   	uint32_t glyph;
 *   	float pixels_per_em;
 *   	float distance_range;
 *   	// [ADDED] Why: the edges msdfgen is given decide its cost with the
 *   	// pixels, and only the font decides them.
 *   	/ ** The most edges #glyph's outline may have (rbttext.h, "Edges"):
 *   	 * not 0; UINT32_MAX for no cap. A glyph with more is
 *   	 * RBT_RESULT_LIMIT, refused while its outline is drawn, before
 *   	 * anything is generated or written. A glyph's time is about its
 *   	 * image's pixels times its edges (tens of nanoseconds each on a
 *   	 * desktop CPU), so the caller chooses it with the image's size.
 *   	 * rbttext_atlas_insert() applies it
 *   	 * too, when it draws the outline to find the image's size; it need
 *   	 * not be the atlas's. * /
 *   	uint32_t max_edges;
 *   } RBTTEXT_GLYPH_GENERATE_DESC;
 *
 * ---------------------------------------------------------------------------
 * RBTTEXT_ATLAS_DESC
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] RBTTEXT_ATLAS_DESC gains one field at its end, in the 4 bytes
 * of padding after `max_pages` (40 bytes on every 64-bit target):
 *
 *   typedef struct RBTTEXT_ATLAS_DESC {
 *   	RBT_STRUCT_BASE base;
 *   	float pixels_per_em;
 *   	float distance_range;
 *   	uint32_t page_width;
 *   	uint32_t page_height;
 *   	uint32_t max_pages;
 *   	// [ADDED] Why: rbttext_atlas_add_layout() generates glyphs itself,
 *   	// with no generate desc of the caller's.
 *   	/ ** The most edges a glyph rbttext_atlas_add_layout() generates may
 *   	 * have, as RBTTEXT_GLYPH_GENERATE_DESC's `max_edges`: not 0;
 *   	 * UINT32_MAX for no cap. Not saved by rbttext_atlas_save() and not
 *   	 * compared by rbttext_atlas_load(), whose desc's value applies to
 *   	 * what the loaded atlas generates after; a loaded glyph is never
 *   	 * drawn again, so never checked. * /
 *   	uint32_t max_edges;
 *   } RBTTEXT_ATLAS_DESC;
 *
 * ---------------------------------------------------------------------------
 * The calls
 * ---------------------------------------------------------------------------
 *
 * Checks, each one `if`, one result, one message, after the desc's
 * existing checks of the same struct (rbttext_atlas.cpp's order):
 *   - check_generate_desc(), after `distance_range`'s: a `max_edges` of 0
 *     is RBT_RESULT_INVALID_ARGUMENT, "desc's max_edges is 0". So in
 *     rbttext_generate_glyph() and rbttext_atlas_insert(), before the
 *     `pixels` checks, as the other fields' are.
 *   - check_atlas_desc(), after `max_pages`'s: "%s's max_edges is 0"
 *     (rbttext_atlas_create()'s "desc", rbttext_atlas_load()'s "desc's
 *     atlas").
 *
 * The refusal, RBT_RESULT_LIMIT, in rbttext_glyph_render()'s first step
 * (the outline drawn), before normalize(), the bounds and the image's
 * size check, so before the 16,384-pixel side is checked (INVALID_ARGUMENT
 * there stays as it is for a glyph within its cap). rbttext_glyph_render()
 * takes the cap and returns the refusal unworded; each caller words it,
 * knowing the owner and, in add_layout, the face index:
 *   - rbttext_generate_glyph(): "glyph %u's outline is over desc's
 *     max_edges of %u edges" (the file's form: "over its max_tables of
 *     %u").
 *     @p pixels and @p out_image untouched (both
 *     are written only on success today; the refusal comes in the call's
 *     first drawing, the size pass, before either).
 *   - rbttext_atlas_insert(): the same message, from its size pass, which
 *     comes before the `pixels_size` comparison and the held-glyph lookup:
 *     a glyph past the desc's cap is refused even if the atlas holds it
 *     (as a wrong `pixels_size` is for a held glyph today). The atlas
 *     unchanged: no page, entry, index slot or dirty rectangle;
 *     @p out_glyph untouched (filled only on success today).
 *   - rbttext_atlas_add_layout(): "glyph %u of the layout's face %u is
 *     over the atlas's max_edges of %u edges" (the face's index in
 *     the layout's chain, which add_glyph() is given beside the face; a
 *     rider: its NOT_FOUND and page-size messages name it the same way). A glyph the
 *     atlas holds is skipped before it is drawn, as today, so never
 *     refused. The glyphs inserted before it stay, as the call's text
 *     says of any failure; the layout's later glyphs are not added, on
 *     this call or any later one with the glyph in it (each draws it to
 *     the cap again). A caller generating fonts it can't vouch for
 *     generates one by one (rbttext_generate_glyph(),
 *     rbttext_atlas_insert()), skipping a refused glyph: the record's Q2.
 *   - Every refusal frees what the drawing built (the shape is the
 *     call's own) and leaves the face as it was.
 *
 * Determinism: the count depends only on the face (its bytes and
 * variations), the glyph and the cap, and is the same on every platform
 * (HarfBuzz pinned, built without contraction; the zero-length test on
 * doubles made alike), but for a VARC glyph that rotates or skews: its
 * coordinates come through each platform's libm (hb-geometry.hh's
 * sincosf and tanf), so HarfBuzz's closing line and the zero-length test
 * may differ by an edge, as its pixels already may (a gap in
 * rbttext_generate_glyph()'s "same bytes" promise, outside this card:
 * the record's Q4).
 *
 * Threads: unchanged. The count is on the call's own builder, so calls
 * that only read a face still overlap (rbttext.h, "Threads").
 *
 * ---------------------------------------------------------------------------
 * The header's own text
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] rbttext.h's "Defaults": "Each face desc's caps are required"
 * reads "Each face desc's caps, and the generate and atlas descs'
 * `max_edges`, are required"; its 0 and largest-value rule then covers
 * them.
 *
 * [ADDED] rbttext.h's file comment gains an "Edges" paragraph after
 * "Defaults", the definition above ("What an edge is", its first
 * paragraph) in the header's words, so both fields point at one place.
 *
 * [CHANGED] rbttext.h's "Results", RBT_RESULT_LIMIT's line: "an atlas over
 * its `max_pages`, a glyph larger than one page" gains "a glyph's outline
 * past its generate or atlas desc's `max_edges` (counted as it is
 * drawn)", a clause of its own before the face caps, whose "claim laid
 * out in the file" it doesn't share.
 *
 * [CHANGED] rbttext_generate_glyph()'s @return: "RBT_RESULT_LIMIT if the
 * glyph's outline has more than `max_edges` edges" before
 * RBT_RESULT_OUT_OF_MEMORY; "a value a field refuses" already covers the
 * 0.
 *
 * [CHANGED] rbttext_atlas_insert()'s @return: RBT_RESULT_LIMIT gains "or
 * its outline has more than the desc's `max_edges` edges".
 *
 * [CHANGED] rbttext_atlas_add_layout()'s @return: "RBT_RESULT_LIMIT as
 * rbttext_atlas_insert()" reads "as rbttext_atlas_insert(), the atlas's
 * `max_edges` in place of the desc's", and (a rider) RBT_RESULT_NOT_FOUND for
 * a glyph past its face's last and INVALID_ARGUMENT for an image over
 * 16,384 pixels a side (add_glyph() returns both today, unlisted);
 * its text gains "A glyph refused stays refused: each call stops at it."
 *
 * Unchanged: the saved atlas's bytes and ATLAS_FORMAT_VERSION (the cap is
 * not saved), RBTTEXT_ATLAS_INFO (it reports settings that shape pixels
 * and pages, and `max_pages` isn't in it either), RBTTEXT_ATLAS_LOAD_DESC,
 * every face desc and call, the layout calls, and the pixels of every
 * glyph within its cap.
 *
 * ---------------------------------------------------------------------------
 * ABI
 * ---------------------------------------------------------------------------
 *
 * Read against abi.txt (2026-12-21: RBTTEXT_GLYPH_GENERATE_DESC size=40
 * align=8, `distance_range` @32; RBTTEXT_ATLAS_DESC size=40 align=8,
 * `max_pages` @32; each with 4 bytes of padding at 36):
 *   - RBTTEXT_GLYPH_GENERATE_DESC: `max_edges` @36, size 40 unchanged.
 *   - RBTTEXT_ATLAS_DESC: `max_edges` @36, size 40 unchanged.
 *   On every 64-bit target, LP64 and LLP64; no 32-bit target is built
 *   (on one, RBT_STRUCT_BASE is 8 bytes and each desc would grow by 4).
 *   - No function, enum, code or struct type added or removed.
 * A break, allowed before 1.0 (rbtcore.h, "Version") and listed with
 * `./check.sh --update-abi` at the build: no size or offset moves, but a
 * caller built against the old header leaves the field as whatever its
 * padding held, so is refused (0) or capped at an arbitrary value,
 * undetected (RBT_STRUCT_BASE has no size and the type is unchanged):
 * harmless only because a caller is built against the header of the
 * library it links; one recompiled without setting the field is refused
 * (a 0). No behaviour break for a desc that sets UINT32_MAX: every glyph
 * generates as today, empty contours included (no pixel changes, above).
 * No version raise: 0.3.0 is untagged, and its first tag holds this with
 * A99's and A105's. From 1.0 the fields are frozen with the structs.
 *
 * Every caller in the workspace sets the field in the build's change:
 * rabbittus' tests/rbttext_tests.c (atlas_desc(), generate_desc() and the
 * descs written out in the tests), tests/rbttext_bits_tests.c (its atlas
 * and generate descs), tests/misuse/misuse_factories.h (its atlas desc),
 * tests/fuzz/rbttext_fuzz.cpp (atlas_settings()), and rabbittustests'
 * tests/rbtrend_gpu_tests.c (its generate desc). tests/rbt_misuse_tests.c
 * calls with zeroes, unchanged; regenerated (`make_misuse_tests.py`), no
 * change expected. No product generates glyphs yet; the first designed to
 * (from fonts a document carries) bounds a glyph's work itself until this
 * is built, and sets the field when it is.
 *
 * ---------------------------------------------------------------------------
 * Tests (none runs now)
 * ---------------------------------------------------------------------------
 *
 * In tests/rbttext_tests.c, through the public API, each first seen
 * failing on the build machine (Fedora, rabbittus-linux-vulkan, Debug):
 * at compile, then, with the fields declared and nothing else changed, as
 * named; "guard" marks one that passes today too. The font builder
 * (TestGlyph, a rectangle or nothing today) gains an outline glyph
 * (contour ends, on- and off-curve points, a codepoint), used only by an
 * edges font of the tests' own, in a Bytes of its own size, so the shared
 * fonts' expected values don't move. Each desc sets every other field
 * valid, so the new check is reached.
 *   - edges_zero: `max_edges` 0 in rbttext_generate_glyph(),
 *     rbttext_atlas_insert(), rbttext_atlas_create() and
 *     rbttext_atlas_load()'s atlas desc: INVALID_ARGUMENT, the field
 *     named, no atlas made. Fails: OK.
 *   - edges_exact: font A's 'a' (4 lines): at `max_edges` 4 OK, the image
 *     as at UINT32_MAX byte for byte; at 3 LIMIT, the message naming
 *     glyph and cap, @p pixels and @p out_image (a sentinel first)
 *     untouched. At a `pixels_per_em` past the 16,384 side: at 4
 *     INVALID_ARGUMENT as today, at 3 LIMIT (the order). Fails: OK at 3.
 *   - edges_short_contours: one quadratic (on, off): 3 OK, 2 LIMIT; a
 *     teardrop (on, off, on, one corner): 6 OK, 5 LIMIT; each beside a
 *     square, the cap at the sum and one under. Fails: OK.
 *   - edges_empty_contours: 5,000 one-point contours, then a square: at 4
 *     OK, its image byte for byte the square's alone. Guard (pixels); the
 *     time with and without them in the build's record, Release.
 *   - edges_insert: a glyph inserted at its cap; then with a desc one
 *     under: LIMIT though held, the atlas's info unchanged, @p out_glyph
 *     untouched; another glyph past the desc's cap: LIMIT, nothing added.
 *     A desc whose cap differs from the atlas's is taken. Fails: OK.
 *   - edges_add_layout: three glyphs of the edges font, the second past
 *     the atlas's cap: LIMIT naming it and its face index, the first held,
 *     the third not; with the second inserted first at no cap, OK (a held
 *     glyph isn't drawn). Fails: OK.
 *   - edges_save_load: two atlases alike but for `max_edges` save the
 *     same bytes; one saved at 4 loads at 1 with every glyph, and its
 *     later add_layout uses 1. Guard (bytes), then fails at the cap's use.
 *   - edges_none: every existing test sets UINT32_MAX and passes
 *     unchanged. Guard.
 * The live budget, which the API can't see (nothing is built after a
 * refusal; only time differs): a VARC font made by fontTools (its command
 * recorded beside it), one glyph referencing a glyf leaf of 1,000 edges
 * 4,000 times: at UINT32_MAX its pixels as today; its time at a cap of
 * 1,000 against no cap read in the build's record, Release. Also a fuzz
 * seed.
 * tests/rbttext_bits_tests.c: each glyph's least cap that is OK (by
 * bisection) recorded beside its bits, so every machine compares the
 * count (determinism); its bits unchanged.
 * tests/rbttext_allocfail_tests.c: the empty-contours glyph, written to
 * a data file by rbttext_tests' write mode (its command recorded), at
 * `max_edges` 3: at every n below the run's allocation count
 * OUT_OF_MEMORY or OK at 0 by 0 (HarfBuzz getting by, listed as the file
 * lists it today), never LIMIT; at the count, LIMIT; nothing live after.
 * tests/fuzz/rbttext_fuzz.cpp: atlas_settings() takes the cap; the
 * existing selectors a large finite one, 1 << 16 (as LFF's points: a VARC
 * glyph at UINT32_MAX reaches 1.6 GB), so the corpus's glyphs read as
 * today. A new selector (16, after card A105's 13 to 15; the next free if
 * A105 isn't built first), its seed font A with its first byte the
 * selector, at `max_edges` 3, under its glyphs' 4: the layout generated
 * into an atlas, then each glyph whose size pass is at most a page
 * generated alone at 3 and at 1 << 16. It checks: no desc refused for
 * `max_edges`; each glyph's result at 3 is its loose result or LIMIT
 * naming max_edges, the same image when OK; through
 * rbttext_atlas_find_glyph(), what the tight atlas holds is held alike by
 * a loose one of the same glyphs (rectangle and page pixels). Fifteen
 * minutes with `rabbittus-linux-vulkan-fuzz`; a crash fixed and kept in
 * regressions/.
 *
 * ---------------------------------------------------------------------------
 * What was compared
 * ---------------------------------------------------------------------------
 *
 *   - Card A99's face caps, as built (drafts/built/rbttext_face_caps_draft.h)
 *     and card A105's SHX caps (rbttext_shx_caps_draft.h, for approval):
 *     the same form, 0 refused, the type's largest for none, the count
 *     made as it is stored, RBT_RESULT_LIMIT naming the cap.
 *   - HarfBuzz 14.6.0: its own per-glyph limits (hb-limits.hh,
 *     HB_GLYF_MAX_POINTS 200,000 over a glyph and its components,
 *     HB_CFF_MAX_OPS 200,000, VARC's 16,384 component visits and
 *     HB_BUDGET_GLYPH 2^24 a glyph), constants of its build no caller
 *     sets; its draw funcs' live budget, which the builder holds.
 *   - msdfgen 1.13: no limit of its own on a shape's edges or contours;
 *     its cost by edges and contours read from generateMTSDF(), the
 *     overlapping contour combiner and MSDFErrorCorrection.
 *   - Hazel: .refs/ missing, not compared.
 */

#ifndef RBTTEXT_GLYPH_EDGES_DRAFT_H
#define RBTTEXT_GLYPH_EDGES_DRAFT_H

#include "include/text/rbttext.h"

/* Draft-only layout check, not part of the change: the descs as they would
 * read, checked against the offsets and sizes under "ABI". */
#if defined(__cplusplus)
#define RBTTEXT_GLYPH_EDGES_DRAFT_ASSERT(c, m) static_assert(c, m)
#else
#define RBTTEXT_GLYPH_EDGES_DRAFT_ASSERT(c, m) _Static_assert(c, m)
#endif
#include <stddef.h>

typedef struct RBTTEXT_GLYPH_EDGES_DRAFT_GENERATE_DESC {
	RBT_STRUCT_BASE base;
	rbttext_face face;
	uint32_t glyph;
	float pixels_per_em;
	float distance_range;
	uint32_t max_edges;
} RBTTEXT_GLYPH_EDGES_DRAFT_GENERATE_DESC;

typedef struct RBTTEXT_GLYPH_EDGES_DRAFT_ATLAS_DESC {
	RBT_STRUCT_BASE base;
	float pixels_per_em;
	float distance_range;
	uint32_t page_width;
	uint32_t page_height;
	uint32_t max_pages;
	uint32_t max_edges;
} RBTTEXT_GLYPH_EDGES_DRAFT_ATLAS_DESC;

RBTTEXT_GLYPH_EDGES_DRAFT_ASSERT(offsetof(RBTTEXT_GLYPH_EDGES_DRAFT_GENERATE_DESC, distance_range) ==
                                     offsetof(RBTTEXT_GLYPH_GENERATE_DESC, distance_range),
                                 "the generate desc's fields before the cap are unchanged");
RBTTEXT_GLYPH_EDGES_DRAFT_ASSERT(offsetof(RBTTEXT_GLYPH_EDGES_DRAFT_GENERATE_DESC, max_edges) == 36,
                                 "the generate desc's max_edges @36");
RBTTEXT_GLYPH_EDGES_DRAFT_ASSERT(sizeof(RBTTEXT_GLYPH_GENERATE_DESC) == 40, "the generate desc is 40 bytes today");
RBTTEXT_GLYPH_EDGES_DRAFT_ASSERT(sizeof(RBTTEXT_GLYPH_EDGES_DRAFT_GENERATE_DESC) == 40,
                                 "the generate desc stays 40 bytes");
RBTTEXT_GLYPH_EDGES_DRAFT_ASSERT(offsetof(RBTTEXT_GLYPH_EDGES_DRAFT_ATLAS_DESC, max_pages) ==
                                     offsetof(RBTTEXT_ATLAS_DESC, max_pages),
                                 "the atlas desc's fields before the cap are unchanged");
RBTTEXT_GLYPH_EDGES_DRAFT_ASSERT(offsetof(RBTTEXT_GLYPH_EDGES_DRAFT_ATLAS_DESC, max_edges) == 36,
                                 "the atlas desc's max_edges @36");
RBTTEXT_GLYPH_EDGES_DRAFT_ASSERT(sizeof(RBTTEXT_ATLAS_DESC) == 40, "the atlas desc is 40 bytes today");
RBTTEXT_GLYPH_EDGES_DRAFT_ASSERT(sizeof(RBTTEXT_GLYPH_EDGES_DRAFT_ATLAS_DESC) == 40, "the atlas desc stays 40 bytes");

#endif
