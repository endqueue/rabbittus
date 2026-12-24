/*
 * rbttext_shaping_cap_draft.h - Rabbittus Text: a cap on what shaping one
 * layout may cost, set by the caller in RBTTEXT_LAYOUT_DESC and counted over
 * the whole build, met as RBT_RESULT_LIMIT, a real failure for memory staying
 * RBT_RESULT_OUT_OF_MEMORY (card A128, option a, decided 2026-12-24 with the
 * user).
 *
 * DRAFT, not approved. Not built, not in any target.
 *   Version 1: the first. Version 2, lens 1 (security: what costs more
 *   than its count). Version 3, lens 2 (the layout: its shaping calls,
 *   plans, pieces, variable advances). Version 4, lens 3 (callers and
 *   tests: the tests' fonts, relations and cases). Version 5, lens 4
 *   (the ABI and the whole against the card).
 *   Findings: the workspace's prompts/owed_drafts_24_a128_record.md, whose
 *   "Measuring" holds every number below, its commands and its program.
 * One field appended to RBTTEXT_LAYOUT_DESC (88 bytes to 96), text, one
 * more named change to the vendored HarfBuzz, and no new call, code or
 * struct type (rabbittus 0.3.0, untagged).
 *
 * Written against include/text/rbttext.h and include/rbtcore.h as read on
 * 2026-12-24 (rabbittus 0.3.0, untagged, commit 8b50615), src/text/
 * rbttext_layout.cpp, src/text/rbttext_internal.hpp,
 * cmake/rbttext_harfbuzz_changes.cmake (its nine changes), CMakeLists.txt,
 * abi.txt, and HarfBuzz 14.6.0 as built (each file named where it is
 * changed below; hb-shape.cc, hb-shape-plan.cc, hb-limits.hh).
 *
 * Every item below is marked [ADDED], [CHANGED] or [REMOVED]; nothing
 * unmarked changes. It compiles after rbttext.h (the form of
 * ../carrottus/drafts/built/crnet_http_address_policy_draft.h, lines 25 to
 * 39): the struct whose field is [ADDED] is written whole in a comment, as
 * it would read, since rbttext.h already declares it; its layout is checked
 * by a draft-only mirror at the end (not part of the change); [CHANGED]
 * text on a declaration the header already makes is a comment. Checked as
 * C11 and C++17 by clang and gcc (the record).
 *
 * ---------------------------------------------------------------------------
 * Why
 * ---------------------------------------------------------------------------
 *
 * A font's substitution and positioning rules are a small program the
 * shaper runs over the text: a rule may call others, nested, at every
 * glyph. A font that passes every cap a face desc sets can still make its
 * rules ask for each other, so laying out a text costs what the font
 * decides. HarfBuzz 14.6.0 bounds one shaping call at 4,096 of its
 * operations a character (at least 65,536), fixed when it is compiled,
 * which no caller sets or reads; past it the layout fails today as
 * RBT_RESULT_OUT_OF_MEMORY, which tells the caller the machine is out of
 * memory. Measured over about 16 KiB (Release; the record): lookups
 * chained twice at each of 8 levels 443 ms;
 * 21,844 one-codepoint runs 2.2 s (each call gets 65,536 at least); a
 * lookahead of 16,384 glyphs 1.5 s, 1,000 rules tried at each glyph 13 s,
 * a `morx` of 10,000 subtables 2.3 s, spending little or none of
 * HarfBuzz's count. And a piece of 524,289 to
 * 1,048,575 codepoints of ordinary text fails as out of memory: HarfBuzz
 * stores 4,096 times its length in an int, negative there.
 * The limit is the caller's to choose, as every other cap on an untrusted
 * font is (cards A99, A105, A106), told apart by its own code when met.
 *
 * ---------------------------------------------------------------------------
 * What an operation is
 * ---------------------------------------------------------------------------
 *
 * A step of shaping, counted as the shaper takes it: each glyph a rule of
 * the face (a lookup, of substitution or positioning, or a state machine's
 * transition) moves, copies, merges or marks; each rule calling another;
 * and, which the shaper's own count leaves out: each lookup the face's
 * features name, at each shaping call; each subtable, rule and ligature
 * tried at a glyph; each glyph a lookup walks past without applying (by
 * coverage or its flags); each glyph a context's match steps over,
 * matched or skipped, input, backtrack and lookahead alike; each glyph a
 * substitution adds; each pass of a state machine (`morx`, `kerx`,
 * `kern`) and each glyph it checks the text against; each lookup index
 * a shaping plan's features list, each plan a build uses; each outline
 * point a variable face's advance is computed from. It is a count, not
 * time: one costs 4 to 24 ns on the build machine, quiet, where a cap
 * stopped hostile faces, and 4 to 43 in ordinary text (the record), so a
 * cap bounds time only with the caller's own margin. The same text, faces
 * and desc spend the same count on every platform (integers only; HarfBuzz
 * pinned, with no shaper chosen
 * from the environment, HB_NO_GETENV); a later pin of HarfBuzz may count
 * differently, which its release notes say.
 *
 * Ordinary text in one face a run of its script spends, over a whole
 * layout (its measuring pass and each line's), at most 50.8 operations a
 * byte in the 24 faces measured (Latin, Arabic, Devanagari, Thai, Hangul,
 * Han; the most Noto Sans Devanagari, lines of a few words); by
 * HarfBuzz's own count alone, at most 2.25. Each piece shaped apart (a
 * change of face, script or direction) adds about twice its face's
 * lookups: words of two scripts over a chain of two faces, 21.6 to 30.2
 * a byte; a face change at every codepoint, up to 66.5.
 *
 * [CHANGED] (inside the vendored copy: cmake/rbttext_harfbuzz_changes.cmake,
 * change 10, its parts checked at configure as the nine are, configure
 * failing where one no longer applies; no text in the header) What
 * HarfBuzz's buffer counts, while a caller's budget is set on it (a call of
 * the copy's own, below; with none set, HarfBuzz's own limits hold as at the pin):
 *   10a hb-buffer.hh: `max_ops` an int64_t (it is an int, made negative by
 *       enter() from 524,289 characters); three members: the budget set
 *       (0 for none), what was left at leave(), and the first reason the
 *       shape stopped (nothing, memory, the budget, `max_len`, nesting),
 *       kept once set.
 *   10b enter(): with a budget set, `max_ops` is the budget, in place of
 *       4,096 a character and its 65,536 floor; the stop reset.
 *   10c leave(): what is left of `max_ops` kept before it is reset.
 *   10d enlarge(): a size past `max_len` records the stop `max_len`, a
 *       failed allocation the stop memory.
 *   10e recurse(): nesting past HB_MAX_NESTING_LEVEL (64) records it.
 *   10f, 10g apply_forward() and apply_backward() (hb-ot-layout.cc): one a
 *       glyph each lookup walks, with a budget set (as every charge below).
 *   10h, 10i the skipping iterator's next() and prev()
 *       (hb-ot-layout-gsubgpos.hh): one a step, matched or skipped (a
 *       backtrack or lookahead may name 65,535 glyphs; only the input is
 *       held to 64).
 *   10j make_room_for() (hb-buffer.cc): one a glyph a substitution adds
 *       (out beyond in).
 *   10k match_input(), and RuleSet's and ChainRuleSet's fast-path loops:
 *       one a rule tried; LigatureSet's two loops: one a ligature tried.
 *   10l hb_ot_layout_lookup_accelerator_t::apply(): one a subtable tried.
 *   10m hb_ot_map_t::apply() (hb-ot-layout.cc): one a lookup visited.
 *   10n the AAT StateTableDriver's drive() (hb-aat-layout-common.hh): one a
 *       pass of its loop; buffer_intersects_machine(): the buffer's glyphs.
 *   10o hb-config.hh: HB_OPTIMIZE_SIZE is no longer set from
 *       __OPTIMIZE_SIZE__ (GCC's and Clang's -Os), which switches the rule
 *       sets' fast paths and so what 10k counts: one count in every
 *       configuration.
 *   10p hb-buffer.h: rbttext_hb_buffer_set_ops_budget() (which also resets
 *       what is left and the stop: HarfBuzz returns before enter() for an
 *       empty buffer), rbttext_hb_buffer_get_ops_left(),
 *       rbttext_hb_buffer_get_stop(), defined in hb-buffer.cc.
 *   10q hb-shape-plan.h: rbttext_hb_shape_plan_execute() (hb-shape-plan.cc):
 *       enter(), hb_shape_plan_execute(), leave(), its result returned.
 *       Only hb_shape_full() calls enter() and leave(), and it takes the
 *       face's cached plan; the layout's own plans (below) run through this.
 *   10r hb-ot-shape.cc, default positioning and fallback mark positioning:
 *       for a variable face whose advances or extents come from its
 *       outlines (gvar or CFF2 with no HVAR), one a point of each glyph's
 *       outline times its variation tuples, read from the glyph's headers
 *       before the advance is computed (composites summed over their
 *       components), per advance asked, never per cache miss (the cache
 *       is the shared face's, and lost to a failed allocation). The default
 *       instance reads hmtx and is not charged.
 * 10p and 10q are the copy's only new names.
 * Each charge that runs `max_ops` below 0 clears `successful`, as
 * HarfBuzz's own do. The state is the buffer's, which is the layout's own:
 * no global, no thread_local. rbttext_harfbuzz_changes.cmake's header
 * comment ("Shaping and drawing read none of the code changed but change
 * 8's") gains change 10, and its copy leaves its nine files out by name.
 * Tried through HarfBuzz's public API, and not enough: no call sets or
 * reads `max_ops`, HB_BUFFER_MAX_OPS_FACTOR is the build's for every call,
 * and hb_buffer_set_message_func()'s "start recursing" is compiled only
 * with HB_DEBUG, its answer ignored (apply_lookup()).
 *
 * ---------------------------------------------------------------------------
 * RBTTEXT_LAYOUT_DESC
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] RBTTEXT_LAYOUT_DESC gains one field at its end, after
 * `letter_spacing` (88 bytes to 96 on every 64-bit target). As it would
 * read (the fields above it unchanged):
 *
 *   typedef struct RBTTEXT_LAYOUT_DESC {
 *   	RBT_STRUCT_BASE base;
 *   	rbttext_chain chain;
 *   	const char *text;
 *   	uint32_t text_size;
 *   	const char *language;
 *   	RBTTEXT_DIRECTION direction;
 *   	uint32_t features;
 *   	const RBTTEXT_FEATURE *extra_features;
 *   	uint32_t extra_feature_count;
 *   	float em_size;
 *   	float max_width;
 *   	RBTTEXT_ALIGN align;
 *   	float line_spacing;
 *   	float letter_spacing;
 *   	// [ADDED] Why: a face's rules decide what shaping costs, and only
 *   	// the font decides them.
 *   	/ ** The most operations shaping the whole layout may spend (rbttext.h,
 *   	 * "Operations"): its measuring and each line, every piece of one
 *   	 * face, one budget for the build. Not 0; UINT64_MAX for no cap (any
 *   	 * cap replaces the shaper's own bound of 4,096 a character): no cap is
 *   	 * for text and faces the caller vouches for. A layout that would spend
 *   	 * more is RBT_RESULT_LIMIT, refused where the budget runs out, the
 *   	 * layout left empty. A build spends a fixed part (each face's plans,
 *   	 * about its features' lookups, and twice its lookups a piece) and a
 *   	 * part with the text: ordinary text in one face a run up to about 51
 *   	 * a byte; one costs about 4 to 43 ns, so the caller chooses the cap
 *   	 * from the text's size, its faces and the time it allows. A stroke
 *   	 * face's runs, which have no rules, spend nothing.
 *   	 * @warning What the layout holds grows with what it shapes, up to
 *   	 * about 42 bytes an operation of the cap, and is kept, a refusal's
 *   	 * too, until the layout is destroyed. * /
 *   	uint64_t max_operations;
 *   } RBTTEXT_LAYOUT_DESC;
 *
 * 64 bits: a layout's text may be up to 4 GiB, at tens a byte (10a).
 * [CHANGED] (rbttext_layout.cpp, a fault today, beyond the card's words)
 * Two bounds of the build, RBT_RESULT_LIMIT before HarfBuzz is called:
 * a paragraph past INT_MAX codepoints, "a paragraph passed the shaper's
 * 2,147,483,647 codepoints" (the `int` hb_buffer_add_codepoints() takes
 * its length in, which wraps today), checked where its codepoints are
 * counted, before its arrays; a piece past INT_MAX / 8, "a piece of text
 * passed the shaper's 268,435,455 codepoints" (hb-buffer.cc drops such a
 * piece silently, `successful` true, so it is laid out as nothing today).
 *
 * ---------------------------------------------------------------------------
 * The call
 * ---------------------------------------------------------------------------
 *
 * rbttext_layout_build()'s check, one `if`, one result, one message, after
 * `letter_spacing`'s (the desc's order): a `max_operations` of 0 is
 * RBT_RESULT_INVALID_ARGUMENT, "desc's max_operations is 0".
 *
 * [CHANGED] (inside rbttext_layout.cpp) The build keeps what is left of the
 * budget (build_context, 64 bits), started at `max_operations`. Each outline
 * face's shaping call is handed what is left plus one (10a, 10b; INT64_MAX
 * past it, and for UINT64_MAX) and run through 10q with its plan (below),
 * whose result it reads (hb_shape() drops a plan's failure), and after it:
 *   0. the first stop memory (10d), the plan not executed: as 4;
 *   1. none left (0 or less): RBT_RESULT_LIMIT, "shaping spent desc's
 *      max_operations of %llu operations". This comes first, whatever
 *      `successful` says: HarfBuzz stops a context's nested calls and
 *      `morx`'s insertions at 0 left with `successful` still true, so a
 *      shape cut short is never laid out. Handed one more than is left, a
 *      shape that spends exactly what is left still leaves 1;
 *   2. the stop `max_len` (10d): RBT_RESULT_LIMIT, "a run's glyphs passed
 *      the shaper's bound of 256 a character, at least 65,536"
 *      (HB_BUFFER_MAX_LEN_FACTOR and _MIN, bounds of the build);
 *   3. the stop nesting (10e): RBT_RESULT_LIMIT, "the face's lookups nest
 *      past the shaper's 64 levels";
 *   4. the plan not made, or the buffer not `successful`:
 *      RBT_RESULT_OUT_OF_MEMORY, as today;
 *   5. else what it spent is taken from what is left, and the build goes on.
 * Step 0 first: a failed allocation may run what is left out through the
 * charges after it, and is memory. The measuring pass and every line's
 * shaping draw on the one budget, in the build's order, so the verdict
 * for one desc, text and chain is the same on every machine, at any call
 * order of other layouts and whatever the layout built before.
 *
 * [CHANGED] (inside rbttext_layout.cpp, beyond the card: the record's Q4)
 * The shaping plans are the layout's own: made by hb_shape_plan_create2()
 * (which HarfBuzz doesn't keep on the face) for each face, script and
 * direction the build meets, kept while the chain, language and features
 * stay those of the last build, and destroyed when they change or with the
 * layout. Each plan is charged at its first use in each build, made then
 * or kept, so a kept plan changes no count: the face's plan charge, worked
 * out by the layout when it first meets the face and kept with its plans
 * (a 64-bit sum; nothing written on the face, which builds share), is the
 * lookup indices its GSUB's and GPOS's feature
 * records list, summed, plus its `morx` chains' feature entries (what
 * HarfBuzz's map builder walks and sorts: one feature listing lookup 0
 * 32,000 times took 16 to 24 ms a plan, charged 17 by a lookup count).
 * A charge above what is left is the step 1 refusal, before the plan is
 * made; one equal to it passes. Why: HarfBuzz keeps a plan on the
 * face for every script, direction, language and feature set a call
 * brings, for the face's life (about 20 bytes a lookup a plan measured:
 * 80 scripts of a 2,200-lookup font, 3.5 MB kept by the face, spending
 * 492), which no cap of the layout's reaches.
 *
 * On any refusal the layout is left empty (no glyph, no line) and usable,
 * as rbttext_layout_build() already says of a failure; nothing is kept of
 * what was spent. A layout built again with a larger cap gives the same
 * glyphs as one never refused.
 *
 * [CHANGED] (inside rbttext_layout.cpp, the build's change, beyond the card:
 * the record's Q2) place_line() finds whether a glyph's cluster is the
 * line's last by one backward pass over the line's glyphs, where it scans
 * forward from each glyph today: one cluster of n glyphs costs n^2/2
 * comparisons today (131,071 marks on one base, 3.2 s, 98.7% of it this
 * scan), and n after. The glyphs and their advances are unchanged, bit for
 * bit.
 *
 * Not counted, and why (each read, linear in the text or bounded by the
 * caller): decoding and the paragraphs (one pass); the bidirectional
 * algorithm (SheenBidi, linear in a paragraph); scripts (one pass); each
 * codepoint's face, chosen by its cmap before shaping and never shaped
 * again in another (at most the chain's faces a codepoint); line breaking
 * (libunibreak, one pass; the wrap loop walks a cluster at most three
 * times); placing and aligning (one pass a line, with
 * place_line()'s change); HarfBuzz's normalisation (its growth charged by
 * 10j), its attachment chains (at most 64 a glyph, each link cleared as it
 * is walked) and its fallback mark positioning (one pass a cluster); a
 * face's sanitizing and lookup accelerators, made once a face and bounded
 * by its face desc's caps.
 *
 * Threads: unchanged. The budget, the buffer and now the plans are the
 * layout's own, so builds over one chain still overlap.
 *
 * ---------------------------------------------------------------------------
 * The header's own text
 * ---------------------------------------------------------------------------
 *
 * [CHANGED] rbttext.h's "Defaults": "Each face desc's caps, the generate
 * and atlas descs' `max_edges` and rbttext_face_get_glyph_outline()'s
 * `max_segments` are required" gains "and the layout desc's
 * `max_operations`"; its 0 and largest-value rule then covers it.
 *
 * [ADDED] rbttext.h's file comment gains, after "Edges":
 *   "@par Operations
 *   Shaping a layout is counted in operations, against its desc's
 *   `max_operations`: each glyph a face's rule moves, copies, merges or
 *   marks, and each rule calling another; each lookup a face's features
 *   name, at each shaping of a piece; each subtable, rule and ligature
 *   tried at a glyph; each glyph a lookup or a context's match steps over;
 *   each glyph a substitution adds; each pass of a state machine and each
 *   glyph it checks; each lookup a shaping plan's features list, for each
 *   plan a build uses; each point a variable face's advance is computed
 *   from. It is a count, not a time. The same text, faces and desc spend
 *   the same count on every machine; a later release of this library may
 *   count differently, which its notes say.
 *
 * [CHANGED] rbttext.h's "Results", RBT_RESULT_LIMIT's line gains, before
 * the face caps: "a layout's shaping past its desc's `max_operations`, or
 * past a bound of the build (a run's glyphs at 256 a character, lookups
 * nested 64 deep)"; RBT_RESULT_OUT_OF_MEMORY's is unchanged, and so no
 * longer covers those.
 *
 * [CHANGED] rbttext_layout_build()'s @return: "RBT_RESULT_LIMIT if shaping
 * would spend more than `max_operations`, or passes a bound of the build
 * (rbttext.h, "Results")" before RBT_RESULT_OUT_OF_MEMORY; "a value a field
 * refuses" already covers the 0. Its text gains "Shaping is counted against
 * `max_operations` over the whole build: each text is shaped to be
 * measured and again for each line."
 *
 * Unchanged: every other desc and call, RBTTEXT_LAYOUT_INFO (no count
 * reported: the record's Q3), every layout within its cap, bit for bit.
 *
 * ---------------------------------------------------------------------------
 * ABI
 * ---------------------------------------------------------------------------
 *
 * Read against abi.txt (2026-12-24: RBTTEXT_LAYOUT_DESC size=88 align=8,
 * `letter_spacing` @84, no padding at its end):
 *   - RBTTEXT_LAYOUT_DESC: `max_operations` @88, size 96. On every 64-bit
 *     target, LP64 and LLP64; no 32-bit target is built.
 *   - No function, enum, code or struct type added or removed.
 * A break, allowed before 1.0 (rbtcore.h, "Version") and listed with
 * `./check.sh --update-abi` at the build: the struct grows, so a caller
 * built against the old header hands 88 bytes the library reads 96 of
 * (RBT_STRUCT_BASE has no size and the type is unchanged): harmless only
 * because a caller is built against the header of the library it links.
 * One recompiled without setting the field is refused (a 0), never laid
 * out uncapped. Behaviour breaks, at any cap, UINT64_MAX included: nesting
 * past 64 and a run past 256 glyphs a character are LIMIT, not
 * OUT_OF_MEMORY; a piece of 524,289 codepoints or more, refused as out of
 * memory, is laid out; the shaper's 4,096 a character no longer refuses
 * (the record's Q1); a piece or paragraph past the bounds above, laid out
 * as nothing or read past today, is LIMIT. The misuse harness is made
 * again after --update-abi, unchanged (it passes a null desc). No version
 * raise: 0.3.0 is untagged, and its first tag holds this with A99's,
 * A105's and A106's. From 1.0 the field is
 * frozen with the struct.
 *
 * ---------------------------------------------------------------------------
 * Tests (none runs now)
 * ---------------------------------------------------------------------------
 *
 * In tests/rbttext_tests.c, through the public API, each first seen
 * failing on the build machine (Fedora, rabbittus-linux-vulkan, Debug), at
 * compile, then, with the field declared and nothing else changed, as
 * named; "guard" passes today too. Its layout_desc() sets a finite cap of
 * 1 << 24, so every existing layout runs the count. The fonts are the
 * tests' own, small, made by tests/data/rbttext/make_shaping_fonts.py
 * (fontTools 4.61.1, its command in NOTICE.md), over font A: chained
 * lookups (60 levels once; 5 levels five times; 64 levels and 65, at and
 * past the bound), multiplications 2 x 16 and 3 x 8 (256 and 512 glyphs a
 * character), one single substitution, lookups whose flags skip every
 * glyph, and the walk fonts below. N, N2, N3 are each test's count, found
 * by bisection and pinned beside it with how: guards against a change of
 * count; each "relation" below holds whatever the pin.
 *   - layout_ops_zero: 0: INVALID_ARGUMENT naming the field, the layout
 *     empty; 0 with `letter_spacing` NaN names `letter_spacing`. Fails: OK.
 *   - layout_ops_exact: font A, a fixed text with ligatures and kerning,
 *     one line: at N OK, the glyphs as at UINT64_MAX; at N - 1 LIMIT
 *     naming the cap, info all 0. Relation: the single substitution over k
 *     and 2k glyphs differs by k times the charge a glyph its lookup
 *     spends, worked out from change 10's list beside the test. Fails: OK.
 *   - layout_ops_whole: the same text in three lines, a chain of two faces,
 *     a right-to-left run: OK at N2, LIMIT at N2 - 1; relation: N2 above
 *     the same text and chain's count at width 0. Fails: OK.
 *   - layout_ops_rebuilt: in one layout, N - 1 then N: the glyphs, lines
 *     and runs of a fresh layout's, bit for bit; N then N - 1: LIMIT (a
 *     kept plan still charged); the 65-level font, then font A: OK (the
 *     stop reset). Fails at the first refusal.
 *   - layout_ops_causes: the chained font under its count: "max_operations";
 *     at UINT64_MAX the 65-level font: "nest", the 64-level font OK, 3 x 8
 *     over 300 characters: "256 a character", 2 x 16 OK (the factor
 *     exactly); the 65-level font under what it spends: "max_operations"
 *     (step 1 first). Each LIMIT fails today as OUT_OF_MEMORY.
 *   - layout_ops_lifted: 5 levels five times over 16 bytes at UINT64_MAX:
 *     OK (the record's Q1). Fails: OUT_OF_MEMORY.
 *   - layout_ops_silent: the 60-level font at each cap from N3 - 70 to
 *     N3 - 1: LIMIT every time. Fails: OK at some.
 *   - layout_ops_walks: at 64 a byte, LIMIT where HarfBuzz's own count
 *     passes: flags skipping every glyph; 2 x 16; a lookahead of 256 and a
 *     backtrack of 256 over 512 bytes; reverse chaining alike; 100 rules
 *     failing at their 50th glyph; 100 ligatures of 64 components; a
 *     `morx` of 100 subtables; 2,000 lookups over 64 one-codepoint runs.
 *     Fails: OK, each. The lenses' sizes are rbttext_bench's, Release.
 *   - layout_ops_plans: one desc built twice in one layout and once fresh:
 *     the same least cap; a feature listing one lookup 1,000 times charged
 *     so; relation: the least cap over 80 scripts less that over one script
 *     of the same length is at least 79 plan charges. Fails: OK.
 *   - layout_ops_variable: a gvar face with no HVAR, two glyphs of a few
 *     points and tuples, at a non-default instance (the default reads
 *     hmtx, uncharged): its least cap the same fresh and after another
 *     layout over the face; above its HVAR twin's. Fails: equal.
 *   - layout_ops_long_piece: 524,288 and 600,000 codepoints of "office "
 *     in font A, one paragraph, at UINT64_MAX: OK. Fails: OUT_OF_MEMORY
 *     at 600,000; UBSan's overflow at both. Its Debug time recorded.
 *   - layout_ops_none: a stroke face at a cap of 1, and layout_desc() at
 *     UINT64_MAX over the existing layouts: OK, unchanged. Guard.
 * The piece bound's LIMIT (a 256 MiB text of one piece): rbttext_bench,
 * Release, its time and peak memory recorded.
 * tests/rbttext_bits_tests.c: each layout's least cap (L OK, L - 1 LIMIT,
 * checked) recorded beside its bits; bits unchanged at UINT64_MAX and at
 * L; a CRC of 'a' and 8,191 U+0301 in font A pinned before place_line()'s
 * change (32,767 for its time, Release, 201 ms today, in the record).
 * tests/rbttext_allocfail_tests.c gains its first layouts, A106's form,
 * font A over the exact test's text: at 4 N each allocation of ours failed
 * in turn, OUT_OF_MEMORY or OK, never LIMIT; at N - 1, the unfailed run
 * LIMIT, each failed one OUT_OF_MEMORY or listed where HarfBuzz got by
 * (step 0's order, and an allocation failing elsewhere that charges then
 * run out); the plans' face memory unchanged after the layout's
 * destroy (`counts.live`). Fails: no such run. Its reader's FONT_CAPACITY
 * grows to the fonts'.
 * tests/rbtnoalloc_tests.c: a finite cap; a rebuild allocates nothing.
 * Guard. tests/rbttext_threads_tests.cpp: two layouts, fresh faces each
 * round, built at once: both at N OK, and N beside N - 1, OK and LIMIT,
 * every time. Fails: OK at N - 1.
 * tests/fuzz/rbttext_fuzz.cpp: lay_out()'s loose cap from LAYOUT_TEXT's
 * count over the corpus (about 1 << 20, recorded), LIMIT accepted naming
 * "max_operations", "nest" or "256 a character" where it checks
 * OUT_OF_MEMORY; selector 19 lays LAYOUT_TEXT out at a tight cap from an
 * input byte (2^8 to 2^20, log scale) and the loose: tight OK means loose
 * OK with the same glyphs, lines, runs and info; else LIMIT. Fifteen
 * minutes with `rabbittus-linux-vulkan-fuzz`, a crash kept in regressions/.
 * Fails: OK at every tight cap. Untested by a test: 10o (no preset builds
 * -Os); configure's check that the part applies is its test.
 *
 * ---------------------------------------------------------------------------
 * What was compared
 * ---------------------------------------------------------------------------
 *
 *   - Cards A99's, A105's and A106's caps, as built (drafts/built/
 *     rbttext_face_caps_draft.h, rbttext_shx_caps_draft.h,
 *     rbttext_glyph_edges_draft.h): the same form, 0 refused, the type's
 *     largest for none, RBT_RESULT_LIMIT naming the cap; A106's draw
 *     budget, handed to HarfBuzz's own counter, as this hands its buffer's.
 *   - HarfBuzz 14.6.0: its own bounds (hb-limits.hh: 4,096 operations and
 *     256 glyphs a character, each at least 65,536, 64 levels of nesting,
 *     64 glyphs a context's input, none on its backtrack or lookahead),
 *     constants of its build no caller sets; what spends `max_ops`
 *     (shift_forward(), move_to(), glyph flags but over
 *     spans past 255, recurse(), `morx`'s epsilon transitions and
 *     insertions) and what doesn't (the rest of change 10's list), read
 *     and measured by lenses 1 and 2.
 *   - Hazel: .refs/ missing, not compared.
 */

#ifndef RBTTEXT_SHAPING_CAP_DRAFT_H
#define RBTTEXT_SHAPING_CAP_DRAFT_H

#include "include/text/rbttext.h"

/* Draft-only layout check, not part of the change: the desc as it would
 * read, checked against the offsets and size under "ABI". */
#if defined(__cplusplus)
#define RBTTEXT_SHAPING_CAP_DRAFT_ASSERT(c, m) static_assert(c, m)
#else
#define RBTTEXT_SHAPING_CAP_DRAFT_ASSERT(c, m) _Static_assert(c, m)
#endif
#include <stddef.h>

typedef struct RBTTEXT_SHAPING_CAP_DRAFT_LAYOUT_DESC {
	RBT_STRUCT_BASE base;
	rbttext_chain chain;
	const char *text;
	uint32_t text_size;
	const char *language;
	RBTTEXT_DIRECTION direction;
	uint32_t features;
	const RBTTEXT_FEATURE *extra_features;
	uint32_t extra_feature_count;
	float em_size;
	float max_width;
	RBTTEXT_ALIGN align;
	float line_spacing;
	float letter_spacing;
	uint64_t max_operations;
} RBTTEXT_SHAPING_CAP_DRAFT_LAYOUT_DESC;

RBTTEXT_SHAPING_CAP_DRAFT_ASSERT(offsetof(RBTTEXT_SHAPING_CAP_DRAFT_LAYOUT_DESC, letter_spacing) ==
                                     offsetof(RBTTEXT_LAYOUT_DESC, letter_spacing),
                                 "the layout desc's fields before the cap are unchanged");
RBTTEXT_SHAPING_CAP_DRAFT_ASSERT(sizeof(RBTTEXT_LAYOUT_DESC) == 88, "the layout desc is 88 bytes today");
RBTTEXT_SHAPING_CAP_DRAFT_ASSERT(offsetof(RBTTEXT_SHAPING_CAP_DRAFT_LAYOUT_DESC, max_operations) == 88,
                                 "the layout desc's max_operations @88");
RBTTEXT_SHAPING_CAP_DRAFT_ASSERT(sizeof(RBTTEXT_SHAPING_CAP_DRAFT_LAYOUT_DESC) == 96,
                                 "the layout desc becomes 96 bytes");

#endif
