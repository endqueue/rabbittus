/*
 * rbttext_face_subset_draft.h - Rabbittus Text: a subset of an outline
 * face, rebuilt as a new font: the glyphs the caller names and those their
 * composites reach, glyph ids kept, hinting dropped, a fixed list of
 * tables, the same bytes for the same glyphs everywhere; a face whose own
 * embedding bits forbid it refused (card A112, its recommendation taken
 * 2026-12-22 with the user; its tables decided the same day: `OS/2` kept
 * with the source's `fsType`).
 *
 * DRAFT, not approved. Not built, not in any target.
 *   Version 1: the first. Version 2, lens 1 (security, a hostile font's
 *   cost, measured); 3, lens 2 (the output read by others); 4, lens 3
 *   (tests); 5, lens 4 (ABI, callers, the card), the last.
 *   Findings: the workspace's prompts/owed_drafts_16_a112_record.md.
 * One call and one result code added, text in rbttext.h's file comment and
 * rbtcore.h's codes, and a build change (HarfBuzz's subsetter compiled in,
 * from a changed copy); no struct, field or struct type added, no layout
 * changed (rabbittus 0.3.0, untagged).
 *
 * Written against include/text/rbttext.h and include/rbtcore.h as read on
 * 2026-12-22 (rabbittus 0.3.0, untagged, commit 379da2b; edeadad since
 * adds only card A111's approved rbttext_glyph_outline_draft.h, whose
 * names this one shares), src/text/rbttext.cpp (the face's
 * creation, its pre-read, its blob, hb_face_t and hb_font_t),
 * src/text/rbttext_internal.hpp (rbttext_face_t), CMakeLists.txt (the
 * HarfBuzz target), abi.txt, and HarfBuzz 14.6.0 as the build fetches it
 * (build-linux-vulkan/_deps/harfbuzz-src, tag 14.6.0: harfbuzz.cc,
 * harfbuzz-subset.cc, hb-subset.h, hb-subset.cc, hb-subset-plan.cc,
 * hb-subset-table*.cc and .hh, hb-subset-cff1.cc, hb-subset-cff-common.hh,
 * hb-face-builder.cc, hb-open-file.hh, hb-ot-head-table.hh,
 * hb-ot-post-table.hh, hb-ot-os2-table.hh, hb-ot-maxp-table.hh,
 * OT/glyf/CompositeGlyph.hh, Glyph.hh, SimpleGlyph.hh, SubsetGlyph.hh,
 * hb-limits.hh).
 *
 * Every item below is marked [ADDED], [CHANGED] or [REMOVED]; nothing
 * unmarked changes. It compiles after rbttext.h (the form of
 * ../carrottus/drafts/built/crnet_http_address_policy_draft.h, lines 25 to
 * 39): the [ADDED] call is declared here as it would read, and the [ADDED]
 * code, which belongs in rbtcore.h's enum, as a macro of its value;
 * [CHANGED] text is a comment, as it would read. Checked with
 *   clang/gcc -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -I include -x c
 *   clang/g++ -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -I include -x c++
 * (no macro set beyond rbttext.h's own).
 *
 * ---------------------------------------------------------------------------
 * Why
 * ---------------------------------------------------------------------------
 *
 * A caller that writes text as text into a file embeds the font its
 * glyphs come from. The whole font is the wrong thing to embed: it can be
 * tens of megabytes, and it carries what a reader of the file never needs
 * and the caller never vetted (hinting programs, layout, colour and bitmap
 * tables, names). A subset holds the glyphs used and nothing else. The face
 * is already read with HarfBuzz, whose subsetter is the industry's;
 * rebuilding it above would be a second font reader and writer beside the
 * face, with its own variations and limits.
 *
 * So one call on the face: the glyph ids the caller names, written as a
 * new sfnt into the caller's buffer, ids kept (so a reader maps them by
 * identity), no hinting, only the tables a reader needs to draw and measure
 * them, and the same bytes for the same glyphs on every platform. The
 * module never says what the subset is for: what a font's licence permits
 * is the caller's reading, and the call refuses only what the font's own
 * embedding bits forbid. A cap on the output's size, required
 * (CONVENTIONS.md, "Limits come from data").
 *
 * ---------------------------------------------------------------------------
 * The call's contract, in full
 * ---------------------------------------------------------------------------
 *
 * Header text is the call's Doxygen below and the [CHANGED] items; the rest
 * of this section is the draft's reasoning, each choice the prompt's
 * "Settle" asks for.
 *
 * The input. An array of glyph ids and its count, each below the face's
 * `glyph_count` (rbttext_face_get_metrics()); one at or past it is
 * RBT_RESULT_NOT_FOUND, its index in the message. Order and repeats don't
 * matter: the ids are a set, so two arrays naming the same ids give the
 * same bytes. A count of 0 is refused (a subset of nothing is no font; a
 * caller wanting only `.notdef` names 0). The array is borrowed for the
 * call.
 *
 * Which faces. An outline face only: a stroke face (Hershey, LFF, SHX, a
 * caller's polylines) has no sfnt to subset, RBT_RESULT_INVALID_ARGUMENT,
 * as every outline-only call refuses it (rbttext.h, "Results"). Of the
 * outline faces, refused as RBT_RESULT_UNSUPPORTED before HarfBuzz runs, by
 * the face's table directory (read as the pre-read reads it, card A99):
 *   - a face with no glyf and no CFF or CFF2 table (bitmap or colour only):
 *     there is no outline to keep, and the bitmap tables aren't on the list;
 *   - a face with a VARC table: HarfBuzz draws its glyphs from VARC first
 *     (hb_ot_draw_glyph_or_fail()), so the atlas and the outline call (card
 *     A111) draw VARC's glyphs, and a subset without VARC (it isn't on the
 *     list, and few readers read it) would draw other ones;
 *   - a CFF2 face, static or variable (the record's Q4): the list holds
 *     glyf or CFF, which every reader reads, and HarfBuzz's downgrade to
 *     CFF fails both ways a reader can tell. It copies a CFF2 operator's
 *     operands as they are, past Type 2's 48-operand stack (measured: 68
 *     to 104 operands in 11 glyphs of three Noto CJK variable faces, each
 *     dropped without a word by FreeType, Ghostscript and poppler); it
 *     rounds each blended operand apart (hb-cff2-interp-cs.hh:266), so
 *     relative operands drift along a contour, up to 9 font units from the
 *     instance the atlas draws (Cantarell-VF at 650: 615 glyphs past half
 *     a unit, contours left open); and it runs only while instancing
 *     (hb-subset-cff2.cc:1106-1107), a static CFF2 staying CFF2. Such a
 *     face's text is written as outlines (card A111);
 *   - a face with glyf and also CFF or CFF2: no font needs both, and
 *     HarfBuzz's `seac` closure reads the CFF even when it is dropped
 *     (hb-subset-plan.cc:504-511), adding glyf glyphs no outline names.
 *
 * Embedding bits. The call reads the source's OS/2 table's `fsType` (the
 * u16 at byte 8) itself: HarfBuzz's subsetter never reads it (no use in
 * hb-subset*.cc). Refused, RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN ([ADDED]
 * below), before HarfBuzz runs, where:
 *   - bit 1 (0x0002, restricted licence embedding) is set and bits 2 and 3
 *     (0x0004 preview and print, 0x0008 editable) are clear: OpenType's
 *     rule that the least restrictive of bits 1 to 3 applies where an old
 *     font sets several (OS/2 before version 3);
 *   - bit 8 (0x0100, no subsetting) is set: the font may be embedded only
 *     whole, which this call never does;
 *   - bit 9 (0x0200, bitmap embedding only) is set: the outlines may not be
 *     embedded.
 * Bit 0 and bits 4 to 7 and 10 to 15 are reserved and read as nothing. A
 * face with no OS/2 table has no bits set (as OpenType's readers take it:
 * installable). An OS/2 table shorter than its version's length (78, 86,
 * 96 and 100 bytes for versions 0, 1, 2 to 4 and 5 on) is
 * RBT_RESULT_TEXT_NOT_A_FONT: HarfBuzz's sanitize would fail the whole
 * subset over it (hb-ot-os2-table.hh:356-363). `fsType` 0 (installable), 4 and 8 are
 * subset; which of them a caller's use allows (4: a document only viewed
 * and printed) is the caller's reading, and the output keeps the source's
 * `fsType` (below) so every reader of the subset reads it too.
 *
 * A collection's face. The face of a TTC or OTC is the font its
 * `collection_index` chose (hb_face_create(blob, index)); the output is
 * that font alone, a plain sfnt, never a collection.
 *
 * A variable face. Instanced at the face's place on its axes: every axis
 * pinned (hb_subset_input_pin_axis_location()) to the face's design
 * coordinate, so the output is a static font of the instance the atlas and
 * the layouts draw, with no fvar, gvar, avar, HVAR, MVAR or cvar
 * (HarfBuzz drops them once all axes are pinned). A glyf glyph's instanced
 * points are rounded to integers (glyf stores integers; HarfBuzz rounds
 * with roundf(), CompositeGlyph.hh:171-177), so a reader draws a simple
 * glyph within half a font unit of the outline call's unrounded points
 * (and 1/16384 of an axis's largest delta, the subsetter rounding the
 * normalized coordinates to 2.14 where the face's font keeps 16.16,
 * hb-subset-plan-var.cc:519-527), and a composite within half a unit more
 * a level (its offset rounded too, times the component's scale; measured,
 * Vazirmatn at 733.3: simple 0.4999, one level 0.9926). An instance's
 * advances are the subsetter's (`hmtx` from HVAR and phantom points; one
 * glyph of 1,333 measured 911 against the face's 926 under
 * USE_MY_METRICS): a caller placing glyphs takes its layout's advances,
 * not the subset's. VARC faces are refused (above), so A110's libm
 * question never reaches this call. HarfBuzz's instancer calls no libm
 * function but roundf(), round(), floor(), ceil() and sqrt(), each exact
 * on every platform, and is built without contraction (rbttext_harfbuzz's
 * flags), so an instance gives the same bytes everywhere.
 *
 * The closure. The named ids, `.notdef` (id 0, always kept: every font has
 * one), and the glyphs a kept glyf composite names, recursively, and a CFF
 * glyph's `seac` accent and base; nothing else. The glyf closure is the
 * call's own, every glyph of it named to HarfBuzz: HarfBuzz's gives each
 * named glyph a budget of the named count times 64 component operations
 * and keeps a glyph reached as the budget ends without its components
 * (hb-subset-plan.cc:398-401, 496-499), so a composite named alone with 100
 * composite components was written naming ids past the output's glyph
 * count (the record, lens 1). The call reads each composite's records
 * itself (flags, glyph id, arguments, transform, as the format lays them
 * out), to HarfBuzz's nesting limit (HB_MAX_NESTING_LEVEL, 64; deeper is
 * RBT_RESULT_TEXT_NOT_A_FONT), each glyph once. No character map is given
 * (the unicode set is empty), and GSUB, MATH, COLR and VARC are dropped
 * (below), so HarfBuzz's closures over them add nothing
 * (_populate_gids_to_retain() closes over a table only where it isn't
 * dropped); HB_SUBSET_FLAGS_NO_LAYOUT_CLOSURE and NO_BIDI_CLOSURE are set
 * as well, so nothing depends on the drop set's reach. A glyf `.notdef`'s
 * outline is kept only where the caller names 0 or the glyf closure reaches
 * it (HB_SUBSET_FLAGS_NOTDEF_OUTLINE set then, else HarfBuzz empties it); a
 * CFF `.notdef` keeps its outline always (only the glyf code reads the
 * flag).
 *
 * The ids kept. HB_SUBSET_FLAGS_RETAIN_GIDS: each kept glyph keeps its id,
 * every other id below the highest kept one is an empty glyph (no
 * contours, advance 0), and the output has highest kept id + 1 glyphs. So a
 * reader that maps character codes to glyph ids by identity finds the
 * source's ids. A CID-keyed CFF is written with CID = GID
 * (HB_SUBSET_FLAGS_CFF_IDENTITY_CHARSET), so its CIDs are the ids too. A
 * name-keyed CFF keeps, for every id below the highest kept one, kept or
 * not, its charset name, its Encoding code and (CID-keyed) its FDSelect
 * entry and Font DICT (hb-subset-cff1.cc:443-480, 549-553): names and
 * numbers of the source, never outlines or programs (the record's Q2).
 *
 * The tables kept, each's reason (T5's list, decided 2026-12-22 with the
 * user), and nothing else:
 *   - `head`: the font's header (units per em, bounds, loca's format);
 *   - `hhea` and `hmtx`: the advances and side bearings a reader measures
 *     with;
 *   - `maxp`: the glyph count (its hinting fields zeroed by
 *     HB_SUBSET_FLAGS_NO_HINTING, hb-ot-maxp-table.hh:113-114);
 *   - `loca` and `glyf`, or `CFF `: the outlines, whichever the source's
 *     outline is (a face with both is refused, above);
 *   - `post`, version 3 (no glyph names): the italic angle, underline and
 *     fixed-pitch flag, written by the call itself (below);
 *   - `OS/2`, with the source's `fsType` (decided 2026-12-22), cut to its
 *     version's length: usFirstCharIndex, usLastCharIndex and
 *     ulUnicodeRange from the characters the source's `cmap` maps to the
 *     kept glyphs (hb-subset-plan.cc:244-379, hb-ot-os2-table.hh:287-293;
 *     the `cmap` itself dropped), an instance's metrics, every other field
 *     the source's.
 * No `cmap`, `name`, hinting, layout, colour, bitmap, vertical or
 * variation table, nor any HarfBuzz doesn't know. Every table in the source's directory not on the
 * list goes in the input's drop set (HB_SUBSET_SETS_DROP_TABLE_TAG), and
 * HB_SUBSET_FLAGS_PASSTHROUGH_UNRECOGNIZED stays clear, so neither a known
 * nor an unknown table passes. A listed table the source lacks is missing
 * from the output (`OS/2` or `post`: a reader then reads `fsType` 0, as the
 * source said). Glyph instructions are emptied (NO_HINTING: a simple
 * glyph's instruction length 0, a composite's WE_HAVE_INSTRUCTIONS flags
 * cleared and its instructions cut off, CompositeGlyph.hh:352-360), and a
 * CFF glyph's hints (stems, hint and counter masks) and its Private
 * DICT's hint values (BlueValues, StdHW and the rest, is_hint_op())
 * dropped.
 *
 * The output's directory checked. After HarfBuzz writes the font, the call
 * reads the output's table directory: every tag on the list or the
 * call refuses (a tag the drop set should have kept out: UNSUPPORTED,
 * nothing written); and `head`, `hhea`, `hmtx`, `maxp` and the outline's
 * tables present (a glyf source: `glyf` and `loca`; a CFF source: `CFF `),
 * or RBT_RESULT_TEXT_NOT_A_FONT. The check is
 * load-bearing: HarfBuzz leaves a table out and reports success where its
 * subset fails without a serializer error (a CFF glyph past HB_CFF_MAX_OPS,
 * an unknown glyf format; measured: a CFF past
 * the limit gave 344 bytes and no `CFF `).
 *
 * `post`. HarfBuzz's subsetter sanitizes the source's `post` and fails the
 * whole subset where it fails: it passes versions 1, 2 (its names checked)
 * and 3 only (hb-ot-post-table.hh:297-305), so a font with the deprecated
 * version 2.5, or a version 2 whose names are broken, would be no subset at
 * all for a table that only names glyphs. So `post` goes in the drop set
 * always, and the call adds its own to the output (hb_face_builder_add_table()
 * on the face HarfBuzz returns, before it is serialised): 32 bytes, version
 * 3.0 (0x00030000), then the source's italicAngle, underlinePosition,
 * underlineThickness and isFixedPitch as the source stores them (bytes 4 to
 * 15, the same in every version), and the four memory-use fields 0 (no
 * reader needs them). A source `post` shorter than 16 bytes, or none, gives
 * no `post`. A variable face's `post` is its default's (MVAR's underline
 * deltas and a `slnt` axis's angle not applied: no reader of an embedded
 * font draws them).
 *
 * What HarfBuzz copies unparsed, each settled:
 *   - a glyf composite's bytes after its last component record (with no
 *     instructions flag, nothing trims them: "Trimming for composites not
 *     implemented", CompositeGlyph.hh:348-350): bytes of the source no
 *     reader reads, carried into the output. Trimmed, by a changed copy
 *     (Inside, below): a composite ends at its last record.
 *   - a CFF DICT's operators HarfBuzz doesn't rewrite (copy_opstr(),
 *     hb-subset-cff-common.hh:290-291, 312-323; hb-subset-cff1.cc:384;
 *     hb-subset-cff2-to-cff1.hh:131-132), in the Top DICT, the Private
 *     DICT and each FDArray Font DICT: an unknown or reserved operator is
 *     kept with its operands (measured: operands behind reserved 22 and
 *     12 63 reached the output). The changed copy (Inside) writes only the
 *     operators the CFF specification defines for each DICT; those, all
 *     numbers, are kept, but a Font DICT's string operators other than
 *     FontName, whose SIDs HarfBuzz copies unmapped
 *     (cff_font_dict_op_serializer_t), so they would name another string.
 *     The `CFF ` table is a whole CFF font program, name-keyed or
 *     CID-keyed as the source's, so a caller may embed the sfnt or take the
 *     table out. Its strings (version, Notice, Copyright, FullName, FamilyName,
 *     Weight, BaseFontName, FontName, a CID font's ROS): kept, re-indexed,
 *     only those its dicts name staying in the String INDEX; a font's own
 *     notices belong with its outlines.
 *   - PostScript (12 21), a DICT string of PostScript code
 *     (hb-subset-cff1.cc:176-185 copies it from the Top DICT; an FDArray
 *     Font DICT's copied too): a program of the source, so dropped, with
 *     its string, from every DICT, by the changed copy (Inside).
 *
 * CFF's subroutines. Desubroutinized (HB_SUBSET_FLAGS_DESUBROUTINIZE, T5):
 * every glyph's charstring flattened, no local or global subroutine in the
 * output, so no byte of a subroutine the kept glyphs don't draw survives,
 * and the output depends on the glyphs alone, not on how the source shared
 * code. A glyph's charstring runs at most HarfBuzz's HB_CFF_MAX_OPS
 * (200,000) operators, past which HarfBuzz leaves `CFF ` out and the
 * output check refuses it (TEXT_NOT_A_FONT).
 *
 * The same bytes everywhere. For the same face (its bytes, collection
 * index and variations) and the same set of ids, every build gives the same
 * bytes: HarfBuzz's builder lays the tables out by size, then tag, and
 * sorts the directory by tag (hb-face-builder.cc:53-67, 116-125), computes each checksum and `head`'s checkSumAdjustment itself
 * (hb-open-file.hh:171-191), and pads with zeros; `head`'s created and
 * modified dates are the source's, copied, never the clock; the call's
 * `post` is from the source's bytes; the instancer's arithmetic is the same
 * code without contraction on every platform. A test pins each test
 * subset's CRC-32, so each port pass checks it (Tests).
 *
 * The memory. Into the caller's buffer, size asked then written, as
 * rbttext_atlas_save(): with @p capacity 0, the call subsets and gives the
 * size; with a buffer at least that size, it subsets and writes. Each call
 * runs the subset once, so a caller guessing a large enough capacity (the
 * source's size is usually more than enough, but not always: a
 * desubroutinized CFF can grow) writes in one call. A buffer too small is
 * RBT_RESULT_LIMIT with `out_size` the size, nothing written. Nothing is
 * written on any refusal. Rabbittus Text's own allocations are none;
 * HarfBuzz's (the input, its sets, the plan, every table it writes, the
 * serialised font) come from the C heap (HarfBuzz is built with no
 * hb_malloc_impl) and are freed before the call returns, but for what it
 * loads onto the source face: the tables it hadn't read yet (each a
 * reference to the face's bytes; MVAR and OS/2 read while instancing,
 * hb-ot-hmtx-table.hh:97, 145) and the draws' scratch (as card A111 says),
 * kept until the face is destroyed. A lazy load whose allocation fails is
 * kept as absent for the face's life (hb-machinery.hh:229-233), so after
 * an allocation failure a face's later subsets may differ (the record's
 * Q6).
 *
 * What HarfBuzz spends first. HarfBuzz has no budget for subsetting and
 * takes no allocator: it holds every kept glyph's flattened charstring
 * before it writes (hb-subset-cff-common.hh:370-399), its only cap 256
 * times the source table. Measured (the record, lens 1): a 1.28 MB CFF of
 * 64,000 glyphs, each calling a subroutine tree under HB_CFF_MAX_OPS,
 * flattens to about 157 KB a glyph: 8,000 glyphs 89 s and 1.27 GB. So
 * before HarfBuzz runs, a CFF face's kept glyphs are drawn once each with
 * the atlas's budgeted draw (HB_BUDGET_GLYPH, card A106) in counting mode
 * (card A111's builder), and their bound summed: each coordinate's delta
 * from the point before at its Type 2 length (1, 2 or 3 bytes for an
 * integer within 107, 1131 or 32767; else 5), 4 bytes a segment and a
 * contour's move (its operator, an escape, a flex's `fd`), 16 a glyph
 * (width, endchar), and 16 an id below the highest named (an empty
 * charstring, its offset, `hmtx`, charset, FDSelect; ids a `seac` adds
 * above it are held by the output's own check against `max_size`); past `max_size` is
 * RBT_RESULT_LIMIT, `out_size` UINT64_MAX, before anything is flattened.
 * The draw shows a contour only at its first segment, so a charstring of
 * moves alone counts nothing (measured: 315,396 bytes from a glyph counted
 * 0); the changed copy's fourth change keeps the bound true: HarfBuzz's
 * flattener writes a move only where a segment follows it (Inside). A
 * flattened, hint-free charstring is then within that bound. As the
 * outline call refuses them, a kept glyph whose draw the budget cuts short
 * is RBT_RESULT_LIMIT, `out_size` 0 (its bound would be short), and one
 * whose draw fails otherwise RBT_RESULT_TEXT_NOT_A_FONT. HarfBuzz's memory then stays
 * within a small multiple of `max_size`, and its time within the kept
 * glyphs' draws, each bounded by the budget. A glyf face needs none: a
 * glyph's output is its source re-encoded; the worst measured, 5,000
 * instanced glyphs of 127 x 127 components, 7.5 s and 29 MB.
 *
 * The cap. `max_size`, required, not 0: an output past it is
 * RBT_RESULT_LIMIT with `out_size` UINT64_MAX (told apart from a short
 * buffer's, whose `out_size` is the size), nothing written. UINT64_MAX for
 * no cap: an sfnt's own offsets are 32-bit, so an output can't pass 4 GiB.
 *
 * Results HarfBuzz can't tell apart: hb_subset_or_fail() returns NULL for
 * a malformed table, a limit passed, an unmet dependency and an allocation
 * failing alike: all RBT_RESULT_TEXT_NOT_A_FONT (the @warning). The input,
 * its sets, an axis's pin, the `post` and the output's blob failing to
 * allocate are RBT_RESULT_OUT_OF_MEMORY.
 *
 * Threads. Only reads the face: the source's hb_face_t is immutable once
 * made (what the subset loads onto it is set by compare-exchange), and
 * every object the subset makes is the call's
 * own. So it may overlap any other call that only reads the face, this one
 * included; rbttext.h's "Threads" list names it.
 *
 * ---------------------------------------------------------------------------
 * [CHANGED] rbttext.h's file comment
 * ---------------------------------------------------------------------------
 *
 * In the opening, after "or for a single-stroke face the strokes as line
 * segments.": "For an outline face it also writes a subset of the font, the
 * glyphs a caller names, as a new font (rbttext_face_write_subset())."
 * Why: the module's summary names what it hands out.
 *
 * In "Threads", the list of calls that only read a face gains
 * "writing a face's subset (rbttext_face_write_subset())". Why: it may
 * overlap them, and the list is where a caller looks.
 *
 * In "Results":
 *   - RBT_RESULT_LIMIT gains "a subset past its `max_size`".
 *   - RBT_RESULT_UNSUPPORTED gains "a face a subset can't be made of (no
 *     glyf or CFF outlines, both, a VARC or CFF2 table)".
 *   - RBT_RESULT_TEXT_NOT_A_FONT's item (card A111's, built first) gains
 *     "; for a subset, also a font HarfBuzz's subsetter fails on, or an
 *     allocation failing inside it".
 * Why: each is a refusal the call adds. EMBEDDING_FORBIDDEN, a code of
 * Text's own, is described in rbtcore.h alone (the list is the general
 * codes'). rbtcore.h's TEXT_NOT_A_FONT comment gains "or one HarfBuzz's
 * subsetter can't subset within its limits or memory" ([CHANGED]).
 *
 * ---------------------------------------------------------------------------
 * [CHANGED] rbtcore.h's codes
 * ---------------------------------------------------------------------------
 *
 * [ADDED] after RBT_RESULT_TEXT_ATLAS_MISMATCH = 6002:
 *   / ** A font whose own embedding bits (OpenType's OS/2 `fsType`) forbid
 *    * what the call would write: a subset of its outlines. Nothing is
 *    * written; the font's outlines are still readable another way. * /
 *   RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN = 6003,
 * Why: a caller branches on it (to write the text another way, as paths),
 * and none of the general codes means it: UNSUPPORTED is a feature the
 * module doesn't handle, INVALID_ARGUMENT the caller's mistake, NOT_A_FONT
 * a broken font. Appended, never renumbering (CONVENTIONS.md, "Codes"). Its
 * card is this one (the record's Q1 asks whether a general code suffices).
 */

#ifndef RBTTEXT_FACE_SUBSET_DRAFT_H
#define RBTTEXT_FACE_SUBSET_DRAFT_H

#include "include/text/rbttext.h"

#if __cplusplus
extern "C" {
#endif

/* [ADDED] rbtcore.h's enum value, as a macro here only (see the file
 * comment, "rbtcore.h's codes"). */
#define RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN ((RBT_RESULT)6003)

/* ---- Faces (after rbttext_face_get_glyph_strokes()) -------------------- */

/* [ADDED] Why: a font holding only the glyphs a caller uses, for a caller
 * embedding text in a file; see "Why" above. */
/**
 * @brief Writes a subset of an outline face as a new font: the glyphs
 * named, `.notdef`, and every glyph their composites reach, with their ids
 * kept, no hinting and a fixed list of tables.
 *
 * The output is one sfnt (TrueType `glyf` or CFF outlines, as the face's
 * are), whose tables are `head`, `hhea`, `hmtx`, `maxp`, `loca` and `glyf`
 * or `CFF `, `post` (version 3) and `OS/2` (with the face's `fsType`), each
 * only where the face has it, and nothing else: no character map, names,
 * layout, colour, bitmap, hinting or variation table, and no glyph
 * instructions, CFF hints or subroutines. Each kept glyph has its id in
 * the face, every other id below the highest kept one is empty, so the
 * output has the highest kept id + 1 glyphs; a CID-keyed CFF's CIDs equal
 * its ids. A variable face is written as its instance at the face's
 * variations, a static font (glyf points rounded to integers, its
 * advances the subsetter's). A collection's face is written as a font of its own. A glyf
 * `.notdef`'s outline is kept only when @p glyphs names 0 or a kept
 * composite does, else it is empty; a CFF `.notdef` keeps its outline.
 *
 * The same face (its bytes, collection index and variations) and the same
 * set of ids give the same bytes on every platform; the order of
 * @p glyphs and its repeats don't matter.
 *
 * Refused before anything is made, as RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN:
 * a face whose OS/2 `fsType` sets bit 1 (0x0002) with neither bit 2
 * (0x0004) nor bit 3 (0x0008), or sets 0x0100 or 0x0200. Which of the
 * others a use allows is the caller's reading of the font's licence.
 *
 * With @p capacity 0 (@p buffer then may be NULL), only gives the size.
 * Each call makes the subset once; nothing is written on any refusal.
 * Refusals are found in this order: the arguments in parameter order, the
 * glyph ids, the face's tables and embedding bits, the composites (nesting,
 * ids), a CFF face's draws and bound against @p max_size, the request's
 * allocation, the subset itself, its `post`, its tables, @p max_size,
 * @p capacity.
 *
 * @warning HarfBuzz's subsetter reports every failure alike, so an
 * allocation failing inside it is RBT_RESULT_TEXT_NOT_A_FONT, as a font it
 * can't subset is. Its working memory is bounded only through
 * @p max_size: a CFF face's glyphs are drawn first and refused as
 * RBT_RESULT_LIMIT where their bound passes it, so a call's time grows with
 * the glyphs kept, each drawn within the budget a glyph is drawn within
 * (rbttext.h, "Results"). HarfBuzz keeps the tables it loads and its
 * drawing scratch on the face until it is destroyed; one of those loads
 * failing for memory leaves that table absent for the face's life, and the
 * face's later subsets may differ.
 *
 * Allocates nothing of Rabbittus Text's. HarfBuzz allocates its working
 * memory and the output from the C heap, and frees them before the call
 * returns, but for what it keeps on the face (the @warning).
 *
 * Thread: only reads the face; may overlap any other call that only reads
 * it, from any thread, this one included.
 *
 * @param[in]  face        An outline face.
 * @param[in]  glyphs      The glyph ids to keep, each below the face's
 *                         `glyph_count`, in any order, repeats allowed.
 *                         Borrowed for the call. Never NULL.
 * @param[in]  count       How many @p glyphs there are: not 0.
 * @param[in]  max_size    The most bytes the output may have: not 0;
 *                         UINT64_MAX for no cap (an sfnt can't pass
 *                         4 GiB). A CFF face is checked first against
 *                         an estimate never below its output, so it may
 *                         be refused at a size its output would fit.
 * @param[out] buffer      Receives the font. May be NULL when @p capacity
 *                         is 0.
 * @param[in]  capacity    The size of @p buffer in bytes: 0 to only give
 *                         the size; else at least the size, or
 *                         RBT_RESULT_LIMIT.
 * @param[out] out_size    The output's size in bytes; on a refusal, as
 *                         @return says. Never NULL.
 * @param[out] out_error   Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK, @p out_size the size; RBT_RESULT_INVALID_ARGUMENT
 *         for a NULL @p face, a stroke face, a NULL @p glyphs, a
 *         @p count of 0, a @p max_size of 0, a NULL @p buffer with a
 *         @p capacity above 0, or a NULL @p out_size;
 *         RBT_RESULT_NOT_FOUND if a glyph id is at or past the face's
 *         `glyph_count`; RBT_RESULT_UNSUPPORTED if the face has no glyf or
 *         CFF outlines, or both, or has a VARC or CFF2 table, or the
 *         output holds a table off the list;
 *         RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN as above;
 *         RBT_RESULT_TEXT_NOT_A_FONT if the face's OS/2 table is shorter
 *         than its version's, a composite nests past 64 levels or names
 *         a glyph at or past `glyph_count`, a CFF glyph fails to draw,
 *         HarfBuzz can't subset the face, or its output lacks a table the
 *         font needs; RBT_RESULT_LIMIT with @p out_size 0 if a CFF glyph's
 *         drawing ran out the work budget a glyph is drawn within
 *         (rbttext.h, "Results"), with @p out_size UINT64_MAX if a CFF
 *         face's bound or the output is over @p max_size, or with
 *         @p out_size the size if @p capacity is above 0 and below it; or
 *         RBT_RESULT_OUT_OF_MEMORY if the call's own request to HarfBuzz,
 *         the `post` it adds or the output's bytes can't be allocated. On every result but RBT_RESULT_OK, @p buffer
 *         is untouched; @p out_size, when not NULL, is 0 unless said
 *         otherwise here.
 *
 * @see rbttext_face_get_glyph_outline() for a glyph as paths,
 * where a face's embedding bits refuse a subset.
 */
RBT_RESULT rbttext_face_write_subset(rbttext_face face, const uint32_t *glyphs, uint32_t count,
                                     uint64_t max_size, void *buffer, uint64_t capacity, uint64_t *out_size,
                                     RBTTEXT_ERROR *out_error);

#if __cplusplus
}
#endif

/*
 * ---------------------------------------------------------------------------
 * Inside (src/text/rbttext_subset.cpp, new; CMakeLists.txt; no text in the
 * header)
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] The build. rbttext_harfbuzz is compiled from
 * src/harfbuzz-subset.cc in place of src/harfbuzz.cc: both are HarfBuzz's
 * one-file amalgamations, and the subset one includes every source the
 * other does but the platform and optional backends this build never
 * compiles (CoreText, DirectWrite, FreeType, GDI, GLib, Graphite2,
 * Uniscribe, WASM: each empty without its HAVE_ macro), plus the
 * subsetter's sixteen files and the GSUB/GPOS repacker. Both can't be
 * compiled: every symbol would be defined twice. HB_EXPERIMENTAL_API stays
 * off (the pre-read's layout rests on it), so only the stable subset API is
 * used: hb_subset_input_create_or_fail(), _set(), _set_flags(),
 * _pin_axis_location(), hb_subset_or_fail(), hb_face_builder_add_table(),
 * hb_face_reference_blob(). The library's size grows by the subsetter's
 * code (measured at the build, Release, beside today's); the new source
 * file rbttext_subset.cpp is added to CMakeLists.txt's list by hand, and
 * rbttext_harfbuzz's PUBLIC include directory (CMakeLists.txt:518) points
 * at the changed copy, so one tree serves the library and that file.
 *
 * [ADDED] A changed copy (CONVENTIONS.md, "Vendored files"): at configure,
 * the fetched src/ is copied into the build directory, four changes are
 * made, and rbttext_harfbuzz compiles the copy; configure fails if any
 * change's expected text isn't found (so a new pin can't drop one
 * silently). Each change named in CMakeLists.txt beside it:
 *   1. CompositeGlyph::trim_padding() (OT/glyf/CompositeGlyph.hh): the
 *      composite's bytes up to the end of its last component record (and
 *      its instructions, which NO_HINTING then cuts), not to the end of its
 *      loca range, so no byte after the last record reaches the output.
 *   2. hb-subset-cff1.cc and hb-subset-cff-common.hh: PostScript (12 21)
 *      not serialised from the Top DICT (:182) or a Font DICT, and its
 *      string given no new SID (collect_sids_in_dicts(), :609-615), so it
 *      stays out of the String INDEX.
 *   3. The DICT serialisers (Top, Private, Font): an operator the CFF
 *      specification (TN 5176, tables 9, 10 and 23) doesn't define for that
 *      DICT written nowhere, where copy_opstr() copied it; a Font DICT
 *      keeps FontName, FontMatrix and Private only.
 *   4. The charstring flattener (hb-subset-cff-common.hh): a moveto
 *      followed by another moveto or by endchar not written, its delta
 *      added to the next move's (a width it carried kept, on the next
 *      operator that may carry one), so a glyph's moves are at most its
 *      contours.
 * The fetch (FetchContent, the pin 14.6.0) is unchanged; the shaping and
 * drawing code is the same source as before (the bits tests still pass
 * unchanged).
 *
 * [ADDED] rbttext_face_write_subset(), in order:
 *   1. The arguments, one `if` each, in parameter order, the face's
 *      RBT_STALE check after its null check (the misuse harness's
 *      destroyed-face case); each glyph id
 *      against the face's `glyph_count` (NOT_FOUND, the first one's index
 *      named).
 *   2. The face's table directory (the pre-read's reader): outline tables
 *      (UNSUPPORTED for none, both, VARC, CFF2); OS/2
 *      (TEXT_NOT_A_FONT under its version's length, EMBEDDING_FORBIDDEN
 *      by `fsType`'s rule).
 *   2a. glyf: the closure, by the call's composite reader (a bit set of
 *      65,536 bits and a stack of 64 on the call's stack, 8.5 KiB, so
 *      nothing allocated); a component id at or past `glyph_count`
 *      TEXT_NOT_A_FONT. CFF: each kept glyph drawn (the budget spent:
 *      LIMIT, `out_size` 0; another failure TEXT_NOT_A_FONT), the bound
 *      summed against @p max_size.
 *   3. The input: hb_subset_input_create_or_fail() (OUT_OF_MEMORY on
 *      NULL); the flags NO_HINTING, RETAIN_GIDS, DESUBROUTINIZE,
 *      NO_LAYOUT_CLOSURE, NO_BIDI_CLOSURE, CFF_IDENTITY_CHARSET, and NOTDEF_OUTLINE where 0 is named or
 *      the glyf closure reaches it; the glyph
 *      set; the drop set: every tag of the source's directory not on the
 *      list, and `post`; each axis pinned at the
 *      face's design coordinate (hb_font_get_var_coords_design() on the
 *      face's hb_font_t, in fvar's order); any set's allocation failing
 *      (hb_set_allocation_successful()) or a pin returning false
 *      OUT_OF_MEMORY.
 *   4. hb_subset_or_fail(face->hb_face, input): NULL is TEXT_NOT_A_FONT.
 *   5. `post` built (32 bytes, above) and added with
 *      hb_face_builder_add_table(); its blob or the call's false
 *      OUT_OF_MEMORY.
 *   6. hb_face_reference_blob(): the bytes; the empty blob (only its
 *      allocation failing, hb-face-builder.cc:101-103, 135-139)
 *      OUT_OF_MEMORY. The directory read and checked
 *      (step 2's reader, on the output).
 *   7. The size against @p max_size, then @p capacity; memcpy into
 *      @p buffer.
 *   Every HarfBuzz object released on every path.
 *
 * ---------------------------------------------------------------------------
 * ABI
 * ---------------------------------------------------------------------------
 *
 * Read against abi.txt (2026-12-22): additions only. One function
 * (`fn rbttext_face_write_subset RBT_RESULT (rbttext_face, const uint32_t *,
 * uint32_t, uint64_t, void *, uint64_t, uint64_t *, RBTTEXT_ERROR *)`) and
 * one enumerator (`const RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN = 6003`), no
 * struct, no layout, no existing value moved. No break; rabbittus stays
 * 0.3.0 (untagged; an addition needs no version raise before 1.0, and the
 * minor is raised at the next tag as for any addition). From 1.0 the code's
 * value and the call's parameters are frozen. The misuse generator is rerun
 * after --update-abi at the build, so the new call enters the harness.
 *
 * Existing callers: every caller of rbttext.h in the workspace (a grep of
 * `rbttext_`) calls nothing that changes.
 *
 * ---------------------------------------------------------------------------
 * Tests (none runs now)
 * ---------------------------------------------------------------------------
 *
 * On the build machine (Fedora, rabbittus-linux-vulkan, Debug and Release,
 * GCC 15 and Clang 21), after A111's build (step 2a draws with its counting
 * builder). rbttext_tests.c's cases report themselves pending against a stub
 * returning RBT_RESULT_NOT_IMPLEMENTED (its built()) and pass unedited once
 * built; the bits, allocfail, thread and fuzz checks have no pending form and
 * are each seen failing against the stub first. The Mac
 * (rabbittus-macos-metal) and Windows (MSVC) not verified yet, until their
 * passes, where the pinned values are their first check, and each opens the
 * test subsets in its platform's readers (Core Text and PDFKit; DirectWrite
 * and Edge), none run here, which may want the `cmap` or `name` the output
 * lacks.
 *
 * A test-only reader, tests/rbttext_sfnt_read.h (C, every read
 * bounds-checked; rbttext_tests.c, rbttext_bits_tests.c and the fuzz
 * target include it), reads what the public API can't show: the directory,
 * head's indexToLocFormat, loca, each glyf header (contours, instruction
 * length, composite records and flags), hmtx, maxp's hint fields, OS/2
 * (version, length, `fsType`, first and last char index, ulUnicodeRange),
 * `post`, and CFF (INDEX, DICT operators, charset, FDSelect, each
 * charstring's width). It is tested first on the fonts rbttext_tests
 * writes, whose layouts it knows. What a marker shows is searched for in
 * the output instead (the 12 21 string, reserved operators' operands, a
 * composite's trailing bytes, a Font DICT's Notice, Q2's gap names).
 *
 * Fonts (tests/data/rbttext/): the OS/2, `post` and nesting variants built
 * in C by rbttext_tests' font builders (build_os2, build_post) and written
 * out by its --write-fonts, as their neighbours; the rest by scripts beside
 * them, each holding its command, fontTools at the pin the existing scripts
 * name (4.61.1; the lenses measured with 4.69.1), and any byte patch
 * fontTools can't write (reserved operators, a composite's trailing bytes),
 * each with its NOTICE.md line (made here: the workspace's own). They are:
 * a name-keyed CFF; a CID-keyed CFF1 (cffLib, ROS, FDArray and FDSelect set
 * by hand, a Font DICT carrying Notice and an unknown operator as markers;
 * the record's Q5); a CFF2 static and variable; a TTC of two faces;
 * `fsType` 0, 2, 4, 8, 0x0006, 0x000E, 0x00F1, 0xFC00, 0x0102, 0x0104,
 * 0x010C, 0x0200, 0x0208, 0x0100; no OS/2; OS/2s cut short (v0 68 bytes,
 * v1 78, v2 95, v5 99); `post` 2.5, 3 of 12 bytes, none; a composite with
 * trailing bytes and instructions; lens 1's wide2; 65 levels deep; the
 * moveto bomb (lens 2's, 2.5 KB); fractional and flex operands; glyf with
 * CFF; 12 21 and reserved DICT operators; a charstring past HB_CFF_MAX_OPS
 * and one failing to draw; A111's budget font in CFF; a composite naming
 * an id past the glyph count; one with glyph 0 as a component; a font with every dropped table (hinting, cmap,
 * name, GSUB, GPOS, COLR, CPAL, sbix, an unknown tag). No large font or
 * bomb over 64 KB is kept (the fuzz seeds and ctest stay small).
 *
 * In tests/rbttext_tests.c (C, the public API and the reader):
 *   - The arguments: each refusal in parameter order. Then the stages'
 *     order, one two-fault case a pair, each the earlier result: an id past
 *     the count on a VARC face (NOT_FOUND); a VARC face with `fsType` 2
 *     (UNSUPPORTED); a 68-byte OS/2 v0 with `fsType` 2 (TEXT_NOT_A_FONT);
 *     `fsType` 2 on the 65-deep font (EMBEDDING_FORBIDDEN); the 65-deep font
 *     at `max_size` 1 (nesting before the output's cap: TEXT_NOT_A_FONT); `max_size` and `capacity` both
 *     size - 1 (LIMIT, UINT64_MAX). On every refusal, `out_size`'s sentinel
 *     (0xA5A5A5A5A5A5A5A5) becomes what @return says and the buffer's
 *     sentinel bytes are untouched.
 *   - NOT_FOUND for an id at `glyph_count`; repeats and order give the
 *     same bytes; a stroke face INVALID_ARGUMENT.
 *   - Each `fsType` face: 2, 0x0102, 0x0104, 0x010C, 0x0200, 0x0208,
 *     0x0100 EMBEDDING_FORBIDDEN; 0, 4, 8, 0x0006, 0x000E, 0x00F1, 0xFC00,
 *     no OS/2 OK, the output's `fsType` the source's; each short OS/2
 *     TEXT_NOT_A_FONT; OS/2's first and last char index and ulUnicodeRange
 *     those of the source `cmap`'s characters for the kept glyphs, its
 *     length its version's.
 *   - The output reopened as a face (rbttext_face_create(), the same caps):
 *     its glyph count the highest kept id + 1, no component id at or past
 *     it (wide2 named alone); each kept glyph's outline
 *     (rbttext_face_get_glyph_outline()) the source's for a static face
 *     (the same segments, bitwise), for an instanced one within the bound
 *     above (simple and composite apart); every other id empty, its advance
 *     0. By the reader: the directory exactly the list's tables the source
 *     has, a TTC's output an sfnt, not `ttcf`; `post` 32 bytes, version 3,
 *     the source's italic angle, underline and isFixedPitch, the memory
 *     fields 0, none from the 12-byte `post` or none, a variable face's its
 *     default's; maxp's hint fields 0; each simple glyph's instruction
 *     length 0, no composite with WE_HAVE_INSTRUCTIONS; the composite's
 *     loca length its records'; a glyf `.notdef` empty unless 0 is named,
 *     a CFF one kept either way; the CID-keyed CFF's charset identity, an
 *     FDSelect entry an id, its Font DICT's markers gone; every CFF glyph's
 *     width the source's (change 4 merges moves that may carry it); the
 *     12 21 string and the reserved operators' operands gone.
 *   - The bombs: the subroutine one at 1,000 glyphs and a `max_size` of
 *     16 MiB LIMIT, UINT64_MAX, with no allocation (by the allocfail
 *     test's count); the moveto bomb's subset under 4 KiB (315,396 bytes
 *     without change 4); past HB_CFF_MAX_OPS, the glyph failing to draw
 *     and the component past the count TEXT_NOT_A_FONT; the budget font
 *     LIMIT, `out_size` 0; glyph 0 as a component drawn whole. Times printed, nothing asserted on them, as
 *     the neighbours.
 *   - The capacity: 0 gives the size; size - 1 LIMIT with the size; the
 *     size writes; `max_size` size - 1 LIMIT with UINT64_MAX; size OK.
 *   - A collection's second face written alone; a variable face at two
 *     instances, two outputs, no fvar or gvar.
 *   - VARC (rbttext_varc_edges.ttf), CFF2 (static and variable), glyf with
 *     CFF UNSUPPORTED; 65 deep TEXT_NOT_A_FONT; the `post` 2.5 font OK.
 *   Checked by reading only: the output check's UNSUPPORTED (no test font
 *   gets a table past the drop set) and an unknown glyf format.
 * In tests/rbttext_bits_tests.c: by CRC-32 and size, as its neighbours,
 * the subsets of the static TrueType, the name-keyed and CID-keyed CFF, a
 * variable glyf instance, the TTC's second face and the 12 21 font, so
 * every platform's pass checks "the same bytes everywhere"; gcc and clang
 * agreeing first. Re-recorded only in a commit changing HarfBuzz's pin,
 * the changed copy or a test font, and named there; a difference on one
 * platform is a determinism bug.
 * In tests/rbttext_allocfail_tests.c (the interposer, which reaches
 * HarfBuzz's malloc: it is linked into the executable; skipped under a
 * sanitizer, as the file is): a glyf and a CFF face's subset, each
 * allocation failed in turn, the face warmed first by one unfailed subset
 * of the same glyphs (so a failure lands in the subset's own memory, not a
 * table load the face keeps; Q6), then a cold face's case listed, not
 * failed; every result OUT_OF_MEMORY, TEXT_NOT_A_FONT
 * or OK (HarfBuzz may do without one), an OK output equal to the unfailed
 * bytes, the buffer untouched otherwise, nothing live after; on the glyf
 * face the first failing OUT_OF_MEMORY exactly (step 2a allocates nothing);
 * a call refused as NOT_FOUND, UNSUPPORTED, EMBEDDING_FORBIDDEN or 65 deep
 * making no allocation.
 * tests/rbttext_thread_tests.cpp (C++ for std::thread, the C API only, as
 * its top says): two threads subsetting one face, and one subsetting while
 * another shapes and generates from it, the bytes equal to a one-thread
 * run; in the workspace's `threads` label list, `./check.sh
 * --thread-census` run (TSan).
 * Fuzzing (tests/fuzz/rbttext_fuzz.cpp, selector 18; 17 is card A111's):
 * after the selector, a byte n (1 to 8), n little-endian u16 ids, then the
 * font; the subset at a cap of 1 MiB, so a bomb ends as LIMIT in the
 * regressions ctest; on OK the output reopens as a face, its glyph count
 * the highest id + 1 and no component id at or past it, its directory only
 * the list's tags, its size at most the cap, and a second run the same
 * bytes. The new fonts are seeds.
 * A benchmark (tests/rbttext_bench.c, Release, built and not registered, as
 * its neighbours): 100 glyphs of a large TrueType and a large CFF font,
 * named by path on its command line (none kept in the repo), and the
 * hostile fonts' worst, the median, minimum and maximum of 11 after a
 * warm-up, peak memory by the platform's own count in a child per case; the
 * numbers in RBTTEXT_TODO.md.
 *
 * ---------------------------------------------------------------------------
 * What was compared
 * ---------------------------------------------------------------------------
 *
 * HarfBuzz's hb-subset (14.6.0's documentation in hb-subset.h, and its
 * source, above). fontTools' subsetter (pyftsubset: --no-hinting,
 * --desubroutinize, --retain-gids, --drop-tables, its "notdef-outline"),
 * whose options HarfBuzz's flags mirror. FreeType's and DirectWrite's
 * readers of an embedded font (no cmap needed where glyphs are mapped by
 * id); OpenType's OS/2 section on `fsType` (bits 1 to 3, 8 and 9, the
 * least restrictive rule); Adobe's CFF specification (TN 5176: each DICT's
 * operators). Core Text's CTFontManager and DirectWrite's font set builder take
 * a font's bytes but write no subset: no platform API to compare. Hazel:
 * no subsetting (`.refs/` read for Rabbittus only; nothing maps).
 */

#endif /* RBTTEXT_FACE_SUBSET_DRAFT_H */
