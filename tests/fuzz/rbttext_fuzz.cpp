// rbttext_fuzz - Rabbittus Text's readers of outside bytes: font files
// (rbttext_face_create(), through HarfBuzz, with and without variations),
// Hershey, LFF and SHX fonts (rbttext_face_create_hershey(), _lff(), _shx())
// and saved atlases (rbttext_atlas_load()).
//
// The input's first byte says which; the rest is what it reads:
//   0: a font file. A face that opens is laid out, and the glyphs of the
//      layout are generated into an atlas, which is saved and loaded again;
//      then the outlines of the layout's glyphs and of every glyph id below
//      64 are taken at LOOSE_SEGMENTS (1 << 18: a fill of 7 MB, never no
//      cap).
//   1: a Hershey font, from U+0020. A face that opens is laid out, and its
//      strokes taken.
//   2: a font file's size (4 bytes, little-endian), the font, then a saved
//      atlas, loaded with that face at fixed settings (the corpus's).
//   3: an LFF font; 4: an SHX font (shape 128 as U+00E9). A face that
//      opens is laid out, and its strokes taken, as Hershey's.
//   5: a font file opened again with every variation axis it has at its
//      most, then laid out.
// Selectors 0 to 5 set every cap of a face desc loosely (each type's
// largest; LFF's max_points 1 << 22, never no cap, which a file of
// references would take to tens of GB; SHX's max_points 1 << 22 and
// max_steps 1 << 18, the reader's old constants, never no cap, which a file
// of subshapes would take to hours), so every input reads as it did before
// the caps. From 6, each sets one cap tightly, the rest loose, under its
// seed's count (a copy of one of the inputs above):
//   6: a font file at max_faces 1 (seed: the collection);
//   7: at max_tables 11 (font A, 12 tables); 8: at max_glyphs 8 (font A, 9
//      glyphs); 9: at max_axes 1 (the variable font, 2 axes);
//   10: an LFF font at max_points 8; 11: at max_glyphs 2 (3 glyphs);
//   12: a font file's collection_index 1, loose caps (the collection);
//   13: an SHX font at max_glyphs 4 (shx.bin, 5 glyphs); 14: at max_points
//   43 (44 points); 15: at max_steps 16 (its costliest glyph, the S, takes
//   17: a code 7, a code 9 list and a code 14 skip among them);
//   16: a font file, its atlases at max_edges 3 (font A, whose glyphs have
//   4; card A106: seed caps_edges.bin, font_a.bin with this first byte);
//   17: a font file, the same glyphs' outlines at max_segments 5 (font A,
//   whose glyphs have 6; card A111: seed caps_segments.bin, font_a.bin with
//   this first byte);
//   18: a face's subset (card A112): a byte n (1 to 8), n little-endian
//   u16 glyph ids, then a font file, its face subset at SUBSET_CAP (1 MiB),
//   so a bomb ends as RBT_RESULT_LIMIT (seeds subset_*.bin, over the fonts
//   tests/data/rbttext holds for the subset tests).
// The corpus's varc_edges.bin is selector 0 over
// tests/data/rbttext/rbttext_varc_edges.ttf, a VARC glyph of 4,000,000
// edges at 'a': refused at LOOSE_EDGES, HarfBuzz's budget spent. cff.bin,
// cff2.bin, color.bin, cbdt.bin, varc_budget.bin and varc_huge.bin are
// selector 0 over card A111's fonts there: CFF's interpreters, the COLR, sbix
// and CBDT readers and VARC's transforms, which an outline reaches
// (varc_budget.bin spends HarfBuzz's whole budget each draw).
// Every atlas but selector 16's caps a glyph at 1 << 16 edges
// (LOOSE_EDGES), never no cap, which a VARC glyph would take to 1.6 GB and
// twenty minutes, so the corpus's glyphs generate as they did before it.
// Beyond not crashing, it checks:
// - no create is refused as an invalid argument, so a cap left unset
//   can't pass silently;
// - a face read under tight caps is within them, and reads alike under
//   loose ones;
// - a failed create or load leaves no object and a terminated message;
// - a layout's glyphs, lines and runs index each other and the text;
// - a stroke layout's segment count is what get_strokes() fills;
// - an atlas saved and loaded again has the same glyphs and pages;
// - under a tight max_edges, no desc is refused for it, each glyph is
//   generated as under the loose cap or refused naming max_edges, and what
//   a tight atlas holds a loose one holds alike;
// - an outline is never refused as an invalid argument, is counted twice
//   alike and filled as counted, one short is RBT_RESULT_LIMIT with the
//   count, and a refusal writes nothing; every point is finite, every
//   contour closed at its start and every unused field 0;
// - under a tight max_segments, a glyph OK at c segments loosely is refused
//   for the cap exactly when c is over it, else has the same segments;
// - glyphs whose outlines have S segments, 3 * S within LOOSE_EDGES, are not
//   refused for edges by selector 0's atlas;
// - a subset is never refused as an invalid argument, refuses with out_size
//   as rbttext.h says and writes nothing then; one that is OK reopens as a
//   face of at most the source's glyphs and more than the highest id named,
//   no composite naming an id at or past its count, its directory only the
//   list's tags, its size within the cap, and a second run the same bytes;
//   a CFF face's is refused by its estimate at a cap a byte smaller; and of
//   a face with no axes, each named glyph with an outline draws from the
//   subset as many segments, of the same kinds.

#include "rbtfuzz.hpp"

#include "../rbttext_sfnt_read.h"

#include "text/rbttext.h"

#include <algorithm>
#include <math.h>
#include <string.h>
#include <vector>

namespace
{
const char LAYOUT_TEXT[] = "fi AV az\n\xD7\x90\xD7\x91 a\xE4\xB8\x80 aa\xE2\x80\x8D"
                           "aa aa";

// Small, so a fuzzed font's glyphs generate quickly.
constexpr float PIXELS_PER_EM = 8.0f;
constexpr float DISTANCE_RANGE = 2.0f;
constexpr uint32_t PAGE = 64;
constexpr uint32_t MAX_PAGES = 16;
constexpr uint32_t LOOSE_EDGES = 1u << 16;
constexpr uint32_t TIGHT_EDGES = 3;
constexpr uint32_t LOOSE_SEGMENTS = 1u << 18;
constexpr uint32_t TIGHT_SEGMENTS = 5;
constexpr uint32_t OUTLINE_GLYPHS = 64; // ids taken whatever the layout holds
constexpr uint64_t SUBSET_CAP = 1u << 20;
constexpr uint32_t SUBSET_MAX_IDS = 8;

bool message_is_terminated(const RBTTEXT_ERROR &error)
{
    return memchr(error.message, '\0', sizeof(error.message)) != nullptr;
}

// An outline face's caps, and which font of a collection.
struct outline_caps
{
    uint64_t max_data_size;
    uint32_t max_faces;
    uint32_t max_tables;
    uint32_t max_glyphs;
    uint32_t max_axes;
    uint32_t collection_index;
};

constexpr outline_caps LOOSE = {UINT64_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, 0};

struct lff_caps
{
    uint64_t max_data_size;
    uint32_t max_glyphs;
    uint32_t max_points;
};

constexpr lff_caps LOOSE_LFF = {UINT64_MAX, UINT32_MAX, 1u << 22};

struct shx_caps
{
    uint64_t max_data_size;
    uint32_t max_glyphs;
    uint32_t max_points;
    uint32_t max_steps;
};

constexpr shx_caps LOOSE_SHX = {UINT64_MAX, UINT32_MAX, 1u << 22, 1u << 18};

RBTTEXT_FACE_DESC face_desc(const uint8_t *data, size_t size, const outline_caps &caps)
{
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = data;
    desc.data_size = size;
    desc.collection_index = caps.collection_index;
    desc.max_data_size = caps.max_data_size;
    desc.max_faces = caps.max_faces;
    desc.max_tables = caps.max_tables;
    desc.max_glyphs = caps.max_glyphs;
    desc.max_axes = caps.max_axes;
    return desc;
}

bool is_loose(const outline_caps &caps)
{
    return caps.max_data_size == LOOSE.max_data_size && caps.max_faces == LOOSE.max_faces &&
           caps.max_tables == LOOSE.max_tables && caps.max_glyphs == LOOSE.max_glyphs && caps.max_axes == LOOSE.max_axes;
}

RBTTEXT_FACE_METRICS metrics_of(rbttext_face face)
{
    RBTTEXT_FACE_METRICS metrics;
    memset(&metrics, 0, sizeof(metrics));
    metrics.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    RBTFUZZ_CHECK(rbttext_face_get_metrics(face, &metrics) == RBT_RESULT_OK);
    return metrics;
}

// A face read under [caps]: within them, and, if they are tight, read
// alike under loose ones (same metrics and axes).
void check_outline_caps(rbttext_face face, const uint8_t *data, size_t size, const outline_caps &caps)
{
    const RBTTEXT_FACE_METRICS metrics = metrics_of(face);
    RBTFUZZ_CHECK(metrics.glyph_count <= caps.max_glyphs);
    RBTFUZZ_CHECK(rbttext_face_get_axis_count(face) <= caps.max_axes);
    if (is_loose(caps))
        return;
    outline_caps loose = LOOSE;
    loose.collection_index = caps.collection_index;
    RBTTEXT_FACE_DESC desc = face_desc(data, size, loose);
    rbttext_face again = nullptr;
    RBTFUZZ_CHECK(rbttext_face_create(&desc, &again, nullptr) == RBT_RESULT_OK);
    if (!again)
        return;
    const RBTTEXT_FACE_METRICS other = metrics_of(again);
    RBTFUZZ_CHECK(memcmp(&metrics, &other, sizeof(metrics)) == 0);
    RBTFUZZ_CHECK(rbttext_face_get_axis_count(again) == rbttext_face_get_axis_count(face));
    rbttext_face_destroy(again);
}

RBTTEXT_ATLAS_DESC atlas_settings(float pixels_per_em, float distance_range, uint32_t max_edges)
{
    RBTTEXT_ATLAS_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_DESC;
    desc.pixels_per_em = pixels_per_em;
    desc.distance_range = distance_range;
    desc.page_width = PAGE;
    desc.page_height = PAGE;
    desc.max_pages = MAX_PAGES;
    desc.max_edges = max_edges;
    return desc;
}

// Lays [face] out in a chain of its own and checks the layout; the layout,
// or null if the build failed.
rbttext_layout lay_out(rbttext_face face, rbttext_chain *out_chain)
{
    RBTTEXT_CHAIN_DESC chain_desc;
    memset(&chain_desc, 0, sizeof(chain_desc));
    chain_desc.base.type = RBT_STRUCT_TYPE_TEXT_CHAIN_DESC;
    chain_desc.faces = &face;
    chain_desc.face_count = 1;
    RBTFUZZ_CHECK(rbttext_chain_create(&chain_desc, out_chain, nullptr) == RBT_RESULT_OK);

    rbttext_layout layout = nullptr;
    RBTFUZZ_CHECK(rbttext_layout_create(&layout) == RBT_RESULT_OK);
    RBTTEXT_LAYOUT_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_LAYOUT_DESC;
    desc.chain = *out_chain;
    desc.text = LAYOUT_TEXT;
    desc.text_size = (uint32_t)strlen(LAYOUT_TEXT);
    desc.direction = RBTTEXT_DIRECTION_AUTO;
    desc.features = RBTTEXT_FEATURE_KERNING | RBTTEXT_FEATURE_LIGATURES | RBTTEXT_FEATURE_CONTEXTUAL_ALTERNATES;
    desc.em_size = 16.0f;
    desc.max_width = 48.0f;
    desc.align = RBTTEXT_ALIGN_START;
    desc.line_spacing = 1.0f;
    desc.letter_spacing = 0.5f;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_layout_build(layout, &desc, &error);
    RBTFUZZ_CHECK(message_is_terminated(error));
    if (result != RBT_RESULT_OK)
    {
        RBTFUZZ_CHECK(result == RBT_RESULT_OUT_OF_MEMORY);
        return layout;
    }

    const RBTTEXT_GLYPH *glyphs = nullptr;
    const RBTTEXT_LINE *lines = nullptr;
    const RBTTEXT_RUN *runs = nullptr;
    uint32_t glyph_count = 0, line_count = 0, run_count = 0;
    RBTFUZZ_CHECK(rbttext_layout_get_glyphs(layout, &glyphs, &glyph_count) == RBT_RESULT_OK);
    RBTFUZZ_CHECK(rbttext_layout_get_lines(layout, &lines, &line_count) == RBT_RESULT_OK);
    RBTFUZZ_CHECK(rbttext_layout_get_runs(layout, &runs, &run_count) == RBT_RESULT_OK);
    RBTFUZZ_CHECK(line_count >= 1);
    for (uint32_t i = 0; i < glyph_count; i++)
    {
        const RBTTEXT_GLYPH &g = glyphs[i];
        RBTFUZZ_CHECK(g.face_index == 0);
        RBTFUZZ_CHECK(g.line < line_count);
        RBTFUZZ_CHECK(g.run < run_count);
        RBTFUZZ_CHECK(g.text_size > 0);
        RBTFUZZ_CHECK(g.text_offset + g.text_size <= desc.text_size);
        RBTFUZZ_CHECK(g.advance >= 0.0f);
    }
    uint32_t next_glyph = 0;
    for (uint32_t l = 0; l < line_count; l++)
    {
        RBTFUZZ_CHECK(lines[l].first_glyph == next_glyph);
        next_glyph += lines[l].glyph_count;
        RBTFUZZ_CHECK(lines[l].text_offset + lines[l].text_size <= desc.text_size);
        RBTFUZZ_CHECK(lines[l].box_left <= lines[l].box_right);
    }
    RBTFUZZ_CHECK(next_glyph == glyph_count);
    for (uint32_t r = 0; r < run_count; r++)
    {
        RBTFUZZ_CHECK(runs[r].glyph_count > 0);
        RBTFUZZ_CHECK(runs[r].first_glyph + runs[r].glyph_count <= glyph_count);
        RBTFUZZ_CHECK(runs[r].line < line_count);
    }
    return layout;
}

bool refused_for_edges(RBT_RESULT result, const RBTTEXT_ERROR &error)
{
    return result == RBT_RESULT_LIMIT && strstr(error.message, "max_edges") != nullptr;
}

// An outline's result, count and segments (when OK).
struct outline
{
    RBT_RESULT result;
    uint32_t count;
    std::vector<RBTTEXT_OUTLINE_SEGMENT> segments;
};

bool is_marked(const RBTTEXT_OUTLINE_SEGMENT *segments, size_t count)
{
    const uint8_t *bytes = (const uint8_t *)segments;
    for (size_t i = 0; i < count * sizeof(*segments); i++)
    {
        if (bytes[i] != 0xA5)
            return false;
    }
    return true;
}

// Each contour a MOVE, at least one segment and a CLOSE, ending at the
// MOVE's bits; every point finite, every unused field 0.
void check_outline_form(const std::vector<RBTTEXT_OUTLINE_SEGMENT> &segments, uint32_t count)
{
    bool open = false;
    uint32_t drawn = 0;
    float start_x = 0.0f, start_y = 0.0f, last_x = 0.0f, last_y = 0.0f;
    for (uint32_t i = 0; i < count; i++)
    {
        const RBTTEXT_OUTLINE_SEGMENT &s = segments[i];
        RBTFUZZ_CHECK(isfinite(s.x1) && isfinite(s.y1) && isfinite(s.x2) && isfinite(s.y2) && isfinite(s.x) &&
                       isfinite(s.y));
        const bool curve = s.kind == RBTTEXT_OUTLINE_SEGMENT_KIND_QUADRATIC || s.kind == RBTTEXT_OUTLINE_SEGMENT_KIND_CUBIC;
        if (!curve)
            RBTFUZZ_CHECK(s.x1 == 0.0f && s.y1 == 0.0f);
        if (s.kind != RBTTEXT_OUTLINE_SEGMENT_KIND_CUBIC)
            RBTFUZZ_CHECK(s.x2 == 0.0f && s.y2 == 0.0f);
        if (s.kind == RBTTEXT_OUTLINE_SEGMENT_KIND_MOVE)
        {
            RBTFUZZ_CHECK(!open);
            open = true;
            drawn = 0;
            start_x = s.x;
            start_y = s.y;
        }
        else if (s.kind == RBTTEXT_OUTLINE_SEGMENT_KIND_CLOSE)
        {
            RBTFUZZ_CHECK(open && drawn > 0);
            RBTFUZZ_CHECK(s.x == 0.0f && s.y == 0.0f);
            RBTFUZZ_CHECK(memcmp(&start_x, &last_x, sizeof(float)) == 0 && memcmp(&start_y, &last_y, sizeof(float)) == 0);
            open = false;
        }
        else
        {
            RBTFUZZ_CHECK(open && (curve || s.kind == RBTTEXT_OUTLINE_SEGMENT_KIND_LINE));
            drawn++;
        }
        last_x = s.x;
        last_y = s.y;
    }
    RBTFUZZ_CHECK(!open);
}

// [glyph]'s outline at [max_segments]: counted twice, filled one short and
// whole.
outline take_outline(rbttext_face face, uint32_t glyph, uint32_t max_segments)
{
    outline o;
    o.count = 0xA5A5A5A5u;
    uint32_t again = 0xA5A5A5A5u;
    RBTTEXT_ERROR error;
    o.result = rbttext_face_get_glyph_outline(face, glyph, max_segments, nullptr, 0, &o.count, &error);
    RBTFUZZ_CHECK(message_is_terminated(error));
    RBTFUZZ_CHECK(o.result != RBT_RESULT_INVALID_ARGUMENT);
    RBTFUZZ_CHECK(rbttext_face_get_glyph_outline(face, glyph, max_segments, nullptr, 0, &again, nullptr) == o.result);
    RBTFUZZ_CHECK(again == o.count);
    uint32_t filled = 0xA5A5A5A5u;
    if (o.result != RBT_RESULT_OK)
    {
        RBTFUZZ_CHECK(o.count == 0 || (o.result == RBT_RESULT_LIMIT && o.count == UINT32_MAX));
        RBTTEXT_OUTLINE_SEGMENT marked[4];
        memset(marked, 0xA5, sizeof(marked));
        RBTFUZZ_CHECK(rbttext_face_get_glyph_outline(face, glyph, max_segments, marked, 4, &filled, nullptr) ==
                       o.result);
        RBTFUZZ_CHECK(filled == o.count);
        RBTFUZZ_CHECK(is_marked(marked, 4));
        return o;
    }
    RBTFUZZ_CHECK(o.count <= max_segments);
    if (o.count == 0)
        return o;
    RBTFUZZ_CHECK(o.count >= 3);
    o.segments.resize((size_t)o.count + 1);
    memset(o.segments.data(), 0xA5, o.segments.size() * sizeof(o.segments[0]));
    RBTFUZZ_CHECK(rbttext_face_get_glyph_outline(face, glyph, max_segments, o.segments.data(), o.count - 1, &filled,
                                                 nullptr) == RBT_RESULT_LIMIT);
    RBTFUZZ_CHECK(filled == o.count);
    RBTFUZZ_CHECK(is_marked(o.segments.data(), o.segments.size()));
    filled = 0xA5A5A5A5u;
    RBTFUZZ_CHECK(rbttext_face_get_glyph_outline(face, glyph, max_segments, o.segments.data(), o.count, &filled,
                                                 nullptr) == RBT_RESULT_OK);
    RBTFUZZ_CHECK(filled == o.count);
    RBTFUZZ_CHECK(is_marked(&o.segments[o.count], 1));
    o.segments.pop_back();
    check_outline_form(o.segments, o.count);
    return o;
}

// The glyph ids whose outlines are taken: the layout's, and every one below
// OUTLINE_GLYPHS, each once.
std::vector<uint32_t> outline_glyphs(rbttext_layout layout, uint32_t glyph_count, std::vector<uint32_t> *out_laid_out)
{
    const RBTTEXT_GLYPH *glyphs = nullptr;
    uint32_t count = 0;
    if (rbttext_layout_get_glyphs(layout, &glyphs, &count) != RBT_RESULT_OK)
        count = 0;
    for (uint32_t i = 0; i < count; i++)
        out_laid_out->push_back(glyphs[i].glyph);
    std::sort(out_laid_out->begin(), out_laid_out->end());
    out_laid_out->erase(std::unique(out_laid_out->begin(), out_laid_out->end()), out_laid_out->end());
    std::vector<uint32_t> ids = *out_laid_out;
    for (uint32_t g = 0; g < glyph_count && g < OUTLINE_GLYPHS; g++)
        ids.push_back(g);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

// Selector 0's outlines, after its atlas took the layout: [edges_refused],
// whether it was refused for a glyph's edges.
void fuzz_outlines(rbttext_face face, rbttext_layout layout, uint32_t glyph_count, bool edges_refused)
{
    std::vector<uint32_t> laid_out;
    const std::vector<uint32_t> ids = outline_glyphs(layout, glyph_count, &laid_out);
    bool within_edges = true; // every glyph laid out is OK, 3 edges a segment within the atlas's cap
    for (uint32_t glyph : ids)
    {
        const outline o = take_outline(face, glyph, LOOSE_SEGMENTS);
        if (std::binary_search(laid_out.begin(), laid_out.end(), glyph))
            within_edges = within_edges && o.result == RBT_RESULT_OK && 3 * (uint64_t)o.count <= LOOSE_EDGES;
    }
    RBTFUZZ_CHECK(!(within_edges && edges_refused));
}

// Selector 17: the same glyphs' outlines at TIGHT_SEGMENTS against
// LOOSE_SEGMENTS.
void fuzz_outline_cap(const uint8_t *data, size_t size)
{
    RBTTEXT_FACE_DESC desc = face_desc(data, size, LOOSE);
    rbttext_face face = nullptr;
    if (rbttext_face_create(&desc, &face, nullptr) != RBT_RESULT_OK)
        return;
    rbttext_chain chain = nullptr;
    rbttext_layout layout = lay_out(face, &chain);
    std::vector<uint32_t> laid_out;
    for (uint32_t glyph : outline_glyphs(layout, metrics_of(face).glyph_count, &laid_out))
    {
        const outline loose = take_outline(face, glyph, LOOSE_SEGMENTS);
        const outline tight = take_outline(face, glyph, TIGHT_SEGMENTS);
        const bool capped = tight.result == RBT_RESULT_LIMIT && tight.count == UINT32_MAX;
        if (loose.result != RBT_RESULT_OK)
        {
            RBTFUZZ_CHECK(tight.result != RBT_RESULT_OK);
            continue;
        }
        RBTFUZZ_CHECK(capped == (loose.count > TIGHT_SEGMENTS));
        if (capped)
            continue;
        RBTFUZZ_CHECK(tight.result == RBT_RESULT_OK);
        RBTFUZZ_CHECK(tight.count == loose.count);
        RBTFUZZ_CHECK(tight.segments.size() == loose.segments.size() &&
                       (loose.segments.empty() || memcmp(tight.segments.data(), loose.segments.data(),
                                                         loose.segments.size() * sizeof(loose.segments[0])) == 0));
    }
    rbttext_layout_destroy(layout);
    rbttext_chain_destroy(chain);
    rbttext_face_destroy(face);
}

// [outlines]: whether the outlines are taken too (selector 0's).
void fuzz_font(const uint8_t *data, size_t size, const outline_caps &caps, bool outlines)
{
    RBTTEXT_FACE_DESC desc = face_desc(data, size, caps);
    rbttext_face face = (rbttext_face)&desc; // must be overwritten
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create(&desc, &face, &error);
    RBTFUZZ_CHECK(result != RBT_RESULT_INVALID_ARGUMENT);
    RBTFUZZ_CHECK(message_is_terminated(error));
    if (result != RBT_RESULT_OK)
    {
        RBTFUZZ_CHECK(face == nullptr);
        return;
    }
    const RBTTEXT_FACE_METRICS metrics = metrics_of(face);
    RBTFUZZ_CHECK(metrics.glyph_count > 0);
    check_outline_caps(face, data, size, caps);

    rbttext_chain chain = nullptr;
    rbttext_layout layout = lay_out(face, &chain);

    RBTTEXT_ATLAS_DESC settings = atlas_settings(PIXELS_PER_EM, DISTANCE_RANGE, LOOSE_EDGES);
    rbttext_atlas atlas = nullptr;
    RBTFUZZ_CHECK(rbttext_atlas_create(&settings, &atlas, nullptr) == RBT_RESULT_OK);
    result = rbttext_atlas_add_layout(atlas, layout, &error);
    RBTFUZZ_CHECK(message_is_terminated(error));
    const bool edges_refused = refused_for_edges(result, error);
    if (result == RBT_RESULT_OK)
    {
        uint64_t saved_size = 0;
        RBTFUZZ_CHECK(rbttext_atlas_save(atlas, &face, 1, nullptr, 0, &saved_size, nullptr) == RBT_RESULT_OK);
        std::vector<uint8_t> saved((size_t)saved_size);
        RBTFUZZ_CHECK(rbttext_atlas_save(atlas, &face, 1, saved.data(), saved_size, &saved_size, nullptr) ==
                       RBT_RESULT_OK);
        RBTTEXT_ATLAS_LOAD_DESC load;
        memset(&load, 0, sizeof(load));
        load.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_LOAD_DESC;
        load.atlas = &settings;
        load.data = saved.data();
        load.data_size = saved_size;
        load.faces = &face;
        load.face_count = 1;
        rbttext_atlas loaded = nullptr;
        result = rbttext_atlas_load(&load, &loaded, &error);
        if (result != RBT_RESULT_OK)
            fprintf(stderr, "rbttext_fuzz: an atlas saved doesn't load: %s\n", error.message);
        RBTFUZZ_CHECK(result == RBT_RESULT_OK);
        RBTTEXT_ATLAS_INFO a, b;
        memset(&a, 0, sizeof(a));
        a.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_INFO;
        b = a;
        RBTFUZZ_CHECK(rbttext_atlas_get_info(atlas, &a) == RBT_RESULT_OK);
        RBTFUZZ_CHECK(rbttext_atlas_get_info(loaded, &b) == RBT_RESULT_OK);
        RBTFUZZ_CHECK(a.glyph_count == b.glyph_count);
        RBTFUZZ_CHECK(a.page_count == b.page_count);
        for (uint32_t p = 0; p < a.page_count; p++)
        {
            const void *x = nullptr;
            const void *y = nullptr;
            RBTFUZZ_CHECK(rbttext_atlas_get_page(atlas, p, &x) == RBT_RESULT_OK);
            RBTFUZZ_CHECK(rbttext_atlas_get_page(loaded, p, &y) == RBT_RESULT_OK);
            RBTFUZZ_CHECK(memcmp(x, y, (size_t)PAGE * PAGE * 4) == 0);
        }
        rbttext_atlas_destroy(loaded);
    }
    else
    {
        RBTFUZZ_CHECK(result == RBT_RESULT_LIMIT || result == RBT_RESULT_INVALID_ARGUMENT ||
                       result == RBT_RESULT_OUT_OF_MEMORY);
    }
    if (outlines)
        fuzz_outlines(face, layout, metrics.glyph_count, edges_refused);
    rbttext_atlas_destroy(atlas);
    rbttext_layout_destroy(layout);
    rbttext_chain_destroy(chain);
    rbttext_face_destroy(face);
}

// One glyph's generation at [max_edges]: its result, image and pixels
// (filled only when [pixels] has room).
RBT_RESULT generate_at(rbttext_face face, uint32_t glyph, uint32_t max_edges, std::vector<uint8_t> *pixels,
                       RBTTEXT_GLYPH_IMAGE *out_image, RBTTEXT_ERROR *error)
{
    RBTTEXT_GLYPH_GENERATE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
    desc.face = face;
    desc.glyph = glyph;
    desc.pixels_per_em = PIXELS_PER_EM;
    desc.distance_range = DISTANCE_RANGE;
    desc.max_edges = max_edges;
    memset(out_image, 0, sizeof(*out_image));
    out_image->base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
    RBT_RESULT result = rbttext_generate_glyph(&desc, nullptr, 0, out_image, error);
    if (result != RBT_RESULT_OK || !pixels)
        return result;
    pixels->assign((size_t)out_image->width * out_image->height * 4, 0);
    if (pixels->empty())
        return result;
    return rbttext_generate_glyph(&desc, pixels->data(), pixels->size(), out_image, error);
}

// Field by field: a struct's padding needn't survive a copy.
bool same_place(const RBTTEXT_ATLAS_GLYPH &a, const RBTTEXT_ATLAS_GLYPH &b)
{
    return a.page == b.page && a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height &&
           a.plane_left == b.plane_left && a.plane_top == b.plane_top && a.plane_right == b.plane_right &&
           a.plane_bottom == b.plane_bottom;
}

bool same_image(const RBTTEXT_GLYPH_IMAGE &a, const RBTTEXT_GLYPH_IMAGE &b)
{
    return a.width == b.width && a.height == b.height && a.plane_left == b.plane_left && a.plane_top == b.plane_top &&
           a.plane_right == b.plane_right && a.plane_bottom == b.plane_bottom;
}

// Selector 16: a font's layout generated into an atlas at max_edges 3 and
// one at LOOSE_EDGES, then each glyph whose size pass fits a page alone at
// both.
void fuzz_edges(const uint8_t *data, size_t size)
{
    RBTTEXT_FACE_DESC desc = face_desc(data, size, LOOSE);
    rbttext_face face = nullptr;
    if (rbttext_face_create(&desc, &face, nullptr) != RBT_RESULT_OK)
        return;
    rbttext_chain chain = nullptr;
    rbttext_layout layout = lay_out(face, &chain);

    RBTTEXT_ATLAS_DESC tight_settings = atlas_settings(PIXELS_PER_EM, DISTANCE_RANGE, TIGHT_EDGES);
    RBTTEXT_ATLAS_DESC loose_settings = atlas_settings(PIXELS_PER_EM, DISTANCE_RANGE, LOOSE_EDGES);
    rbttext_atlas tight = nullptr;
    rbttext_atlas loose = nullptr;
    RBTFUZZ_CHECK(rbttext_atlas_create(&tight_settings, &tight, nullptr) == RBT_RESULT_OK);
    RBTFUZZ_CHECK(rbttext_atlas_create(&loose_settings, &loose, nullptr) == RBT_RESULT_OK);
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_atlas_add_layout(tight, layout, &error);
    RBTFUZZ_CHECK(message_is_terminated(error));
    RBTFUZZ_CHECK(!(result == RBT_RESULT_INVALID_ARGUMENT && strstr(error.message, "max_edges")));
    (void)rbttext_atlas_add_layout(loose, layout, nullptr);

    const RBTTEXT_GLYPH *glyphs = nullptr;
    uint32_t glyph_count = 0;
    if (layout && rbttext_layout_get_glyphs(layout, &glyphs, &glyph_count) != RBT_RESULT_OK)
        glyph_count = 0;
    std::vector<uint8_t> loose_pixels, tight_pixels;
    for (uint32_t i = 0; i < glyph_count; i++)
    {
        const uint32_t glyph = glyphs[i].glyph;
        // What the tight atlas holds, the loose one holds alike.
        RBTTEXT_ATLAS_GLYPH held, other;
        memset(&held, 0, sizeof(held));
        held.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_GLYPH;
        other = held;
        if (rbttext_atlas_find_glyph(tight, face, glyph, &held) == RBT_RESULT_OK)
        {
            RBTFUZZ_CHECK(rbttext_atlas_find_glyph(loose, face, glyph, &other) == RBT_RESULT_OK);
            RBTFUZZ_CHECK(same_place(held, other));
            if (held.width && held.height)
            {
                const void *a = nullptr;
                const void *b = nullptr;
                RBTFUZZ_CHECK(rbttext_atlas_get_page(tight, held.page, &a) == RBT_RESULT_OK);
                RBTFUZZ_CHECK(rbttext_atlas_get_page(loose, other.page, &b) == RBT_RESULT_OK);
                for (uint32_t row = 0; a && b && row < held.height; row++)
                {
                    const size_t at = ((size_t)(held.y + row) * PAGE + held.x) * 4;
                    RBTFUZZ_CHECK(memcmp((const uint8_t *)a + at, (const uint8_t *)b + at, (size_t)held.width * 4) == 0);
                }
            }
        }
        // Alone: at the tight cap, the loose result or a refusal naming it.
        RBTTEXT_GLYPH_IMAGE size_image;
        RBT_RESULT sized = generate_at(face, glyph, LOOSE_EDGES, nullptr, &size_image, &error);
        if (sized != RBT_RESULT_OK || size_image.width > PAGE || size_image.height > PAGE)
            continue;
        RBTTEXT_GLYPH_IMAGE loose_image, tight_image;
        RBT_RESULT loose_result = generate_at(face, glyph, LOOSE_EDGES, &loose_pixels, &loose_image, &error);
        RBT_RESULT tight_result = generate_at(face, glyph, TIGHT_EDGES, &tight_pixels, &tight_image, &error);
        RBTFUZZ_CHECK(message_is_terminated(error));
        RBTFUZZ_CHECK(tight_result == loose_result || refused_for_edges(tight_result, error));
        if (tight_result == RBT_RESULT_OK && loose_result == RBT_RESULT_OK)
        {
            RBTFUZZ_CHECK(same_image(tight_image, loose_image));
            RBTFUZZ_CHECK(tight_pixels == loose_pixels);
        }
    }
    rbttext_atlas_destroy(loose);
    rbttext_atlas_destroy(tight);
    rbttext_layout_destroy(layout);
    rbttext_chain_destroy(chain);
    rbttext_face_destroy(face);
}

void fuzz_hershey(const uint8_t *data, size_t size)
{
    RBTTEXT_HERSHEY_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_HERSHEY_FACE_DESC;
    desc.data = data;
    desc.data_size = size;
    desc.first_codepoint = 0x20;
    desc.units_per_em = 32.0f;
    desc.baseline = 9.0f;
    desc.metrics.ascender = 0.75f;
    desc.metrics.descender = -0.25f;
    rbttext_face face = (rbttext_face)&desc; // must be overwritten
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create_hershey(&desc, &face, &error);
    RBTFUZZ_CHECK(message_is_terminated(error));
    if (result != RBT_RESULT_OK)
    {
        RBTFUZZ_CHECK(face == nullptr);
        return;
    }
    rbttext_chain chain = nullptr;
    rbttext_layout layout = lay_out(face, &chain);
    uint32_t count = 0;
    if (rbttext_layout_get_strokes(layout, nullptr, 0, &count) == RBT_RESULT_OK && count < (1u << 20))
    {
        std::vector<RBTTEXT_SEGMENT> segments(count ? count : 1);
        uint32_t filled = 0;
        RBTFUZZ_CHECK(rbttext_layout_get_strokes(layout, count ? segments.data() : nullptr, count, &filled) ==
                       RBT_RESULT_OK);
        RBTFUZZ_CHECK(filled == count);
    }
    rbttext_layout_destroy(layout);
    rbttext_chain_destroy(chain);
    rbttext_face_destroy(face);
}

// A stroke face that opened: laid out, and its strokes taken.
void lay_out_strokes(rbttext_face face)
{
    rbttext_chain chain = nullptr;
    rbttext_layout layout = lay_out(face, &chain);
    uint32_t count = 0;
    if (rbttext_layout_get_strokes(layout, nullptr, 0, &count) == RBT_RESULT_OK && count < (1u << 20))
    {
        std::vector<RBTTEXT_SEGMENT> segments(count ? count : 1);
        uint32_t filled = 0;
        RBTFUZZ_CHECK(rbttext_layout_get_strokes(layout, count ? segments.data() : nullptr, count, &filled) ==
                       RBT_RESULT_OK);
        RBTFUZZ_CHECK(filled == count);
    }
    rbttext_layout_destroy(layout);
    rbttext_chain_destroy(chain);
    rbttext_face_destroy(face);
}

void fuzz_lff(const uint8_t *data, size_t size, const lff_caps &caps)
{
    RBTTEXT_LFF_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_LFF_FACE_DESC;
    desc.data = data;
    desc.data_size = size;
    desc.units_per_em = 9.0f;
    desc.arc_tolerance = 0.01f;
    desc.metrics.ascender = 1.0f;
    desc.metrics.descender = -0.25f;
    desc.max_data_size = caps.max_data_size;
    desc.max_glyphs = caps.max_glyphs;
    desc.max_points = caps.max_points;
    rbttext_face face = (rbttext_face)&desc; // must be overwritten
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create_lff(&desc, &face, &error);
    RBTFUZZ_CHECK(result != RBT_RESULT_INVALID_ARGUMENT);
    RBTFUZZ_CHECK(message_is_terminated(error));
    if (result != RBT_RESULT_OK)
    {
        RBTFUZZ_CHECK(face == nullptr);
        return;
    }
    // Within its caps: the file's glyphs, .notdef and perhaps a space; its
    // points, each glyph's strokes summed.
    const RBTTEXT_FACE_METRICS metrics = metrics_of(face);
    RBTFUZZ_CHECK((uint64_t)metrics.glyph_count <= (uint64_t)caps.max_glyphs + 2);
    uint64_t points = 0;
    for (uint32_t g = 0; g < metrics.glyph_count; g++)
    {
        const RbtVec2 *p = nullptr;
        const RBTTEXT_STROKE_POLYLINE *l = nullptr;
        uint32_t point_count = 0, polyline_count = 0;
        if (rbttext_face_get_glyph_strokes(face, g, &p, &point_count, &l, &polyline_count) == RBT_RESULT_OK)
            points += point_count;
    }
    RBTFUZZ_CHECK(points <= caps.max_points);
    if (caps.max_glyphs != LOOSE_LFF.max_glyphs || caps.max_points != LOOSE_LFF.max_points)
    {
        desc.max_glyphs = LOOSE_LFF.max_glyphs;
        desc.max_points = LOOSE_LFF.max_points;
        rbttext_face again = nullptr;
        RBTFUZZ_CHECK(rbttext_face_create_lff(&desc, &again, nullptr) == RBT_RESULT_OK);
        if (again)
        {
            const RBTTEXT_FACE_METRICS other = metrics_of(again);
            RBTFUZZ_CHECK(memcmp(&metrics, &other, sizeof(metrics)) == 0);
            rbttext_face_destroy(again);
        }
    }
    lay_out_strokes(face);
}

// A stroke face's points, every glyph's summed.
uint64_t stroke_points(rbttext_face face, uint32_t glyph_count)
{
    uint64_t points = 0;
    for (uint32_t g = 0; g < glyph_count; g++)
    {
        const RbtVec2 *p = nullptr;
        const RBTTEXT_STROKE_POLYLINE *l = nullptr;
        uint32_t point_count = 0, polyline_count = 0;
        if (rbttext_face_get_glyph_strokes(face, g, &p, &point_count, &l, &polyline_count) == RBT_RESULT_OK)
            points += point_count;
    }
    return points;
}

// Two stroke faces' glyphs alike: each glyph's points and polylines.
bool same_strokes(rbttext_face a, rbttext_face b, uint32_t glyph_count)
{
    for (uint32_t g = 0; g < glyph_count; g++)
    {
        const RbtVec2 *pa = nullptr, *pb = nullptr;
        const RBTTEXT_STROKE_POLYLINE *la = nullptr, *lb = nullptr;
        uint32_t pca = 0, pcb = 0, lca = 0, lcb = 0;
        const RBT_RESULT ra = rbttext_face_get_glyph_strokes(a, g, &pa, &pca, &la, &lca);
        const RBT_RESULT rb = rbttext_face_get_glyph_strokes(b, g, &pb, &pcb, &lb, &lcb);
        if (ra != rb || pca != pcb || lca != lcb)
            return false;
        if (pca && memcmp(pa, pb, pca * sizeof(RbtVec2)) != 0)
            return false;
        if (lca && memcmp(la, lb, lca * sizeof(RBTTEXT_STROKE_POLYLINE)) != 0)
            return false;
    }
    return true;
}

void fuzz_shx(const uint8_t *data, size_t size, const shx_caps &caps)
{
    static const uint32_t high[1] = {0xE9};
    RBTTEXT_SHX_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_SHX_FACE_DESC;
    desc.data = data;
    desc.data_size = size;
    desc.high_codepoints = high;
    desc.high_codepoint_count = 1;
    desc.arc_tolerance = 0.01f;
    desc.max_data_size = caps.max_data_size;
    desc.max_glyphs = caps.max_glyphs;
    desc.max_points = caps.max_points;
    desc.max_steps = caps.max_steps;
    rbttext_face face = (rbttext_face)&desc; // must be overwritten
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create_shx(&desc, &face, &error);
    RBTFUZZ_CHECK(result != RBT_RESULT_INVALID_ARGUMENT);
    RBTFUZZ_CHECK(message_is_terminated(error));
    if (result != RBT_RESULT_OK)
    {
        RBTFUZZ_CHECK(face == nullptr);
        return;
    }
    // Within its caps: the file's glyphs and .notdef; its points.
    const RBTTEXT_FACE_METRICS metrics = metrics_of(face);
    RBTFUZZ_CHECK((uint64_t)metrics.glyph_count <= (uint64_t)caps.max_glyphs + 1);
    RBTFUZZ_CHECK(stroke_points(face, metrics.glyph_count) <= caps.max_points);
    if (caps.max_glyphs != LOOSE_SHX.max_glyphs || caps.max_points != LOOSE_SHX.max_points ||
        caps.max_steps != LOOSE_SHX.max_steps)
    {
        desc.max_glyphs = LOOSE_SHX.max_glyphs;
        desc.max_points = LOOSE_SHX.max_points;
        desc.max_steps = LOOSE_SHX.max_steps;
        rbttext_face again = nullptr;
        RBTFUZZ_CHECK(rbttext_face_create_shx(&desc, &again, nullptr) == RBT_RESULT_OK);
        if (again)
        {
            const RBTTEXT_FACE_METRICS other = metrics_of(again);
            RBTFUZZ_CHECK(memcmp(&metrics, &other, sizeof(metrics)) == 0);
            RBTFUZZ_CHECK(same_strokes(face, again, metrics.glyph_count));
            rbttext_face_destroy(again);
        }
    }
    lay_out_strokes(face);
}

void fuzz_variable(const uint8_t *data, size_t size)
{
    RBTTEXT_FACE_DESC desc = face_desc(data, size, LOOSE);
    rbttext_face face = nullptr;
    RBT_RESULT result = rbttext_face_create(&desc, &face, nullptr);
    RBTFUZZ_CHECK(result != RBT_RESULT_INVALID_ARGUMENT);
    if (result != RBT_RESULT_OK)
        return;
    const uint32_t count = rbttext_face_get_axis_count(face);
    // No two axes of a face have one tag: such a font is refused.
    std::vector<uint32_t> tags;
    for (uint32_t i = 0; i < count; i++)
    {
        RBTTEXT_AXIS axis;
        RBTFUZZ_CHECK(rbttext_face_get_axis(face, i, &axis) == RBT_RESULT_OK);
        tags.push_back(axis.tag);
    }
    std::sort(tags.begin(), tags.end());
    RBTFUZZ_CHECK(std::adjacent_find(tags.begin(), tags.end()) == tags.end());
    std::vector<RBTTEXT_VARIATION> variations;
    for (uint32_t i = 0; i < count && i < 64; i++)
    {
        RBTTEXT_AXIS axis;
        RBTFUZZ_CHECK(rbttext_face_get_axis(face, i, &axis) == RBT_RESULT_OK);
        RBTFUZZ_CHECK(!(axis.min_value > axis.max_value));
        if (axis.max_value == axis.max_value)
            variations.push_back({axis.tag, axis.max_value});
    }
    rbttext_face_destroy(face);
    if (variations.empty())
        return;
    desc.variations = variations.data();
    desc.variation_count = (uint32_t)variations.size();
    face = nullptr;
    RBTTEXT_ERROR error;
    result = rbttext_face_create(&desc, &face, &error);
    RBTFUZZ_CHECK(result != RBT_RESULT_INVALID_ARGUMENT);
    if (result != RBT_RESULT_OK)
    {
        RBTFUZZ_CHECK(face == nullptr);
        RBTFUZZ_CHECK(message_is_terminated(error));
        return;
    }
    rbttext_chain chain = nullptr;
    rbttext_layout layout = lay_out(face, &chain);
    rbttext_layout_destroy(layout);
    rbttext_chain_destroy(chain);
    rbttext_face_destroy(face);
}

void fuzz_atlas(const uint8_t *data, size_t size)
{
    if (size < 4)
        return;
    const uint32_t font_size = (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) |
                               ((uint32_t)data[3] << 24);
    if (font_size == 0 || font_size > size - 4)
        return;
    RBTTEXT_FACE_DESC desc = face_desc(data + 4, font_size, LOOSE);
    rbttext_face face = nullptr;
    RBT_RESULT created = rbttext_face_create(&desc, &face, nullptr);
    RBTFUZZ_CHECK(created != RBT_RESULT_INVALID_ARGUMENT);
    if (created != RBT_RESULT_OK)
        return;
    const size_t atlas_size = size - 4 - font_size;
    if (atlas_size > 0)
    {
        RBTTEXT_ATLAS_DESC settings = atlas_settings(32.0f, 4.0f, LOOSE_EDGES);
        RBTTEXT_ATLAS_LOAD_DESC load;
        memset(&load, 0, sizeof(load));
        load.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_LOAD_DESC;
        load.atlas = &settings;
        load.data = data + 4 + font_size;
        load.data_size = atlas_size;
        load.faces = &face;
        load.face_count = 1;
        rbttext_atlas atlas = (rbttext_atlas)&load; // must be overwritten
        RBTTEXT_ERROR error;
        RBT_RESULT result = rbttext_atlas_load(&load, &atlas, &error);
        RBTFUZZ_CHECK(message_is_terminated(error));
        if (result == RBT_RESULT_OK)
        {
            RBTTEXT_ATLAS_INFO info;
            memset(&info, 0, sizeof(info));
            info.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_INFO;
            RBTFUZZ_CHECK(rbttext_atlas_get_info(atlas, &info) == RBT_RESULT_OK);
            RBTFUZZ_CHECK(info.page_count <= MAX_PAGES);
            RBTFUZZ_CHECK(info.dirty_rect_count == info.page_count);
            rbttext_atlas_destroy(atlas);
        }
        else
            RBTFUZZ_CHECK(atlas == nullptr);
    }
    rbttext_face_destroy(face);
}

// Selector 18: a face's subset of the ids the input names.
void fuzz_subset(const uint8_t *data, size_t size)
{
    const uint32_t n = data[0];
    if (n < 1 || n > SUBSET_MAX_IDS || size < 1 + 2 * (size_t)n)
        return;
    uint32_t ids[SUBSET_MAX_IDS];
    uint32_t highest = 0;
    for (uint32_t i = 0; i < n; i++)
    {
        ids[i] = data[1 + 2 * i] | ((uint32_t)data[2 + 2 * i] << 8);
        highest = std::max(highest, ids[i]);
    }
    const uint8_t *font = data + 1 + 2 * n;
    const size_t font_size = size - 1 - 2 * n;
    RBTTEXT_FACE_DESC desc = face_desc(font, font_size, LOOSE);
    rbttext_face face = nullptr;
    if (rbttext_face_create(&desc, &face, nullptr) != RBT_RESULT_OK)
        return;
    const uint32_t glyph_count = metrics_of(face).glyph_count;
    uint64_t subset_size = 0xA5A5A5A5A5A5A5A5ull;
    RBTTEXT_ERROR error;
    const RBT_RESULT result = rbttext_face_write_subset(face, ids, n, SUBSET_CAP, nullptr, 0, &subset_size, &error);
    RBTFUZZ_CHECK(result != RBT_RESULT_INVALID_ARGUMENT);
    RBTFUZZ_CHECK(result != RBT_RESULT_NOT_IMPLEMENTED);
    RBTFUZZ_CHECK(message_is_terminated(error));
    if (result != RBT_RESULT_OK)
    {
        RBTFUZZ_CHECK(subset_size == 0 || (result == RBT_RESULT_LIMIT && subset_size == UINT64_MAX));
        RBTFUZZ_CHECK(result != RBT_RESULT_NOT_FOUND || highest >= glyph_count);
        rbttext_face_destroy(face);
        return;
    }
    RBTFUZZ_CHECK(highest < glyph_count);
    RBTFUZZ_CHECK(subset_size > 0 && subset_size <= SUBSET_CAP);
    std::vector<uint8_t> out((size_t)subset_size + 1, 0xA5);
    uint64_t written = 0;
    // One byte short: refused with the size, nothing written.
    RBTFUZZ_CHECK(rbttext_face_write_subset(face, ids, n, SUBSET_CAP, out.data(), subset_size - 1, &written,
                                            nullptr) == RBT_RESULT_LIMIT);
    RBTFUZZ_CHECK(written == subset_size);
    RBTFUZZ_CHECK(std::all_of(out.begin(), out.end(), [](uint8_t b) { return b == 0xA5; }));
    const RBT_RESULT wrote = rbttext_face_write_subset(face, ids, n, SUBSET_CAP, out.data(), subset_size, &written,
                                                       nullptr);
    RBTFUZZ_CHECK(wrote == RBT_RESULT_OK && written == subset_size);
    RBTFUZZ_CHECK(out[(size_t)subset_size] == 0xA5);
    if (wrote != RBT_RESULT_OK)
    {
        rbttext_face_destroy(face);
        return;
    }
    out.resize((size_t)subset_size);
    // A second run, the same bytes.
    std::vector<uint8_t> again((size_t)subset_size);
    RBTFUZZ_CHECK(rbttext_face_write_subset(face, ids, n, SUBSET_CAP, again.data(), subset_size, &written,
                                            nullptr) == RBT_RESULT_OK);
    RBTFUZZ_CHECK(again == out);
    // The named glyphs' outlines, held against the subset's below. Not a
    // variable face's: its instance's points are rounded to integers, so a
    // contour's closing line may come or go.
    std::vector<outline> outlines;
    if (rbttext_face_get_axis_count(face) == 0)
    {
        for (uint32_t i = 0; i < n; i++)
            outlines.push_back(take_outline(face, ids[i], LOOSE_SEGMENTS));
    }
    // A cap one byte under it: refused, and for a CFF face by the estimate
    // made before HarfBuzz runs, which is never below the output.
    if (subset_size > 1)
    {
        RBTFUZZ_CHECK(rbttext_face_write_subset(face, ids, n, subset_size - 1, nullptr, 0, &written, &error) ==
                      RBT_RESULT_LIMIT);
        RBTFUZZ_CHECK(written == UINT64_MAX);
        SfntBytes cff;
        if (sfnt_table(SfntBytes{out.data(), out.size()}, "CFF ", &cff))
            RBTFUZZ_CHECK(strstr(error.message, "bound") != nullptr);
    }
    rbttext_face_destroy(face);
    // The output: only the list's tags, every composite's ids below its count.
    static const char *const LIST[9] = {"head", "hhea", "hmtx", "maxp", "loca", "glyf", "CFF ", "post", "OS/2"};
    const SfntBytes sfnt = {out.data(), out.size()};
    const uint32_t tables = sfnt_table_count(sfnt);
    RBTFUZZ_CHECK(tables > 0);
    for (uint32_t i = 0; i < tables; i++)
    {
        uint32_t tag = 0, offset = 0, length = 0;
        RBTFUZZ_CHECK(sfnt_table_at(sfnt, i, &tag, &offset, &length));
        bool listed = false;
        for (const char *t : LIST)
            listed = listed || tag == sfnt_tag(t);
        RBTFUZZ_CHECK(listed);
    }
    const uint32_t out_count = sfnt_glyph_count(sfnt);
    RBTFUZZ_CHECK(out_count > highest && out_count <= glyph_count);
    SfntBytes glyf;
    if (sfnt_table(sfnt, "glyf", &glyf))
    {
        for (uint32_t g = 0; g < out_count; g++)
        {
            SfntBytes bytes;
            SfntGlyphInfo info;
            RBTFUZZ_CHECK(sfnt_glyph(sfnt, g, &bytes));
            // Read whole, but a composite whose last record says another
            // follows where the source ends: copied as it is, and drawn so.
            RBTFUZZ_CHECK(sfnt_glyph_info(bytes, &info) || (info.contours < 0 && info.component_count > 0));
            for (uint32_t c = 0; c < info.component_count && c < 64; c++)
                RBTFUZZ_CHECK(info.components[c] < out_count);
        }
    }
    RBTTEXT_FACE_DESC reopen = face_desc(out.data(), out.size(), LOOSE);
    rbttext_face reopened = nullptr;
    RBTFUZZ_CHECK(rbttext_face_create(&reopen, &reopened, nullptr) == RBT_RESULT_OK);
    if (reopened)
        RBTFUZZ_CHECK(metrics_of(reopened).glyph_count == out_count);
    for (size_t i = 0; reopened && i < outlines.size(); i++)
    {
        const outline &from = outlines[i];
        if (from.result != RBT_RESULT_OK)
            continue;
        const outline to = take_outline(reopened, ids[i], LOOSE_SEGMENTS);
        RBTFUZZ_CHECK(to.result == RBT_RESULT_OK && to.count == from.count);
        for (uint32_t s = 0; s < from.count && s < to.count; s++)
            RBTFUZZ_CHECK(to.segments[s].kind == from.segments[s].kind);
    }
    rbttext_face_destroy(reopened);
}
} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 2)
        return 0;
    outline_caps caps = LOOSE;
    lff_caps tight_lff = LOOSE_LFF;
    shx_caps tight_shx = LOOSE_SHX;
    switch (data[0])
    {
    case 0:
        fuzz_font(data + 1, size - 1, LOOSE, true);
        break;
    case 1:
        fuzz_hershey(data + 1, size - 1);
        break;
    case 2:
        fuzz_atlas(data + 1, size - 1);
        break;
    case 3:
        fuzz_lff(data + 1, size - 1, LOOSE_LFF);
        break;
    case 4:
        fuzz_shx(data + 1, size - 1, LOOSE_SHX);
        break;
    case 5:
        fuzz_variable(data + 1, size - 1);
        break;
    case 6:
        caps.max_faces = 1;
        fuzz_font(data + 1, size - 1, caps, false);
        break;
    case 7:
        caps.max_tables = 11;
        fuzz_font(data + 1, size - 1, caps, false);
        break;
    case 8:
        caps.max_glyphs = 8;
        fuzz_font(data + 1, size - 1, caps, false);
        break;
    case 9:
        caps.max_axes = 1;
        fuzz_font(data + 1, size - 1, caps, false);
        break;
    case 10:
        tight_lff.max_points = 8;
        fuzz_lff(data + 1, size - 1, tight_lff);
        break;
    case 11:
        tight_lff.max_glyphs = 2;
        fuzz_lff(data + 1, size - 1, tight_lff);
        break;
    case 12:
        caps.collection_index = 1;
        fuzz_font(data + 1, size - 1, caps, false);
        break;
    case 13:
        tight_shx.max_glyphs = 4;
        fuzz_shx(data + 1, size - 1, tight_shx);
        break;
    case 14:
        tight_shx.max_points = 43;
        fuzz_shx(data + 1, size - 1, tight_shx);
        break;
    case 15:
        tight_shx.max_steps = 16;
        fuzz_shx(data + 1, size - 1, tight_shx);
        break;
    case 16:
        fuzz_edges(data + 1, size - 1);
        break;
    case 17:
        fuzz_outline_cap(data + 1, size - 1);
        break;
    case 18:
        fuzz_subset(data + 1, size - 1);
        break;
    default:
        break;
    }
    return 0;
}
