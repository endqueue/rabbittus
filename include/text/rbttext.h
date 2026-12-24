#ifndef RBTTEXT_H
#define RBTTEXT_H

#include "../rbtcore.h"
#include "../rbtmath.h"
#include <stdbool.h>
#include <stdint.h>

#if __cplusplus
extern "C" {
#endif

/**
 * @file rbttext.h
 * @brief Rabbittus Text - text into positioned glyphs, and the glyphs' distance-field
 * atlas, and their outlines.
 *
 * General purpose: it doesn't know what the text is for. A string, a style
 * and a width go in; glyph ids, positions, source byte ranges and boxes come
 * out, and for the glyphs a multi-channel signed distance field atlas
 * (MTSDF) to draw them from, or their outlines as contours of lines and
 * curves, or for a single-stroke face the strokes as line segments. For an
 * outline face it also writes a subset of the font, the glyphs a caller
 * names, as a new font (rbttext_face_write_subset()).
 *
 * What it holds, each an object the caller creates and passes in:
 *   - Faces (#rbttext_face): an OpenType or TrueType font made from bytes the
 *     caller supplies (rbttext_face_create()), or a single-stroke face made
 *     from the caller's polylines (rbttext_face_create_stroke()) or read from
 *     a Hershey font (rbttext_face_create_hershey()).
 *   - Fallback chains (#rbttext_chain): an ordered list of faces; for each
 *     codepoint the first face that has a glyph for it wins.
 *   - Layouts (#rbttext_layout): UTF-8 text shaped and broken into lines
 *     with one chain.
 *   - Atlases (#rbttext_atlas): the MTSDF of every glyph a caller has asked
 *     for, packed on demand into pages of a size the caller chose.
 *
 * What it deliberately does not do:
 *   - No file I/O. A face is made from bytes in memory; an atlas is saved
 *     to and loaded from bytes in memory. No font search path, no system
 *     font lookup, no disk cache: where fonts and cached atlases live is
 *     the caller's.
 *   - No GPU. An atlas page is RGBA8 pixels in memory and the glyphs are
 *     positions and rectangles; uploading and drawing them is the caller's.
 *   - No default font and no global state.
 *   - No platform text engine. Shaping, bidirectional reordering and line
 *     breaking are one implementation on every platform, so the same input
 *     gives the same output, bit for bit, everywhere: a layout can be
 *     cached, compared or sent to another machine by its caller.
 *
 * @par Coordinates
 * Three spaces, and every field says which it is in:
 *   - Font space, for what describes a face (RBTTEXT_FACE_METRICS, and the
 *     polylines a caller gives rbttext_face_create_stroke()): em units (1 is
 *     the em), y up, the origin on the baseline at the glyph's pen
 *     position. A descender is negative.
 *   - Font units, for a glyph's outline (rbttext_face_get_glyph_outline()):
 *     the font's design units, RBTTEXT_FACE_METRICS's `units_per_em` to the
 *     em, y up, the origin on the baseline at the glyph's pen position; a
 *     variable face's points at its variations, their fractions kept.
 *   - Layout space, for everything else Rabbittus Text produces (but a glyph's
 *     outline and a stroke face's polylines): x right, y down, the
 *     origin at the top-left of the layout, in output units, which are em
 *     units times RBTTEXT_LAYOUT_DESC's `em_size` (an `em_size` of 1 gives em
 *     units, a pixel size gives pixels). An atlas glyph's plane bounds are
 *     in em units with y down, relative to the glyph's origin, so they
 *     scale by `em_size` straight into layout space.
 *
 * @par Not built yet
 * (RBTTEXT_TODO.md) A caller-set script per run, tab stops, hit-testing
 * and caret calls, ellipsis truncation, an atlas that evicts. Each is a new
 * call or a struct chained onto a desc; none changes what today's calls
 * produce.
 *
 * @par Threads
 * rbtcore.h's rule ("Threads"): a layout and an atlas are each used by one
 * caller at a time. What is particular here: a face and a chain never
 * change after they are created, so the calls that only read them may
 * overlap each other, from any number of threads - building layouts (each
 * on its own layout), generating glyphs with rbttext_generate_glyph(),
 * taking their outlines with rbttext_face_get_glyph_outline(), writing a
 * face's subset (rbttext_face_write_subset()), inserting into atlases (each
 * its own) and the face and chain getters.
 * None of them may overlap the destroy of a face or chain they read. Each
 * call that may is marked. rbttext_generate_glyph() is the expensive call
 * and takes no layout or atlas, so a caller can spread generation over its
 * own threads and insert the results one at a time. Rabbittus Text starts no thread
 * and never calls back.
 *
 * @par Results
 * Calls return RBT_RESULT (rbtcore.h): RBT_RESULT_OK, a general code, or an
 * RBT_RESULT_TEXT_* one. The general codes mean, here:
 *   - RBT_RESULT_INVALID_ARGUMENT: also a desc field left at a value its
 *     comment refuses, a stroke face where a call needs an outline face,
 *     and a face or chain of the wrong kind.
 *   - RBT_RESULT_NOT_FOUND: no such glyph, codepoint, page or collection
 *     index.
 *   - RBT_RESULT_LIMIT: an atlas over its `max_pages`, a glyph larger than
 *     one page, a glyph's outline past its generate or atlas desc's
 *     `max_edges` (counted as it is drawn), a glyph's outline past
 *     rbttext_face_get_glyph_outline()'s `max_segments`, or past the work
 *     budget a glyph is drawn within (HarfBuzz's, 2^24 of its units, fixed
 *     by the build, the one rbttext_generate_glyph() draws within), or a
 *     font past a cap its face desc sets (`max_data_size`,
 *     `max_faces`, `max_tables`, `max_glyphs`, `max_axes`, `max_points`,
 *     `max_steps`): the caller's bound or the build's, compared with what
 *     the file lays out or what reading it makes, so it is told apart from
 *     RBT_RESULT_TEXT_NOT_A_FONT; a subset past its `max_size`.
 *   - RBT_RESULT_CORRUPT_DATA: saved atlas bytes that fail their checksum.
 *   - RBT_RESULT_UNSUPPORTED: saved atlas bytes in a format version this
 *     build doesn't read; a font container or outline kind Rabbittus Text
 *     doesn't read (dfont, 'typ1'; an SHX big font); a glyph given only as
 *     a bitmap or colour layers, where its outline is asked for; a face a
 *     subset can't be made of (no glyf or CFF outlines, both, a VARC or
 *     CFF2 table).
 *   - RBT_RESULT_OUT_OF_MEMORY: an allocation failed; nothing the call
 *     made is left behind; for rbttext_face_get_glyph_outline(), also a
 *     fill whose two draws differ (an allocation HarfBuzz failed without
 *     saying so), which may leave the caller's array's first elements 0; for
 *     rbttext_face_write_subset(), also two makings of the subset that
 *     differ, for the same reason, with nothing written.
 * Of the RBT_RESULT_TEXT_* codes (rbtcore.h), RBT_RESULT_TEXT_NOT_A_FONT is
 * bytes that aren't a font the call reads, or one too broken to read; for
 * an outline, also HarfBuzz's allocation failing inside its draw, and where
 * it failed loading a table of the face, every later outline of the face;
 * for a subset, also a font HarfBuzz's subsetter fails on, or an allocation
 * failing inside it.
 *
 * @par Error messages
 * Every call that can fail for a reason worth a sentence takes an
 * RBTTEXT_ERROR pointer (NULL to skip it), as rbtarchive.h's do: on failure
 * it holds a description naming the argument or the part that failed; on
 * success its message is empty. Being per call, not on an object, it lets
 * the calls that read one face overlap (see "Threads").
 *
 * @par Struct bases
 * Every desc and every struct Rabbittus Text fills in for one call starts with a
 * `base` (rbtcore.h, "Struct bases"): the caller sets `base.type` to the
 * struct's own RBT_STRUCT_TYPE_TEXT_* and `base.next` to NULL, on the
 * output structs too. A wrong type is RBT_RESULT_STRUCT_WRONG_TYPE and a
 * chained struct RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN: nothing chains onto any
 * of them yet. The array elements Rabbittus Text reads or hands out (RBTTEXT_GLYPH,
 * RBTTEXT_LINE, RBTTEXT_RUN and the others marked frozen) and RBTTEXT_ERROR
 * have none.
 *
 * @par Defaults
 * Nothing in a desc has a default. A size, a range or a limit left at 0 is
 * refused unless its comment says what 0 means; which OpenType features
 * apply is the caller's to say, kerning and ligatures included. Each face
 * desc's caps, the generate and atlas descs' `max_edges` and
 * rbttext_face_get_glyph_outline()'s `max_segments` are required:
 * a cap of 0 is refused, except `max_axes`, whose 0 means no axes; a cap's
 * type's largest value means no cap.
 *
 * @par Edges
 * A glyph's edges are what its distance field is generated over, and with
 * its image's pixels they make its cost. Each line, quadratic or cubic
 * segment the face's outline draws, its variations applied, is an edge,
 * but one whose points all equal its start, which is dropped (it has no
 * direction); and a contour of one or two segments counts 3 a segment,
 * since the generator splits each in thirds. So the count is the most
 * edges a glyph is generated over, never fewer, made with no geometry but
 * that test. A contour with no segment counts nothing. The count is made
 * as the outline is drawn, and a glyph past its cap is refused there,
 * before anything is generated.
 */

/* ---- Conventions ----------------------------------------------------- */

/** @brief The size of RBTTEXT_ERROR's `message`, its NUL included. */
#define RBTTEXT_ERROR_MESSAGE_SIZE 256

/**
 * @brief Why a call failed, filled per call (rbttext.h, "Error messages").
 */
/* Frozen: filled per call. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_ERROR {
	char message[RBTTEXT_ERROR_MESSAGE_SIZE]; /**< NUL-terminated, truncated to fit; empty on success. */
} RBTTEXT_ERROR;

/**
 * @brief Makes an OpenType tag (a feature or a script) from its four
 * characters, as OpenType stores it: the first character in the high byte.
 *
 * @param a The first character.
 * @param b The second character.
 * @param c The third character.
 * @param d The fourth character.
 */
#define RBTTEXT_TAG(a, b, c, d)                                                                                         \
	((((uint32_t)(uint8_t)(a)) << 24U) | (((uint32_t)(uint8_t)(b)) << 16U) | (((uint32_t)(uint8_t)(c)) << 8U) |        \
	 ((uint32_t)(uint8_t)(d)))

/* ---- Faces ----------------------------------------------------------- */

/**
 * @brief Opaque handle to a face: one font, of either kind
 * (RBTTEXT_FACE_KIND).
 *
 * A face never changes after it is created.
 *
 * Thread: the calls that only read a face (marked on each) may overlap each
 * other, from any number of threads; not its destroy.
 */
typedef struct rbttext_face_t *rbttext_face;

/** @brief What a face's glyphs are. */
typedef enum RBTTEXT_FACE_KIND RBT_ENUM_BASE {
	/** Filled outlines (OpenType or TrueType), drawn from an atlas's
	 * distance fields or taken as outlines
	 * (rbttext_face_get_glyph_outline()). */
	RBTTEXT_FACE_KIND_OUTLINE = 1,
	/** Open polylines, drawn as lines; no distance field. */
	RBTTEXT_FACE_KIND_STROKE = 2,
} RBTTEXT_FACE_KIND;

/**
 * @brief Configuration descriptor for an outline face.
 *
 * The bytes are borrowed by default, as HarfBuzz's and FreeType's memory
 * faces borrow: a memory-mapped or embedded font, which can be tens of
 * megabytes, isn't held twice. `copy_data` has Rabbittus Text copy them instead, for
 * bytes from a network or a temporary buffer.
 */
typedef struct RBTTEXT_FACE_DESC {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_FACE_DESC, and its chain (rbtcore.h, "Struct bases"). */
	RBT_STRUCT_BASE base;
	/** The font file's bytes: an OpenType (CFF or TrueType outlines) or
	 * TrueType font, or a collection of them (TTC/OTC), whose first four
	 * bytes are 0x00010000, 'OTTO', 'true' or 'ttcf'. Never NULL. Unless
	 * #copy_data is set, they must stay valid and unchanged until the face
	 * is destroyed. */
	const void *data;
	/** The size of #data in bytes. Neither 0 nor over 4 GiB, which a font's
	 * 32-bit offsets can't address. */
	uint64_t data_size;
	/** Which font of a collection; 0 for a file holding one font. At most
	 * 65,535. */
	uint32_t collection_index;
	/** Copy #data into the face, so the caller's bytes need only last the
	 * call. */
	bool copy_data;
	/** A variable font's place on its axes (weight, width, slant...), or
	 * NULL for the font's default. Every axis named must be one of the
	 * font's (rbttext_face_get_axis()), once, at a value within its range;
	 * axes left out keep their defaults. Shaping, metrics and generated
	 * glyphs all follow it, and the face's fingerprint changes with it, so
	 * a saved atlas is never taken for another instance. Only read during
	 * the call. */
	const struct RBTTEXT_VARIATION *variations;
	/** How many #variations there are; 0 for none. */
	uint32_t variation_count;
	/** The most bytes a font file may have: not 0; UINT64_MAX for no cap
	 * beyond #data_size's own 4 GiB. A #data_size above it is
	 * RBT_RESULT_LIMIT, nothing read. */
	uint64_t max_data_size;
	/** The most faces a collection may hold: not 0; UINT32_MAX for no cap.
	 * A collection (TTC/OTC) whose header counts more is RBT_RESULT_LIMIT;
	 * a file holding one font counts 1. Checked before #collection_index is
	 * looked up. */
	uint32_t max_faces;
	/** The most tables the chosen face's table directory may list: not 0;
	 * UINT32_MAX for no cap (the format counts at most 65,535, so any value
	 * from 65,535 up caps nothing). More is RBT_RESULT_LIMIT. */
	uint32_t max_tables;
	/** The most glyphs the chosen face may have: its maxp table's
	 * numGlyphs, `.notdef` included, the `glyph_count`
	 * rbttext_face_get_metrics() reports. Not 0; UINT32_MAX for no cap (as
	 * #max_tables, at most 65,535 by the format). More is RBT_RESULT_LIMIT. */
	uint32_t max_glyphs;
	/** The most variation axes the chosen face may have (its fvar table's
	 * count): at least #variation_count to succeed. 0 takes only a face
	 * with no axes, a variable font then being RBT_RESULT_LIMIT; UINT32_MAX
	 * for no cap (as #max_tables). A #variation_count over it never
	 * succeeds: RBT_RESULT_LIMIT when the font's axes are over it, else
	 * RBT_RESULT_INVALID_ARGUMENT for the variation naming no axis of the
	 * font. */
	uint32_t max_axes;
} RBTTEXT_FACE_DESC;

/**
 * @brief One axis of a variable font set to a value.
 */
/* Frozen: an element of the array RBTTEXT_FACE_DESC's `variations` names. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_VARIATION {
	/** The axis's four-letter tag, as OpenType packs it: 'w' 'g' 'h' 't'
	 * is 0x77676874, weight. */
	uint32_t tag;
	/** The value, in the axis's own units (weight 100 to 900, width a
	 * percentage). Finite. */
	float value;
} RBTTEXT_VARIATION;

/**
 * @brief One axis of a variable font, as the font defines it.
 */
/* Frozen: filled whole by rbttext_face_get_axis(). It never changes; a new need gets a new type. */
typedef struct RBTTEXT_AXIS {
	uint32_t tag;        /**< Its four-letter tag, packed as RBTTEXT_VARIATION's. */
	float min_value;     /**< The least value it takes. */
	float default_value; /**< Its value when none is given. */
	float max_value;     /**< The most it takes. */
	bool hidden;         /**< The font asks that it not be offered to people. */
} RBTTEXT_AXIS;

/**
 * @brief Creates an outline face from font bytes.
 *
 * Reads only the font's header and the tables it needs to answer for
 * metrics and its character map; glyph outlines are read when first used.
 *
 * @param[in]  desc      Face configuration. Only read during the call.
 * @param[out] out_face  The new face; NULL on failure.
 * @param[out] out_error Why it failed, when it did. May be NULL.
 *
 * Before HarfBuzz reads a byte, Rabbittus Text reads the file's signature,
 * a collection's header, the chosen face's table directory and its maxp
 * and fvar tables, each count and offset checked against `data_size`, and
 * compares them with the desc's caps: a face within them is read as
 * without them.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a
 *         NULL `data`, a `data_size` of 0 or over 4 GiB, a
 *         `collection_index` over 65,535, a bad `variations`, or a
 *         `max_data_size`, `max_faces`, `max_tables` or `max_glyphs` of 0;
 *         a struct-base code for a wrong `base`; RBT_RESULT_LIMIT for a
 *         `data_size` over `max_data_size`, or a file past `max_faces`,
 *         `max_tables`, `max_glyphs` or `max_axes`; RBT_RESULT_UNSUPPORTED
 *         for a dfont or a 'typ1' font; RBT_RESULT_TEXT_NOT_A_FONT if the
 *         bytes aren't a font Rabbittus Text reads, a count, offset or
 *         table runs past them, or two of its axes have one tag; RBT_RESULT_NOT_FOUND if `collection_index`
 *         is past the last font in the file (any index but 0 for a file
 *         holding one font); or RBT_RESULT_OUT_OF_MEMORY.
 *
 * @see rbttext_face_destroy()
 */
RBT_RESULT rbttext_face_create(const RBTTEXT_FACE_DESC *desc, rbttext_face *out_face, RBTTEXT_ERROR *out_error);

/**
 * @brief One polyline of a single-stroke glyph: a range of
 * RBTTEXT_STROKE_FACE_DESC's `points`.
 */
/* Frozen: an element of a caller's array, and of the arrays a face hands out. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_STROKE_POLYLINE {
	uint32_t first_point; /**< The index of its first point. */
	uint32_t point_count; /**< How many points it has: at least 2. */
} RBTTEXT_STROKE_POLYLINE;

/**
 * @brief One glyph of a single-stroke face, as the caller gives it: a
 * codepoint, an advance and a range of RBTTEXT_STROKE_FACE_DESC's
 * `polylines`.
 */
/* Frozen: an element of a caller's array. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_STROKE_GLYPH {
	uint32_t codepoint;      /**< The Unicode codepoint it draws; no two glyphs share one. Not a surrogate, not over U+10FFFF. */
	float advance;           /**< How far the pen moves after it, in em units. Finite and not negative. */
	uint32_t first_polyline; /**< The index of its first polyline. */
	uint32_t polyline_count; /**< How many polylines it has; 0 for a glyph that draws nothing, such as a space. */
} RBTTEXT_STROKE_GLYPH;

/**
 * @brief A single-stroke face's vertical metrics, in em units, font space
 * (y up).
 */
/* Frozen: held by value in the stroke face descs. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_STROKE_METRICS {
	float ascender;  /**< The top of the line above the baseline: finite, above #descender. */
	float descender; /**< The bottom of the line, negative below the baseline: finite. */
	float line_gap;  /**< Extra space between lines: finite and not negative. */
} RBTTEXT_STROKE_METRICS;

/**
 * @brief Configuration descriptor for a single-stroke face made from the
 * caller's polylines.
 *
 * Every array is copied, so none need outlive the call. Where the strokes
 * came from is the caller's.
 */
typedef struct RBTTEXT_STROKE_FACE_DESC {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_STROKE_FACE_DESC, and its chain (rbtcore.h, "Struct bases"). */
	RBT_STRUCT_BASE base;
	/** The glyphs, in any order. Never NULL. Glyph id i of the face is
	 * #glyphs [i - 1]: id 0 is the face's `.notdef`, which draws nothing and
	 * advances by half an em. */
	const RBTTEXT_STROKE_GLYPH *glyphs;
	/** How many #glyphs there are: not 0. */
	uint32_t glyph_count;
	/** Every glyph's polylines. NULL only when #polyline_count is 0. */
	const RBTTEXT_STROKE_POLYLINE *polylines;
	/** How many #polylines there are. */
	uint32_t polyline_count;
	/** Every polyline's points, in em units, font space (y up, the origin
	 * at the glyph's pen position on the baseline). Finite. NULL only when
	 * #point_count is 0. */
	const RbtVec2 *points;
	/** How many #points there are. */
	uint32_t point_count;
	/** The face's vertical metrics. */
	RBTTEXT_STROKE_METRICS metrics;
} RBTTEXT_STROKE_FACE_DESC;

/**
 * @brief Creates a single-stroke face from the caller's polylines.
 *
 * @param[in]  desc      Face configuration. Only read during the call.
 * @param[out] out_face  The new face; NULL on failure.
 * @param[out] out_error Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, an
 *         array that is NULL with a count above 0, a glyph or polyline
 *         whose range runs past its array, a polyline of fewer than 2
 *         points, a non-finite or negative value where the field refuses
 *         one, an invalid codepoint, or two glyphs with one codepoint; a
 *         struct-base code for a wrong `base`; or RBT_RESULT_OUT_OF_MEMORY.
 *
 * @see rbttext_face_destroy()
 */
RBT_RESULT rbttext_face_create_stroke(const RBTTEXT_STROKE_FACE_DESC *desc, rbttext_face *out_face,
                                   RBTTEXT_ERROR *out_error);

/**
 * @brief Configuration descriptor for a single-stroke face read from a
 * Hershey font.
 *
 * The Hershey fonts (1967) are in the public domain. The format read is
 * the common ".jhf" distribution: one glyph per line (a line may be
 * continued over several, and a line feed or CR LF ends it); columns 1-5
 * the glyph's number, ignored; columns 6-8 its vertex count, the bounds pair
 * included; then pairs of characters, each a coordinate as its character
 * code minus 'R' (82), y down. The first pair is the glyph's left and right
 * bounds; " R" lifts the pen. Glyph i of the file (from 0) draws
 * `codepoints[i]`, or `first_codepoint + i` when `codepoints` is NULL.
 *
 * The format has no scale and no baseline, so the caller gives both. Its
 * units become em units by dividing by `units_per_em`; a glyph's pen origin
 * is its left bound on the baseline, and it advances by its right bound
 * minus its left.
 */
typedef struct RBTTEXT_HERSHEY_FACE_DESC {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_HERSHEY_FACE_DESC, and its chain (rbtcore.h, "Struct bases"). */
	RBT_STRUCT_BASE base;
	/** The file's bytes, ASCII. Never NULL. Only read during the call. */
	const void *data;
	/** The size of #data in bytes; not 0. */
	uint64_t data_size;
	/** The codepoint each glyph of the file draws, in file order, or NULL
	 * for consecutive codepoints from #first_codepoint. */
	const uint32_t *codepoints;
	/** How many #codepoints there are: the file's glyph count exactly, or
	 * 0 when #codepoints is NULL. */
	uint32_t codepoint_count;
	/** The codepoint of the file's first glyph when #codepoints is NULL
	 * (32 for the usual files, which start at the space); ignored
	 * otherwise. */
	uint32_t first_codepoint;
	/** How many of the file's units make an em: finite and above 0. */
	float units_per_em;
	/** The baseline's y in the file's coordinates (y down; 9 for the usual
	 * Roman fonts, whose capitals run from -12 to 9). Finite. */
	float baseline;
	/** The face's vertical metrics, in em units. */
	RBTTEXT_STROKE_METRICS metrics;
} RBTTEXT_HERSHEY_FACE_DESC;

/**
 * @brief Creates a single-stroke face from a Hershey font.
 *
 * @param[in]  desc      Face configuration. Only read during the call.
 * @param[out] out_face  The new face; NULL on failure.
 * @param[out] out_error Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a
 *         NULL `data`, a `data_size` of 0, a `codepoint_count` that doesn't
 *         match the file or #RBTTEXT_HERSHEY_FACE_DESC::codepoints, a value a
 *         field refuses, or two glyphs with one codepoint; a struct-base
 *         code for a wrong `base`; RBT_RESULT_TEXT_NOT_A_FONT if a line isn't
 *         a Hershey glyph; or RBT_RESULT_OUT_OF_MEMORY.
 *
 * @see rbttext_face_destroy()
 */
RBT_RESULT rbttext_face_create_hershey(const RBTTEXT_HERSHEY_FACE_DESC *desc, rbttext_face *out_face,
                                    RBTTEXT_ERROR *out_error);

/**
 * @brief Configuration descriptor for a single-stroke face read from an
 * LFF font (LibreCAD's format).
 *
 * LibreCAD's own fonts are under the GPL: a caller reads fonts its users
 * have, and ships none of them. The format read is text, UTF-8: lines
 * starting with '#' are the header ("# LetterSpacing: 3", "# WordSpacing:
 * 6.75"; other keys are read past); a glyph starts with a line
 * "[hhhh] c", its codepoint in hexadecimal; each line after it until a
 * blank line is either a polyline - vertices "x,y" separated by ';', a
 * vertex "x,y,Ab" reaching it by an arc of bulge b (the tangent of a
 * quarter of its angle, positive anticlockwise) - or "Chhhh", every
 * polyline of the glyph with that codepoint, which must come earlier.
 * Coordinates are y up, the pen at (0, 0) on the baseline. A glyph
 * advances by its rightmost x plus the letter spacing; the space advances
 * by the word spacing. Arcs become points no further than `arc_tolerance`
 * from the arc, by halving it, so the result is the same on every
 * platform.
 */
typedef struct RBTTEXT_LFF_FACE_DESC {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_LFF_FACE_DESC, and its chain (rbtcore.h, "Struct bases"). */
	RBT_STRUCT_BASE base;
	/** The file's bytes. Never NULL. Only read during the call. */
	const void *data;
	/** The size of #data in bytes; not 0. */
	uint64_t data_size;
	/** How many of the file's units make an em: finite and above 0 (9 for
	 * LibreCAD's fonts, whose capitals are 9 high, makes the em their
	 * height). */
	float units_per_em;
	/** How far an arc's points may stray from it, in em units: finite and
	 * above 0. */
	float arc_tolerance;
	/** The face's vertical metrics, in em units. */
	RBTTEXT_STROKE_METRICS metrics;
	/** The most bytes an LFF file may have: not 0; UINT64_MAX for no cap.
	 * A #data_size above it is RBT_RESULT_LIMIT, nothing read. */
	uint64_t max_data_size;
	/** The most glyphs the file may hold (its "[hhhh]" lines): not 0;
	 * UINT32_MAX for no cap. The face adds `.notdef`, and a space when the
	 * file has none, so its `glyph_count` is at most #max_glyphs + 2. The
	 * glyph past it is RBT_RESULT_LIMIT, refused at its "[hhhh]" line. */
	uint32_t max_glyphs;
	/** The most points the face may hold: not 0; UINT32_MAX for no cap.
	 * Every point counts as it would be stored: each vertex, each point an
	 * arc becomes, the second point of a one-point polyline, and each point
	 * a "Chhhh" reference copies, the referenced glyph's whole count added
	 * before any is copied. The point past it is RBT_RESULT_LIMIT. Every
	 * polyline holds at least 2 points, so polylines are at most half of
	 * it.
	 * @warning Points grow exponentially with a file's references, not with
	 * its size: no cap is for bytes the caller vouches for. */
	uint32_t max_points;
} RBTTEXT_LFF_FACE_DESC;

/**
 * @brief Creates a single-stroke face from an LFF font.
 *
 * @param[in]  desc      Face configuration. Only read during the call.
 * @param[out] out_face  The new face; NULL on failure.
 * @param[out] out_error Why it failed, when it did. May be NULL.
 *
 * Each glyph or point past the desc's caps ends the call before it is
 * stored, so the face's memory is bounded by the caps whatever the file
 * claims.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a
 *         NULL `data`, a `data_size` of 0, a value a field refuses, or a
 *         `max_data_size`, `max_glyphs` or `max_points` of 0; a struct-base
 *         code for a wrong `base`; RBT_RESULT_LIMIT for a `data_size` over
 *         `max_data_size`, or a file past `max_glyphs` or `max_points`;
 *         RBT_RESULT_TEXT_NOT_A_FONT for a line that isn't LFF, a glyph
 *         twice, a reference to a glyph not read yet, or a file with no
 *         glyph; or RBT_RESULT_OUT_OF_MEMORY.
 * @see rbttext_face_destroy()
 */
RBT_RESULT rbttext_face_create_lff(const RBTTEXT_LFF_FACE_DESC *desc, rbttext_face *out_face, RBTTEXT_ERROR *out_error);

/**
 * @brief Configuration descriptor for a single-stroke face read from an
 * SHX font (AutoCAD's compiled shapes).
 *
 * The format is reverse-engineered and its well-known fonts are
 * Autodesk's: a caller reads its users' own files and ships none. Read are
 * "AutoCAD-86 shapes 1.0" or "1.1" files (shape numbers as codepoints,
 * which are Unicode below 128 and the file's own code page above, so the
 * caller names that page's codepoints in `high_codepoints`) and
 * "AutoCAD-86 unifont 1.0" (shape numbers are Unicode). Big fonts are
 * refused. Within the desc's caps, every shape command is read: vectors,
 * pen up and down, scale, push and pop, subshapes, displacements, octant,
 * fractional and bulge arcs, and the vertical-text skip (horizontal text
 * is laid out). One em is the font's "above" height (CAD's text height); a
 * glyph advances by where its pen ends. Arcs become points as LFF's do; a
 * fractional arc's ends need sines, worked out here by series, not by the
 * platform's library, so the result is the same everywhere.
 */
typedef struct RBTTEXT_SHX_FACE_DESC {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_SHX_FACE_DESC, and its chain (rbtcore.h, "Struct bases"). */
	RBT_STRUCT_BASE base;
	/** The file's bytes. Never NULL. Only read during the call. */
	const void *data;
	/** The size of #data in bytes; not 0. */
	uint64_t data_size;
	/** For a shapes 1.0 or 1.1 file: the codepoint shape number 128 + i
	 * draws is `high_codepoints[i]`; NULL for a file whose shapes stop at
	 * 127, or to leave those above out. Not read for a unifont. */
	const uint32_t *high_codepoints;
	/** How many #high_codepoints there are (at most 65,408); 0 for none. */
	uint32_t high_codepoint_count;
	/** How far an arc's points may stray from it, in em units: finite and
	 * above 0. */
	float arc_tolerance;
	/** The space between lines, in em units: finite, not negative. The
	 * ascender is 1 (the above height) and the descender the file's
	 * "below", both from the file. */
	float line_gap;
	/** The most bytes an SHX file may have: not 0; UINT64_MAX for no cap.
	 * A #data_size above it is RBT_RESULT_LIMIT, nothing read. */
	uint64_t max_data_size;
	/** The most glyphs the face may hold from the file (its shapes that
	 * draw a codepoint: numbered 32 or more, and for a shapes 1.0 or 1.1
	 * file below 128 or named by #high_codepoints, and whose codepoint is
	 * one: a surrogate's shape is read past): not 0; UINT32_MAX for no cap.
	 * The face adds `.notdef`, so its `glyph_count` is at most #max_glyphs
	 * + 1. Counted over the file's shapes in its order before any shape
	 * runs: the shape past it is RBT_RESULT_LIMIT, nothing run, unless an
	 * earlier shape repeats a codepoint (RBT_RESULT_TEXT_NOT_A_FONT). */
	uint32_t max_glyphs;
	/** The most points the face may hold: not 0; UINT32_MAX for no cap.
	 * Every point counts as it is stored: each vector's or displacement's
	 * end, each polyline's first point, each point an arc becomes, the
	 * second point of a one-point polyline, and every point a subshape
	 * draws, each time it is drawn. The point past it is RBT_RESULT_LIMIT.
	 * Every polyline holds at least 2 points, so polylines are at most half
	 * of it.
	 * @warning Points grow exponentially with a file's subshapes, not with
	 * its size: no cap is for bytes the caller vouches for. */
	uint32_t max_points;
	/** The most steps one glyph may take: not 0; UINT32_MAX for no cap, the
	 * count never compared. A step is each command run, its ending code 0
	 * and a code 7 included, with each of a subshape's own commands every
	 * time it is drawn; each displacement of a code 9 list and arc of a
	 * code 13 list beside the command's own step, the ending 0,0 not; and a
	 * command code 14 skips, counted as if run (its list's 0,0 not). A
	 * shape of code 9, 1,000 pairs, 0,0 and code 0 takes 1,002 steps. The
	 * step past it is RBT_RESULT_LIMIT. A font's creation runs at most
	 * #max_glyphs times #max_steps steps, each a bounded amount of work but
	 * for its points (#max_points).
	 * @warning Steps grow exponentially with a file's subshapes, not with
	 * its size: no cap is for bytes the caller vouches for. */
	uint32_t max_steps;
} RBTTEXT_SHX_FACE_DESC;

/**
 * @brief Creates a single-stroke face from an SHX font.
 *
 * @param[in]  desc      Face configuration. Only read during the call.
 * @param[out] out_face  The new face; NULL on failure.
 * @param[out] out_error Why it failed, when it did. May be NULL.
 *
 * Each glyph, point or step past the desc's caps ends the call before it is
 * stored or run, so the face's memory and the call's time are bounded by
 * the caps whatever the file claims (the time only with `max_steps` below
 * UINT32_MAX): at most about 32 bytes a point of `max_points` at the call's
 * peak (the reader's arrays and the face's copy), beside the format's own
 * bounds (65,536 shapes).
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a
 *         NULL `data`, a `data_size` of 0, a value a field refuses, or a
 *         `max_data_size`, `max_glyphs`, `max_points` or `max_steps` of 0; a
 *         struct-base code for a wrong `base`; RBT_RESULT_LIMIT for a
 *         `data_size` over `max_data_size`, or a file past `max_glyphs`,
 *         `max_points` or `max_steps`; RBT_RESULT_UNSUPPORTED for a big font;
 *         RBT_RESULT_TEXT_NOT_A_FONT for a file that isn't SHX, a shape cut
 *         short or running past its file, a command it doesn't know,
 *         subshapes nested past 8 deep, a stack pushed past 16, two shapes
 *         drawing one codepoint, or no shape that draws a codepoint; or
 *         RBT_RESULT_OUT_OF_MEMORY.
 * @see rbttext_face_destroy()
 */
RBT_RESULT rbttext_face_create_shx(const RBTTEXT_SHX_FACE_DESC *desc, rbttext_face *out_face, RBTTEXT_ERROR *out_error);

/**
 * @brief What a face says about itself. Metrics are in em units, font
 * space (y up).
 */
typedef struct RBTTEXT_FACE_METRICS {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_FACE_METRICS, and its chain (rbtcore.h, "Struct bases"). The caller sets it. */
	RBT_STRUCT_BASE_OUT base;
	/** Outline or stroke. */
	RBTTEXT_FACE_KIND kind;
	/** The font's design units per em; 0 for a stroke face. */
	uint32_t units_per_em;
	/** How many glyphs it has, `.notdef` included. */
	uint32_t glyph_count;
	/** The top of the line above the baseline. For an outline face, the
	 * OS/2 table's typographic ascender where the font sets
	 * USE_TYPO_METRICS, else the hhea table's (as HarfBuzz reads them). */
	float ascender;
	/** The bottom of the line, negative below the baseline; from the same
	 * table as #ascender. */
	float descender;
	/** Extra space between lines; from the same table as #ascender. */
	float line_gap;
	/** The underline's position, negative below the baseline, as the
	 * font gives it (an outline face's post table); 0 when the face
	 * doesn't say. */
	float underline_position;
	/** The underline's thickness; 0 when the face doesn't say. */
	float underline_thickness;
	/** The strikeout's position above the baseline, as the font gives it
	 * (an outline face's OS/2 table); 0 when the face doesn't say. */
	float strikeout_position;
	/** The strikeout's thickness; 0 when the face doesn't say. */
	float strikeout_thickness;
	/** The height of flat capitals; 0 when the face doesn't say. */
	float cap_height;
	/** The height of flat lowercase letters; 0 when the face doesn't say. */
	float x_height;
} RBTTEXT_FACE_METRICS;

/**
 * @brief Reads a face's metrics.
 *
 * Fills @p out_metrics, whose base the caller sets, and leaves its base as
 * it was.
 *
 * Thread: only reads the face; may overlap any other call that only reads
 * it, from any thread.
 *
 * @param[in]     face        The face.
 * @param[in,out] out_metrics The face's metrics.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument; or a
 *         struct-base code for a wrong `base`.
 */
RBT_RESULT rbttext_face_get_metrics(rbttext_face face, RBTTEXT_FACE_METRICS *out_metrics);

/**
 * @brief How many variation axes a face has.
 *
 * Thread: only reads the face; may overlap any other call that only reads
 * it, from any thread.
 *
 * @param[in] face The face.
 *
 * @return The count: 0 for a font that isn't variable, a stroke face, or
 *         a NULL @p face.
 */
uint32_t rbttext_face_get_axis_count(rbttext_face face);

/**
 * @brief One of a face's variation axes, as its font defines it.
 *
 * Thread: only reads the face; may overlap any other call that only reads
 * it, from any thread.
 *
 * @param[in]  face     The face.
 * @param[in]  index    From 0, below rbttext_face_get_axis_count().
 * @param[out] out_axis The axis.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument; or
 *         RBT_RESULT_NOT_FOUND for an index past the last axis.
 */
RBT_RESULT rbttext_face_get_axis(rbttext_face face, uint32_t index, RBTTEXT_AXIS *out_axis);

/**
 * @brief Finds the glyph a face maps a codepoint to, through its character
 * map alone (no shaping).
 *
 * Thread: only reads the face; may overlap any other call that only reads
 * it, from any thread.
 *
 * @param[in]  face      The face.
 * @param[in]  codepoint A Unicode codepoint.
 * @param[out] out_glyph The glyph id; 0 when there is none.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument; or
 *         RBT_RESULT_NOT_FOUND if the face has no glyph for @p codepoint.
 */
RBT_RESULT rbttext_face_find_glyph(rbttext_face face, uint32_t codepoint, uint32_t *out_glyph);

/**
 * @brief A stroke face's polylines for one glyph, in em units, relative to
 * the glyph's origin, with y down (layout space's direction, unscaled).
 *
 * The arrays belong to the face and stay valid until it is destroyed.
 * Each polyline indexes @p out_points, as in RBTTEXT_STROKE_FACE_DESC.
 *
 * Thread: only reads the face; may overlap any other call that only reads
 * it, from any thread.
 *
 * @param[in]  face               A stroke face.
 * @param[in]  glyph              A glyph id of the face.
 * @param[out] out_points         The glyph's points; NULL when it has none.
 * @param[out] out_point_count    How many points.
 * @param[out] out_polylines      The glyph's polylines; NULL when it has
 *                                none.
 * @param[out] out_polyline_count How many polylines.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument or an
 *         outline face; or RBT_RESULT_NOT_FOUND if @p glyph is past the face's
 *         last glyph.
 */
RBT_RESULT rbttext_face_get_glyph_strokes(rbttext_face face, uint32_t glyph, const RbtVec2 **out_points,
                                       uint32_t *out_point_count, const RBTTEXT_STROKE_POLYLINE **out_polylines,
                                       uint32_t *out_polyline_count);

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
 * fill draws the glyph twice, once to check it and once to write it, so
 * nothing is written on any refusal but RBT_RESULT_OUT_OF_MEMORY, which may
 * leave zeros (below). Refusals are found in this order: the arguments in
 * parameter order, the cap, the budget, a point not finite, a failed draw
 * or a glyph with no outline but colour or a PNG bitmap, @p capacity, a
 * fill's two draws differing.
 *
 * @warning Some cuts HarfBuzz makes without saying so are given as drawn,
 * as rbttext_generate_glyph() draws them: a VARC component past its
 * nesting (64) or its 16,384 visits, on a cycle, or whose leaf fails, is
 * left out; a glyph given only as a bitmap other than PNG, or whose drawing
 * scratch fails to allocate, or a glyf glyph whose data is shorter than its
 * header, is RBT_RESULT_OK with no segments. HarfBuzz's allocation failing
 * inside a draw may show as RBT_RESULT_TEXT_NOT_A_FONT, and where it fails
 * loading one of the face's tables, every later outline of the face is that
 * code. After an allocation of HarfBuzz's fails, a VARC glyph with axes can
 * come back RBT_RESULT_OK with its later parts missing, on every later draw
 * of that face.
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
 *         On every other result but RBT_RESULT_OK, @p segments is
 *         untouched; @p out_count, when not NULL, is 0 unless said
 *         otherwise here.
 *
 * @see rbttext_face_get_glyph_strokes() for a stroke face's glyph.
 */
RBT_RESULT rbttext_face_get_glyph_outline(rbttext_face face, uint32_t glyph, uint32_t max_segments,
                                          RBTTEXT_OUTLINE_SEGMENT *segments, uint32_t capacity, uint32_t *out_count,
                                          RBTTEXT_ERROR *out_error);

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
 * advances the subsetter's). A collection's face is written as a font of
 * its own. A glyf `.notdef`'s outline is kept only when @p glyphs names 0
 * or a kept composite does, else it is empty; a CFF `.notdef` keeps its
 * outline.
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
 * Each call makes the subset twice and compares the two (the @warning);
 * nothing is written on any refusal.
 * Refusals are found in this order: the arguments in parameter order, the
 * glyph ids, the face's tables and embedding bits, the composites (nesting,
 * ids), a CFF face's draws and bound against @p max_size, the request's
 * allocation, the subset itself, its `post`, its two makings differing, its
 * tables, @p max_size, @p capacity.
 *
 * @warning HarfBuzz's subsetter reports every failure alike, so an
 * allocation failing inside it is RBT_RESULT_TEXT_NOT_A_FONT, as a font it
 * can't subset is; and some it doesn't report, leaving a table of its output
 * empty, short or missing. Two makings that differ are therefore refused as
 * RBT_RESULT_OUT_OF_MEMORY; only memory running short at the same point of
 * both can still give RBT_RESULT_OK with such a table. Its working memory is
 * bounded only through @p max_size: a CFF face's glyphs are drawn first and
 * refused as RBT_RESULT_LIMIT where their bound passes it, so a call's time
 * grows with the glyphs kept, each drawn within the budget a glyph is drawn
 * within (rbttext.h, "Results"). HarfBuzz keeps the tables it loads and its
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
 *         the `post` it adds or the output's bytes can't be allocated, or
 *         two makings of the subset differ. On every result but
 *         RBT_RESULT_OK, @p buffer is untouched; @p out_size, when not
 *         NULL, is 0 unless said otherwise here.
 *
 * @see rbttext_face_get_glyph_outline() for a glyph as paths,
 * where a face's embedding bits refuse a subset.
 */
RBT_RESULT rbttext_face_write_subset(rbttext_face face, const uint32_t *glyphs, uint32_t count,
                                     uint64_t max_size, void *buffer, uint64_t capacity, uint64_t *out_size,
                                     RBTTEXT_ERROR *out_error);

/**
 * @brief Destroys a face.
 *
 * @warning Destroy every chain holding the face first, and every atlas
 * holding a glyph of it.
 *
 * @param[in] face The face. NULL is accepted and does nothing.
 */
void rbttext_face_destroy(rbttext_face face);

/* ---- Fallback chains ------------------------------------------------- */

/**
 * @brief Opaque handle to a fallback chain: an ordered list of faces of one
 * kind.
 *
 * For each codepoint the first face with a glyph for it wins; a codepoint
 * no face has becomes the first face's `.notdef` (glyph 0), never a
 * skipped glyph. A chain never changes after it is created.
 *
 * Thread: the calls that only read a chain (marked on each) may overlap
 * each other, from any number of threads; not its destroy.
 */
typedef struct rbttext_chain_t *rbttext_chain;

/** @brief Configuration descriptor for a fallback chain. */
typedef struct RBTTEXT_CHAIN_DESC {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_CHAIN_DESC, and its chain (rbtcore.h, "Struct bases"). */
	RBT_STRUCT_BASE base;
	/** The faces, first choice first. Never NULL, no NULL entry, no face
	 * twice, all of one RBTTEXT_FACE_KIND. The array is copied; the faces
	 * must outlive the chain. */
	const rbttext_face *faces;
	/** How many #faces there are: not 0. */
	uint32_t face_count;
} RBTTEXT_CHAIN_DESC;

/**
 * @brief Creates a fallback chain.
 *
 * @param[in]  desc      Chain configuration. Only read during the call.
 * @param[out] out_chain The new chain; NULL on failure.
 * @param[out] out_error Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a
 *         NULL `faces` or entry in it, a `face_count` of 0, a face twice,
 *         or faces of more than one kind; a struct-base code for a wrong
 *         `base`; or RBT_RESULT_OUT_OF_MEMORY.
 *
 * Thread: only reads the faces; may overlap any other call that only reads
 * them, from any thread.
 *
 * @see rbttext_chain_destroy()
 */
RBT_RESULT rbttext_chain_create(const RBTTEXT_CHAIN_DESC *desc, rbttext_chain *out_chain, RBTTEXT_ERROR *out_error);

/**
 * @brief One of a chain's faces.
 *
 * Thread: only reads the chain; may overlap any other call that only reads
 * it, from any thread.
 *
 * @param[in] chain The chain.
 * @param[in] index The face's place in the chain, from 0.
 *
 * @return The face, or NULL if @p chain is NULL or @p index is past its last
 *         face.
 */
rbttext_face rbttext_chain_get_face(rbttext_chain chain, uint32_t index);

/**
 * @brief How many faces a chain has.
 *
 * Thread: only reads the chain; may overlap any other call that only reads
 * it, from any thread.
 *
 * @param[in] chain The chain.
 *
 * @return The count, or 0 if @p chain is NULL.
 */
uint32_t rbttext_chain_get_face_count(rbttext_chain chain);

/**
 * @brief Which face of a chain draws a codepoint, and with which glyph,
 * through each face's character map alone (no shaping).
 *
 * Thread: only reads the chain and its faces; may overlap any other call
 * that only reads them, from any thread.
 *
 * @param[in]  chain          The chain.
 * @param[in]  codepoint      A Unicode codepoint.
 * @param[out] out_face_index The first face with a glyph for it; 0 when
 *                            none has one.
 * @param[out] out_glyph      Its glyph id; 0 (the first face's `.notdef`)
 *                            when no face has one.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument; or
 *         RBT_RESULT_NOT_FOUND if no face has a glyph for @p codepoint, with
 *         the outputs set to the `.notdef` that stands in for it.
 */
RBT_RESULT rbttext_chain_find_glyph(rbttext_chain chain, uint32_t codepoint, uint32_t *out_face_index,
                                 uint32_t *out_glyph);

/**
 * @brief Destroys a chain. Its faces are the caller's and stay.
 *
 * @warning Build no layout with the chain, and destroy or rebuild every
 * layout built with it, first.
 *
 * @param[in] chain The chain. NULL is accepted and does nothing.
 */
void rbttext_chain_destroy(rbttext_chain chain);

/* ---- Layout ---------------------------------------------------------- */

/** @brief A direction of text. */
typedef enum RBTTEXT_DIRECTION RBT_ENUM_BASE {
	/** Left to right. */
	RBTTEXT_DIRECTION_LTR = 1,
	/** Right to left. */
	RBTTEXT_DIRECTION_RTL = 2,
	/** A paragraph's direction from its first strongly directional
	 * character (Unicode's bidirectional algorithm, rules P2 and P3), left
	 * to right when it has none. Only for RBTTEXT_LAYOUT_DESC's `direction`. */
	RBTTEXT_DIRECTION_AUTO = 3,
} RBTTEXT_DIRECTION;

/**
 * @brief Where a line sits across the layout's width: `max_width`, or the
 * widest line's width when `max_width` is 0.
 */
typedef enum RBTTEXT_ALIGN RBT_ENUM_BASE {
	/** Against the left edge. */
	RBTTEXT_ALIGN_LEFT = 1,
	/** Centred. */
	RBTTEXT_ALIGN_CENTER = 2,
	/** Against the right edge. */
	RBTTEXT_ALIGN_RIGHT = 3,
	/** Against the edge the paragraph starts from: left for a left-to-right
	 * paragraph, right for a right-to-left one. */
	RBTTEXT_ALIGN_START = 4,
	/** Against the edge the paragraph ends at. */
	RBTTEXT_ALIGN_END = 5,
} RBTTEXT_ALIGN;

/**
 * @brief The OpenType features most text switches, as bits of
 * RBTTEXT_LAYOUT_DESC's `features`.
 *
 * A bit set turns its features on for the whole text, clear turns them
 * off. The features a script needs to be correct at all (`ccmp`, `locl`,
 * mark positioning, and the script's own shaping features, Arabic's joining
 * forms among them) are always on and aren't listed here. Any other feature
 * goes in RBTTEXT_LAYOUT_DESC's `extra_features`.
 */
typedef enum RBTTEXT_FEATURE_FLAGS RBT_ENUM_BASE {
	/** Kerning: `kern`, and the font's legacy kern table where it has no
	 * GPOS. */
	RBTTEXT_FEATURE_KERNING = 0x1,
	/** Standard and contextual ligatures: `liga` and `clig`. */
	RBTTEXT_FEATURE_LIGATURES = 0x2,
	/** Contextual alternates: `calt`. */
	RBTTEXT_FEATURE_CONTEXTUAL_ALTERNATES = 0x4,
} RBTTEXT_FEATURE_FLAGS;

/** @brief One more OpenType feature for a layout, over its whole text. */
/* Frozen: an element of a caller's array. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_FEATURE {
	uint32_t tag;   /**< The feature's tag (RBTTEXT_TAG()); not one RBTTEXT_FEATURE_FLAGS controls, and not twice in one layout. */
	uint32_t value; /**< 0 off, 1 on, or for an alternates feature the alternate to use, from 1. */
} RBTTEXT_FEATURE;

/**
 * @brief Opaque handle to a layout: text shaped and broken into lines.
 *
 * Made empty and filled by rbttext_layout_build(), which can be called again
 * to lay out other text into the same memory.
 */
typedef struct rbttext_layout_t *rbttext_layout;

/**
 * @brief What to lay out, and how.
 *
 * How lines are measured, in output units, with `asc`, `desc` and `gap`
 * the first face of `chain`'s ascender, descender and line gap
 * (RBTTEXT_FACE_METRICS), the same for every line:
 *   - a line's natural height is (asc - desc + gap) * `em_size`;
 *   - its advance, from one line's top to the next's, is the natural height
 *     times `line_spacing`;
 *   - line i's top is i times the advance, and its baseline is its top plus
 *     (advance - (asc - desc) * `em_size`) / 2 plus asc * `em_size`, so that
 *     the space beyond the ascender and descender is shared equally above
 *     and below.
 */
typedef struct RBTTEXT_LAYOUT_DESC {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_LAYOUT_DESC, and its chain (rbtcore.h, "Struct bases"). */
	RBT_STRUCT_BASE base;
	/** The faces to lay out with. Never NULL. The layout keeps it: it must
	 * outlive the layout, or the layout's next build. */
	rbttext_chain chain;
	/** The text, UTF-8, need not be NUL-terminated; only read during the
	 * call. An ill-formed sequence is laid out as U+FFFD, never refused:
	 * one U+FFFD for each maximal subpart, Unicode's recommended practice
	 * (so a sequence cut short is one). NULL only when #text_size is 0. */
	const char *text;
	/** The size of #text in bytes. 0 gives one empty line. */
	uint32_t text_size;
	/** A BCP 47 language tag ("en", "sr-Latn"), NUL-terminated, for the
	 * forms that differ between languages; NULL for none. Only read during
	 * the call. */
	const char *language;
	/** The paragraphs' base direction. Each paragraph is reordered by
	 * Unicode's bidirectional algorithm within it. */
	RBTTEXT_DIRECTION direction;
	/** RBTTEXT_FEATURE_FLAGS bits; no others. 0 turns them all off. */
	uint32_t features;
	/** More features, or NULL for none. Only read during the call. */
	const RBTTEXT_FEATURE *extra_features;
	/** How many #extra_features there are. */
	uint32_t extra_feature_count;
	/** Output units per em: 1 for em units, a pixel size for pixels. Finite
	 * and above 0. */
	float em_size;
	/** The widest a line may be, in output units, beyond which it wraps at
	 * a line break opportunity (Unicode's line breaking algorithm); a word
	 * wider than this alone wraps between grapheme clusters. 0 for no limit:
	 * lines end only at mandatory breaks. Finite and not negative. */
	float max_width;
	/** Where each line sits across the width. */
	RBTTEXT_ALIGN align;
	/** The line advance as a multiple of the natural height (see above): 1
	 * for the font's own spacing. Finite and above 0. */
	float line_spacing;
	/** Space added after every grapheme cluster but the last on its line,
	 * in output units; 0 for none. Finite. */
	float letter_spacing;
} RBTTEXT_LAYOUT_DESC;

/**
 * @brief One positioned glyph of a layout, in layout space.
 *
 * A layout's glyphs are in visual order: line by line, and within a line
 * from left to right, whatever the text's direction.
 */
/* Frozen: an element of the layout's glyph array. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_GLYPH {
	uint32_t glyph;       /**< The glyph id in its face. */
	uint32_t face_index;  /**< Its face's place in the layout's chain. */
	float x;              /**< Its origin's x: the pen position on the baseline, offsets from shaping included. */
	float y;              /**< Its origin's y: the line's baseline, plus any vertical offset from shaping. */
	float advance;        /**< How far it moves the pen, letter spacing and kerning included; never negative. */
	uint32_t text_offset; /**< The first byte of the cluster it came from in the desc's `text`. */
	uint32_t text_size;   /**< The cluster's size in bytes; glyphs of one cluster share the range (a ligature covers several characters, a decomposed character gives several glyphs). */
	uint32_t line;        /**< The line it is on, from 0. */
	uint32_t run;         /**< The run it belongs to, from 0. */
	float box_left;       /**< Its box's left edge, for selection: the box spans its advance across and its line's box down. */
	float box_top;        /**< Its box's top edge: its line's top. */
	float box_right;      /**< Its box's right edge: #box_left plus #advance. */
	float box_bottom;     /**< Its box's bottom edge: its line's bottom. */
} RBTTEXT_GLYPH;

/**
 * @brief One line of a layout, in layout space.
 *
 * Lines are in order from the top. Each mandatory break (line feed, CR,
 * CR LF, NEL, U+2028, U+2029) ends a line and gives no glyph; text that
 * ends with one has a last, empty line after it.
 */
/* Frozen: an element of the layout's line array. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_LINE {
	uint32_t first_glyph; /**< Its first glyph in the layout's glyph array. */
	uint32_t glyph_count; /**< How many glyphs it has, trailing spaces included. */
	uint32_t first_run;   /**< Its first run in the layout's run array. */
	uint32_t run_count;   /**< How many runs it has. */
	uint32_t text_offset; /**< The first byte of its text, in logical order. */
	uint32_t text_size;   /**< Its text's size in bytes, trailing spaces and its break included. */
	float baseline;       /**< Its baseline's y (RBTTEXT_LAYOUT_DESC has the formula). */
	float box_left;       /**< Its box's left edge: its first glyph's, after alignment. */
	float box_top;        /**< Its box's top edge: the line's top. */
	float box_right;      /**< Its box's right edge: its last glyph's, trailing spaces left out. */
	float box_bottom;     /**< Its box's bottom edge: #box_top plus the line advance. */
} RBTTEXT_LINE;

/**
 * @brief One run of a layout: glyphs on one line from one face, in one
 * script and one direction, shaped together.
 *
 * Runs are in visual order, as glyphs are.
 */
/* Frozen: an element of the layout's run array. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_RUN {
	uint32_t first_glyph;       /**< Its first glyph in the layout's glyph array. */
	uint32_t glyph_count;       /**< How many glyphs it has. */
	uint32_t text_offset;       /**< The first byte of its text. */
	uint32_t text_size;         /**< Its text's size in bytes. */
	uint32_t face_index;        /**< Its face's place in the layout's chain. */
	uint32_t script;            /**< Its ISO 15924 script as a tag (RBTTEXT_TAG('L','a','t','n')); 'Zyyy' where it has only common characters. */
	uint32_t bidi_level;        /**< Its embedding level from the bidirectional algorithm: even left to right, odd right to left. */
	RBTTEXT_DIRECTION direction; /**< RBTTEXT_DIRECTION_LTR or RBTTEXT_DIRECTION_RTL, from #bidi_level. */
	uint32_t line;              /**< The line it is on. */
} RBTTEXT_RUN;

/** @brief The sizes and counts of a built layout. */
typedef struct RBTTEXT_LAYOUT_INFO {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_LAYOUT_INFO, and its chain (rbtcore.h, "Struct bases"). The caller sets it. */
	RBT_STRUCT_BASE_OUT base;
	/** How many glyphs. */
	uint32_t glyph_count;
	/** How many lines; at least 1 once built. */
	uint32_t line_count;
	/** How many runs. */
	uint32_t run_count;
	/** How many codepoints no face of the chain had, each laid out as the
	 * first face's `.notdef`. Default-ignorable codepoints (zero-width
	 * joiners, variation selectors and the like) a face lacks give no glyph
	 * and aren't counted. */
	uint32_t missing_codepoint_count;
	/** How many invalid UTF-8 sequences were laid out as U+FFFD. */
	uint32_t replaced_sequence_count;
	/** The widest line's box width, trailing spaces left out. */
	float width;
	/** The line advance times the line count. */
	float height;
} RBTTEXT_LAYOUT_INFO;

/**
 * @brief Creates an empty layout.
 *
 * @param[out] out_layout The new layout; NULL on failure.
 *
 * @return RBT_RESULT_OK, RBT_RESULT_INVALID_ARGUMENT if @p out_layout is NULL,
 *         or RBT_RESULT_OUT_OF_MEMORY.
 *
 * @see rbttext_layout_destroy()
 */
RBT_RESULT rbttext_layout_create(rbttext_layout *out_layout);

/**
 * @brief Lays text out, replacing what the layout held.
 *
 * Decodes the text, splits it into paragraphs at mandatory breaks, finds
 * each paragraph's bidirectional runs, splits those by script and by the
 * face of the chain that has each character's glyph, shapes each run with
 * the desc's features, breaks lines, reorders each line's runs visually
 * and aligns it. U+0009 (tab) is laid out as a space in this version.
 *
 * The output is deterministic: the same desc, text and faces give the same
 * glyphs, lines and runs, bit for bit, on every platform.
 *
 * On failure the layout is left empty (no glyph, no line), and usable.
 *
 * Thread: reads the desc's chain and its faces only; may overlap any other
 * call that only reads them (another layout's build among them), from any
 * thread. The layout itself is one caller's at a time.
 *
 * @param[in]  layout    The layout.
 * @param[in]  desc      What to lay out. Only read during the call, but
 *                       for its `chain`.
 * @param[out] out_error Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a
 *         NULL `chain`, a NULL `text` with a `text_size` above 0, a value a
 *         field refuses, an unknown `features` bit, or an extra feature
 *         that is a flag's or is listed twice; a struct-base code for a
 *         wrong `base`; or RBT_RESULT_OUT_OF_MEMORY.
 */
RBT_RESULT rbttext_layout_build(rbttext_layout layout, const RBTTEXT_LAYOUT_DESC *desc, RBTTEXT_ERROR *out_error);

/**
 * @brief Reads a layout's sizes and counts.
 *
 * Fills @p out_info, whose base the caller sets, and leaves its base as it
 * was. An empty layout (never built, or after a failed build) has every
 * count and size 0.
 *
 * @param[in]     layout   The layout.
 * @param[in,out] out_info Its sizes and counts.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument; or a
 *         struct-base code for a wrong `base`.
 */
RBT_RESULT rbttext_layout_get_info(rbttext_layout layout, RBTTEXT_LAYOUT_INFO *out_info);

/**
 * @brief A layout's glyphs, in visual order.
 *
 * The array belongs to the layout and stays valid until it is built again
 * or destroyed.
 *
 * @param[in]  layout     The layout.
 * @param[out] out_glyphs The glyphs; NULL when there are none.
 * @param[out] out_count  How many.
 *
 * @return RBT_RESULT_OK, or RBT_RESULT_INVALID_ARGUMENT for a NULL argument.
 */
RBT_RESULT rbttext_layout_get_glyphs(rbttext_layout layout, const RBTTEXT_GLYPH **out_glyphs, uint32_t *out_count);

/**
 * @brief A layout's lines, from the top.
 *
 * The array belongs to the layout and stays valid until it is built again
 * or destroyed.
 *
 * @param[in]  layout    The layout.
 * @param[out] out_lines The lines; NULL when there are none.
 * @param[out] out_count How many.
 *
 * @return RBT_RESULT_OK, or RBT_RESULT_INVALID_ARGUMENT for a NULL argument.
 */
RBT_RESULT rbttext_layout_get_lines(rbttext_layout layout, const RBTTEXT_LINE **out_lines, uint32_t *out_count);

/**
 * @brief A layout's runs, in visual order.
 *
 * The array belongs to the layout and stays valid until it is built again
 * or destroyed.
 *
 * @param[in]  layout    The layout.
 * @param[out] out_runs  The runs; NULL when there are none.
 * @param[out] out_count How many.
 *
 * @return RBT_RESULT_OK, or RBT_RESULT_INVALID_ARGUMENT for a NULL argument.
 */
RBT_RESULT rbttext_layout_get_runs(rbttext_layout layout, const RBTTEXT_RUN **out_runs, uint32_t *out_count);

/** @brief One straight piece of a laid-out stroke glyph, in layout space. */
/* Frozen: an element of a caller's array that rbttext_layout_get_strokes() fills. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_SEGMENT {
	float x0;             /**< Its start's x. */
	float y0;             /**< Its start's y. */
	float x1;             /**< Its end's x. */
	float y1;             /**< Its end's y. */
	uint32_t glyph_index; /**< The glyph it belongs to, in the layout's glyph array. */
} RBTTEXT_SEGMENT;

/**
 * @brief A stroke layout's glyphs as line segments, placed and scaled into
 * layout space: each polyline of n points gives n - 1 segments, in glyph
 * order, then polyline order.
 *
 * With @p segments NULL and @p capacity 0, only counts them.
 *
 * Thread: also reads the layout's chain and its faces; may overlap any
 * other call that only reads them, from any thread.
 *
 * @param[in]  layout    A layout built with a chain of stroke faces.
 * @param[out] segments  Receives the segments. May be NULL when
 *                       @p capacity is 0.
 * @param[in]  capacity  How many @p segments can hold.
 * @param[out] out_count How many segments the layout has.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL @p layout or
 *         @p out_count, a NULL @p segments with a @p capacity above 0, or a
 *         layout of outline faces; or RBT_RESULT_LIMIT if @p capacity is
 *         above 0 and below the count, with nothing written.
 */
RBT_RESULT rbttext_layout_get_strokes(rbttext_layout layout, RBTTEXT_SEGMENT *segments, uint32_t capacity,
                                   uint32_t *out_count);

/**
 * @brief Destroys a layout.
 *
 * @param[in] layout The layout. NULL is accepted and does nothing.
 */
void rbttext_layout_destroy(rbttext_layout layout);

/* ---- Glyph generation ------------------------------------------------ */

/**
 * @brief Which glyph to generate, and at what scale: the settings an atlas
 * must have to take it.
 *
 * A glyph's image is its multi-channel signed distance field with a true
 * signed distance in alpha (MTSDF), RGBA8, 4 bytes per pixel, rows from the
 * top, each `width` * 4 bytes. With d a pixel's signed distance to the
 * outline in pixels, positive inside, alpha is round(255 * clamp(0.5 + d /
 * `distance_range`, 0, 1)); the median of red, green and blue is the same
 * near the outline and keeps its corners sharp. Each image has a margin of
 * at least `distance_range` / 2 pixels around the outline, so a shader can
 * draw an outline or halo that wide.
 *
 * Generating an image takes working memory beside the caller's pixels: 17
 * bytes for each of its pixels, over four times the image itself, and what
 * the outline's edges take. It is allocated by the call and freed before the
 * call returns, once for each call running at a time. An image of 64 by 64
 * pixels takes 68 KiB, one of 16384 by 16384 takes 4.25 GiB. Asking for the
 * size alone (NULL pixels) takes the edges' only.
 */
typedef struct RBTTEXT_GLYPH_GENERATE_DESC {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC, and its chain (rbtcore.h, "Struct bases"). */
	RBT_STRUCT_BASE base;
	/** An outline face. Never NULL. */
	rbttext_face face;
	/** A glyph id of #face. */
	uint32_t glyph;
	/** The em's size in the image, in pixels. Finite and above 0. */
	float pixels_per_em;
	/** The distance in pixels over which alpha goes from 0 to 255 across
	 * the outline (msdfgen's pxRange): 4 to 8 leaves room for outlines and
	 * halos. Finite and above 0. */
	float distance_range;
	/** The most edges #glyph's outline may have (rbttext.h, "Edges"):
	 * not 0; UINT32_MAX for no cap. A glyph with more is
	 * RBT_RESULT_LIMIT, refused while its outline is drawn, before
	 * anything is generated or written. A glyph's time is about its
	 * image's pixels times its edges (tens of nanoseconds each on a
	 * desktop CPU), so the caller chooses it with the image's size.
	 * rbttext_atlas_insert() applies it too, when it draws the outline to
	 * find the image's size; it need not be the atlas's. */
	uint32_t max_edges;
} RBTTEXT_GLYPH_GENERATE_DESC;

/**
 * @brief A generated glyph's size, and where it sits.
 *
 * The image covers the glyph's plane bounds: the top-left corner of pixel
 * (0, 0) is at (`plane_left`, `plane_top`) and the bottom-right corner of
 * pixel (width - 1, height - 1) at (`plane_right`, `plane_bottom`), in em
 * units relative to the glyph's origin, y down. A glyph with no outline
 * (a space) has a 0 by 0 image and plane bounds all 0.
 */
typedef struct RBTTEXT_GLYPH_IMAGE {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE, and its chain (rbtcore.h, "Struct bases"). The caller sets it. */
	RBT_STRUCT_BASE_OUT base;
	/** The image's width in pixels. */
	uint32_t width;
	/** The image's height in pixels. */
	uint32_t height;
	/** The image's left edge, in em units from the origin. */
	float plane_left;
	/** The image's top edge, in em units from the baseline, y down (above
	 * the baseline is negative). */
	float plane_top;
	/** The image's right edge. */
	float plane_right;
	/** The image's bottom edge. */
	float plane_bottom;
} RBTTEXT_GLYPH_IMAGE;

/**
 * @brief Generates one glyph's MTSDF into the caller's memory.
 *
 * This is the expensive part of text: a caller with many glyphs to
 * generate runs this as jobs on its own threads, then gives each result to
 * rbttext_atlas_insert() in turn. With @p pixels NULL and @p pixels_size 0,
 * it only fills @p out_image, so the caller knows how much memory to give.
 *
 * The pixels are deterministic: the same face, glyph and settings give the
 * same bytes on every platform.
 *
 * Thread: only reads the face; may overlap any other call that only reads
 * it, from any thread, this one included.
 *
 * @param[in]     desc        The glyph and the scale. Only read during the
 *                            call.
 * @param[out]    pixels      Receives the image. May be NULL when
 *                            @p pixels_size is 0.
 * @param[in]     pixels_size The size of @p pixels in bytes: 0, or at least
 *                            `width` * `height` * 4.
 * @param[in,out] out_image   The image's size and plane bounds; the caller
 *                            sets its base.
 * @param[out]    out_error   Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL @p desc or
 *         @p out_image, a NULL `face`, a stroke face, a value a field
 *         refuses, a `pixels_per_em` that would make the image over 16384
 *         pixels a side, a NULL @p pixels with a @p pixels_size above 0,
 *         or a @p pixels_size above 0 but too small; a struct-base code for a
 *         wrong `base`; RBT_RESULT_NOT_FOUND if `glyph` is past the face's
 *         last glyph; RBT_RESULT_LIMIT if the glyph's outline has more than
 *         `max_edges` edges; or RBT_RESULT_OUT_OF_MEMORY.
 */
RBT_RESULT rbttext_generate_glyph(const RBTTEXT_GLYPH_GENERATE_DESC *desc, void *pixels, uint64_t pixels_size,
                               RBTTEXT_GLYPH_IMAGE *out_image, RBTTEXT_ERROR *out_error);

/* ---- Atlas ----------------------------------------------------------- */

/**
 * @brief Opaque handle to an atlas: generated glyphs packed into pages.
 *
 * Glyphs are added on demand, packed into the first page with room (a
 * skyline packer), and a glyph no page has room for starts a new page.
 * Nothing is evicted. Each page is RGBA8, 4 bytes per pixel, rows from the
 * top, each `page_width` * 4 bytes, as RBTTEXT_GLYPH_GENERATE_DESC
 * describes; a page no glyph has reached yet is zero. A caller uploads the
 * pages as the layers of one 2D array texture, sampled linearly with no
 * mips, and after each change only the rectangles rbttext_atlas_take_dirty()
 * gives.
 *
 * An atlas keys its glyphs by face and glyph id; it holds glyphs of any
 * number of outline faces.
 */
typedef struct rbttext_atlas_t *rbttext_atlas;

/** @brief Configuration descriptor for an atlas. */
typedef struct RBTTEXT_ATLAS_DESC {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_ATLAS_DESC, and its chain (rbtcore.h, "Struct bases"). */
	RBT_STRUCT_BASE base;
	/** Every glyph's em size in pixels (RBTTEXT_GLYPH_GENERATE_DESC). Finite
	 * and above 0. rbttext_atlas_add_layout() takes the same working memory
	 * for each glyph it generates, one glyph at a time
	 * (RBTTEXT_GLYPH_GENERATE_DESC). */
	float pixels_per_em;
	/** Every glyph's distance range in pixels (RBTTEXT_GLYPH_GENERATE_DESC),
	 * reported back for the shader. Finite and above 0. */
	float distance_range;
	/** Each page's width in pixels: at least #pixels_per_em plus
	 * #distance_range. */
	uint32_t page_width;
	/** Each page's height in pixels: at least #pixels_per_em plus
	 * #distance_range. */
	uint32_t page_height;
	/** The most pages it may have: not 0; UINT32_MAX for no limit. */
	uint32_t max_pages;
	/** The most edges a glyph rbttext_atlas_add_layout() generates may
	 * have, as RBTTEXT_GLYPH_GENERATE_DESC's `max_edges`: not 0;
	 * UINT32_MAX for no cap. Not saved by rbttext_atlas_save() and not
	 * compared by rbttext_atlas_load(), whose desc's value applies to what
	 * the loaded atlas generates after; a loaded glyph is never drawn
	 * again, so never checked. */
	uint32_t max_edges;
} RBTTEXT_ATLAS_DESC;

/**
 * @brief Creates an empty atlas: no glyph, no page.
 *
 * @param[in]  desc      Atlas configuration. Only read during the call.
 * @param[out] out_atlas The new atlas; NULL on failure.
 * @param[out] out_error Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument or a
 *         value a field refuses; a struct-base code for a wrong `base`; or
 *         RBT_RESULT_OUT_OF_MEMORY.
 *
 * @see rbttext_atlas_destroy(), rbttext_atlas_load()
 */
RBT_RESULT rbttext_atlas_create(const RBTTEXT_ATLAS_DESC *desc, rbttext_atlas *out_atlas, RBTTEXT_ERROR *out_error);

/** @brief An atlas's settings and counts. */
typedef struct RBTTEXT_ATLAS_INFO {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_ATLAS_INFO, and its chain (rbtcore.h, "Struct bases"). The caller sets it. */
	RBT_STRUCT_BASE_OUT base;
	/** As created. */
	float pixels_per_em;
	/** As created: the value a shader's distance range must be. */
	float distance_range;
	/** As created. */
	uint32_t page_width;
	/** As created. */
	uint32_t page_height;
	/** How many pages it has now. */
	uint32_t page_count;
	/** How many glyphs it holds, those with no outline included. */
	uint32_t glyph_count;
	/** How many rectangles rbttext_atlas_take_dirty() has to give. */
	uint32_t dirty_rect_count;
} RBTTEXT_ATLAS_INFO;

/**
 * @brief Reads an atlas's settings and counts.
 *
 * Fills @p out_info, whose base the caller sets, and leaves its base as it
 * was.
 *
 * @param[in]     atlas    The atlas.
 * @param[in,out] out_info Its settings and counts.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument; or a
 *         struct-base code for a wrong `base`.
 */
RBT_RESULT rbttext_atlas_get_info(rbttext_atlas atlas, RBTTEXT_ATLAS_INFO *out_info);

/**
 * @brief Where an atlas holds one glyph.
 *
 * A glyph with no outline (a space) has a 0 by 0 rectangle on page 0 and
 * plane bounds all 0: there is nothing to draw.
 */
typedef struct RBTTEXT_ATLAS_GLYPH {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_ATLAS_GLYPH, and its chain (rbtcore.h, "Struct bases"). The caller sets it. */
	RBT_STRUCT_BASE_OUT base;
	/** The page it is on, from 0. */
	uint32_t page;
	/** Its rectangle's left edge in the page, in pixels. */
	uint32_t x;
	/** Its rectangle's top edge in the page, in pixels. */
	uint32_t y;
	/** Its rectangle's width in pixels: its image's (RBTTEXT_GLYPH_IMAGE). */
	uint32_t width;
	/** Its rectangle's height in pixels. */
	uint32_t height;
	/** Its image's plane bounds, as RBTTEXT_GLYPH_IMAGE's: the rectangle's
	 * left edge, in em units from the glyph's origin. */
	float plane_left;
	/** The rectangle's top edge, y down. */
	float plane_top;
	/** The rectangle's right edge. */
	float plane_right;
	/** The rectangle's bottom edge. */
	float plane_bottom;
} RBTTEXT_ATLAS_GLYPH;

/**
 * @brief Packs a generated glyph into an atlas.
 *
 * Copies the image into a page and marks its rectangle dirty. A glyph the
 * atlas already holds is left where it is, and its place returned: two
 * jobs that generated the same glyph both insert it safely.
 *
 * Thread: also reads the desc's face; may overlap any other call that only
 * reads it, from any thread. The atlas itself is one caller's at a time.
 *
 * @param[in]     atlas       The atlas.
 * @param[in]     desc        The desc the pixels were generated with: its
 *                            `pixels_per_em` and `distance_range` must be
 *                            the atlas's.
 * @param[in]     pixels      The image from rbttext_generate_glyph(). May be
 *                            NULL for a glyph with no outline.
 * @param[in]     pixels_size The size of @p pixels in bytes: the image's
 *                            `width` * `height` * 4 exactly.
 * @param[in,out] out_glyph   Where the glyph is; the caller sets its base.
 *                            May be NULL.
 * @param[out]    out_error   Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL @p atlas or
 *         @p desc, settings other than the atlas's, a stroke face, or a
 *         @p pixels or @p pixels_size that isn't the image's; a struct-base
 *         code for a wrong `base`; RBT_RESULT_NOT_FOUND if `glyph` is past
 *         the face's last glyph; RBT_RESULT_LIMIT if the glyph is larger than
 *         a page, needs a page past `max_pages`, or its outline has more
 *         than the desc's `max_edges` edges; or RBT_RESULT_OUT_OF_MEMORY.
 */
RBT_RESULT rbttext_atlas_insert(rbttext_atlas atlas, const RBTTEXT_GLYPH_GENERATE_DESC *desc, const void *pixels,
                             uint64_t pixels_size, RBTTEXT_ATLAS_GLYPH *out_glyph, RBTTEXT_ERROR *out_error);

/**
 * @brief Generates and inserts every glyph of a layout the atlas doesn't
 * hold yet, one after another, on the caller's thread.
 *
 * The simple way to keep an atlas up to date: call it after each build.
 * Glyphs inserted before a failure stay. A glyph refused stays refused:
 * each call stops at it.
 *
 * Thread: also reads the layout's chain and its faces; may overlap any
 * other call that only reads them, from any thread.
 *
 * @param[in]  atlas     The atlas.
 * @param[in]  layout    A layout built with a chain of outline faces.
 * @param[out] out_error Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a
 *         layout of stroke faces, or a glyph whose image would be over
 *         16384 pixels a side; RBT_RESULT_NOT_FOUND for a glyph past its
 *         face's last; RBT_RESULT_LIMIT as rbttext_atlas_insert(), the
 *         atlas's `max_edges` in place of the desc's; or
 *         RBT_RESULT_OUT_OF_MEMORY.
 */
RBT_RESULT rbttext_atlas_add_layout(rbttext_atlas atlas, rbttext_layout layout, RBTTEXT_ERROR *out_error);

/**
 * @brief Finds where an atlas holds a glyph.
 *
 * @param[in]     atlas     The atlas.
 * @param[in]     face      The glyph's face.
 * @param[in]     glyph     The glyph id.
 * @param[in,out] out_glyph Where it is; the caller sets its base.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument; a
 *         struct-base code for a wrong `base`; or RBT_RESULT_NOT_FOUND if the
 *         atlas doesn't hold it.
 */
RBT_RESULT rbttext_atlas_find_glyph(rbttext_atlas atlas, rbttext_face face, uint32_t glyph,
                                 RBTTEXT_ATLAS_GLYPH *out_glyph);

/**
 * @brief One page's pixels.
 *
 * The memory belongs to the atlas and stays at the same address until the
 * atlas is destroyed; its contents change as glyphs are inserted.
 *
 * @param[in]  atlas      The atlas.
 * @param[in]  page       The page, from 0.
 * @param[out] out_pixels The page: `page_height` rows of `page_width` * 4
 *                        bytes.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument; or
 *         RBT_RESULT_NOT_FOUND if @p page is past the last page.
 */
RBT_RESULT rbttext_atlas_get_page(rbttext_atlas atlas, uint32_t page, const void **out_pixels);

/** @brief A rectangle of a page that changed, in pixels. */
/* Frozen: an element of a caller's array that rbttext_atlas_take_dirty() fills. It never changes; a new need gets a new type. */
typedef struct RBTTEXT_DIRTY_RECT {
	uint32_t page;   /**< The page. */
	uint32_t x;      /**< The left edge. */
	uint32_t y;      /**< The top edge. */
	uint32_t width;  /**< The width; never 0. */
	uint32_t height; /**< The height; never 0. */
} RBTTEXT_DIRTY_RECT;

/**
 * @brief Takes the rectangles that changed since they were last taken: at
 * most one per page, covering everything that changed on it, in page
 * order.
 *
 * Takes up to @p capacity of them; those not taken stay for the next call.
 * RBTTEXT_ATLAS_INFO's `dirty_rect_count` says how many there are. A new
 * page's first rectangle covers only what was written to it: the rest of
 * the page is zero.
 *
 * @param[in]  atlas     The atlas.
 * @param[out] rects     Receives the rectangles. May be NULL when
 *                       @p capacity is 0.
 * @param[in]  capacity  How many @p rects can hold.
 * @param[out] out_count How many were taken.
 *
 * @return RBT_RESULT_OK, or RBT_RESULT_INVALID_ARGUMENT for a NULL @p atlas or
 *         @p out_count, or a NULL @p rects with a @p capacity above 0.
 */
RBT_RESULT rbttext_atlas_take_dirty(rbttext_atlas atlas, RBTTEXT_DIRTY_RECT *rects, uint32_t capacity,
                                 uint32_t *out_count);

/**
 * @brief Saves an atlas as bytes, for the caller to keep wherever it keeps
 * files.
 *
 * The bytes hold the settings, every glyph's place and plane bounds, every
 * page, a checksum, and for each face a fingerprint (from the font's own
 * header: its revision, checksum adjustment and glyph count; for a stroke
 * face, its data), so that loading them with other faces fails rather than
 * draws the wrong glyphs. They also name the generator's version, since
 * another version may generate other pixels. The same atlas gives the same
 * bytes on every platform.
 *
 * With @p buffer NULL and @p capacity 0, only gives the size.
 *
 * @param[in]  atlas      The atlas.
 * @param[in]  faces      Every face the atlas holds a glyph of, in the
 *                        order rbttext_atlas_load() will be given them.
 * @param[in]  face_count How many @p faces there are.
 * @param[out] buffer     Receives the bytes. May be NULL when @p capacity
 *                        is 0.
 * @param[in]  capacity   The size of @p buffer in bytes.
 * @param[out] out_size   The size of the saved bytes.
 * @param[out] out_error  Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL @p atlas or
 *         @p out_size, a NULL @p faces with a @p face_count above 0, a NULL
 *         entry or a face twice, a face the atlas holds a glyph of missing
 *         from @p faces, or a NULL @p buffer with a @p capacity above 0; or
 *         RBT_RESULT_LIMIT if @p capacity is above 0 and below the size, with
 *         nothing written.
 */
RBT_RESULT rbttext_atlas_save(rbttext_atlas atlas, const rbttext_face *faces, uint32_t face_count, void *buffer,
                           uint64_t capacity, uint64_t *out_size, RBTTEXT_ERROR *out_error);

/** @brief What rbttext_atlas_load() loads, and what it must match. */
typedef struct RBTTEXT_ATLAS_LOAD_DESC {
	/** This struct's type, RBT_STRUCT_TYPE_TEXT_ATLAS_LOAD_DESC, and its chain (rbtcore.h, "Struct bases"). */
	RBT_STRUCT_BASE base;
	/** The settings the caller wants; the saved atlas's must be the same.
	 * Never NULL. */
	const RBTTEXT_ATLAS_DESC *atlas;
	/** The saved bytes. Never NULL. Only read during the call. */
	const void *data;
	/** The size of #data in bytes; not 0. */
	uint64_t data_size;
	/** The faces, in the order they were given to rbttext_atlas_save(). NULL
	 * only when #face_count is 0. The faces must outlive the atlas. */
	const rbttext_face *faces;
	/** How many #faces there are. */
	uint32_t face_count;
} RBTTEXT_ATLAS_LOAD_DESC;

/**
 * @brief Creates an atlas from saved bytes.
 *
 * Every loaded page is dirty in full, so the caller uploads it all.
 *
 * Thread: also reads the faces; may overlap any other call that only reads
 * them, from any thread.
 *
 * @param[in]  desc      What to load. Only read during the call.
 * @param[out] out_atlas The new atlas; NULL on failure.
 * @param[out] out_error Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_INVALID_ARGUMENT for a NULL argument, a
 *         NULL `atlas` or `data`, a `data_size` of 0, a value
 *         RBTTEXT_ATLAS_DESC refuses, or a NULL `faces` with a `face_count`
 *         above 0 or a NULL entry; a struct-base code for a wrong `base`,
 *         the atlas desc's included; RBT_RESULT_TEXT_ATLAS_MISMATCH if the
 *         bytes were saved with other settings, other faces, another face
 *         count or another generator version; RBT_RESULT_CORRUPT_DATA if they
 *         fail their checksum or their structure; RBT_RESULT_UNSUPPORTED if
 *         they are in a format version this build doesn't read; or
 *         RBT_RESULT_OUT_OF_MEMORY.
 *
 * @see rbttext_atlas_save()
 */
RBT_RESULT rbttext_atlas_load(const RBTTEXT_ATLAS_LOAD_DESC *desc, rbttext_atlas *out_atlas, RBTTEXT_ERROR *out_error);

/**
 * @brief Destroys an atlas, and every page with it.
 *
 * @param[in] atlas The atlas. NULL is accepted and does nothing.
 */
void rbttext_atlas_destroy(rbttext_atlas atlas);

#if __cplusplus
}
#endif

#endif // RBTTEXT_H
