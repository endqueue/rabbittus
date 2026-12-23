#include "rbttext_internal.hpp"
#include <hb-subset.h>
#include <string.h>

// A subset of an outline face, rebuilt as a new font (rbttext_face_write_subset(),
// card A112; the approved draft, drafts/built/rbttext_face_subset_draft.h,
// "Inside", whose steps the comments below name). HarfBuzz's subsetter writes
// the font; the call reads the face's bytes itself around it: the table
// directory, OS/2, the glyf composites, the CFF table's INDEXes, and the
// output's directory. Every read is checked against the bytes it reads and
// allocates nothing (hb_face_reference_table() would allocate a blob, so the
// face's own blob is read in place); every number is big-endian, as the
// format is (OpenType 1.9.1).
//
// Allocates nothing of Rabbittus Text's: the closure's sets and stack are on
// the call's stack (16.5 KiB), and every HarfBuzz object the call makes is
// released on every path before it returns.

namespace
{
// The bytes of one table, or none.
struct table_bytes
{
    const uint8_t *data;
    uint64_t size;
    bool present;
};

// The tables the call reads of the face's directory.
struct face_tables
{
    table_bytes head, hhea, maxp, os2, post, loca, glyf, cff;
    bool cff2;
    bool varc;
};

// A set of glyph ids, one bit each: an sfnt's ids are 16-bit (maxp's
// numGlyphs), so 65,536 bits hold any face's (8 KiB).
struct glyph_bits
{
    uint64_t words[65536 / 64];
};

// One composite the closure is inside: the next record's offset in glyf, and
// its glyph's end.
struct closure_frame
{
    uint64_t next;
    uint64_t end;
};

// The result of the glyf closure.
struct closure_result
{
    RBT_RESULT result;
    bool notdef_reached; // a kept composite names glyph 0
};
} // namespace

// The tables a subset keeps (the draft's list, T5); every other source tag
// goes in the drop set, `post` too, which the call writes itself.
static const hb_tag_t KEPT_TABLES[8] = {
    HB_TAG('h', 'e', 'a', 'd'), HB_TAG('h', 'h', 'e', 'a'), HB_TAG('h', 'm', 't', 'x'), HB_TAG('m', 'a', 'x', 'p'),
    HB_TAG('l', 'o', 'c', 'a'), HB_TAG('g', 'l', 'y', 'f'), HB_TAG('C', 'F', 'F', ' '), HB_TAG('O', 'S', '/', '2'),
};
static const hb_tag_t POST_TAG = HB_TAG('p', 'o', 's', 't');

// The sfnt's layout: a collection's header and a directory's header and
// record (OpenType 1.9.1, "Font file"); a collection's offsets follow its
// 12-byte header in both versions, as HarfBuzz 14.6.0 reads them with
// HB_NO_BEYOND_64K (rbttext.cpp's pre-read says why that holds).
static const uint32_t SFNT_COLLECTION_TAG = 0x74746366u; // 'ttcf'
static const uint64_t COLLECTION_HEADER_BYTES = 12;
static const uint64_t DIRECTORY_HEADER_BYTES = 12;
static const uint64_t TABLE_RECORD_BYTES = 16;

// OS/2's length by version (OpenType 1.9.1, "OS/2"): version 0 is 78 bytes,
// 1 is 86, 2 to 4 are 96 and 5 is 100; a later version is at least 5's.
static const uint64_t OS2_V0_BYTES = 78;
static const uint64_t OS2_V1_BYTES = 86;
static const uint64_t OS2_V2_BYTES = 96;
static const uint64_t OS2_V5_BYTES = 100;
static const uint64_t OS2_FS_TYPE_AT = 8;
// fsType's bits (OpenType 1.9.1, "OS/2", fsType): restricted licence,
// preview and print, editable, no subsetting, bitmap embedding only.
static const uint32_t FS_RESTRICTED = 0x0002;
static const uint32_t FS_PREVIEW_AND_PRINT = 0x0004;
static const uint32_t FS_EDITABLE = 0x0008;
static const uint32_t FS_NO_SUBSETTING = 0x0100;
static const uint32_t FS_BITMAP_ONLY = 0x0200;

// head as HarfBuzz sanitizes it (hb-ot-head-table.hh): at least 54 bytes,
// major version 1 and its magic number, else read as zeros; loca's format
// and glyf's data format the int16s at 50 and 52.
static const uint64_t HEAD_MIN_BYTES = 54;
static const uint32_t HEAD_MAGIC = 0x5F0F3CF5u;
static const uint64_t HEAD_MAGIC_AT = 12;
static const uint64_t HEAD_LOCA_FORMAT_AT = 50;
static const uint64_t HEAD_GLYF_FORMAT_AT = 52;

// A glyf glyph's header (numberOfContours and its bounds), and a component
// record's flags as HarfBuzz's composite iterator reads them
// (OT/glyf/CompositeGlyph.hh: get_size(), composite_iter_tmpl): flags and
// glyph id, two arguments of 1 or 2 bytes, then one of a scale, an x and y
// scale or a 2 x 2, in that order of precedence.
static const uint64_t GLYPH_HEADER_BYTES = 10;
static const uint64_t COMPONENT_MIN_BYTES = 4;
static const uint32_t ARG_1_AND_2_ARE_WORDS = 0x0001;
static const uint32_t WE_HAVE_A_SCALE = 0x0008;
static const uint32_t MORE_COMPONENTS = 0x0020;
static const uint32_t WE_HAVE_AN_X_AND_Y_SCALE = 0x0040;
static const uint32_t WE_HAVE_A_TWO_BY_TWO = 0x0080;
// HarfBuzz's nesting limit (HB_MAX_NESTING_LEVEL): a glyph reached through
// more composites than this is refused. The stack holds one frame a level,
// the named glyph's included.
static const uint32_t MAX_NESTING = 64;

// The CFF bound's parts (the draft, "What HarfBuzz spends first"): 16 bytes
// an id up to the highest kept (its offset, hmtx, charset, FDSelect and, for
// a gap, endchar) and 16 a kept glyph beside its charstring, and a fixed part
// for the directory, its padding and the CFF's own structure beside what the
// source's holds.
static const uint64_t BOUND_PER_ID = 16;
static const uint64_t BOUND_PER_GLYPH = 16;
static const uint64_t BOUND_FIXED = 1024;
static const uint64_t POST_BYTES = 32;
// An Encoding's most: 256 codes, then 255 supplements of 3 bytes, each with
// its format and count (Adobe TN 5176, "Encodings").
static const uint64_t BOUND_ENCODING = 1024;
// A DICT's shortest operator with an offset, 2 bytes, is written as 6 (a
// Font DICT's Private, 3, as 11), so a DICT grows to 4 times its size at most.
static const uint64_t BOUND_DICT_GROWTH = 4;
// CFF's DICT operators the bound reads (TN 5176, tables 9 and 10; 12 n as
// 1200 + n), and the predefined charset whose glyphs' ids are their SIDs.
static const uint32_t CFF_OP_CHARSET = 15;
static const uint32_t CFF_OP_CHARSTRINGS = 17;
static const uint32_t CFF_OP_PRIVATE = 18;
static const uint32_t CFF_OP_ROS = 1230;
static const uint32_t CFF_OP_FDARRAY = 1236;
static const uint64_t CFF_CHARSET_ISO_ADOBE = 0;
static const uint64_t CFF_CHARSET_LAST_PREDEFINED = 2;
// StandardEncoding's glyphs, the only ones a seac names, are SIDs 1 to 149
// (TN 5176, appendix B).
static const uint32_t CFF_LAST_STANDARD_SID = 149;

// The axes read at once on the stack when pinning a variable face.
static const unsigned int AXIS_CHUNK = 16;

static uint32_t be16(const uint8_t *data, uint64_t at)
{
    return ((uint32_t)data[at] << 8) | (uint32_t)data[at + 1];
}

static uint32_t be32(const uint8_t *data, uint64_t at)
{
    return ((uint32_t)data[at] << 24) | ((uint32_t)data[at + 1] << 16) | ((uint32_t)data[at + 2] << 8) |
           (uint32_t)data[at + 3];
}

static bool has_bit(const glyph_bits &bits, uint32_t id)
{
    return (bits.words[id >> 6] >> (id & 63)) & 1u;
}

static void set_bit(glyph_bits &bits, uint32_t id)
{
    bits.words[id >> 6] |= (uint64_t)1 << (id & 63);
}

static bool is_kept_tag(hb_tag_t tag)
{
    for (uint32_t i = 0; i < 8; i++)
    {
        if (KEPT_TABLES[i] == tag)
            return true;
    }
    return false;
}

// [tag] as a message writes it: its four characters when printable ASCII,
// else 0x%08X.
namespace
{
struct tag_name
{
    char text[16];
};
} // namespace

static tag_name name_of(uint32_t tag)
{
    tag_name out;
    bool printable = true;
    for (int shift = 24; shift >= 0; shift -= 8)
    {
        const uint32_t c = (tag >> shift) & 0xFF;
        printable = printable && c >= 0x20 && c <= 0x7E;
    }
    if (printable)
        snprintf(out.text, sizeof(out.text), "'%c%c%c%c'", (char)(tag >> 24), (char)(tag >> 16), (char)(tag >> 8),
                 (char)tag);
    else
        snprintf(out.text, sizeof(out.text), "0x%08X", (unsigned)tag);
    return out;
}

// The face's table directory's offset in its bytes: a collection's member
// at the face's index, else 0. False if it can't be read (never, for a face
// the pre-read passed).
static bool find_directory(const uint8_t *data, uint64_t size, unsigned int index, uint64_t *out_at)
{
    *out_at = 0;
    if (size < 4)
        return false;
    if (be32(data, 0) != SFNT_COLLECTION_TAG)
        return true;
    if (size < COLLECTION_HEADER_BYTES)
        return false;
    const uint32_t count = be32(data, 8);
    if (index >= count)
        return false;
    const uint64_t entry = COLLECTION_HEADER_BYTES + 4 * (uint64_t)index;
    if (entry + 4 > size)
        return false;
    *out_at = be32(data, entry);
    return true;
}

// The table a directory record names, cut to the bytes there are, as
// HarfBuzz's sub-blob cuts it.
static table_bytes table_of(const uint8_t *data, uint64_t size, uint64_t offset, uint64_t length)
{
    table_bytes out = {nullptr, 0, true};
    if (offset >= size)
        return out;
    out.data = data + offset;
    out.size = length < size - offset ? length : size - offset;
    return out;
}

// Reads the face's directory for the tables the call needs; false if the
// directory can't be read.
static bool read_tables(rbttext_face face, face_tables *out)
{
    memset(out, 0, sizeof(*out));
    unsigned int length = 0;
    const uint8_t *data = (const uint8_t *)hb_blob_get_data(face->blob, &length);
    const uint64_t size = length;
    if (!data)
        return false;
    uint64_t directory = 0;
    if (!find_directory(data, size, hb_face_get_index(face->hb_face), &directory))
        return false;
    if (directory + DIRECTORY_HEADER_BYTES > size)
        return false;
    const uint32_t count = be16(data, directory + 4);
    const uint64_t records = directory + DIRECTORY_HEADER_BYTES;
    if (records + TABLE_RECORD_BYTES * count > size)
        return false;
    for (uint32_t i = 0; i < count; i++)
    {
        const uint64_t record = records + TABLE_RECORD_BYTES * i;
        const uint32_t tag = be32(data, record);
        const table_bytes table = table_of(data, size, be32(data, record + 8), be32(data, record + 12));
        switch (tag)
        {
        case HB_TAG('h', 'e', 'a', 'd'):
            out->head = table;
            break;
        case HB_TAG('h', 'h', 'e', 'a'):
            out->hhea = table;
            break;
        case HB_TAG('m', 'a', 'x', 'p'):
            out->maxp = table;
            break;
        case HB_TAG('O', 'S', '/', '2'):
            out->os2 = table;
            break;
        case HB_TAG('p', 'o', 's', 't'):
            out->post = table;
            break;
        case HB_TAG('l', 'o', 'c', 'a'):
            out->loca = table;
            break;
        case HB_TAG('g', 'l', 'y', 'f'):
            out->glyf = table;
            break;
        case HB_TAG('C', 'F', 'F', ' '):
            out->cff = table;
            break;
        case HB_TAG('C', 'F', 'F', '2'):
            out->cff2 = true;
            break;
        case HB_TAG('V', 'A', 'R', 'C'):
            out->varc = true;
            break;
        default:
            break;
        }
    }
    return true;
}

// OS/2's length by its version.
static uint64_t os2_length_of(uint32_t version)
{
    if (version == 0)
        return OS2_V0_BYTES;
    if (version == 1)
        return OS2_V1_BYTES;
    if (version <= 4)
        return OS2_V2_BYTES;
    return OS2_V5_BYTES;
}

// ---- Step 2a, glyf: the closure ------------------------------------------------

// glyf and loca as HarfBuzz's glyf accelerator reads them (OT/glyf/glyf.hh):
// loca's format from head (a head that fails its sanitize read as zeros),
// glyf unread where head's formats are unknown, the glyph count loca covers
// cut to the face's.
namespace
{
struct glyf_reader
{
    const uint8_t *loca;
    const uint8_t *glyf;
    uint64_t glyf_size;
    uint32_t glyphs; // the ids loca covers, at most the face's count
    bool short_offsets;
};
} // namespace

static glyf_reader make_glyf_reader(const face_tables &tables, uint32_t glyph_count)
{
    glyf_reader out = {};
    int32_t loca_format = 0;
    int32_t glyf_format = 0;
    const table_bytes &head = tables.head;
    if (head.size >= HEAD_MIN_BYTES && be16(head.data, 0) == 1 && be32(head.data, HEAD_MAGIC_AT) == HEAD_MAGIC)
    {
        loca_format = (int16_t)be16(head.data, HEAD_LOCA_FORMAT_AT);
        glyf_format = (int16_t)be16(head.data, HEAD_GLYF_FORMAT_AT);
    }
    if (loca_format > 1 || glyf_format > 1)
        return out; // an unknown format: HarfBuzz reads no glyph of it
    out.short_offsets = loca_format == 0;
    out.loca = tables.loca.data;
    out.glyf = tables.glyf.data;
    out.glyf_size = tables.glyf.size;
    const uint64_t entries = tables.loca.size / (out.short_offsets ? 2 : 4);
    const uint64_t covered = (entries > 1 ? entries : 1) - 1;
    out.glyphs = covered < glyph_count ? (uint32_t)covered : glyph_count;
    return out;
}

// [glyph]'s bytes in glyf, as [start, end): false for an empty glyph (past
// loca, a range backwards or past glyf, or shorter than a glyph's header).
static bool glyph_range(const glyf_reader &reader, uint32_t glyph, uint64_t *out_start, uint64_t *out_end)
{
    if (glyph >= reader.glyphs)
        return false;
    uint64_t start = 0;
    uint64_t end = 0;
    if (reader.short_offsets)
    {
        start = 2 * (uint64_t)be16(reader.loca, 2 * (uint64_t)glyph);
        end = 2 * (uint64_t)be16(reader.loca, 2 * (uint64_t)glyph + 2);
    }
    else
    {
        start = be32(reader.loca, 4 * (uint64_t)glyph);
        end = be32(reader.loca, 4 * (uint64_t)glyph + 4);
    }
    if (start > end || end > reader.glyf_size)
        return false;
    if (end - start < GLYPH_HEADER_BYTES)
        return false;
    *out_start = start;
    *out_end = end;
    return true;
}

// Whether [glyph] is a composite; its first record and end in [frame].
static bool composite_frame(const glyf_reader &reader, uint32_t glyph, closure_frame *frame)
{
    uint64_t start = 0;
    uint64_t end = 0;
    if (!glyph_range(reader, glyph, &start, &end))
        return false;
    if ((int16_t)be16(reader.glyf, start) > -1)
        return false;
    frame->next = start + GLYPH_HEADER_BYTES;
    frame->end = end;
    return true;
}

// The next component of [frame]'s composite, as HarfBuzz's iterator reads
// it: false once a record doesn't fit or the last one is read.
static bool next_component(const glyf_reader &reader, closure_frame *frame, uint32_t *out_glyph)
{
    if (frame->next + COMPONENT_MIN_BYTES > frame->end)
        return false;
    const uint32_t flags = be16(reader.glyf, frame->next);
    uint64_t size = COMPONENT_MIN_BYTES + ((flags & ARG_1_AND_2_ARE_WORDS) ? 4 : 2);
    if (flags & WE_HAVE_A_SCALE)
        size += 2;
    else if (flags & WE_HAVE_AN_X_AND_Y_SCALE)
        size += 4;
    else if (flags & WE_HAVE_A_TWO_BY_TWO)
        size += 8;
    if (frame->next + size > frame->end)
        return false;
    *out_glyph = be16(reader.glyf, frame->next + 2);
    frame->next = (flags & MORE_COMPONENTS) ? frame->next + size : frame->end;
    return true;
}

// Every glyph the named ones' composites reach, recursively, added to
// [kept] (which holds the named ids and 0 already). Roots are taken in
// ascending id order, each read from depth 0, and every other glyph read
// once, at the depth it is first reached, so the depth a glyph is reached
// at depends on the set of ids alone, not on the order they were given in.
static closure_result close_glyf(const glyf_reader &reader, uint32_t glyph_count, const glyph_bits &roots,
                                 glyph_bits &kept, RBTTEXT_ERROR *error)
{
    closure_result out = {RBT_RESULT_OK, false};
    closure_frame stack[MAX_NESTING + 1];
    for (uint32_t root = 0; root < glyph_count; root++)
    {
        if (!has_bit(roots, root))
            continue;
        if (!composite_frame(reader, root, &stack[0]))
            continue;
        uint32_t depth = 1; // frames on the stack: a child is reached at this depth
        while (depth > 0)
        {
            uint32_t child = 0;
            if (!next_component(reader, &stack[depth - 1], &child))
            {
                depth--;
                continue;
            }
            if (child >= glyph_count)
            {
                out.result = rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT,
                                          "a composite names glyph %u, past the face's last glyph (%u)", child,
                                          glyph_count - 1);
                return out;
            }
            if (child == 0)
                out.notdef_reached = true;
            if (has_bit(kept, child))
                continue;
            if (depth > MAX_NESTING)
            {
                out.result = rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT,
                                          "glyph %u's composites nest past 64 levels", root);
                return out;
            }
            set_bit(kept, child);
            if (composite_frame(reader, child, &stack[depth]))
                depth++;
        }
    }
    return out;
}

// ---- Step 2a, CFF: the bound --------------------------------------------------

// A CFF INDEX's size at [at] (Adobe TN 5176, "INDEX Data"); false if it
// runs past [table].
static bool cff_index_size(const table_bytes &table, uint64_t at, uint64_t *out_size)
{
    if (at + 2 > table.size)
        return false;
    const uint32_t count = be16(table.data, at);
    if (count == 0)
    {
        *out_size = 2;
        return true;
    }
    if (at + 3 > table.size)
        return false;
    const uint32_t off_size = table.data[at + 2];
    if (off_size < 1 || off_size > 4)
        return false;
    const uint64_t last_at = at + 3 + (uint64_t)count * off_size;
    if (last_at + off_size > table.size)
        return false;
    uint64_t last = 0;
    for (uint32_t i = 0; i < off_size; i++)
        last = (last << 8) | table.data[last_at + i];
    if (last < 1)
        return false;
    const uint64_t size = 3 + ((uint64_t)count + 1) * off_size + last - 1;
    if (at + size > table.size)
        return false;
    *out_size = size;
    return true;
}

// Object [i] of the INDEX at [at], whose size was read: its start and end,
// empty where its offsets run backwards, and from the byte before the first
// object where its offset is 0 (the format's first is 1), as HarfBuzz reads
// it; false if it has no such object or it runs past the INDEX.
static bool cff_index_item(const table_bytes &table, uint64_t at, uint32_t i, uint64_t *out_start, uint64_t *out_end)
{
    uint64_t size = 0;
    if (!cff_index_size(table, at, &size))
        return false;
    const uint32_t count = be16(table.data, at);
    if (i >= count)
        return false;
    const uint32_t off_size = table.data[at + 2];
    const uint64_t offsets = at + 3 + (uint64_t)i * off_size;
    uint64_t first = 0;
    uint64_t second = 0;
    for (uint32_t b = 0; b < off_size; b++)
    {
        first = (first << 8) | table.data[offsets + b];
        second = (second << 8) | table.data[offsets + off_size + b];
    }
    const uint64_t data = at + 3 + ((uint64_t)count + 1) * off_size - 1;
    if (second < first)
        second = first = 1;
    if (data + second > at + size)
        return false;
    *out_start = data + first;
    *out_end = data + second;
    return true;
}

// An operator's operands in a DICT: its last two, -1 for one that isn't
// there or isn't an integer.
namespace
{
struct cff_operands
{
    bool read; // the whole DICT was read
    bool present;
    int64_t before_last;
    int64_t last;
};
} // namespace

// Operator [wanted]'s operands in the DICT in [start, end) (TN 5176, "DICT
// Data"), its last occurrence's, as HarfBuzz keeps them.
static cff_operands cff_dict_find(const table_bytes &table, uint64_t start, uint64_t end, uint32_t wanted)
{
    cff_operands out = {false, false, -1, -1};
    int64_t before_last = -1;
    int64_t last = -1;
    uint64_t at = start;
    while (at < end)
    {
        const uint32_t b0 = table.data[at];
        if (b0 <= 21)
        {
            uint32_t op = b0;
            at++;
            if (b0 == 12)
            {
                if (at >= end)
                    return out;
                op = 1200 + table.data[at];
                at++;
            }
            if (op == wanted)
            {
                out.present = true;
                out.before_last = before_last;
                out.last = last;
            }
            before_last = last = -1;
            continue;
        }
        int64_t operand = -1;
        if (b0 == 28)
        {
            if (at + 3 > end)
                return out;
            operand = (int16_t)be16(table.data, at + 1);
            at += 3;
        }
        else if (b0 == 29)
        {
            if (at + 5 > end)
                return out;
            operand = (int32_t)be32(table.data, at + 1);
            at += 5;
        }
        else if (b0 == 30)
        {
            // A real: nibbles to the one that ends it, 0xF; never an offset.
            at++;
            bool ended = false;
            while (at < end && !ended)
            {
                const uint32_t b = table.data[at++];
                ended = (b & 0x0F) == 0x0F || (b >> 4) == 0x0F;
            }
            if (!ended)
                return out;
        }
        else if (b0 >= 32 && b0 <= 246)
        {
            operand = (int64_t)b0 - 139;
            at++;
        }
        else if (b0 >= 247 && b0 <= 250)
        {
            if (at + 2 > end)
                return out;
            operand = ((int64_t)b0 - 247) * 256 + table.data[at + 1] + 108;
            at += 2;
        }
        else if (b0 >= 251 && b0 <= 254)
        {
            if (at + 2 > end)
                return out;
            operand = -((int64_t)b0 - 251) * 256 - table.data[at + 1] - 108;
            at += 2;
        }
        else
        {
            return out; // 22 to 27, 31, 255: reserved
        }
        before_last = last;
        last = operand;
    }
    out.read = true;
    return out;
}

// What the bound reads of the CFF table.
namespace
{
struct cff_facts
{
    uint64_t fixed;            // the bytes a subset writes beside its charstrings and each id's
    uint32_t highest_standard; // the highest id a seac can name, 0 where none can
};
} // namespace

// The highest glyph whose SID StandardEncoding holds, by the charset at
// [at]: the last glyph where the charset runs past the table.
static uint32_t cff_highest_standard(const table_bytes &cff, uint64_t at, uint32_t glyph_count)
{
    if (at == CFF_CHARSET_ISO_ADOBE)
        return glyph_count - 1 < CFF_LAST_STANDARD_SID ? glyph_count - 1 : CFF_LAST_STANDARD_SID;
    if (at <= CFF_CHARSET_LAST_PREDEFINED)
        return 0; // Expert and ExpertSubset, where HarfBuzz finds no seac's glyph
    if (at >= cff.size)
        return glyph_count - 1;
    const uint32_t format = cff.data[at];
    const uint64_t record = format == 0 ? 2 : format == 1 ? 3 : 4;
    uint32_t highest = 0;
    uint64_t next = at + 1;
    for (uint32_t glyph = 1; glyph < glyph_count;)
    {
        if (next + record > cff.size)
            return glyph_count - 1;
        const uint32_t sid = be16(cff.data, next);
        const uint32_t left = format == 0 ? 0 : format == 1 ? cff.data[next + 2] : be16(cff.data, next + 2);
        if (sid <= CFF_LAST_STANDARD_SID)
        {
            const uint32_t standard = CFF_LAST_STANDARD_SID - sid;
            highest = glyph + (left < standard ? left : standard);
        }
        glyph += left + 1;
        next += record;
    }
    return highest < glyph_count ? highest : glyph_count - 1;
}

// The size of the Private DICT that [dict]'s operator names, 0 where it
// names none.
static uint64_t cff_private_size(const table_bytes &cff, uint64_t start, uint64_t end)
{
    const cff_operands found = cff_dict_find(cff, start, end, CFF_OP_PRIVATE);
    if (found.before_last < 0)
        return 0;
    return (uint64_t)found.before_last < cff.size ? (uint64_t)found.before_last : cff.size;
}

// Reads [cff] for the bound; false if a part HarfBuzz also needs can't be read. Each
// part is summed by itself, never as the table's size less others: a font's
// INDEXes and DICTs may share bytes, which a subset writes apart.
static bool read_cff(const table_bytes &cff, uint32_t glyph_count, cff_facts *out)
{
    if (cff.size < 4)
        return false;
    uint64_t at = cff.data[2]; // hdrSize
    out->fixed = at;
    uint64_t size = 0;
    if (!cff_index_size(cff, at, &size)) // Name INDEX
        return false;
    out->fixed += size;
    at += size;
    uint64_t top_start = 0;
    uint64_t top_end = 0;
    if (!cff_index_item(cff, at, 0, &top_start, &top_end)) // Top DICT INDEX
        return false;
    if (!cff_index_size(cff, at, &size))
        return false;
    out->fixed += BOUND_DICT_GROWTH * size;
    at += size;
    if (!cff_index_size(cff, at, &size)) // String INDEX: each string apart, as two may share bytes
        return false;
    const uint32_t strings = be16(cff.data, at);
    out->fixed += 7 + 4 * (uint64_t)strings; // its count, offSize and offsets
    for (uint32_t i = 0; i < strings; i++)
    {
        uint64_t start = 0;
        uint64_t end = 0;
        if (cff_index_item(cff, at, i, &start, &end))
            out->fixed += end - start;
    }
    const cff_operands charstrings = cff_dict_find(cff, top_start, top_end, CFF_OP_CHARSTRINGS);
    if (!charstrings.read)
        return false;
    if (charstrings.last < 0)
        return false;
    if (!cff_dict_find(cff, top_start, top_end, CFF_OP_ROS).present)
    {
        out->fixed += BOUND_ENCODING + cff_private_size(cff, top_start, top_end);
        const cff_operands charset = cff_dict_find(cff, top_start, top_end, CFF_OP_CHARSET);
        const uint64_t charset_at = !charset.present ? CFF_CHARSET_ISO_ADOBE
                                    : charset.last < 0 ? cff.size
                                                       : (uint64_t)charset.last;
        out->highest_standard = cff_highest_standard(cff, charset_at, glyph_count);
        return true;
    }
    // CID-keyed: no seac, and a Font DICT and its Private DICT for each entry.
    out->highest_standard = 0;
    const cff_operands array = cff_dict_find(cff, top_start, top_end, CFF_OP_FDARRAY);
    if (array.last < 0)
        return false;
    const uint64_t array_at = (uint64_t)array.last;
    if (!cff_index_size(cff, array_at, &size))
        return false;
    const uint32_t dicts = be16(cff.data, array_at);
    out->fixed += 7 + 4 * (uint64_t)dicts;
    for (uint32_t i = 0; i < dicts; i++)
    {
        uint64_t start = 0;
        uint64_t end = 0;
        if (cff_index_item(cff, array_at, i, &start, &end))
            out->fixed += BOUND_DICT_GROWTH * (end - start) + cff_private_size(cff, start, end);
    }
    return true;
}

// The kept glyphs drawn and their bound summed against [max_size]
// (the draft, "What HarfBuzz spends first"); OK if HarfBuzz may run.
static RBT_RESULT bound_cff(rbttext_face face, const face_tables &tables, const glyph_bits &kept, uint32_t highest,
                            uint64_t max_size, uint64_t *out_size, RBTTEXT_ERROR *error)
{
    cff_facts facts = {};
    if (!read_cff(tables.cff, face->metrics.glyph_count, &facts))
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the face's CFF table can't be read");
    // A seac's base and accent are kept too, each at 16 for its id and its
    // charstring in the drawn bytes below, wherever StandardEncoding's
    // glyphs lie. Which glyphs end in one shows only once each is
    // interpreted, so the ids are counted as if one did.
    const uint32_t last = highest > facts.highest_standard ? highest : facts.highest_standard;
    uint64_t bound = BOUND_FIXED + POST_BYTES + tables.head.size + tables.hhea.size + tables.maxp.size +
                     tables.os2.size + facts.fixed + BOUND_PER_ID * ((uint64_t)last + 1);
    if (bound > max_size)
    {
        *out_size = UINT64_MAX;
        return rbttext_fail(error, RBT_RESULT_LIMIT, "the subset's bound is over max_size of %llu bytes",
                            (unsigned long long)max_size);
    }
    for (uint32_t glyph = 0; glyph <= highest; glyph++)
    {
        if (!has_bit(kept, glyph))
            continue;
        const rbttext_bound_draw drawn = rbttext_draw_bound(face, glyph);
        if (drawn.spent)
            return rbttext_fail(error, RBT_RESULT_LIMIT,
                                "glyph %u's outline ran out the work budget a glyph is drawn within", glyph);
        if (!drawn.drawn)
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "glyph %u's outline can't be read", glyph);
        bound += BOUND_PER_GLYPH + drawn.bytes;
        if (bound > max_size)
        {
            *out_size = UINT64_MAX;
            return rbttext_fail(error, RBT_RESULT_LIMIT,
                                "the subset's bound passes max_size of %llu bytes at glyph %u",
                                (unsigned long long)max_size, glyph);
        }
    }
    return RBT_RESULT_OK;
}

// ---- Step 3: the input ---------------------------------------------------------

// Pins each of the face's axes at its design coordinate (fvar's order); false
// if a pin can't be allocated.
static bool pin_axes(rbttext_face face, hb_subset_input_t *input)
{
    unsigned int coord_count = 0;
    const float *coords = hb_font_get_var_coords_design(face->font, &coord_count);
    hb_ot_var_axis_info_t axes[AXIS_CHUNK];
    unsigned int start = 0;
    for (;;)
    {
        unsigned int count = AXIS_CHUNK;
        const unsigned int total = hb_ot_var_get_axis_infos(face->hb_face, start, &count, axes);
        for (unsigned int i = 0; i < count; i++)
        {
            const unsigned int index = start + i;
            const float value = coords && index < coord_count ? coords[index] : axes[i].default_value;
            if (!hb_subset_input_pin_axis_location(input, face->hb_face, axes[i].tag, value))
                return false;
        }
        start += count;
        if (count == 0 || start >= total)
            return true;
    }
}

// The request: flags, the glyph set, the drop set and the pins.
static RBT_RESULT fill_input(rbttext_face face, hb_subset_input_t *input, const glyph_bits &kept, uint32_t highest,
                             bool notdef_outline, RBTTEXT_ERROR *error)
{
    unsigned int flags = HB_SUBSET_FLAGS_NO_HINTING | HB_SUBSET_FLAGS_RETAIN_GIDS | HB_SUBSET_FLAGS_DESUBROUTINIZE |
                         HB_SUBSET_FLAGS_NO_LAYOUT_CLOSURE | HB_SUBSET_FLAGS_NO_BIDI_CLOSURE |
                         HB_SUBSET_FLAGS_CFF_IDENTITY_CHARSET;
    if (notdef_outline)
        flags |= HB_SUBSET_FLAGS_NOTDEF_OUTLINE;
    hb_subset_input_set_flags(input, flags);
    hb_set_t *unicodes = hb_subset_input_unicode_set(input);
    hb_set_clear(unicodes);
    hb_set_t *glyph_set = hb_subset_input_glyph_set(input);
    hb_set_clear(glyph_set);
    for (uint32_t glyph = 0; glyph <= highest; glyph++)
    {
        if (has_bit(kept, glyph))
            hb_set_add(glyph_set, glyph);
    }
    hb_set_t *drop = hb_subset_input_set(input, HB_SUBSET_SETS_DROP_TABLE_TAG);
    hb_set_clear(drop);
    hb_tag_t tags[16];
    unsigned int start = 0;
    for (;;)
    {
        unsigned int count = 16;
        const unsigned int total = hb_face_get_table_tags(face->hb_face, start, &count, tags);
        for (unsigned int i = 0; i < count; i++)
        {
            if (!is_kept_tag(tags[i]))
                hb_set_add(drop, tags[i]);
        }
        start += count;
        if (count == 0 || start >= total)
            break;
    }
    hb_set_add(drop, POST_TAG);
    if (!hb_set_allocation_successful(unicodes))
        return rbttext_out_of_memory(error, "making the subset's request");
    if (!hb_set_allocation_successful(glyph_set))
        return rbttext_out_of_memory(error, "making the subset's request");
    if (!hb_set_allocation_successful(drop))
        return rbttext_out_of_memory(error, "making the subset's request");
    if (!pin_axes(face, input))
        return rbttext_out_of_memory(error, "pinning the face's axes for the subset");
    return RBT_RESULT_OK;
}

// ---- Step 5: post --------------------------------------------------------------

// Adds the call's `post` to [subset]: version 3, the source's italic angle,
// underline and fixed pitch (bytes 4 to 15), the memory fields 0. Nothing
// where the source has no `post` of 16 bytes.
static RBT_RESULT add_post(hb_face_t *subset, const table_bytes &source, uint8_t (&post)[POST_BYTES],
                           RBTTEXT_ERROR *error)
{
    if (source.size < 16)
        return RBT_RESULT_OK;
    memset(post, 0, POST_BYTES);
    post[1] = 3; // 0x00030000
    memcpy(post + 4, source.data + 4, 12);
    hb_blob_t *blob = hb_blob_create((const char *)post, (unsigned int)POST_BYTES, HB_MEMORY_MODE_READONLY,
                                     nullptr, nullptr);
    if (blob == hb_blob_get_empty())
        return rbttext_out_of_memory(error, "adding the subset's post");
    const bool added = hb_face_builder_add_table(subset, POST_TAG, blob) != 0;
    hb_blob_destroy(blob);
    if (!added)
        return rbttext_out_of_memory(error, "adding the subset's post");
    return RBT_RESULT_OK;
}

// ---- Step 6: the output's directory --------------------------------------------

// Whether the directory names [tag] with a byte in it: HarfBuzz writes a
// table whose copy it couldn't allocate as one of no bytes (card BOT1-2).
static bool output_has(const uint8_t *data, uint64_t records, uint32_t count, hb_tag_t tag)
{
    for (uint32_t i = 0; i < count; i++)
    {
        const uint64_t record = records + TABLE_RECORD_BYTES * i;
        if (be32(data, record) == tag)
            return be32(data, record + 12) != 0;
    }
    return false;
}

static RBT_RESULT check_output(const uint8_t *data, uint64_t size, bool glyf_outlines, RBTTEXT_ERROR *error)
{
    if (size < DIRECTORY_HEADER_BYTES)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the subset has no table directory");
    const uint32_t count = be16(data, 4);
    const uint64_t records = DIRECTORY_HEADER_BYTES;
    if (records + TABLE_RECORD_BYTES * count > size)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the subset's table directory runs past its end");
    for (uint32_t i = 0; i < count; i++)
    {
        const uint32_t tag = be32(data, records + TABLE_RECORD_BYTES * i);
        if (!is_kept_tag(tag) && tag != POST_TAG)
            return rbttext_fail(error, RBT_RESULT_UNSUPPORTED, "the subset holds the table %s, off the list",
                                name_of(tag).text);
    }
    static const hb_tag_t REQUIRED[4] = {HB_TAG('h', 'e', 'a', 'd'), HB_TAG('h', 'h', 'e', 'a'),
                                         HB_TAG('h', 'm', 't', 'x'), HB_TAG('m', 'a', 'x', 'p')};
    for (uint32_t i = 0; i < 4; i++)
    {
        if (!output_has(data, records, count, REQUIRED[i]))
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the subset lacks the table %s",
                                name_of(REQUIRED[i]).text);
    }
    if (glyf_outlines && !output_has(data, records, count, HB_TAG('g', 'l', 'y', 'f')))
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the subset lacks the table 'glyf'");
    if (glyf_outlines && !output_has(data, records, count, HB_TAG('l', 'o', 'c', 'a')))
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the subset lacks the table 'loca'");
    if (!glyf_outlines && !output_has(data, records, count, HB_TAG('C', 'F', 'F', ' ')))
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the subset lacks the table 'CFF '");
    return RBT_RESULT_OK;
}

// Steps 3 to 6: the subset made once, its bytes in [out_blob], which the
// caller destroys; null on a failure. Every other HarfBuzz object is
// released here, on every path.
static RBT_RESULT make_subset(rbttext_face face, const face_tables &tables, const glyph_bits &kept, uint32_t highest,
                              bool notdef_outline, hb_blob_t **out_blob, RBTTEXT_ERROR *error)
{
    *out_blob = nullptr;
    hb_subset_input_t *input = hb_subset_input_create_or_fail();
    if (!input)
        return rbttext_out_of_memory(error, "making the subset's request");
    RBT_RESULT result = fill_input(face, input, kept, highest, notdef_outline, error);
    if (result != RBT_RESULT_OK)
    {
        hb_subset_input_destroy(input);
        return result;
    }
    hb_face_t *subset = hb_subset_or_fail(face->hb_face, input);
    hb_subset_input_destroy(input);
    if (!subset)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "HarfBuzz can't subset the face");
    uint8_t post[POST_BYTES]; // referenced by the subset until it is destroyed
    result = add_post(subset, tables.post, post, error);
    if (result != RBT_RESULT_OK)
    {
        hb_face_destroy(subset);
        return result;
    }
    hb_blob_t *blob = hb_face_reference_blob(subset);
    hb_face_destroy(subset);
    if (hb_blob_get_length(blob) == 0)
    {
        hb_blob_destroy(blob);
        return rbttext_out_of_memory(error, "writing the subset's bytes");
    }
    *out_blob = blob;
    return RBT_RESULT_OK;
}

static bool same_bytes(hb_blob_t *a, hb_blob_t *b)
{
    unsigned int a_length = 0;
    unsigned int b_length = 0;
    const char *a_data = hb_blob_get_data(a, &a_length);
    const char *b_data = hb_blob_get_data(b, &b_length);
    return a_length == b_length && memcmp(a_data, b_data, a_length) == 0;
}

// Steps 3 to 7, once the face and the ids are checked. The subset is made
// twice and refused where the two differ (card BOT1-2): HarfBuzz's subsetter
// passes over some of its failed allocations and answers with a table
// empty, short or missing, which nothing in the bytes shows, and one
// failure falls in one making. The same request gives the same bytes, so a
// second making that fails alone is a difference too.
static RBT_RESULT write_subset(rbttext_face face, const face_tables &tables, const glyph_bits &kept,
                               uint32_t highest, bool notdef_outline, uint64_t max_size, void *buffer,
                               uint64_t capacity, uint64_t *out_size, RBTTEXT_ERROR *error)
{
    hb_blob_t *blob = nullptr;
    RBT_RESULT result = make_subset(face, tables, kept, highest, notdef_outline, &blob, error);
    if (result != RBT_RESULT_OK)
        return result;
    hb_blob_t *again = nullptr;
    result = make_subset(face, tables, kept, highest, notdef_outline, &again, error);
    const bool same = result == RBT_RESULT_OK && same_bytes(blob, again);
    hb_blob_destroy(again);
    if (!same)
    {
        hb_blob_destroy(blob);
        return rbttext_out_of_memory(error, "making the subset (two makings of it differ)");
    }
    unsigned int length = 0;
    const uint8_t *data = (const uint8_t *)hb_blob_get_data(blob, &length);
    result = check_output(data, length, tables.glyf.present, error);
    if (result == RBT_RESULT_OK && length > max_size)
    {
        *out_size = UINT64_MAX;
        result = rbttext_fail(error, RBT_RESULT_LIMIT, "the subset is %u bytes, over max_size of %llu", length,
                              (unsigned long long)max_size);
    }
    else if (result == RBT_RESULT_OK && capacity != 0 && capacity < length)
    {
        *out_size = length;
        result = rbttext_fail(error, RBT_RESULT_LIMIT, "the subset is %u bytes, over the capacity of %llu", length,
                              (unsigned long long)capacity);
    }
    else if (result == RBT_RESULT_OK)
    {
        if (capacity != 0)
            memcpy(buffer, data, length);
        *out_size = length;
    }
    hb_blob_destroy(blob);
    return result;
}

extern "C"
{
    RBT_RESULT rbttext_face_write_subset(rbttext_face face, const uint32_t *glyphs, uint32_t count, uint64_t max_size,
                                         void *buffer, uint64_t capacity, uint64_t *out_size, RBTTEXT_ERROR *out_error)
    {
        rbttext_clear_error(out_error);
        if (out_size)
            *out_size = 0;
        // Step 1: the arguments, in parameter order.
        if (!face)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "face is null");
        if (RBT_STALE(face, "rbttext_face_write_subset", "face"))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "face is destroyed");
        if (face->kind != RBTTEXT_FACE_KIND_OUTLINE)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT,
                                "face is a stroke face, whose glyphs are strokes, not outlines");
        if (!glyphs)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "glyphs is null");
        if (count == 0)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "count is 0");
        if (max_size == 0)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "max_size is 0");
        if (rbttext_missing(buffer, capacity))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "buffer is null with a capacity of %llu",
                                (unsigned long long)capacity);
        if (!out_size)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "out_size is null");
        // The ids, the first one past named.
        const uint32_t glyph_count = face->metrics.glyph_count;
        uint32_t highest = 0;
        for (uint32_t i = 0; i < count; i++)
        {
            if (glyphs[i] >= glyph_count)
                return rbttext_fail(out_error, RBT_RESULT_NOT_FOUND,
                                    "glyph %u (glyphs[%u]) is past the face's last glyph (%u)", glyphs[i], i,
                                    glyph_count - 1);
            highest = glyphs[i] > highest ? glyphs[i] : highest;
        }

        // Step 2: the face's tables, in the draft's order.
        face_tables tables;
        if (!read_tables(face, &tables))
            return rbttext_fail(out_error, RBT_RESULT_TEXT_NOT_A_FONT, "the face's table directory can't be read");
        const uint32_t outlines = (tables.glyf.present ? 1u : 0u) + (tables.cff.present ? 1u : 0u) +
                                  (tables.cff2 ? 1u : 0u);
        if (outlines == 0)
            return rbttext_fail(out_error, RBT_RESULT_UNSUPPORTED, "the face has no glyf or CFF outlines");
        if (outlines > 1)
            return rbttext_fail(out_error, RBT_RESULT_UNSUPPORTED,
                                "the face has both glyf and CFF outlines, which a subset can't keep");
        if (tables.varc)
            return rbttext_fail(out_error, RBT_RESULT_UNSUPPORTED,
                                "the face has a VARC table, whose glyphs a subset isn't written of");
        if (tables.cff2)
            return rbttext_fail(out_error, RBT_RESULT_UNSUPPORTED,
                                "the face's outlines are CFF2, which a subset isn't written of");
        if (tables.os2.present)
        {
            const uint32_t version = tables.os2.size >= 2 ? be16(tables.os2.data, 0) : 0;
            const uint64_t needed = os2_length_of(version);
            if (tables.os2.size < needed)
                return rbttext_fail(out_error, RBT_RESULT_TEXT_NOT_A_FONT,
                                    "the face's OS/2 table is %llu bytes, under version %u's %llu",
                                    (unsigned long long)tables.os2.size, version, (unsigned long long)needed);
            const uint32_t fs_type = be16(tables.os2.data, OS2_FS_TYPE_AT);
            if ((fs_type & FS_RESTRICTED) && !(fs_type & (FS_PREVIEW_AND_PRINT | FS_EDITABLE)))
                return rbttext_fail(out_error, RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN,
                                    "the face's OS/2 fsType (0x%04X) is a restricted licence", fs_type);
            if (fs_type & FS_NO_SUBSETTING)
                return rbttext_fail(out_error, RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN,
                                    "the face's OS/2 fsType (0x%04X) forbids subsetting", fs_type);
            if (fs_type & FS_BITMAP_ONLY)
                return rbttext_fail(out_error, RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN,
                                    "the face's OS/2 fsType (0x%04X) allows bitmap embedding only", fs_type);
        }

        // The ids kept: the named ones and 0.
        glyph_bits named;
        memset(&named, 0, sizeof(named));
        for (uint32_t i = 0; i < count; i++)
            set_bit(named, glyphs[i]);
        const bool notdef_named = has_bit(named, 0);
        set_bit(named, 0);

        // Step 2a: the composites, or the CFF bound.
        if (tables.glyf.present)
        {
            glyph_bits kept;
            memcpy(&kept, &named, sizeof(kept));
            const glyf_reader reader = make_glyf_reader(tables, glyph_count);
            const closure_result closed = close_glyf(reader, glyph_count, named, kept, out_error);
            if (closed.result != RBT_RESULT_OK)
                return closed.result;
            uint32_t kept_highest = highest;
            for (uint32_t glyph = highest + 1; glyph < glyph_count; glyph++)
            {
                if (has_bit(kept, glyph))
                    kept_highest = glyph;
            }
            return write_subset(face, tables, kept, kept_highest, notdef_named || closed.notdef_reached, max_size,
                                buffer, capacity, out_size, out_error);
        }
        const RBT_RESULT bounded = bound_cff(face, tables, named, highest, max_size, out_size, out_error);
        if (bounded != RBT_RESULT_OK)
            return bounded;
        return write_subset(face, tables, named, highest, notdef_named, max_size, buffer, capacity, out_size,
                            out_error);
    }
}
