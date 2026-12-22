/*
 * rbttext_glyph_outline_draft.h - Rabbittus Text: an outline face's glyph
 * as contours of moves, lines, quadratic and cubic segments in font units,
 * counted then filled into the caller's array, with a cap on its segments,
 * the same bits everywhere (card A111, its recommendation taken
 * 2026-12-22 with the user).
 *
 * APPROVED by the user 2026-12-22, version 7 (card A113: Q1 to Q6 as
 * recommended). Not built, not in any target.
 *   Version 1: the first. Version 2, lens 1 (the outline's meaning,
 *   measured against the atlas); 3, lens 2 (untrusted fonts and cost); 4,
 *   lens 3 (the tests); 5, lens 4 (results, ABI, the whole); 6, lens 5
 *   (the whole against the card, last); 7, the approval's Q3: a fill whose
 *   two draws differ leaves 0s, never unspecified elements.
 *   Findings: the workspace's prompts/owed_drafts_15_a111_record.md.
 * One call, one frozen struct and one enum added, and text in rbttext.h's
 * file comment and rbtcore.h's RBT_RESULT_LIMIT; no field, code or struct
 * type added, no layout changed (rabbittus 0.3.0, untagged).
 *
 * Written against include/text/rbttext.h and include/rbtcore.h as read on
 * 2026-12-22 (rabbittus 0.3.0, untagged, commit 379da2b, the tree clean),
 * src/text/rbttext_atlas.cpp (outline_builder and the draw callbacks,
 * rbttext_glyph_render(), check_generate_face()), src/text/rbttext.cpp
 * (the face's hb_font_t, its scale set to units_per_em), abi.txt, and
 * HarfBuzz 14.6.0 as the build fetches it (build-linux-vulkan/_deps/
 * harfbuzz-src/src: hb-font.h, hb-ot-font.cc's hb_ot_draw_glyph_or_fail(),
 * hb-draw.hh, hb-limits.hh, OT/glyf/glyf.hh and Glyph.hh,
 * hb-cff-interp-cs-common.hh, OT/Var/VARC/VARC.hh and VARC.cc, hb-ot-color.h,
 * hb-machinery.hh, OT/glyf/path-builder.hh, OT/Color/COLR/COLR.hh,
 * OT/Color/sbix/sbix.hh, OT/Color/CBDT/CBDT.hh, hb-ot-var-gvar-table.hh).
 *
 * Every item below is marked [ADDED], [CHANGED] or [REMOVED]; nothing
 * unmarked changes. It compiles after rbttext.h (the form of
 * ../carrottus/drafts/built/crnet_http_address_policy_draft.h, lines 25 to
 * 39): the [ADDED] enum, struct and call are declared here as they would
 * read, since rbttext.h declares none of them; [CHANGED] text in rbttext.h's
 * file comment is a comment, as it would read; a layout check at the end is
 * the draft's only, not part of the change. Checked with
 *   clang/gcc -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -I include -x c
 *   clang/g++ -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -I include -x c++
 * (no macro set beyond rbttext.h's own).
 *
 * ---------------------------------------------------------------------------
 * Why
 * ---------------------------------------------------------------------------
 *
 * Rabbittus Text hands out an outline face's glyphs only as distance-field
 * images (rbttext_generate_glyph(), the atlas), and a stroke face's as line
 * segments (rbttext_face_get_glyph_strokes(), rbttext_layout_get_strokes()).
 * A caller that writes text as vector paths (a page description, a cutter,
 * an engraver, a mesh) needs the outline itself: what HarfBuzz's draw
 * callbacks give inside rbttext_atlas.cpp today, where it becomes an
 * msdfgen shape and is gone. Rebuilding it above would mean a second font
 * reader beside the face, with its own variations and its own limits, and
 * outlines that could differ from the glyphs the atlas draws.
 *
 * So one call on the face: the glyph's contours as an array of segments in
 * font units, the kinds the fonts themselves hold (TrueType's quadratics,
 * CFF's cubics) and the moves and closes between contours, with nothing
 * flattened, hinted or rescaled, so a caller scales and writes them as
 * they are. Count then fill, as rbttext_layout_get_strokes() is, so the
 * caller owns the memory and nothing crosses as a callback. A cap on the
 * segments, required, as the face desc's caps and `max_edges` are
 * (CONVENTIONS.md, "Limits come from data"), since the font decides the
 * count and a VARC glyph reaches millions from a small file. HarfBuzz's
 * silent cuts are refused or told apart, never handed on as a whole glyph.
 *
 * ---------------------------------------------------------------------------
 * The call's contract, in full
 * ---------------------------------------------------------------------------
 *
 * Header text is the call's Doxygen below and the [CHANGED] items; the rest
 * of this section is the draft's reasoning.
 *
 * What is drawn. The glyph as rbttext_generate_glyph() draws it before its
 * distance field: HarfBuzz's own outline of it (VARC first, then glyf,
 * CFF2, CFF, as hb_ot_draw_glyph_or_fail() tries them), at the face's
 * variations, unhinted, with no synthetic bold or slant (the face sets
 * neither), at no size. HarfBuzz is given the same live budget as the
 * atlas's builder: started at the build's HB_BUDGET_GLYPH (2^24, set by
 * CMakeLists.txt and checked at configure, card A106), never lower.
 *
 * Coordinates. Font units: the font's design units, RBTTEXT_FACE_METRICS's
 * `units_per_em` to the em; x right, y up, the origin on the baseline at
 * the glyph's pen position, placed by the left side bearing as HarfBuzz
 * places a glyf glyph (hmtx's lsb, not the stored xMin). The face's hb_font_t
 * has its scale at units_per_em, so HarfBuzz's multipliers are exactly 1:
 * a static TrueType font's points are its integers or, where TrueType
 * implies an on-curve point between two off-curve ones, their midpoint (a
 * half), exactly; a CFF font's are its charstring's values as HarfBuzz sums
 * them; a variable face's carry their deltas' fractions, unrounded. Every
 * zero is written +0 (-0 never reaches the caller). A caller
 * wanting em units divides by `units_per_em` itself (rbttext.h's other
 * font-space values are em units; these are not, so nothing is rounded
 * twice).
 *
 * Every point finite, or the glyph refused: HarfBuzz computes a VARC
 * glyph's points through nested float transforms (VARC.cc:233-281), whose
 * scales and deltas a font can multiply past a float's range (TrueType's and
 * CFF's can't leave it); any coordinate that isn't finite, a control
 * point's and NaN included, is RBT_RESULT_TEXT_NOT_A_FONT, nothing written.
 * A finite one may be of any magnitude (a glyf composite reaches about
 * 1e24): a caller scaling them checks its own range (the record's Q5).
 *
 * Contours. Each starts with a MOVE and ends with a CLOSE; between them at
 * least one LINE, QUADRATIC or CUBIC segment, and the last of them ends
 * exactly at the MOVE's point (the same bits, -0 written +0). The MOVE is
 * written at a contour's first segment, not at HarfBuzz's move_to (14.6.0
 * calls it only there, hb-draw.hh's start_path(); 15.0.0 gives a one-point
 * contour as a move and a close), so a contour with no segment never
 * reaches the caller on any pin. HarfBuzz closes every
 * contour itself with a line back to its start where its last point
 * differs (close_path(), also at a move_to and at the draw's end). So every
 * contour is closed, and a caller writing a path may write the CLOSE as a
 * close-path or drop it. A segment whose points all equal its start is kept
 * as the font draws it (it changes no fill).
 *
 * Winding and overlaps as the font gives them: TrueType's outer contours
 * run clockwise, CFF's counter-clockwise, and contours may overlap
 * (variable fonts' commonly do). Filled by the nonzero winding rule, as
 * TrueType and CFF define a glyph, the outline is the glyph. It is the
 * outline the atlas makes its distance field from, and away from overlaps
 * they agree: measured (the record, lens 1) at every pixel centre over half
 * a pixel from an edge, 104,000 of them in the test fonts at 64 and 128
 * pixels an em, none differs but 42 in the variable font's 'b', whose two
 * outer contours overlap, where msdfgen's overlapping contour combiner (a
 * per-contour heuristic, not a fill rule) leaves pixels inside under half
 * alpha. So the outline, not the image, is the glyph's shape (the record's
 * Q4). Under the even-odd rule overlaps would show as holes; the header
 * says nonzero.
 *
 * A glyph with no outline, each told apart:
 *   - empty by design (a space): RBT_RESULT_OK, `out_count` 0;
 *   - bitmap or colour only: it draws nothing, and the face gives it as
 *     colour layers (COLR v0: hb_ot_color_glyph_get_layers() above 0; v1:
 *     hb_ot_color_glyph_has_paint(), which reads v1 only) or as a PNG bitmap
 *     (sbix or CBDT: hb_ot_color_glyph_reference_png() non-empty), or
 *     HarfBuzz fails it in a face with no glyf, CFF or CFF2 table:
 *     RBT_RESULT_UNSUPPORTED (every glyph of such a face, a space
 *     included), `out_count` 0 (rbttext.h's "an outline kind
 *     Rabbittus Text doesn't read"). A colour or bitmap glyph that also draws
 *     an outline (a font's monochrome form) gives that outline, OK;
 *   - failed: hb_font_draw_glyph_or_fail() returns false (a glyf or CFF
 *     glyph HarfBuzz can't read) in a face with an outline table, the
 *     budget not spent: RBT_RESULT_TEXT_NOT_A_FONT, `out_count` 0. Today's
 *     atlas calls hb_font_draw_glyph(), which can't tell this from a space;
 *     the outline call uses the _or_fail form;
 *   - cut short by the budget: the live budget is at or below 0 after the
 *     draw, not by the cap's refusal (a glyph that spends it to exactly 0 is
 *     refused too, though drawn whole: CFF leaves a cut glyph at exactly 0,
 *     and the two can't be told apart). HarfBuzz reports that as a failure
 *     for glyf (hb_budget_spend() left negative) and CFF (the charstring's
 *     operators capped at the budget, then charged back to exactly 0, after
 *     part of it was drawn), and as success with the rest left out for VARC
 *     (OT/Var/VARC/VARC.cc:478-480: "Out of budget: draw nothing, but signal
 *     success"; rbttext_atlas.cpp:24-27). Every one is RBT_RESULT_LIMIT,
 *     `out_count` 0, never a part of the glyph.
 *
 * Not told apart, and why (each as rbttext_generate_glyph() draws it, so
 * what is printed is what the atlas shows): a VARC glyph's component past
 * HarfBuzz's nesting depth (64), past its 16,384 component visits, on a
 * cycle, or whose leaf fails, each left out with success reported
 * (VARC::get_path_at()). In a face with a VARC table every glyph is drawn
 * through it, a plain one as its leaf (VARC.cc:470-500), so the budget's
 * VARC form applies to every glyph there; and a leaf that fails part-drawn
 * is drawn again by glyf (hb-ot-font.cc:920-924), so such a glyph may be
 * refused as past the cap rather than as TEXT_NOT_A_FONT. A glyph given as
 * a bitmap other than PNG (sbix JPEG or TIFF, EBDT, CBDT's other formats)
 * that draws nothing is OK, 0, as a space; so is a PNG only in a strike
 * other than the largest (the probe's, with no size set) or behind more
 * than 8 sbix 'dupe' links, and one whose probe blob fails to allocate.
 * HarfBuzz's own allocation
 * failing inside a draw is reported as a glyph it can't draw
 * (TEXT_NOT_A_FONT) or, for glyf's or VARC's scratch (glyf.hh:582-583,
 * VARC.hh:231-232), as an empty success, OK, 0; a table whose lazy load
 * fails at a face's first draw is kept as absent for the face's life
 * (hb-machinery.hh:229-233), so every later outline of that face is
 * TEXT_NOT_A_FONT. (Whether a face has a glyf, CFF or CFF2 table is read
 * from its table directory, allocating nothing.) A glyf glyph whose data
 * ends inside its header is drawn as empty, OK, 0, as a space. Telling
 * these would take a
 * changed copy of HarfBuzz (the record's "For the user", Q2).
 *
 * The cap. `max_segments` counts every segment the call would write, of
 * every kind, MOVE and CLOSE included, as it is drawn; the segment that
 * would take the count past it is refused there, RBT_RESULT_LIMIT, and the
 * live budget set to 0, so HarfBuzz stops at its next check of it: after
 * the rest of a glyf glyph's points, a CFF charstring's end or a VARC
 * leaf's end (1,002 callbacks after a refusal at 100, measured). Every
 * callback after the refusal returns at once (as the atlas's builder's).
 * The cap bounds what is written, not the work: the budget does.
 * Not the count rbttext.h's "Edges" makes: here none is dropped and none
 * counts 3. For one glyph, its edges are at most 3 times its LINE,
 * QUADRATIC and CUBIC segments, so a glyph whose outline is within
 * `max_segments` S is never refused by a `max_edges` of 3 * S.
 *
 * Results and `out_count`, in the order they are found (the draw's checks
 * after the arguments'):
 *   - the arguments, in parameter order (below): their codes, `out_count`
 *     0 where it isn't NULL;
 *   - past the cap: RBT_RESULT_LIMIT, `out_count` UINT32_MAX;
 *   - the budget spent: RBT_RESULT_LIMIT, `out_count` 0;
 *   - a point not finite: RBT_RESULT_TEXT_NOT_A_FONT, `out_count` 0;
 *   - a failed draw, then no outline (colour, a PNG bitmap): as listed above;
 *   - @p capacity above 0 and below the count: RBT_RESULT_LIMIT,
 *     `out_count` the count, nothing written;
 *   - (a fill's writing pass) another count than the first pass's:
 *     RBT_RESULT_OUT_OF_MEMORY, `out_count` 0 (below);
 *   - else RBT_RESULT_OK, `out_count` the count, and with @p capacity above
 *     0 the first count elements of @p segments written.
 * So a LIMIT's `out_count` tells its three kinds apart: UINT32_MAX the cap,
 * 0 the budget, anything else a short capacity (which is never 0, since a
 * count of 0 fits any capacity). A fill sized from an earlier count sees
 * LIMIT with another count only where HarfBuzz's allocation failed in one
 * draw; asking again with the new count is the answer. A count that would
 * reach UINT32_MAX is
 * past the cap whatever `max_segments` is; the budget keeps every count
 * under 2^25 (below), so this is a definition, not a case a font reaches.
 *
 * Nothing is written on any refusal. A refusal is often found only at the
 * draw's end (the budget, a last point, a failure), so a fill (@p capacity
 * above 0) draws the glyph twice: once counting and checking, writing
 * nothing, then again writing, once the first pass has found the count
 * within @p capacity. The face never changes and HarfBuzz's draw is
 * deterministic, so both passes give the same segments, but for HarfBuzz's
 * scratch: it is taken for each draw, and made anew while draws overlap,
 * and its allocation failing draws nothing (above). So the writing pass
 * counts every segment HarfBuzz gives, writing only the first pass's count,
 * and any difference from that count (either way: a VARC leaf's points
 * failing to allocate in the first pass leaves it out, success reported) is
 * RBT_RESULT_OUT_OF_MEMORY,
 * `out_count` 0, and every element the writing pass wrote is set to 0 before
 * the call returns (every byte; a kind of 0 is no kind), the rest untouched:
 * the one refusal that may change the array, to a stated value (Q3, b; card
 * A116, since CONVENTIONS.md asks that a failed call change nothing). A
 * caller that counts first, then fills, draws the glyph three times:
 * microseconds for a text glyph. Each draw's work is bounded by the budget,
 * not the cap: at most HB_BUDGET_GLYPH (2^24) of HarfBuzz's units, under
 * 2^25 segments (two-point contours give about one a unit), about 40 ms a
 * draw on the build machine (Release; 18 ms measured for 8.1 million units),
 * so about 0.1 s for the three, a glyph of a hostile face; a font can spend
 * it all with no segment (one-point contours), which the cap never sees.
 *
 * Memory. The call allocates nothing of Rabbittus Text's: the builder is on
 * the stack and the segments go to the caller's array. HarfBuzz keeps its
 * drawing scratch on the face's font (glyf's and gvar's point buffers,
 * grown to the largest glyph drawn, up to HarfBuzz's 200,000-point cap on
 * a composite and a simple glyph's 65,535, several MB; a variable face's
 * cache; a VARC glyph's scratch), made at a face's first draw and again
 * while draws overlap, kept until the face is destroyed; the cap bounds
 * none of it. The first colour query on a face makes HarfBuzz's colour
 * tables once, and an empty glyph's outline in a face with PNG bitmaps
 * allocates and frees one HarfBuzz blob each time. So drawing outlines one
 * at a time after the first allocates nothing but that blob
 * (rbtnoalloc_tests, below, over a face without bitmaps). It returns
 * RBT_RESULT_OUT_OF_MEMORY only for the two passes' mismatch above;
 * HarfBuzz's other failures are as "Not told apart" says.
 *
 * Threads. Only reads the face, as rbttext_generate_glyph() does (its
 * hb_font_t is drawn from concurrently today), so it may overlap any other
 * call that only reads the face, itself included; no Debug overlap check,
 * as no Thread:-marked call has one.
 *
 * The same bits everywhere. Rabbittus Text is built without contraction and
 * HarfBuzz's draw is plain float arithmetic but for a VARC glyph's rotation
 * and skew (sincosf, tanf: card A110, open). The call promises what
 * rbttext_generate_glyph()'s pixels promise, in the same words, so whatever
 * A110 decides for one holds for the other: the header says "the same
 * face and glyph give the same segments on every platform, as
 * rbttext_generate_glyph()'s pixels". If A110 takes an exception, it is
 * written once beside generate's promise and this sentence points to it.
 *
 * ---------------------------------------------------------------------------
 * [CHANGED] rbttext.h's file comment
 * ---------------------------------------------------------------------------
 *
 * In the opening list, "or for a single-stroke face the strokes as line
 * segments" becomes, as it would read:
 *
 *   (MTSDF) to draw them from, or their outlines as contours of lines and
 *   curves, or for a single-stroke face the strokes as line segments.
 *
 * The @brief gains ", and their outlines"; RBTTEXT_FACE_KIND_OUTLINE's
 * "drawn from an atlas's distance fields" gains "or taken as outlines
 * (rbttext_face_get_glyph_outline())"; "Layout space, for everything
 * Rabbittus Text produces" becomes "for everything else Rabbittus Text
 * produces (but a glyph's outline and a stroke face's polylines)": a fix
 * too, since it is already untrue of rbttext_face_get_glyph_strokes() (em
 * units, y down).
 *
 * "@par Coordinates": "Two spaces" becomes "Three spaces", with a third
 * item after "Font space". Why: the outline's points are in the font's own
 * units, which nothing else in the header is.
 *
 *   - Font units, for a glyph's outline (rbttext_face_get_glyph_outline()):
 *     the font's design units, RBTTEXT_FACE_METRICS's `units_per_em` to the
 *     em, y up, the origin on the baseline at the glyph's pen position; a
 *     variable face's points at its variations, their fractions kept.
 *
 * "@par Threads", the list of calls that only read a face, gains one, as it
 * would read: "... generating glyphs with rbttext_generate_glyph(), taking
 * their outlines with rbttext_face_get_glyph_outline(), inserting into
 * atlases (each its own) and the face and chain getters." Why: every call
 * that may overlap is listed there and marked.
 *
 * "@par Results", RBT_RESULT_LIMIT's item gains, after "`max_edges`
 * (counted as it is drawn),": "a glyph's outline past
 * rbttext_face_get_glyph_outline()'s `max_segments`, or past the work
 * budget a glyph is drawn within (HarfBuzz's, 2^24 of its units, fixed by
 * the build, the one rbttext_generate_glyph() draws within)," and its
 * closing words become "the caller's bound or the build's, compared with
 * what the file lays out or what reading it makes, so it is told apart from
 * RBT_RESULT_TEXT_NOT_A_FONT." Why: the budget is the build's bound, not the
 * caller's, and is a LIMIT so that a caller treats it as a cap's refusal (a
 * font too costly), not as a broken file. RBT_RESULT_UNSUPPORTED's item
 * gains "; a glyph given only as a bitmap or colour layers, where its
 * outline is asked for"; RBT_RESULT_OUT_OF_MEMORY's gains "; for
 * rbttext_face_get_glyph_outline(), also a fill whose two draws differ (an
 * allocation HarfBuzz failed without saying so), which may leave the
 * caller's array's first elements 0" (Q3); RBT_RESULT_TEXT_NOT_A_FONT's gains
 * "; for an outline, also HarfBuzz's allocation failing inside its draw,
 * and where it failed loading a table of the face, every later outline of
 * the face".
 *
 * "@par Defaults": "and the generate and atlas descs' `max_edges`" becomes
 * "the generate and atlas descs' `max_edges` and
 * rbttext_face_get_glyph_outline()'s `max_segments`".
 *
 * [CHANGED] rbtcore.h: RBT_RESULT_LIMIT's "Over a limit the caller set"
 * becomes "Over a limit the caller set, or a fixed one the module's header
 * names". Why: the budget is the build's. (A CFF charstring past HarfBuzz's
 * 200,000 operators, with budget left, stays TEXT_NOT_A_FONT, as HarfBuzz
 * fails it as a broken glyph: "Not told apart".)
 */

#ifndef RBTTEXT_GLYPH_OUTLINE_DRAFT_H
#define RBTTEXT_GLYPH_OUTLINE_DRAFT_H

#include "include/text/rbttext.h"

#if __cplusplus
extern "C" {
#endif

/* ---- Faces (after rbttext_face_get_glyph_strokes()) -------------------- */

/* [ADDED] Why: a segment's kind, so one array holds contours of every kind
 * the fonts store, and the moves and closes between them, in draw order. */
/** @brief What one segment of a glyph's outline is
 * (rbttext_face_get_glyph_outline()): every value the call gives, at every
 * version; a new kind would be a new call. Never 0. */
typedef enum RBTTEXT_OUTLINE_SEGMENT_KIND RBT_ENUM_BASE {
	/** Starts a contour at (`x`, `y`). The control points are 0. */
	RBTTEXT_OUTLINE_SEGMENT_KIND_MOVE = 1,
	/** A straight line from the previous point to (`x`, `y`). The control
	 * points are 0. */
	RBTTEXT_OUTLINE_SEGMENT_KIND_LINE = 2,
	/** A quadratic Bezier curve from the previous point through the control
	 * point (`x1`, `y1`) to (`x`, `y`). `x2` and `y2` are 0. */
	RBTTEXT_OUTLINE_SEGMENT_KIND_QUADRATIC = 3,
	/** A cubic Bezier curve from the previous point through (`x1`, `y1`)
	 * and (`x2`, `y2`) to (`x`, `y`). */
	RBTTEXT_OUTLINE_SEGMENT_KIND_CUBIC = 4,
	/** Ends the contour; the segment before it ends at the contour's MOVE
	 * point exactly. Every point is 0. */
	RBTTEXT_OUTLINE_SEGMENT_KIND_CLOSE = 5,
} RBTTEXT_OUTLINE_SEGMENT_KIND;

/* [ADDED] Why: the element of the caller's array the call fills; frozen, as
 * RBTTEXT_SEGMENT is. Every field is written, unused points 0, so two fills
 * of one glyph are the same bytes. */
/** @brief One segment of a glyph's outline, in font units (rbttext.h,
 * "Coordinates"). */
/* Frozen: an element of a caller's array that rbttext_face_get_glyph_outline() fills. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_OUTLINE_SEGMENT {
	RBTTEXT_OUTLINE_SEGMENT_KIND kind; /**< What it is. */
	float x1;                          /**< The first control point's x (QUADRATIC, CUBIC); else 0. */
	float y1;                          /**< The first control point's y (QUADRATIC, CUBIC); else 0. */
	float x2;                          /**< The second control point's x (CUBIC); else 0. */
	float y2;                          /**< The second control point's y (CUBIC); else 0. */
	float x;                           /**< The end point's x (MOVE: the contour's start); 0 for CLOSE. */
	float y;                           /**< The end point's y; 0 for CLOSE. */
} RBTTEXT_OUTLINE_SEGMENT;

/* [ADDED] Why: the outline itself, for a caller writing glyphs as paths;
 * see "Why" above. */
/**
 * @brief An outline face's glyph as contours of moves, lines, quadratic and
 * cubic segments, in font units: the glyph as HarfBuzz draws it, at the
 * face's variations, unhinted, at no size.
 *
 * Each contour is a MOVE, at least one LINE, QUADRATIC or CUBIC segment,
 * the last ending exactly at the MOVE's point, and a CLOSE, in the font's
 * order and winding (TrueType's outer contours clockwise, CFF's
 * counter-clockwise; contours may overlap). Filled by the nonzero winding
 * rule, as TrueType and CFF define a glyph, the outline is the glyph: the
 * outline rbttext_generate_glyph() makes its distance field from, where
 * overlapping contours may leave a pixel or two inside marked outside. A
 * segment whose points all equal its start is kept.
 *
 * With @p capacity 0 (@p segments then may be NULL), only counts them. A
 * fill draws
 * the glyph twice, once to check it and once to write it, so nothing is
 * written on any refusal but RBT_RESULT_OUT_OF_MEMORY, which may leave
 * zeros (below). Refusals are
 * found in this order: the arguments in parameter order, the cap, the
 * budget, a point not finite, a failed draw or a glyph with no outline but
 * colour or a PNG bitmap, @p capacity, a fill's two draws differing.
 *
 * @warning Some cuts HarfBuzz makes without saying so are given as drawn,
 * as rbttext_generate_glyph() draws them: a VARC component past its
 * nesting (64) or its 16,384 visits, on a cycle, or whose leaf fails, is
 * left out; a glyph given only as a bitmap other than PNG, or whose drawing
 * scratch fails to allocate, or a glyf glyph whose data is shorter than its
 * header, is RBT_RESULT_OK with no segments. HarfBuzz's allocation failing
 * inside a draw may show as RBT_RESULT_TEXT_NOT_A_FONT, and where it fails
 * loading one of the face's tables, every later outline of the face is that
 * code.
 *
 * The same face and glyph give the same segments on every platform, as
 * rbttext_generate_glyph()'s pixels.
 *
 * Allocates nothing of Rabbittus Text's. HarfBuzz keeps its drawing scratch
 * on the face, made at the face's first draw (and while draws overlap).
 *
 * Thread: only reads the face; may overlap any other call that only reads
 * it, from any thread, this one included.
 *
 * @param[in]  face         An outline face.
 * @param[in]  glyph        A glyph id of @p face, below its `glyph_count`.
 * @param[in]  max_segments The most segments the outline may have, of
 *                          every kind, MOVE and CLOSE included: not 0;
 *                          UINT32_MAX for no cap but `out_count`'s own
 *                          (below). Counted as the outline is drawn, and
 *                          a glyph past it refused there. It bounds what is
 *                          written, not the work, which a budget of the
 *                          build bounds (rbttext.h, "Results"). A glyph's
 *                          edges (rbttext.h, "Edges") are at most 3 times
 *                          its outline's LINE, QUADRATIC and CUBIC
 *                          segments.
 * @param[out] segments     Receives the segments. May be NULL when
 *                          @p capacity is 0.
 * @param[in]  capacity     How many @p segments can hold: 0 to only
 *                          count; else at least the count, or
 *                          RBT_RESULT_LIMIT.
 * @param[out] out_count    How many segments the outline has; on a
 *                          refusal, as @return says. Never NULL.
 * @param[out] out_error    Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK, @p out_count the count; RBT_RESULT_INVALID_ARGUMENT
 *         for a NULL @p face, a stroke face, a @p max_segments of 0, a NULL
 *         @p segments with a @p capacity above 0, or a NULL @p out_count;
 *         RBT_RESULT_NOT_FOUND if @p glyph is at or past the face's
 *         `glyph_count`; RBT_RESULT_LIMIT with @p out_count UINT32_MAX if
 *         the outline has more than @p max_segments segments (or would
 *         count UINT32_MAX), with @p out_count 0 if drawing it ran out the
 *         work budget a glyph is drawn within (rbttext.h, "Results"), or
 *         with @p out_count the count if @p capacity is above 0 and below
 *         it; RBT_RESULT_TEXT_NOT_A_FONT if a point isn't finite or the
 *         face's outline of the glyph can't be read;
 *         RBT_RESULT_UNSUPPORTED if the glyph has no outline but colour
 *         layers or a PNG bitmap, or the face has no outlines; or
 *         RBT_RESULT_OUT_OF_MEMORY if the fill's second draw gave another
 *         count than its first (HarfBuzz's allocation failing in one),
 *         @p out_count 0, and any element of @p segments it had written
 *         set to 0 (a kind of 0, never a segment's), the others untouched.
 *         On every other result but RBT_RESULT_OK, @p segments is untouched; @p out_count, when not NULL, is 0 unless said
 *         otherwise here.
 *
 * @see rbttext_face_get_glyph_strokes() for a stroke face's glyph.
 */
RBT_RESULT rbttext_face_get_glyph_outline(rbttext_face face, uint32_t glyph, uint32_t max_segments,
                                          RBTTEXT_OUTLINE_SEGMENT *segments, uint32_t capacity, uint32_t *out_count,
                                          RBTTEXT_ERROR *out_error);

#if __cplusplus
}
#endif

/*
 * ---------------------------------------------------------------------------
 * Inside (rbttext_atlas.cpp; no text in the header)
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] The draw callbacks gain a second builder, beside the msdfgen
 * one, for the outline: the same draw funcs object (face->draw) can't take
 * two builders' kinds, so a mode in outline_builder picks, per call, whether
 * a segment becomes an msdfgen edge (the atlas, unchanged) or is counted,
 * checked and, on the writing pass, stored into the caller's array. Each
 * callback's existing atlas path is untouched: a glyph's pixels and edge
 * count don't move (rbttext_bits_tests unchanged, below). The outline mode
 * counts in 64 bits, checks isfinite() on every coordinate, writes each
 * coordinate as v + 0.0f (so -0 is +0), a MOVE at a contour's first
 * segment (a move_to only sets its point) and a CLOSE
 * at close_path() after one. Once refused, each callback returns at once.
 *
 * Order after the draw (outline mode): the cap's refusal (`refused`), then
 * the budget (`budget` <= 0, not refused), then a non-finite point, then
 * hb_font_draw_glyph_or_fail()'s false (UNSUPPORTED where the face has no
 * glyf, CFF or CFF2 table, else TEXT_NOT_A_FONT), then an empty outline
 * with COLR v0 layers, COLR v1 paint or a PNG bitmap (UNSUPPORTED), then
 * the capacity, then (the writing pass) the count written, a mismatch
 * clearing what it wrote (memset over those elements). The
 * bitmap test (hb_ot_color_glyph_reference_png()) is made only for an empty
 * outline in a face that has bitmaps (hb_ot_color_has_png()); it creates a
 * sub-blob, HarfBuzz's allocation, freed before the call returns.
 *
 * Not changed: rbttext_glyph_render() keeps hb_font_draw_glyph() and draws
 * a budget-cut glyph as HarfBuzz leaves it (the record's Q1).
 *
 * ---------------------------------------------------------------------------
 * ABI
 * ---------------------------------------------------------------------------
 *
 * Read against abi.txt (2026-12-22): additions only. One function,
 * rbttext_face_get_glyph_outline(); one enum, RBTTEXT_OUTLINE_SEGMENT_KIND
 * (4 bytes, RBT_ENUM_BASE); one frozen struct, RBTTEXT_OUTLINE_SEGMENT, 28
 * bytes, 4-aligned, the same on every target (checked below). No existing
 * declaration, layout, value or code changes; no new RBT_RESULT or
 * RBT_STRUCT_TYPE. Not a break. No version raise: 0.3.0 is untagged and the
 * addition goes in it (rbtcore.h, "Version"). At 1.0 the struct and the
 * enum's five values freeze; a new segment kind would be a new enumerator a
 * caller of 1.0 doesn't know, so it is never added to this call: a new
 * kind is a new call. `./check.sh --update-abi` and the misuse generator at
 * the build.
 *
 * Existing callers: every caller of rbttext.h in the workspace (each
 * repository's, by a grep for rbttext_ on 2026-12-22) calls nothing that
 * moves; additions only, so no deps.lock changes until a caller calls the
 * new function.
 *
 * ---------------------------------------------------------------------------
 * Tests (none runs now)
 * ---------------------------------------------------------------------------
 *
 * Each first seen failing on the build machine (Fedora,
 * rabbittus-linux-vulkan, Debug; -fuzz, -tsan where named): at link (the
 * call missing), then with a stub drawing nothing and returning OK, 0, each
 * behavioural test failing on its own CHECK (the bits CRC recorded 0, the
 * no-allocation scenario given a malloc in the stub), then as named. Not
 * verified yet: macOS, iOS and Windows, at their passes. Every refusal's
 * @p segments is a sentinel array (0xA5 bytes) and `out_count` starts
 * 0xA5A5A5A5, both checked after it; a fill's elements past the count stay
 * sentinel, and capacity 0 with a sentinel array leaves it untouched.
 *
 * New fonts beside tests/data/rbttext/make_varc_edges.py, made with fontTools
 * 4.61.1 (its pin; each made at lens 3 in a scratch folder and checked with
 * HarfBuzz), their commands and provenance in NOTICE.md:
 *   - rbttext_test_cff.otf and rbttext_test_cff2.otf (make_outline_fonts.py):
 *     a square and an 'o' of cubics (two contours, counter-clockwise outer);
 *   - rbttext_test_color.ttf (the same script): glyf, 'a' empty with COLR v0
 *     layers, 'b' an outline with a COLR layer, 'c' empty with a CBDT PNG
 *     (ttx XML: fontTools has no CBDT builder), 'd' empty with a COLR v1
 *     paint, 'e' empty with an sbix PNG, 'f' empty with an sbix 'jpg ';
 *     rbttext_test_cbdt.ttf, CBDT only, no glyf;
 *   - rbttext_varc_budget.ttf (make_varc_budget.py, 7 KB): 'a' nests 64 x 64
 *     references to a leaf of 3,000 one-point contours and a square (4,096
 *     visits, under HarfBuzz's 16,384; about 24 million of budget, over
 *     2^24), so the budget runs out after about 17,000 segments;
 *   - rbttext_varc_huge.ttf (the same script): 60 nested components each
 *     scaling by 8 over a square at 30,000 units: NaN points, measured.
 *
 * In tests/rbttext_tests.c (C, the public API), font A's 'a' the square:
 *   - outline_arguments: NULL face, a stroke face, max_segments 0, NULL
 *     segments with capacity 1, NULL out_count: INVALID_ARGUMENT; glyph at
 *     glyph_count and UINT32_MAX: NOT_FOUND; a glyph past the count with
 *     max_segments 0: NOT_FOUND (parameter order); out_count 0 each.
 *   - outline_square: count 6 (MOVE, 3 lines, the closing line, CLOSE), the
 *     font's integers, y up, unused fields 0, at capacity 6 and 100 alike.
 *   - outline_quadratic: the edges font's quadratic 'y' (3) and 'w' (4), and
 *     the variable 'a' at its default: a coordinate an odd multiple of 0.5.
 *   - outline_cubic: the CFF and CFF2 squares and 'o's, counter-clockwise.
 *   - outline_variable: the variable 'a' at a fractional axis value: a
 *     coordinate not a multiple of 0.5.
 *   - outline_empty: the space and the empty .notdef: OK, 0.
 *   - outline_colour: 'a', 'c', 'd', 'e' UNSUPPORTED; 'b' its outline; 'f'
 *     OK, 0 (not told apart); the CBDT-only font's glyph and space
 *     UNSUPPORTED.
 *   - outline_failed: font A with 'a''s next loca offset moved into its
 *     coordinates: TEXT_NOT_A_FONT; the cut inside its header: OK, 0; the CFF
 *     square's charstring broken: TEXT_NOT_A_FONT.
 *   - outline_budget: the budget font's 'a' at max_segments 1 << 18: LIMIT,
 *     out_count 0; generated at max_edges 1 << 18, OK as today (Q1).
 *   - outline_cap: at 5 LIMIT, out_count UINT32_MAX, the message naming
 *     glyph and cap; at 6 OK; the edges font's 'e' (5,000 one-point
 *     contours, then the square) 6, at 5 LIMIT.
 *   - outline_capacity: capacity 5: LIMIT, out_count 6.
 *   - outline_not_finite: the huge glyph, its count under the cap:
 *     TEXT_NOT_A_FONT, not LIMIT; generate's answer to it recorded beside
 *     (INVALID_ARGUMENT today, blaming pixels_per_em: the record's Q6).
 *   - outline_closed and outline_edges: every glyph of every test font within
 *     OUTLINE_TEST_SEGMENTS (1 << 14), varc_edges' 'a' only counted
 *     (4,008,000): each contour MOVE, at least one segment, CLOSE, closed
 *     exactly; count then fill alike, twice the same bytes; OK at S segments
 *     and generate OK at max_edges 3 * S.
 * tests/rbttext_threads_tests.cpp (C++: it needs threads, the C API only):
 * four threads each taking every glyph's outline of one variable face,
 * beside two generating its glyphs, each result compared with one thread's
 * alone; registered with LABELS threads, rabbittus' first label (its other
 * threaded tests have none: in the record, not fixed here), then
 * `./check.sh --thread-census`; run with rabbittus-linux-vulkan-tsan-debug.
 * tests/rbttext_bits_tests.c: EXPECTED_OUTLINE_CRC, the CRC-32 of the filled
 * segments (little-endian) of the layout's glyphs, the CFF 'o' and the
 * variable 'a' at its fractional value, recorded on the Fedora desktop (GCC
 * 15, x86-64), Debug and Release; no VARC glyph (A110, open).
 * tests/rbttext_allocfail_tests.c, each Nth allocation failed on a fresh
 * face: the variable 'a''s fill (it never reaches the mismatch: its second
 * draw allocates nothing), and a VARC glyph of two different leaves counted
 * then filled: OK whole, OK 0, TEXT_NOT_A_FONT, or OUT_OF_MEMORY, never OK
 * with another count; nothing of ours live after. The fill's array is a
 * sentinel: on OUT_OF_MEMORY each element is all 0 or all sentinel, the 0s
 * first, seen failing with the clearing taken out.
 * tests/rbtnoalloc_tests.c: the variable 'a''s outline again after a first
 * draw, its face at its default with no bitmaps: no allocation, HarfBuzz's
 * included (linked in the executable).
 * tests/rbttext_outline_bench.c, built, not registered (as
 * rbtmathnoise_scale_search.cpp): varc_budget's 'a' (the whole budget), a
 * text glyph, and the atlas's draw before and after the outline mode (a
 * changed hot path), Release, median, minimum and maximum of 11 runs after
 * a warm-up, the numbers in RBTTEXT_TODO.md.
 * tests/rbt_misuse_tests.c: regenerated (zeroes INVALID_ARGUMENT; a
 * destroyed face refused in Debug).
 * tests/fuzz/rbttext_fuzz.cpp: selector 0 also takes, at LOOSE_SEGMENTS
 * (1 << 18, a 7 MB fill, never no cap), the outline of the layout's glyphs
 * and of every glyph id below min(glyph_count, 64); new selector 0 seeds
 * from the new fonts (cff.bin, cff2.bin, color.bin, cbdt.bin,
 * varc_budget.bin, varc_huge.bin), so the CFF interpreters, the COLR, sbix
 * and CBDT readers and VARC's transforms, which the call reaches and the
 * corpus doesn't hold, are mutated from real tables (varc_budget spends the
 * whole budget in about 7 draws a run); a new selector 17 (free: the switch
 * ends at 16), seed font A with this first byte, at max_segments 5, under
 * its glyphs' 6. It checks: no call refused as an invalid argument; a count
 * twice alike; for a count above 0, a fill at count - 1 LIMIT with
 * out_count the count, the sentinel kept; a fill at the count OK, the same
 * count; every point finite, every contour closed, unused fields 0; at the
 * tight cap, a glyph OK at c loosely is LIMIT with UINT32_MAX exactly when
 * c > 5, else the same segments; where 3 * S <= LOOSE_EDGES, a glyph OK at S
 * is not refused for edges by selector 0's own atlas. The header comment's
 * list and checks gain them. Fifteen minutes with rabbittus-linux-vulkan-fuzz;
 * a crash fixed and kept in regressions/.
 *
 * ---------------------------------------------------------------------------
 * What was compared
 * ---------------------------------------------------------------------------
 *
 *   - FreeType's FT_Outline_Decompose() (an FT_Outline from FT_Load_Glyph):
 *     callbacks for move_to, line_to, conic_to and cubic_to, no close (every
 *     contour implicitly closed); at FT_LOAD_NO_SCALE in font units, as
 *     integers, so a variable font's fractions are rounded; y up. Taken:
 *     font units, y up, the font's own curve kinds. Not taken: callbacks
 *     (count then fill as rbttext_layout_get_strokes(), no callback across
 *     the API), rounding.
 *   - DirectWrite's IDWriteFontFace::GetGlyphRunOutline() into an
 *     ID2D1SimplifiedGeometrySink: BeginFigure, AddLines, AddBeziers (cubics
 *     only, quadratics raised), EndFigure(D2D1_FIGURE_END_CLOSED), the fill
 *     mode the sink is told (winding); at an em size, y down, a run's glyphs
 *     placed. Taken: an explicit close, the nonzero rule. Not taken: one
 *     curve kind, a size, a run.
 *   - Core Text's CTFontCreatePathForGlyph(): a CGPath of moveTo, addLine,
 *     addQuadCurve, addCurve and closeSubpath, at the CTFont's point size, y
 *     up, a matrix optional. Taken: the five kinds, exactly these. Not
 *     taken: a size, an allocated path the caller frees.
 *   - Per case, from each API's documentation (no backend at hand, not run):
 *     a glyph id past the face's glyphs is refused by FreeType
 *     (FT_Load_Glyph's FT_Err_Invalid_Argument) and gives Core Text no path;
 *     a bitmap or colour glyph is FreeType's FT_GLYPH_FORMAT_BITMAP with no
 *     outline and Core Text's NULL path, DirectWrite drawing nothing: here
 *     UNSUPPORTED, so it isn't taken for a space. None of the three caps a
 *     glyph or reports a cut: the cap and the budget are this call's own.
 *     FreeType's decomposition and the sinks hand on what was drawn before
 *     an error; here nothing is written on a refusal. Fill rule: FreeType's
 *     FT_OUTLINE_EVEN_ODD_FILL clear for TrueType and CFF, DirectWrite's
 *     winding, Core Text's left to the caller's fill; here nonzero, in the
 *     header. Threads: an FT_Face is one caller's at a time; here the face
 *     is only read, as generate's.
 *   - rbttext_layout_get_strokes() and rbttext_face_get_glyph_strokes():
 *     the count-then-fill form, LIMIT for a short capacity with nothing
 *     written, a frozen element; the face call's place and Thread: line.
 *   - rbttext_generate_glyph(): the face and glyph checks (NOT_FOUND at or
 *     past glyph_count), the cap's form (A106: not 0, UINT32_MAX none,
 *     refused as drawn, LIMIT), the budget, the same-bits promise.
 *   - HarfBuzz 14.6.0: hb_font_draw_glyph_or_fail() and its draw funcs,
 *     the live budget (hb_draw_funcs_set_get_budget_remaining_func()), its
 *     limits (hb-limits.hh: HB_BUDGET_GLYPH 2^24, HB_MAX_NESTING_LEVEL 64,
 *     HB_MAX_GRAPH_EDGE_COUNT 16,384, HB_GLYF_MAX_POINTS and HB_CFF_MAX_OPS
 *     200,000), hb_ot_color_glyph_has_paint(), hb_ot_color_has_png(),
 *     hb_ot_color_glyph_reference_png().
 *   - Hazel: .refs/ missing, not compared.
 */

/* Draft-only layout check, not part of the change. */
#if defined(__cplusplus)
#define RBTTEXT_GLYPH_OUTLINE_DRAFT_ASSERT(c, m) static_assert(c, m)
#else
#define RBTTEXT_GLYPH_OUTLINE_DRAFT_ASSERT(c, m) _Static_assert(c, m)
#endif
#include <stddef.h>

RBTTEXT_GLYPH_OUTLINE_DRAFT_ASSERT(sizeof(RBTTEXT_OUTLINE_SEGMENT_KIND) == 4, "the kind is 4 bytes");
RBTTEXT_GLYPH_OUTLINE_DRAFT_ASSERT(offsetof(RBTTEXT_OUTLINE_SEGMENT, x1) == 4, "x1 @4");
RBTTEXT_GLYPH_OUTLINE_DRAFT_ASSERT(offsetof(RBTTEXT_OUTLINE_SEGMENT, y) == 24, "y @24");
RBTTEXT_GLYPH_OUTLINE_DRAFT_ASSERT(sizeof(RBTTEXT_OUTLINE_SEGMENT) == 28, "a segment is 28 bytes");

#endif
