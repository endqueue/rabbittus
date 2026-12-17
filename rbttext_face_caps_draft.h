/*
 * rbttext_face_caps_draft.h - Rabbittus Text: caps on a font face, set by
 * the caller in the face's desc and checked where the bytes are read,
 * before HarfBuzz is handed them (card A99, part a, decided 2026-12-16
 * with the user).
 *
 * DRAFT, not approved. Not built, not in any target.
 *   Version 1: the first. Version 2, lens 1 (security); 3, lens 2 (the caps
 *   as desc fields); 4, lens 3 (the tests); 5, lens 4
 *   (results and messages: the early stop met).
 *   Findings: the workspace's prompts/owed_drafts_09_a99_record.md.
 * Fields added at the end of two descs, text, and no new call, code or
 * struct type (rabbittus 0.3.0, untagged).
 *
 * Written against include/text/rbttext.h and include/rbtcore.h as read on
 * 2026-12-17 (rabbittus 0.3.0, untagged, commit 88f958a), src/text/rbttext.cpp
 * (rbttext_face_create(), open_outline(), set_variations(), the LFF and
 * SHX creates), src/text/rbttext_cadfonts.cpp (the LFF reader; MAX_POINTS,
 * MAX_STEPS, MAX_ARC_DEPTH), abi.txt, and HarfBuzz 14.6.0 (the pinned
 * tag: hb-open-file.hh, hb-limits.hh, hb-sanitize.hh).
 *
 * Every item below is marked [ADDED], [CHANGED] or [REMOVED]; nothing
 * unmarked changes. It compiles after rbttext.h (the form of
 * ../carrottus/drafts/built/crnet_http_address_policy_draft.h, lines 25 to
 * 39): a struct whose fields are [ADDED] is written whole in a comment, as
 * it would read, since rbttext.h already declares it; the layout is checked
 * by a draft-only mirror at the end (not part of the change); [CHANGED]
 * text on a declaration the header already makes is a comment. Checked with
 *   clang/gcc -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -I include -x c
 *   clang/g++ -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -I include -x c++
 * (no macro set beyond rbttext.h's own).
 *
 * ---------------------------------------------------------------------------
 * Why
 * ---------------------------------------------------------------------------
 *
 * A face is made from bytes the caller may not vouch for: a font a person
 * picked, or one carried inside a document from another machine.
 * rbttext_face_create() hands them to HarfBuzz, whose sanitizer bounds the
 * work per byte (hb-sanitize.hh: 64 operations a byte of each table, at
 * least 16,384) and per glyph (hb-limits.hh: 200,000 points a glyf glyph,
 * 200,000 CFF operations), but sets no bound a caller chooses on how large
 * a face may be. What each cap bounds: faces, the sanitizing of every
 * member's directory (hb-open-file.hh 328 to 335); tables, the directory
 * walk and lookups, and the sanitizer's budget where tables share bytes
 * (below); glyphs, what is sized from a face's glyph count by its reader;
 * axes, the per-axis arrays made at every create (hb_font_create() sets
 * variations) and the time of each glyph's variation (each gvar tuple's
 * scalar is O(axes)). A collection of 10,000 faces or 65,535 axes passes
 * today. The LFF
 * reader copies a referenced glyph's points whole ("Chhhh"), so a file of
 * a few KiB whose glyphs each copy the one before twice doubles per glyph,
 * stopped today only by a constant no caller can change
 * (rbttext_cadfonts.cpp's MAX_POINTS, 4,194,304 points, refused as
 * RBT_RESULT_TEXT_NOT_A_FONT); and it finds a duplicate codepoint by
 * walking every glyph read before, quadratic in a count nothing bounds.
 *
 * Today each caller would prefilter the bytes before the call (one does,
 * by design, until this is built). Caps on untrusted bytes belong where
 * the bytes are parsed, once for every caller (the card's reason), and
 * CONVENTIONS.md's "Limits come from data": a bound a caller could need to
 * change is a desc field, not a constant at the point of use. So each
 * face desc that reads a file the card names takes its caps, every one
 * required (rbttext.h, "Defaults"), and a face past one is refused with
 * the general RBT_RESULT_LIMIT, naming the cap and the count, before
 * HarfBuzz parses a byte (outline) or before the next glyph or point is
 * stored (LFF). A face within its caps is read exactly as today.
 *
 * What a caller chooses is its own: a value it would sooner refuse than
 * read (64 faces, 64 tables, 16 axes are one caller's), or the type's
 * largest value for none.
 *
 * ---------------------------------------------------------------------------
 * The outline face: RBTTEXT_FACE_DESC
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] RBTTEXT_FACE_DESC gains five fields at its end (56 bytes to
 * 80). As it would read (the fields above them unchanged):
 *
 *   typedef struct RBTTEXT_FACE_DESC {
 *   	RBT_STRUCT_BASE base;
 *   	const void *data;
 *   	uint64_t data_size;
 *   	uint32_t collection_index;
 *   	bool copy_data;
 *   	const struct RBTTEXT_VARIATION *variations;
 *   	uint32_t variation_count;
 *
 *   	// [ADDED] The most bytes a font file may have: not 0; UINT64_MAX
 *   	// for no cap beyond #data_size's own 4 GiB. A #data_size above it
 *   	// is RBT_RESULT_LIMIT, nothing read.
 *   	uint64_t max_data_size;
 *   	// [ADDED] The most faces a collection may hold: not 0; UINT32_MAX
 *   	// for no cap. A collection (TTC/OTC) whose header counts more is
 *   	// RBT_RESULT_LIMIT; a file holding one font counts 1. Checked
 *   	// before #collection_index is looked up.
 *   	uint32_t max_faces;
 *   	// [ADDED] The most tables the chosen face's table directory may
 *   	// list: not 0; UINT32_MAX for no cap (the format counts at most
 *   	// 65,535, so any value from 65,535 up caps nothing). More is
 *   	// RBT_RESULT_LIMIT.
 *   	uint32_t max_tables;
 *   	// [ADDED] The most glyphs the chosen face may have: its maxp
 *   	// table's numGlyphs, `.notdef` included, the glyph_count
 *   	// rbttext_face_get_metrics() reports. Not 0; UINT32_MAX for no cap
 *   	// (as #max_tables, at most 65,535 by the format). More is
 *   	// RBT_RESULT_LIMIT.
 *   	uint32_t max_glyphs;
 *   	// [ADDED] The most variation axes the chosen face may have (its
 *   	// fvar table's count): at least #variation_count to succeed. 0
 *   	// takes only a face with no axes, a variable font then being
 *   	// RBT_RESULT_LIMIT; UINT32_MAX for no cap (as #max_tables). A
 *   	// #variation_count over it never succeeds: RBT_RESULT_LIMIT when
 *   	// the font's axes are over it, else RBT_RESULT_INVALID_ARGUMENT for
 *   	// the variation naming no axis of the font.
 *   	uint32_t max_axes;
 *   } RBTTEXT_FACE_DESC;
 *
 * Each [ADDED] field's Doxygen in the real header is the comment above in
 * `/ ** ... * /` form, with #data_size, #collection_index and the codes
 * linked as rbttext.h's neighbours link them. No cap is refused for
 * being large. `max_data_size` repeats a comparison the caller could make
 * itself, kept because the card names bytes: one policy in one desc, one
 * code and message, checked before `copy_data` duplicates (Q4).
 *
 * [ADDED] What is read, and in what order. The argument checks, one `if`
 * each, in field order: today's `data` and `data_size` (0, over 4 GiB);
 * then a `collection_index` over 65,535 (RBT_RESULT_INVALID_ARGUMENT:
 * HarfBuzz takes its low 16 bits as the face and the rest as a named
 * instance, hb-face.cc 170, hb-font.cc 2155; [CHANGED] the field's comment
 * says "at most 65,535"); today's `variations`; `max_data_size` 0,
 * `max_faces` 0, `max_tables` 0, `max_glyphs` 0 (each
 * RBT_RESULT_INVALID_ARGUMENT, "desc's max_faces is 0"); then `data_size` above `max_data_size` (RBT_RESULT_LIMIT, "desc's
 * data_size 40000000 is over its max_data_size 33554432"). Nothing is
 * allocated before them, as today. Then, before HarfBuzz reads them
 * (before hb_face_count(); over HarfBuzz's copy when `copy_data` is set,
 * so the bytes checked are the bytes read), a reader of Rabbittus Text's own reads,
 * each count and offset checked against `data_size` in 64-bit arithmetic
 * before it is used, big-endian as the format is:
 *   1. The file's first four bytes: 0x00010000, 'OTTO' or 'true' (one
 *      font), or 'ttcf' (a collection). dfont (0x00000100) and 'typ1' are
 *      RBT_RESULT_UNSUPPORTED ([CHANGED] below); anything else
 *      RBT_RESULT_TEXT_NOT_A_FONT, as today.
 *   2. A collection: its header (12 bytes) inside the file; a major
 *      version but 1 or 2 is NOT_A_FONT (as HarfBuzz, hb-open-file.hh 277);
 *      numFonts 0 is NOT_A_FONT; its offset table (4 bytes a face) inside
 *      the file, else NOT_A_FONT; only then numFonts above `max_faces`
 *      RBT_RESULT_LIMIT, so LIMIT means a claim laid out in the file. A
 *      `collection_index` at or past numFonts is RBT_RESULT_NOT_FOUND, as
 *      today. The chosen face's offset is read from the table: 0 is
 *      NOT_A_FONT, and its sfntVersion one of step 1's three for one font
 *      ('typ1' UNSUPPORTED).
 *   2'. One font: a `collection_index` above 0 is RBT_RESULT_NOT_FOUND,
 *      as today, before step 3.
 *   3. The chosen face's table directory: its 12-byte header inside the
 *      file; numTables 0 is NOT_A_FONT; its 16-byte records inside the
 *      file, else NOT_A_FONT; only then numTables above `max_tables`
 *      RBT_RESULT_LIMIT; the records read here
 *      (maxp, fvar) each with offset plus length, in 64 bits, at most
 *      `data_size` (NOT_A_FONT naming the tag), the rest clamped by
 *      HarfBuzz as today (Q5); a tag listed twice is NOT_A_FONT naming it (HarfBuzz
 *      finds a tag linearly under 16 tables and by binary search from 16,
 *      hb-open-file.hh 100 to 111, so with two 'maxp' it could read one
 *      the caps never saw). Overlap is not checked: members of a
 *      collection share tables; within a face, tables sharing bytes
 *      multiply the sanitizer's budget (64 operations a byte, per table)
 *      by at most the tables it reads, which `max_tables` bounds.
 *   4. maxp, by its record: missing, or under 6 bytes, is NOT_A_FONT (today's
 *      "no glyphs"); numGlyphs 0 NOT_A_FONT; above `max_glyphs`
 *      RBT_RESULT_LIMIT.
 *   5. fvar, by its record, if present: under 16 bytes is NOT_A_FONT;
 *      axisCount above `max_axes` RBT_RESULT_LIMIT. Absent is 0 axes.
 * The new messages, one phrasing ("over its <cap> of"), today's text kept
 * where it fits (maxp missing: "the font has no glyphs (no maxp table, or
 * one cut short)"): "desc's data_size %llu is over its max_data_size of
 * %llu" (both descs); "the collection holds %u faces, over its max_faces
 * of %u"; "face %u's table directory lists %u tables, over its max_tables
 * of %u"; "face %u's maxp counts %u glyphs, over its max_glyphs of %u";
 * "face %u's fvar counts %u axes, over its max_axes of %u"; "the bytes are
 * a Mac resource-fork font (dfont), which isn't read"; "the font's
 * outlines are Type 1 ('typ1'), which aren't read"; "the collection's
 * major version %u isn't 1 or 2"; "the collection has no fonts"; "face
 * %u's offset is 0"; "face %u's table directory is empty", "runs past the
 * file", "lists %s twice"; "face %u's %s runs past the file"; "face %u's
 * fvar is %u bytes, under 16"; LFF's "line %u: glyph U+%04X is over its
 * max_glyphs of %u" and "line %u: the font holds more than its max_points
 * of %u points". A tag from the file is written 'abcd' only when its four
 * bytes are 0x20 to 0x7E, else 0x%08X (no NUL or invalid UTF-8 in a
 * message). Each fits RBTTEXT_ERROR_MESSAGE_SIZE with the largest values.
 * Then HarfBuzz is given the bytes and the face is read as today. A face
 * HarfBuzz would read with fewer axes than fvar's count (its sanitizer
 * dropping a damaged fvar) is still capped at fvar's count: the cap is on
 * what the file claims, read before HarfBuzz decides. The read follows
 * HarfBuzz's TTC layout with HB_NO_BEYOND_64K (hb-config.hh 38, set while
 * HB_EXPERIMENTAL_API is off, as Rabbittus builds it); the build adds a
 * compile-time check that it stays so.
 *
 * [CHANGED] rbttext_face_create()'s @return, as it would read:
 *   RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a NULL
 *   `data`, a `data_size` of 0 or over 4 GiB, a `collection_index` over
 *   65,535, a bad `variations`, or a `max_data_size`,
 *   `max_faces`, `max_tables` or `max_glyphs` of 0; a struct-base code for
 *   a wrong `base`; RBT_RESULT_LIMIT for a `data_size` over `max_data_size`,
 *   or a file past `max_faces`, `max_tables`, `max_glyphs` or `max_axes`;
 *   RBT_RESULT_UNSUPPORTED for a dfont or a 'typ1' font;
 *   RBT_RESULT_TEXT_NOT_A_FONT if the bytes aren't a font Rabbittus Text
 *   reads, or a count, offset or table runs past them; RBT_RESULT_NOT_FOUND
 *   if `collection_index` is past the last font in the file (any index but
 *   0 for a file holding one font); or RBT_RESULT_OUT_OF_MEMORY.
 *
 * [CHANGED] RBTTEXT_FACE_DESC::data's comment: "an OpenType (CFF or
 * TrueType outlines) or TrueType font, or a collection of them (TTC/OTC)"
 * gains "whose first four bytes are 0x00010000, 'OTTO', 'true' or 'ttcf'".
 * Apple's resource-fork container (dfont, 0x00000100) and Type 1 in an
 * sfnt ('typ1'), which HarfBuzz 14.6.0 reads (hb-open-file.hh 488 to 507)
 * and the header never named, become RBT_RESULT_UNSUPPORTED (well-formed
 * input of a kind the module declines, as an SHX big font): a dfont
 * is a second container with its own map to bound, and HarfBuzz draws no
 * Type 1 outline. A behaviour break before 1.0, listed under "ABI".
 *
 * ---------------------------------------------------------------------------
 * The LFF face: RBTTEXT_LFF_FACE_DESC
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] RBTTEXT_LFF_FACE_DESC gains three fields at its end (56 bytes
 * to 72). As it would read:
 *
 *   typedef struct RBTTEXT_LFF_FACE_DESC {
 *   	RBT_STRUCT_BASE base;
 *   	const void *data;
 *   	uint64_t data_size;
 *   	float units_per_em;
 *   	float arc_tolerance;
 *   	RBTTEXT_STROKE_METRICS metrics;
 *
 *   	// [ADDED] The most bytes an LFF file may have: not 0; UINT64_MAX
 *   	// for no cap. A #data_size above it is RBT_RESULT_LIMIT, nothing read.
 *   	uint64_t max_data_size;
 *   	// [ADDED] The most glyphs the file may hold (its "[hhhh]" lines):
 *   	// not 0; UINT32_MAX for no cap. The face adds `.notdef`, and a space
 *   	// when the file has none, so its glyph_count is at most
 *   	// #max_glyphs + 2. The glyph past it is RBT_RESULT_LIMIT, refused at
 *   	// its "[hhhh]" line.
 *   	uint32_t max_glyphs;
 *   	// [ADDED] The most points the face may hold: not 0; UINT32_MAX for
 *   	// no cap (@warning: points grow exponentially with a file's
 *   	// references, not with its size; no cap is for bytes the caller
 *   	// vouches for). Every point counts as it would be stored: each vertex,
 *   	// each point an arc becomes, the second point of a one-point
 *   	// polyline, and each point a "Chhhh" reference copies, the
 *   	// referenced glyph's whole count (kept per glyph as it is read)
 *   	// added in 64 bits before any is copied. The point past it is
 *   	// RBT_RESULT_LIMIT. Every polyline holds at least 2 points, so
 *   	// polylines are at most half of it.
 *   	uint32_t max_points;
 *   } RBTTEXT_LFF_FACE_DESC;
 *
 * [ADDED] Order: after today's checks (`data`, `data_size` 0, the floats,
 * the metrics), `max_data_size` 0, `max_glyphs` 0, `max_points` 0 (each
 * RBT_RESULT_INVALID_ARGUMENT); then `data_size` over `max_data_size`
 * (RBT_RESULT_LIMIT), all before anything is allocated. While reading, a
 * glyph or point past its cap ends the call with RBT_RESULT_LIMIT, its
 * message naming the line (the forms above), before it is stored, so the face's memory is
 * bounded by the caps whatever the file claims.
 *
 * [REMOVED] For LFF: rbttext_cadfonts.cpp's MAX_POINTS (1 << 22), and its
 * refusal as RBT_RESULT_TEXT_NOT_A_FONT, in favour of `max_points`. The
 * SHX reader keeps it until a card says otherwise ("For the user" in the
 * record, Q2); the constant moves beside the SHX reader alone.
 *
 * [CHANGED] rbttext_face_create_lff()'s @return, as it would read:
 *   RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a NULL
 *   `data`, a `data_size` of 0, a value a field refuses, or a
 *   `max_data_size`, `max_glyphs` or `max_points` of 0; a struct-base code
 *   for a wrong `base`; RBT_RESULT_LIMIT for a `data_size` over
 *   `max_data_size`, or a file past `max_glyphs` or `max_points`;
 *   RBT_RESULT_TEXT_NOT_A_FONT for a line that isn't LFF, a glyph twice, a
 *   reference to a glyph not read yet, or a file with no glyph; or
 *   RBT_RESULT_OUT_OF_MEMORY.
 *
 * Built with it, no header text: the duplicate-codepoint check and the
 * reference's lookup stop walking every glyph read before (quadratic) and
 * use one open-addressing table keyed by codepoint, grown by doubling with
 * the glyphs actually read (load at most one half): O(1) amortised a
 * lookup, memory in proportion to the file's glyphs, never to the cap.
 *
 * ---------------------------------------------------------------------------
 * The header's own text
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] rbttext.h's "Results", RBT_RESULT_LIMIT's line, as it would
 * read: "an atlas over its `max_pages`, a glyph larger than one page, or a
 * font past a cap its face desc sets (`max_data_size`, `max_faces`,
 * `max_tables`, `max_glyphs`, `max_axes`, `max_points`): the caller's
 * bound, the claim laid out in the file before it is compared, so it is
 * told apart from RBT_RESULT_TEXT_NOT_A_FONT." Its UNSUPPORTED line gains
 * "a font container or outline kind Rabbittus Text doesn't read (dfont,
 * 'typ1'; an SHX big font)", the big font missing from it today.
 *
 * [CHANGED] rbtcore.h's RBT_RESULT_TEXT_NOT_A_FONT comment: "(OpenType or
 * TrueType, or a Hershey font)" reads "(OpenType or TrueType, or a
 * Hershey, LFF or SHX font)". SHX's MAX_POINTS refusal stays NOT_A_FONT,
 * a constant of the module's, not a cap of the caller's, until Q2.
 *
 * [CHANGED] rbttext.h's "Defaults" gains: "Each face desc's caps are
 * required: a cap of 0 is refused, except `max_axes`, whose 0 means no
 * axes; a cap's type's largest value means no cap."
 *
 * Unchanged: rbttext_face_create_stroke() (the caller's own arrays, which
 * it sizes), rbttext_face_create_hershey() (no references: its points are
 * at most half its bytes, so its bytes bound it) and rbttext_face_create_shx()
 * (not in the card: Q2), the face's fingerprint, every layout and atlas
 * call, and a saved atlas's bytes.
 *
 * ---------------------------------------------------------------------------
 * ABI
 * ---------------------------------------------------------------------------
 *
 * Read against abi.txt (2026-12-17):
 *   - RBTTEXT_FACE_DESC: size 56 to 80; `max_data_size` @56,
 *     `max_faces` @64, `max_tables` @68, `max_glyphs` @72, `max_axes` @76
 *     (4 bytes of padding stay at 52, after `variation_count`).
 *   - RBTTEXT_LFF_FACE_DESC: size 56 to 72; `max_data_size` @56,
 *     `max_glyphs` @64, `max_points` @68 (4 bytes of padding stay at 52).
 *   - No function, enum, code or struct type added or removed.
 * A break, allowed before 1.0 (rbtcore.h, "Version") and listed with
 * `./check.sh --update-abi` at the build: a caller built against 0.3.0's
 * layout passes a smaller struct, which the call reads 24 (outline) or 16
 * (LFF) bytes past, undetected (RBT_STRUCT_BASE has no size and the type is
 * unchanged): harmless only because a caller is built against the header
 * of the library it links; and one recompiled without setting the
 * caps is refused (a 0 cap). Also behaviour breaks, each read today and
 * refused after: dfont and 'typ1' bytes (UNSUPPORTED); a maxp or fvar running past the
 * file's end (HarfBuzz clamps it); an fvar under 16
 * bytes (HarfBuzz reads 0 axes); a tag listed twice; a `collection_index`
 * over 65,535; and an LFF font past 4,194,304 points answered
 * RBT_RESULT_LIMIT (under its caller's cap) not RBT_RESULT_TEXT_NOT_A_FONT.
 * No version raise: 0.3.0 is untagged, and its first tag holds this.
 * From 1.0 the fields are frozen with their structs.
 *
 * Every caller in the workspace sets the caps in the build's change:
 * rabbittus' tests/rbttext_tests.c, rbttext_bits_tests.c,
 * rbtnoalloc_tests.c and tests/fuzz/rbttext_fuzz.cpp, and
 * ../rabbittustests/tests/rbtrend_gpu_tests.c (12310). The misuse harness
 * is regenerated (`make_misuse_tests.py`), no change expected. No product calls them yet; the
 * one designed to (its prefilter, its section 2) sets its own caps here
 * when it is built after this.
 *
 * ---------------------------------------------------------------------------
 * Tests (none runs now)
 * ---------------------------------------------------------------------------
 *
 * In tests/rbttext_tests.c, through the public API, each first seen
 * failing on the build machine (Fedora, rabbittus-linux-vulkan, Debug):
 * at compile, then, with the fields declared and the reader not written,
 * as named; "guard" marks one that passes today too. Fonts: build_font()'s
 * (font_a 12 tables and 9 glyphs, font_b 10 and 6, their collection) and
 * tests/data/rbttext/rbttext_variable_abc.ttf (22, 4, 2 axes). build_font()
 * gains an extra-tables argument, `font_tables` grows to 16, and put8
 * reports an overflow of `Bytes` (it drops writes past 16,384 today), so
 * no test passes on cut-short bytes.
 *   - caps_zero: each required cap of each desc at 0: INVALID_ARGUMENT,
 *     the field named, out_face NULL. Fails: OK.
 *   - caps_none: every cap at its type's largest value reads every font
 *     as today; `max_faces` 1 reads a single font. Guard.
 *   - caps_bytes: `max_data_size` one under `data_size` over bytes that
 *     aren't a font: LIMIT (nothing read; fails: NOT_A_FONT); font_a at
 *     exactly its size: OK. Both descs.
 *   - caps_faces: the collection at `max_faces` 1: LIMIT, with
 *     `collection_index` 5 too (fails: OK, and NOT_FOUND); at 2: OK.
 *     `collection_index` 65,535: NOT_FOUND (guard); 65,536: INVALID_ARGUMENT
 *     (fails: NOT_FOUND).
 *   - caps_tables, _glyphs, _axes: at the font's count OK, one under
 *     LIMIT (fails: OK); `max_axes` 0 takes font_a, refuses the variable
 *     font; the bounds come before the cap (numFonts 70,000 or numTables
 *     70 in a 12-byte file, small cap: NOT_A_FONT, guard).
 *   - directory: each NOT_A_FONT. Fail first (OK today): maxp's or
 *     fvar's offset plus length past the end, and wrapping 32 bits; a
 *     15-byte fvar; two 'maxp' (one of numGlyphs 1) in a 16-table font;
 *     a duplicate tag of bytes 00 FF 41 41 (written 0x00FF4141). UNSUPPORTED
 *     (fails: OK): a member tagged 'typ1', 'typ1' as the file's signature;
 *     dfont (fails: NOT_A_FONT). Guards: a
 *     directory or a collection's offset table past the end, a face offset
 *     past it or 0, a 5-byte maxp, TTC major version 3, numFonts
 *     0x40000001 at `max_faces` UINT32_MAX (4 x n wraps in 32 bits),
 *     numFonts, numTables or numGlyphs 0, a member tagged 'ttcf'.
 *   - lff_caps: a 20-glyph file (396 bytes) whose glyph i references i - 1
 *     twice, glyph 0 holding 2 points (2^21 - 2 points in all; OK today):
 *     at `max_points` 4096, LIMIT naming glyph 11's first "C" line (4,094
 *     points after glyph 10, the line adding 2,048: refused before it is
 *     stored). Exactly at the cap OK and one under LIMIT for each place a
 *     point is stored (a vertex, an arc's halving, a one-point line's
 *     second point, a reference); a file past 2^22 points under a looser
 *     cap: LIMIT (fails: NOT_A_FONT). Glyphs: a file with no space at
 *     exactly `max_glyphs` OK (glyph_count `max_glyphs` + 2), one more
 *     LIMIT at its line; on a "[hhhh]" both past the cap and a duplicate,
 *     the cap first (the line's order).
 *   - Every refusal: out_face NULL, a message naming the cap, no leak
 *     under the `-asan` run (LeakSanitizer). Out of memory: an
 *     nth-allocation sweep (tests/rbtarchive_allocfail.h, an executable of
 *     its own) over rbttext_face_create() and _lff() on the reference
 *     file: OUT_OF_MEMORY or OK at every n, nothing live after; the
 *     outline pre-read allocates nothing (a `max_faces` LIMIT, `copy_data`
 *     on and off: exactly new_face()'s and the blob's allocations). HarfBuzz may answer a failed
 *     allocation as NOT_A_FONT; if the sweep shows it, it is listed.
 * SHX's MAX_POINTS refusal stays untested (a file past 2^22 points is
 * costly to build; Q2).
 * tests/fuzz/rbttext_fuzz.cpp: all five creates (fuzz_font, fuzz_variable
 * twice, fuzz_atlas, fuzz_lff) set the caps, each followed by
 * RBTFUZZ_CHECK(result != RBT_RESULT_INVALID_ARGUMENT), so a forgotten cap
 * can't pass silently. Selectors 0 to 5 keep their inputs and take loose
 * caps (each type's largest; LFF `max_points` 1 << 22, today's bound, never
 * UINT32_MAX, which a reference bomb would take to tens of GB), so every
 * corpus and regression input reads as today (checked by a script over
 * them, 2026-12-17: none has a table past the end, a duplicate tag, a
 * short fvar or another signature). New selectors from 6, each its seed a
 * copy of one of today's: one tight cap each, the rest loose (`max_faces`
 * 1, `max_tables` 11, `max_glyphs` 8, `max_axes` 1, LFF points and
 * glyphs), and one taking `collection_index` 1. On success it checks
 * glyph_count against `max_glyphs` (LFF: + 2), the axes against
 * `max_axes`, and that a face read under tight caps reads alike under
 * loose ones. Fifteen minutes with `rabbittus-linux-vulkan-fuzz`; a crash
 * fixed and kept in regressions/.
 * rbttext_bits_tests: the caps set, its bits unchanged. The misuse harness:
 * regenerated, no change expected (its face is a stroke face).
 * ---------------------------------------------------------------------------
 * What was compared
 * ---------------------------------------------------------------------------
 *
 *   - HarfBuzz 14.6.0: hb_face_count() and hb_face_create() read the
 *     signature and a collection's header with no cap of the caller's;
 *     its sanitizer bounds operations per byte and per glyph, not a
 *     face's size; OpenTypeFontFile accepts six signatures (above).
 *   - OpenType 1.9.1's "Font file" (the table directory, TTC header
 *     versions 1 and 2) and its maxp and fvar tables, for the offsets read.
 *   - msdfgen: draws the outline HarfBuzz hands it through Rabbittus
 *     Text's callbacks, bounded per glyph only by HarfBuzz's constants
 *     (200,000 glyf points, 200,000 CFF operations, a draw budget of
 *     2^24), not by a cap of the caller's: one hostile glyph can cost
 *     minutes and hundreds of MB to generate (the record's Q3).
 *   - The LFF reader's own constants (MAX_POINTS, MAX_ARC_DEPTH 16).
 *   - Hazel: .refs/ missing, not compared.
 */

#ifndef RBTTEXT_FACE_CAPS_DRAFT_H
#define RBTTEXT_FACE_CAPS_DRAFT_H

#include "include/text/rbttext.h"

/* Draft-only layout check, not part of the change: the two descs as they
 * would read, checked against the offsets and sizes under "ABI". */
#if defined(__cplusplus)
#define RBTTEXT_FACE_CAPS_DRAFT_ASSERT(c, m) static_assert(c, m)
#else
#define RBTTEXT_FACE_CAPS_DRAFT_ASSERT(c, m) _Static_assert(c, m)
#endif
#include <stddef.h>

typedef struct RBTTEXT_FACE_CAPS_DRAFT_FACE_DESC {
	RBT_STRUCT_BASE base;
	const void *data;
	uint64_t data_size;
	uint32_t collection_index;
	bool copy_data;
	const struct RBTTEXT_VARIATION *variations;
	uint32_t variation_count;
	uint64_t max_data_size;
	uint32_t max_faces;
	uint32_t max_tables;
	uint32_t max_glyphs;
	uint32_t max_axes;
} RBTTEXT_FACE_CAPS_DRAFT_FACE_DESC;

typedef struct RBTTEXT_FACE_CAPS_DRAFT_LFF_FACE_DESC {
	RBT_STRUCT_BASE base;
	const void *data;
	uint64_t data_size;
	float units_per_em;
	float arc_tolerance;
	RBTTEXT_STROKE_METRICS metrics;
	uint64_t max_data_size;
	uint32_t max_glyphs;
	uint32_t max_points;
} RBTTEXT_FACE_CAPS_DRAFT_LFF_FACE_DESC;

RBTTEXT_FACE_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_FACE_CAPS_DRAFT_FACE_DESC, variation_count) ==
                                   offsetof(RBTTEXT_FACE_DESC, variation_count),
                               "the outline desc's fields before the caps are unchanged");
RBTTEXT_FACE_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_FACE_CAPS_DRAFT_FACE_DESC, max_data_size) == 56, "max_data_size @56");
RBTTEXT_FACE_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_FACE_CAPS_DRAFT_FACE_DESC, max_axes) == 76, "max_axes @76");
RBTTEXT_FACE_CAPS_DRAFT_ASSERT(sizeof(RBTTEXT_FACE_CAPS_DRAFT_FACE_DESC) == 80, "the outline desc is 80 bytes");
RBTTEXT_FACE_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_FACE_CAPS_DRAFT_LFF_FACE_DESC, metrics) ==
                                   offsetof(RBTTEXT_LFF_FACE_DESC, metrics),
                               "the LFF desc's fields before the caps are unchanged");
RBTTEXT_FACE_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_FACE_CAPS_DRAFT_LFF_FACE_DESC, max_data_size) == 56, "max_data_size @56");
RBTTEXT_FACE_CAPS_DRAFT_ASSERT(offsetof(RBTTEXT_FACE_CAPS_DRAFT_LFF_FACE_DESC, max_points) == 68, "max_points @68");
RBTTEXT_FACE_CAPS_DRAFT_ASSERT(sizeof(RBTTEXT_FACE_CAPS_DRAFT_LFF_FACE_DESC) == 72, "the LFF desc is 72 bytes");

#endif
