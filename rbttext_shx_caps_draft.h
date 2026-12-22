/*
 * rbttext_shx_caps_draft.h - Rabbittus Text: caps on an SHX face, set by
 * the caller in RBTTEXT_SHX_FACE_DESC and checked where the file is read
 * (card A105, part a, decided 2026-12-21 with the user).
 *
 * DRAFT, not approved. Not built, not in any target.
 *   Version 1: the first. Version 2, lens 1 (security); 3, lens 2 (the caps
 *   as desc fields); 4, lens 3 (the tests: the early stop met).
 *   Findings: the workspace's prompts/owed_drafts_13_a105_record.md.
 * Four fields added at the end of one desc, text, and no new call, code or
 * struct type (rabbittus 0.3.0, untagged).
 *
 * Written against include/text/rbttext.h and include/rbtcore.h as read on
 * 2026-12-21 (rabbittus 0.3.0, untagged, commit 8c44bc0 with card A99's
 * caps built over it and not yet committed), src/text/rbttext.cpp
 * (rbttext_face_create_shx(), make_stroke_face(), fill_stroke()),
 * src/text/rbttext_cadfonts.cpp (the pen, the SHX reader whole:
 * SHX_MAX_POINTS, SHX_MAX_STEPS, MAX_ARC_DEPTH, shx_run(),
 * shx_command_size(), add_shape(), rbttext_read_shx()), abi.txt, and the
 * model, card A99's drafts/built/rbttext_face_caps_draft.h (LFF's caps).
 *
 * Every item below is marked [ADDED], [CHANGED] or [REMOVED]; nothing
 * unmarked changes. It compiles after rbttext.h (the form of
 * ../carrottus/drafts/built/crnet_http_address_policy_draft.h, lines 25 to
 * 39): the struct whose fields are [ADDED] is written whole in a comment,
 * as it would read, since rbttext.h already declares it; the layout is
 * checked by a draft-only mirror at the end (not part of the change);
 * [CHANGED] text on a declaration the header already makes is a comment.
 * Checked with
 *   clang/gcc -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -I include -x c
 *   clang/g++ -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -I include -x c++
 * (no macro set beyond rbttext.h's own).
 *
 * ---------------------------------------------------------------------------
 * Why
 * ---------------------------------------------------------------------------
 *
 * An SHX file is a program: each shape is commands a turtle runs, and a
 * shape may draw another (code 7, a subshape) up to 8 deep. What it costs
 * is set by what it runs, not by its size. A unifont of a few KiB whose
 * shape calls a shape that calls another, each 20,000 times, asks for
 * about 20,000^8 commands; one whose arcs are halved to a fine tolerance
 * asks for 65,536 points an arc command. Today two constants of the
 * reader's stop it (rbttext_cadfonts.cpp: SHX_MAX_POINTS, 4,194,304 points
 * the font, and SHX_MAX_STEPS, 262,144 commands a glyph), refused as
 * RBT_RESULT_TEXT_NOT_A_FONT, which no caller can change and which don't
 * bound what they are meant to: a code 9 or 13 list counts as one step
 * however long it is (about 32,000 displacements in a 65,535-byte shape),
 * so a glyph's time is bounded only by 262,144 x 32,767 moves, about
 * 8.6 x 10^9, and a font's by 65,504 such glyphs. The file's bytes are
 * capped by nothing but 4 GiB, and the reader finds a codepoint drawn
 * twice by walking every glyph read before, quadratic in the glyphs.
 *
 * CONVENTIONS.md's "Limits come from data": a bound a caller could need to
 * change is a desc field, not a constant at the point of use. A caller
 * reading SHX fonts it can't vouch for (a folder of a person's fonts, one
 * carried with a document) sets, as for LFF (card A99): the bytes, the
 * glyphs, the points, and for SHX a step budget a glyph, since its cost is
 * what it runs. Every cap required (rbttext.h, "Defaults"); a face past
 * one is refused with the general RBT_RESULT_LIMIT, naming the cap and
 * where, before what is past it is stored or run. A face within its caps
 * is read exactly as today. The two constants go.
 *
 * ---------------------------------------------------------------------------
 * RBTTEXT_SHX_FACE_DESC
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] RBTTEXT_SHX_FACE_DESC gains four fields at its end (56 bytes
 * to 80). As it would read (the fields above them unchanged):
 *
 *   typedef struct RBTTEXT_SHX_FACE_DESC {
 *   	RBT_STRUCT_BASE base;
 *   	const void *data;
 *   	uint64_t data_size;
 *   	const uint32_t *high_codepoints;
 *   	uint32_t high_codepoint_count;
 *   	float arc_tolerance;
 *   	float line_gap;
 *   	// [ADDED] Why: the bytes a caller will read, as LFF's; checked
 *   	// before any is.
 *   	/ ** The most bytes an SHX file may have: not 0; UINT64_MAX for no
 *   	 * cap. A #data_size above it is RBT_RESULT_LIMIT, nothing read. * /
 *   	uint64_t max_data_size;
 *   	// [ADDED] Why: a unifont holds up to 65,504 drawing shapes, each
 *   	// run at creation; the glyphs bound the run's count and the face's
 *   	// records.
 *   	/ ** The most glyphs the face may hold from the file (its shapes
 *   	 * that draw a codepoint: numbered 32 or more, and for a shapes 1.0
 *   	 * or 1.1 file below 128 or named by #high_codepoints, and whose
 *   	 * codepoint is one: a surrogate's shape is read past): not 0; UINT32_MAX
 *   	 * for no cap. The face adds `.notdef`, so its `glyph_count` is at
 *   	 * most #max_glyphs + 1. Counted over the file's shapes in its
 *   	 * order before any shape runs: the shape past it is
 *   	 * RBT_RESULT_LIMIT, nothing run, unless an earlier shape repeats a
 *   	 * codepoint (RBT_RESULT_TEXT_NOT_A_FONT). * /
 *   	uint32_t max_glyphs;
 *   	// [ADDED] Why: points are made by running, not read; the cap
 *   	// bounds the face's memory whatever the file asks.
 *   	/ ** The most points the face may hold: not 0; UINT32_MAX for no
 *   	 * cap. Every point counts as it is stored: each vector's or
 *   	 * displacement's end, each polyline's first point, each point an
 *   	 * arc becomes, the second point of a one-point polyline, and every
 *   	 * point a subshape draws, each time it is drawn. The point past it
 *   	 * is RBT_RESULT_LIMIT. Every polyline holds at least 2 points, so
 *   	 * polylines are at most half of it.
 *   	 * @warning Points grow exponentially with a file's subshapes, not
 *   	 * with its size: no cap is for bytes the caller vouches for. * /
 *   	uint32_t max_points;
 *   	// [ADDED] Why: a glyph's time is what it runs; subshapes multiply
 *   	// it with the file's size unchanged.
 *   	/ ** The most steps one glyph may take: not 0; UINT32_MAX for no
 *   	 * cap, the count never compared. A step is each command run, its
 *   	 * ending code 0 and a code 7 included, with each of a subshape's
 *   	 * own commands every time it is drawn; each displacement of a code
 *   	 * 9 list and arc of a code 13 list beside the command's own step,
 *   	 * the ending 0,0 not; and a command code 14 skips, counted as if
 *   	 * run (its list's 0,0 not). A shape of code 9, 1,000 pairs, 0,0 and
 *   	 * code 0 takes 1,002 steps. The step past it is RBT_RESULT_LIMIT. A
 *   	 * font's creation runs at most #max_glyphs times #max_steps steps,
 *   	 * each a bounded amount of work but for its points (#max_points).
 *   	 * @warning Steps grow exponentially with a file's subshapes, not
 *   	 * with its size: no cap is for bytes the caller vouches for. * /
 *   	uint32_t max_steps;
 *   } RBTTEXT_SHX_FACE_DESC;
 *
 * (The doc comments are written "/ **" and "* /" above only so this
 * comment can hold them; in the header they are Doxygen's own.)
 *
 * [CHANGED] rbttext_face_create_shx()'s comment gains, as LFF's: "Each
 * glyph, point or step past the desc's caps ends the call before it is
 * stored or run, so the face's memory and the call's time are bounded by
 * the caps whatever the file claims (the time only with `max_steps`
 * below UINT32_MAX): at most about 32 bytes a point of
 * `max_points` at the call's peak (the reader's arrays and the face's
 * copy), beside the format's own bounds (65,536 shapes)." Its @return, as it would read:
 * "RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a NULL
 * `data`, a `data_size` of 0, a value a field refuses, or a
 * `max_data_size`, `max_glyphs`, `max_points` or `max_steps` of 0; a
 * struct-base code for a wrong `base`; RBT_RESULT_LIMIT for a `data_size`
 * over `max_data_size`, or a file past `max_glyphs`, `max_points` or
 * `max_steps`; RBT_RESULT_UNSUPPORTED for a big font;
 * RBT_RESULT_TEXT_NOT_A_FONT for a file that isn't SHX, a shape cut short
 * or running past its file, a command it doesn't know, subshapes nested
 * past 8 deep, a stack pushed past 16, two shapes drawing one codepoint,
 * or no shape that draws a codepoint; or RBT_RESULT_OUT_OF_MEMORY."
 * ("two shapes drawing one codepoint" is refused today and missing from
 * the list.)
 *
 * The order the call refuses in: the desc's fields in order (the caps
 * after `line_gap`, each 0 its own INVALID_ARGUMENT), then `data_size`
 * over `max_data_size` (LIMIT, nothing read), then the reader as today
 * (4 GiB, the signature, the header, each shape's place in the file), then
 * the pass over the shapes that counts glyphs and finds a codepoint drawn
 * twice, in the file's shape order, whichever comes first (LIMIT or
 * NOT_A_FONT), then each glyph run in that order, its steps and points
 * refused where they pass their caps.
 *
 * Built with it, no header text:
 *   - SHX_MAX_POINTS and SHX_MAX_STEPS [REMOVED] from
 *     rbttext_cadfonts.cpp, and with them the pen's constant-cap path
 *     (pen_t's `caller_cap`, its NOT_A_FONT message): both readers' caps
 *     are the caller's. The messages, as LFF's: "desc's max_steps is
 *     0" (each cap's own); "desc's data_size %llu is over its
 *     max_data_size of %llu"; "shape %u draws U+%04X, which shape %u
 *     drew" (today "two shapes draw U+%04X"); "shape %u: the file holds more than its
 *     max_glyphs of %u glyphs"; "shape %u: the font holds more than its
 *     max_points of %u points"; "shape %u takes more than its max_steps
 *     of %u steps", each %u the glyph's shape (", in subshape %u" added
 *     while one runs), as LFF's names the line. The nesting (8) and the stack (16) stay
 *     constants: bounds of the format's own, beside the code that checks
 *     them, each a named constant (`SHX_MAX_NESTING`, `SHX_STACK_SIZE`,
 *     and `SHX_MAX_SHAPES`, 65,536, the shape numbers' range) in place of
 *     the literals written at their uses today. What the format bounds
 *     is stored before the caps are met: the index of 65,536 shape
 *     numbers (256 KiB, made before the signature is read) and every
 *     shape's place (at most 65,536 x 12 bytes) before the glyph pass.
 *   - A glyph's steps counted in a uint64_t, the step refused when the
 *     count before it is already `max_steps`, so no count
 *     wraps; at UINT32_MAX the comparison isn't made.
 *   - fill_stroke() (shared with LFF) reserves the face's points and
 *     polylines at the reader's exact counts before copying, so the
 *     copy doesn't double past them.
 *   - The step counted where the definition above says: one at each
 *     displacement of code 9's and arc of code 13's loops, and in
 *     shx_command_size()'s list walk for code 14, so a step is a bounded
 *     amount of work.
 *   - The duplicate-codepoint check stops walking every glyph read
 *     before: only a shapes 1.0 file can repeat one (a unifont's
 *     codepoint is its shape number, which add_shape() refuses twice), by
 *     `high_codepoints`; the glyph pass sorts the drawing shapes' codepoints (with
 *     their shape order) and finds a repeat in one walk, ahead of
 *     fill_stroke()'s cmap sort, so it stays NOT_A_FONT, O(n log n) over
 *     the shapes the file has, memory in proportion to them, never to
 *     the cap; the shape refused is the first in file order whose
 *     codepoint an earlier shape drew, as today.
 *
 * ---------------------------------------------------------------------------
 * The header's own text
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] rbttext.h's "Results", RBT_RESULT_LIMIT's line: its list of
 * caps gains `max_steps`, and "the claim laid out in the file before it
 * is compared" reads "compared with what the file lays out or what
 * reading it makes", since SHX's points and steps are made by running.
 *
 * [CHANGED] RBTTEXT_SHX_FACE_DESC's own comment: "Every shape command is
 * read" gains "within the desc's caps"; "shapes 1.0" there and in
 * #high_codepoints reads "shapes 1.0 or 1.1", which the reader takes.
 *
 * Unchanged: every other desc and call, "Defaults" (its caps sentence
 * already covers every face desc), the face's fingerprint, the strokes a
 * face within its caps draws, and every layout and atlas call.
 *
 * ---------------------------------------------------------------------------
 * ABI
 * ---------------------------------------------------------------------------
 *
 * Read against abi.txt (2026-12-21: RBTTEXT_SHX_FACE_DESC size=56 align=8,
 * `line_gap` @48, 4 bytes of padding at 52):
 *   - RBTTEXT_SHX_FACE_DESC: size 56 to 80; `max_data_size` @56,
 *     `max_glyphs` @64, `max_points` @68, `max_steps` @72 (4 bytes of
 *     padding stay at 52, and 4 more at 76).
 *   - No function, enum, code or struct type added or removed.
 * A break, allowed before 1.0 (rbtcore.h, "Version") and listed with
 * `./check.sh --update-abi` at the build: a caller built against the old
 * layout passes a smaller struct, which the call reads 24 bytes past,
 * undetected (RBT_STRUCT_BASE has no size and the type is unchanged):
 * harmless only because a caller is built against the header of the
 * library it links; and one recompiled without setting the caps is
 * refused (a 0 cap). Also behaviour breaks: a font past 4,194,304 points
 * or 262,144 steps a glyph is answered RBT_RESULT_LIMIT under a cap at
 * those values, not RBT_RESULT_TEXT_NOT_A_FONT; and a glyph whose code 9
 * or 13 lists or code 14 skips make it pass 262,144 steps counted the new
 * way, within them counted today's, is refused at a cap of 262,144 where
 * it was read. No version raise: 0.3.0 is untagged, and its first tag
 * holds this with A99's. From 1.0 the fields are frozen with the struct.
 *
 * Every caller in the workspace sets the caps in the build's change:
 * rabbittus' tests/rbttext_tests.c (shx_face() and test_shx_face()'s own
 * refused desc), tests/rbttext_bits_tests.c and
 * tests/fuzz/rbttext_fuzz.cpp (fuzz_shx()). tests/rbt_misuse_tests.c
 * calls it with zeroes, unchanged; regenerated (`make_misuse_tests.py`),
 * no change expected. No product calls it yet; the one designed to sets
 * its caps when its SHX reading is built after this, and until then
 * reads only with the reader's constants as they stand.
 *
 * ---------------------------------------------------------------------------
 * Tests (none runs now)
 * ---------------------------------------------------------------------------
 *
 * In tests/rbttext_tests.c, through the public API, each first seen
 * failing on the build machine (Fedora, rabbittus-linux-vulkan, Debug):
 * at compile, then, with the fields declared and the reader not changed,
 * as named; "guard" marks one that passes today too. Files are built by
 * shx_shapes() and a unifont builder beside it (test_shx_face()'s, made a
 * function) into a ShxFile that grows on the heap (its 1,024-byte array
 * today, three held on the stack, takes none of the files below), the
 * duplicate test's arrays on the heap too; shx_face() takes the caps and
 * an RBTTEXT_ERROR, so each message is checked.
 *   - shx_caps_zero: each cap at 0: INVALID_ARGUMENT, the field named,
 *     out_face NULL. Fails: OK.
 *   - shx_caps_none: every cap at its type's largest reads
 *     test_shx_face()'s fonts as today, strokes alike. Guard.
 *   - shx_caps_bytes: `max_data_size` one under `data_size` over bytes
 *     that aren't SHX: LIMIT (fails: NOT_A_FONT); a font at exactly its
 *     size: OK.
 *   - shx_caps_glyphs: a shapes 1.0 file of 3 drawing shapes and shape 0
 *     (not a glyph) and a control shape under 32 (not a glyph): at
 *     `max_glyphs` 3 OK, glyph_count 4; at 2 LIMIT naming the third
 *     drawing shape (fails: OK). A high shape left out by
 *     `high_codepoint_count` isn't counted (guard at 3). A file whose
 *     third shape both passes the cap and repeats a codepoint: LIMIT (the
 *     shape's order, the cap checked first at a shape). A file whose
 *     third shape repeats a codepoint and whose first glyph would pass
 *     `max_steps`: NOT_A_FONT naming the repeat, nothing run (fails:
 *     the message names the steps).
 *   - shx_caps_points: exactly at the cap OK and one under LIMIT for each
 *     place a point is stored (a vector's start and end, a code 9
 *     displacement, an arc's halving, a one-point polyline's second
 *     point, a subshape's point drawn twice). A unifont of 4 shapes where
 *     each draws the one below 2,048 times, the lowest one vector
 *     (2^33 points asked; about 18 KB): under `max_points` 4,194,304 and
 *     `max_steps` UINT32_MAX, LIMIT (fails: NOT_A_FONT), the call quick.
 *   - shx_caps_steps: exactly at the cap OK and one under LIMIT for each
 *     kind of step (a vector, a code 7, a subshape's command, a code 9
 *     displacement, a code 13 arc, a code 14 skip of a 9 list, counted
 *     per entry); a code 9 list of 1,000 pen-up displacements at
 *     `max_steps` 999: LIMIT (fails: OK, a list one step today). The
 *     unifont above with its pen up: at `max_steps` 262,144 LIMIT (fails:
 *     NOT_A_FONT). The budget a glyph: two glyphs of 600 steps each at
 *     `max_steps` 600 OK.
 *   - shx_duplicate_linear: a shapes 1.0 file of 65,408 shapes numbered
 *     128 to 65,535, each one vector, named by `high_codepoints`, the
 *     last naming the first's codepoint (about 460 KB, built in the test):
 *     NOT_A_FONT, "shape 65535 draws U+%04X, which shape %u drew" (fails:
 *     the message, today "two shapes draw U+%04X"); that no shape ran is
 *     seen in its time, before and after, in the build's record, Release.
 *   - Every refusal: out_face NULL, a message naming the cap, and the
 *     shape where one is read (the bomb's ", in subshape %u"), no leak under the `-asan` run (LeakSanitizer).
 * `max_steps` at UINT32_MAX (never compared) is untested by design (2^32
 * steps), checked in the diff.
 * tests/rbttext_allocfail_tests.c: its nth-allocation sweep gains
 * rbttext_face_create_shx() over shx.bin's bytes, copied in, caps loose:
 * OUT_OF_MEMORY or OK at every n (NOT_A_FONT a failure on this path,
 * HarfBuzz's allowance not taken), nothing live after.
 * tests/rbttext_bits_tests.c: the caps set, its bits unchanged.
 * tests/fuzz/rbttext_fuzz.cpp: fuzz_shx() takes caps and is followed by
 * RBTFUZZ_CHECK(result != RBT_RESULT_INVALID_ARGUMENT). Selector 4 takes
 * loose caps: `max_data_size` UINT64_MAX, `max_glyphs` UINT32_MAX,
 * `max_points` 1 << 22 and `max_steps` 1 << 18 (today's constants, never
 * UINT32_MAX, which a subshape bomb would take to hours), so the corpus
 * (shx.bin, shx_unifont.bin) and the regressions read as today (checked
 * at the build by a script over them, the new step count included). New
 * selectors, each its seed a copy of shx.bin (5 glyphs) with its first
 * byte the selector, one cap tight, the rest loose: 13, `max_glyphs` 4;
 * 14, `max_points` one under the file's count; 15, `max_steps` one under
 * its costliest glyph's, counted the new way (a seed shape with a code 7,
 * a 9 list and a 14 skip added). The harness's comment names SHX's two
 * loose caps under the type's largest. On success it checks glyph_count against
 * `max_glyphs` + 1, the strokes' points against `max_points` (as
 * fuzz_lff() does), and that a face read under tight caps reads alike
 * under loose ones. Fifteen minutes with `rabbittus-linux-vulkan-fuzz`; a
 * crash fixed and kept in regressions/.
 *
 * ---------------------------------------------------------------------------
 * What was compared
 * ---------------------------------------------------------------------------
 *
 *   - Card A99's LFF caps, as built (rbttext.h's RBTTEXT_LFF_FACE_DESC;
 *     drafts/built/rbttext_face_caps_draft.h): the same three caps with
 *     the same meanings, 0 refused and the type's largest for none, the
 *     points counted as stored; SHX adds the steps.
 *   - The SHX format: AutoCAD's shape specification as the reader
 *     implements it (codes 0 to 14, the shapes 1.0 and unifont 1.0
 *     headers, its nesting and stack bounds); no published limit on a
 *     shape's commands or a font's points. Reverse-engineered, so read
 *     from the reader, not from a specification.
 *   - Hazel: .refs/ missing, not compared.
 */

#ifndef RBTTEXT_SHX_CAPS_DRAFT_H
#define RBTTEXT_SHX_CAPS_DRAFT_H

#include "include/text/rbttext.h"

/* Draft-only layout check, not part of the change: the desc as it would
 * read, checked against the offsets and size under "ABI". */
#if defined(__cplusplus)
#define RBTTEXT_SHX_CAPS_DRAFT_ASSERT(c, m) static_assert(c, m)
#else
#define RBTTEXT_SHX_CAPS_DRAFT_ASSERT(c, m) _Static_assert(c, m)
#endif
#include <stddef.h>

typedef struct RBTTEXT_SHX_CAPS_DRAFT_SHX_FACE_DESC {
	RBT_STRUCT_BASE base;
	const void *data;
	uint64_t data_size;
	const uint32_t *high_codepoints;
	uint32_t high_codepoint_count;
	float arc_tolerance;
	float line_gap;
	uint64_t max_data_size;
	uint32_t max_glyphs;
	uint32_t max_points;
	uint32_t max_steps;
} RBTTEXT_SHX_CAPS_DRAFT_SHX_FACE_DESC;

RBTTEXT_SHX_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_SHX_CAPS_DRAFT_SHX_FACE_DESC, line_gap) ==
                                  offsetof(RBTTEXT_SHX_FACE_DESC, line_gap),
                              "the fields before the caps are unchanged");
RBTTEXT_SHX_CAPS_DRAFT_ASSERT(sizeof(RBTTEXT_SHX_FACE_DESC) == 56, "the desc is 56 bytes today");
RBTTEXT_SHX_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_SHX_CAPS_DRAFT_SHX_FACE_DESC, max_data_size) == 56, "max_data_size @56");
RBTTEXT_SHX_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_SHX_CAPS_DRAFT_SHX_FACE_DESC, max_glyphs) == 64, "max_glyphs @64");
RBTTEXT_SHX_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_SHX_CAPS_DRAFT_SHX_FACE_DESC, max_points) == 68, "max_points @68");
RBTTEXT_SHX_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_SHX_CAPS_DRAFT_SHX_FACE_DESC, max_steps) == 72, "max_steps @72");
RBTTEXT_SHX_CAPS_DRAFT_ASSERT(sizeof(RBTTEXT_SHX_CAPS_DRAFT_SHX_FACE_DESC) == 80, "the desc is 80 bytes");

#endif
