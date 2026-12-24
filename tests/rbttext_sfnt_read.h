// A test-only reader of an sfnt's bytes (card A112): what the public API can't
// show of a subset rbttext_face_write_subset() writes - its table directory,
// head's indexToLocFormat, loca, each glyf header (contours, instruction
// length, composite records and their flags), hmtx, maxp's hint fields, OS/2,
// post, and CFF (INDEX, DICT operators, charset, FDSelect, each charstring's
// width). Every read is bounds-checked: a read past the end gives false and
// leaves its outputs 0. C, included by rbttext_tests.c, rbttext_bits_tests.c
// and the fuzz target; every function static.

#ifndef RBTTEXT_SFNT_READ_H
#define RBTTEXT_SFNT_READ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct SfntBytes
{
    const uint8_t *data;
    uint64_t size;
} SfntBytes;

static bool sfnt_u8(SfntBytes b, uint64_t at, uint32_t *out)
{
    *out = 0;
    if (at >= b.size)
        return false;
    *out = b.data[at];
    return true;
}

static bool sfnt_u16(SfntBytes b, uint64_t at, uint32_t *out)
{
    *out = 0;
    if (at + 2 > b.size || at + 2 < at)
        return false;
    *out = ((uint32_t)b.data[at] << 8) | b.data[at + 1];
    return true;
}

static bool sfnt_u32(SfntBytes b, uint64_t at, uint32_t *out)
{
    *out = 0;
    if (at + 4 > b.size || at + 4 < at)
        return false;
    *out = ((uint32_t)b.data[at] << 24) | ((uint32_t)b.data[at + 1] << 16) | ((uint32_t)b.data[at + 2] << 8) |
           b.data[at + 3];
    return true;
}

static uint32_t sfnt_tag(const char *tag)
{
    return ((uint32_t)(uint8_t)tag[0] << 24) | ((uint32_t)(uint8_t)tag[1] << 16) | ((uint32_t)(uint8_t)tag[2] << 8) |
           (uint8_t)tag[3];
}

// The sfnt's table count (its directory's numTables); 0 if it has no header.
static uint32_t sfnt_table_count(SfntBytes b)
{
    uint32_t n;
    return sfnt_u16(b, 4, &n) ? n : 0;
}

// The [i]th directory record's tag, offset and length.
static bool sfnt_table_at(SfntBytes b, uint32_t i, uint32_t *tag, uint32_t *offset, uint32_t *length)
{
    const uint64_t record = 12 + 16 * (uint64_t)i;
    if (!sfnt_u32(b, record, tag) || !sfnt_u32(b, record + 8, offset) || !sfnt_u32(b, record + 12, length))
        return false;
    return (uint64_t)*offset + *length <= b.size;
}

// The table [tag]'s bytes; false (empty) if it isn't there or lies past the end.
static bool sfnt_table(SfntBytes b, const char *tag, SfntBytes *out)
{
    out->data = NULL;
    out->size = 0;
    const uint32_t want = sfnt_tag(tag), count = sfnt_table_count(b);
    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t t, offset, length;
        if (!sfnt_table_at(b, i, &t, &offset, &length))
            return false;
        if (t == want)
        {
            out->data = b.data + offset;
            out->size = length;
            return true;
        }
    }
    return false;
}

// ---- glyf and loca ----------------------------------------------------------------

// Glyph [gid]'s bytes in glyf by loca (empty for an empty glyph).
static bool sfnt_glyph(SfntBytes font, uint32_t gid, SfntBytes *out)
{
    out->data = NULL;
    out->size = 0;
    SfntBytes head, loca, glyf;
    uint32_t format, start, end;
    if (!sfnt_table(font, "head", &head) || !sfnt_table(font, "loca", &loca) || !sfnt_table(font, "glyf", &glyf))
        return false;
    if (!sfnt_u16(head, 50, &format))
        return false;
    if (format == 0)
    {
        if (!sfnt_u16(loca, 2 * (uint64_t)gid, &start) || !sfnt_u16(loca, 2 * (uint64_t)gid + 2, &end))
            return false;
        start *= 2;
        end *= 2;
    }
    else if (!sfnt_u32(loca, 4 * (uint64_t)gid, &start) || !sfnt_u32(loca, 4 * (uint64_t)gid + 4, &end))
        return false;
    if (start > end || end > glyf.size)
        return false;
    out->data = glyf.data + start;
    out->size = end - start;
    return true;
}

// What a glyf glyph's header and records say.
typedef struct SfntGlyphInfo
{
    int32_t contours;              // numberOfContours; -1 for a composite
    uint32_t instruction_length;   // a simple glyph's
    uint32_t component_count;      // a composite's records
    uint32_t components[64];       // their glyph ids, the first 64
    bool any_instructions_flag;    // a record with WE_HAVE_INSTRUCTIONS
    uint32_t records_end;          // a composite: the byte after its last record
} SfntGlyphInfo;

static bool sfnt_glyph_info(SfntBytes g, SfntGlyphInfo *out)
{
    memset(out, 0, sizeof(*out));
    if (g.size == 0)
        return true;
    uint32_t n;
    if (!sfnt_u16(g, 0, &n))
        return false;
    out->contours = (int16_t)n;
    if (out->contours >= 0)
    {
        uint32_t len;
        if (!sfnt_u16(g, 10 + 2 * (uint64_t)out->contours, &len))
            return false;
        out->instruction_length = len;
        return true;
    }
    uint64_t at = 10;
    for (;;)
    {
        uint32_t flags, gid;
        if (!sfnt_u16(g, at, &flags) || !sfnt_u16(g, at + 2, &gid))
            return false;
        if (out->component_count < 64)
            out->components[out->component_count] = gid;
        out->component_count++;
        if (flags & 0x0100)
            out->any_instructions_flag = true;
        at += 4 + ((flags & 0x0001) ? 4 : 2);
        if (flags & 0x0008)
            at += 2;
        else if (flags & 0x0040)
            at += 4;
        else if (flags & 0x0080)
            at += 8;
        if (at > g.size)
            return false;
        if (!(flags & 0x0020))
            break;
    }
    out->records_end = (uint32_t)at;
    return true;
}

// ---- hmtx, maxp, OS/2, post -------------------------------------------------------

static bool sfnt_advance(SfntBytes font, uint32_t gid, uint32_t *out)
{
    *out = 0;
    SfntBytes hhea, hmtx;
    uint32_t metrics;
    if (!sfnt_table(font, "hhea", &hhea) || !sfnt_table(font, "hmtx", &hmtx) || !sfnt_u16(hhea, 34, &metrics) ||
        metrics == 0)
        return false;
    return sfnt_u16(hmtx, 4 * (uint64_t)(gid < metrics ? gid : metrics - 1), out);
}

static uint32_t sfnt_glyph_count(SfntBytes font)
{
    SfntBytes maxp;
    uint32_t n;
    return sfnt_table(font, "maxp", &maxp) && sfnt_u16(maxp, 4, &n) ? n : 0;
}

// The sum of maxp version 1's hinting fields (maxTwilightPoints to
// maxSizeOfInstructions, maxZones apart); 0 for version 0.5.
static uint32_t sfnt_maxp_hint_sum(SfntBytes font)
{
    SfntBytes maxp;
    uint32_t version, sum = 0;
    if (!sfnt_table(font, "maxp", &maxp) || !sfnt_u32(maxp, 0, &version) || version != 0x00010000u)
        return 0;
    for (uint64_t at = 16; at <= 26; at += 2)
    {
        uint32_t v;
        sfnt_u16(maxp, at, &v);
        sum += v;
    }
    return sum;
}

typedef struct SfntOs2
{
    bool present;
    uint32_t length, version, fs_type, first_char, last_char;
    uint32_t unicode_range[4];
} SfntOs2;

static SfntOs2 sfnt_os2(SfntBytes font)
{
    SfntOs2 o;
    memset(&o, 0, sizeof(o));
    SfntBytes t;
    if (!sfnt_table(font, "OS/2", &t))
        return o;
    o.present = true;
    o.length = (uint32_t)t.size;
    sfnt_u16(t, 0, &o.version);
    sfnt_u16(t, 8, &o.fs_type);
    for (int i = 0; i < 4; i++)
        sfnt_u32(t, 42 + 4 * (uint64_t)i, &o.unicode_range[i]);
    sfnt_u16(t, 64, &o.first_char);
    sfnt_u16(t, 66, &o.last_char);
    return o;
}

// ---- CFF ----------------------------------------------------------------------------

// One INDEX: its count, where its data starts, its offSize, and the byte after it.
typedef struct CffIndex
{
    uint32_t count, off_size;
    uint64_t offsets, data, end;
} CffIndex;

static bool cff_index(SfntBytes cff, uint64_t at, CffIndex *out)
{
    memset(out, 0, sizeof(*out));
    uint32_t count, off_size;
    if (!sfnt_u16(cff, at, &count))
        return false;
    out->count = count;
    if (count == 0)
    {
        out->end = at + 2;
        return true;
    }
    if (!sfnt_u8(cff, at + 2, &off_size) || off_size < 1 || off_size > 4)
        return false;
    out->off_size = off_size;
    out->offsets = at + 3;
    out->data = out->offsets + (uint64_t)(count + 1) * off_size - 1;
    uint64_t last = 0;
    for (uint32_t k = 0; k < off_size; k++)
    {
        uint32_t byte;
        if (!sfnt_u8(cff, out->offsets + (uint64_t)count * off_size + k, &byte))
            return false;
        last = (last << 8) | byte;
    }
    out->end = out->data + last;
    return out->end <= cff.size;
}

// INDEX item [i]: its start and size.
static bool cff_item(SfntBytes cff, const CffIndex *index, uint32_t i, uint64_t *start, uint64_t *size)
{
    *start = *size = 0;
    if (i >= index->count)
        return false;
    uint64_t a = 0, b = 0;
    for (uint32_t k = 0; k < index->off_size; k++)
    {
        uint32_t x, y;
        if (!sfnt_u8(cff, index->offsets + (uint64_t)i * index->off_size + k, &x) ||
            !sfnt_u8(cff, index->offsets + (uint64_t)(i + 1) * index->off_size + k, &y))
            return false;
        a = (a << 8) | x;
        b = (b << 8) | y;
    }
    if (a < 1 || b < a || index->data + b > cff.size)
        return false;
    *start = index->data + a;
    *size = b - a;
    return true;
}

// One DICT's operators, in order: each op (12 x as 1200 + x) and its last
// operand (a number, the integer part of a real), up to 48.
typedef struct CffDict
{
    uint32_t count;
    uint32_t ops[48];
    double last[48];
    uint32_t operands[48];
} CffDict;

static bool cff_dict(SfntBytes cff, uint64_t start, uint64_t size, CffDict *out)
{
    memset(out, 0, sizeof(*out));
    uint64_t at = start, end = start + size;
    double stack[48];
    uint32_t depth = 0;
    if (end > cff.size)
        return false;
    while (at < end)
    {
        uint32_t b0 = cff.data[at];
        double v = 0;
        if (b0 <= 21)
        {
            uint32_t op = b0;
            at++;
            if (b0 == 12)
            {
                if (at >= end)
                    return false;
                op = 1200 + cff.data[at++];
            }
            if (out->count < 48)
            {
                out->ops[out->count] = op;
                out->last[out->count] = depth ? stack[depth - 1] : 0;
                out->operands[out->count] = depth;
                out->count++;
            }
            depth = 0;
            continue;
        }
        if (b0 == 28)
        {
            if (at + 3 > end)
                return false;
            v = (int16_t)((cff.data[at + 1] << 8) | cff.data[at + 2]);
            at += 3;
        }
        else if (b0 == 29)
        {
            if (at + 5 > end)
                return false;
            v = (int32_t)(((uint32_t)cff.data[at + 1] << 24) | ((uint32_t)cff.data[at + 2] << 16) |
                          ((uint32_t)cff.data[at + 3] << 8) | cff.data[at + 4]);
            at += 5;
        }
        else if (b0 == 30)
        {
            at++;
            while (at < end && (cff.data[at] & 0x0F) != 0x0F && (cff.data[at] >> 4) != 0x0F)
                at++;
            at++;
            v = 0.5; // a real: its value isn't read here
        }
        else if (b0 >= 32 && b0 <= 246)
        {
            v = (double)b0 - 139;
            at++;
        }
        else if (b0 >= 247 && b0 <= 250)
        {
            if (at + 2 > end)
                return false;
            v = (double)(b0 - 247) * 256 + cff.data[at + 1] + 108;
            at += 2;
        }
        else if (b0 >= 251 && b0 <= 254)
        {
            if (at + 2 > end)
                return false;
            v = -(double)(b0 - 251) * 256 - cff.data[at + 1] - 108;
            at += 2;
        }
        else
            return false; // 22 to 27, 31, 255: reserved
        if (depth < 48)
            stack[depth++] = v;
    }
    return true;
}

static bool cff_dict_find(const CffDict *d, uint32_t op, double *out)
{
    for (uint32_t i = 0; i < d->count; i++)
        if (d->ops[i] == op)
        {
            if (out)
                *out = d->last[i];
            return true;
        }
    return false;
}

// What a CFF table holds: its Top DICT, CharStrings, charset and the rest.
typedef struct CffFont
{
    SfntBytes cff;
    CffDict top;
    CffIndex strings, char_strings, fd_array;
    uint32_t glyph_count;
    bool cid;
    uint64_t charset, fd_select;
} CffFont;

static bool cff_font(SfntBytes font, CffFont *out)
{
    memset(out, 0, sizeof(*out));
    SfntBytes cff;
    if (!sfnt_table(font, "CFF ", &cff))
        return false;
    out->cff = cff;
    uint32_t header;
    CffIndex names, tops, gsubrs;
    if (!sfnt_u8(cff, 2, &header) || !cff_index(cff, header, &names) || !cff_index(cff, names.end, &tops) ||
        !cff_index(cff, tops.end, &out->strings) || !cff_index(cff, out->strings.end, &gsubrs))
        return false;
    uint64_t start, size;
    if (!cff_item(cff, &tops, 0, &start, &size) || !cff_dict(cff, start, size, &out->top))
        return false;
    double v;
    if (!cff_dict_find(&out->top, 17, &v) || !cff_index(cff, (uint64_t)v, &out->char_strings))
        return false;
    out->glyph_count = out->char_strings.count;
    out->cid = cff_dict_find(&out->top, 1230, NULL);
    out->charset = cff_dict_find(&out->top, 15, &v) ? (uint64_t)v : 0;
    if (out->cid)
    {
        if (!cff_dict_find(&out->top, 1236, &v) || !cff_index(cff, (uint64_t)v, &out->fd_array))
            return false;
        out->fd_select = cff_dict_find(&out->top, 1237, &v) ? (uint64_t)v : 0;
    }
    return true;
}

// Glyph [gid]'s charset entry (a SID, or a CID for a CID-keyed font): format
// 0, 1 or 2.
static bool cff_charset(const CffFont *f, uint32_t gid, uint32_t *out)
{
    *out = 0;
    if (gid == 0)
        return true;
    if (f->charset <= 2)
        return false; // a predefined charset
    uint32_t format;
    if (!sfnt_u8(f->cff, f->charset, &format))
        return false;
    if (format == 0)
        return sfnt_u16(f->cff, f->charset + 1 + 2 * (uint64_t)(gid - 1), out);
    uint64_t at = f->charset + 1;
    uint32_t g = 1;
    while (g < f->glyph_count)
    {
        uint32_t first, left;
        if (!sfnt_u16(f->cff, at, &first))
            return false;
        if (format == 1 ? !sfnt_u8(f->cff, at + 2, &left) : !sfnt_u16(f->cff, at + 2, &left))
            return false;
        if (gid >= g && gid <= g + left)
        {
            *out = first + (gid - g);
            return true;
        }
        g += left + 1;
        at += format == 1 ? 3 : 4;
    }
    return false;
}

// Glyph [gid]'s Font DICT, by FDSelect format 0 or 3.
static bool cff_fd(const CffFont *f, uint32_t gid, uint32_t *out)
{
    *out = 0;
    uint32_t format;
    if (!sfnt_u8(f->cff, f->fd_select, &format))
        return false;
    if (format == 0)
        return sfnt_u8(f->cff, f->fd_select + 1 + gid, out);
    if (format != 3)
        return false;
    uint32_t ranges;
    if (!sfnt_u16(f->cff, f->fd_select + 1, &ranges))
        return false;
    for (uint32_t r = 0; r < ranges; r++)
    {
        uint32_t first, fd, next;
        const uint64_t at = f->fd_select + 3 + 3 * (uint64_t)r;
        if (!sfnt_u16(f->cff, at, &first) || !sfnt_u8(f->cff, at + 2, &fd) || !sfnt_u16(f->cff, at + 3, &next))
            return false;
        if (gid >= first && gid < next)
        {
            *out = fd;
            return true;
        }
    }
    return false;
}

// A Private DICT's widths, from the DICT whose Private operator is [dict]'s.
static bool cff_private_widths(const CffFont *f, uint64_t dict_start, uint64_t dict_size, double *default_width,
                               double *nominal_width)
{
    *default_width = 0;
    *nominal_width = 0;
    // Private's operands are size then offset.
    double stack[2] = {0, 0};
    uint32_t depth = 0;
    uint64_t at = dict_start, end = dict_start + dict_size;
    while (at < end)
    {
        uint32_t b0 = f->cff.data[at];
        double v;
        if (b0 <= 21)
        {
            at += b0 == 12 ? 2 : 1;
            if (b0 == 18 && depth == 2)
            {
                CffDict p;
                if (!cff_dict(f->cff, (uint64_t)stack[1], (uint64_t)stack[0], &p))
                    return false;
                cff_dict_find(&p, 20, default_width);
                cff_dict_find(&p, 21, nominal_width);
                return true;
            }
            depth = 0;
            continue;
        }
        if (b0 == 28 && at + 3 <= end)
        {
            v = (int16_t)((f->cff.data[at + 1] << 8) | f->cff.data[at + 2]);
            at += 3;
        }
        else if (b0 == 29 && at + 5 <= end)
        {
            v = (int32_t)(((uint32_t)f->cff.data[at + 1] << 24) | ((uint32_t)f->cff.data[at + 2] << 16) |
                          ((uint32_t)f->cff.data[at + 3] << 8) | f->cff.data[at + 4]);
            at += 5;
        }
        else if (b0 == 30)
        {
            // A real (FontMatrix's): never Private's size or offset.
            at++;
            while (at < end && (f->cff.data[at] & 0x0F) != 0x0F && (f->cff.data[at] >> 4) != 0x0F)
                at++;
            at++;
            v = -1;
        }
        else if (b0 >= 32 && b0 <= 246)
        {
            v = (double)b0 - 139;
            at++;
        }
        else if (b0 >= 247 && b0 <= 250 && at + 2 <= end)
        {
            v = (double)(b0 - 247) * 256 + f->cff.data[at + 1] + 108;
            at += 2;
        }
        else if (b0 >= 251 && b0 <= 254 && at + 2 <= end)
        {
            v = -(double)(b0 - 251) * 256 - f->cff.data[at + 1] - 108;
            at += 2;
        }
        else
            return false;
        if (depth < 2)
            stack[depth] = v;
        else
        {
            stack[0] = stack[1];
            stack[1] = v;
        }
        depth = depth < 2 ? depth + 1 : 2;
    }
    return false;
}

// Glyph [gid]'s width from its charstring (Type 2: the first stack-clearing
// operator's odd operand), its Private DICT's nominal and default widths.
static bool cff_width(const CffFont *f, uint32_t gid, double *out)
{
    *out = 0;
    double default_width = 0, nominal_width = 0;
    if (f->cid)
    {
        uint32_t fd;
        uint64_t start, size;
        if (!cff_fd(f, gid, &fd) || !cff_item(f->cff, &f->fd_array, fd, &start, &size))
            return false;
        if (!cff_private_widths(f, start, size, &default_width, &nominal_width))
            return false;
    }
    else
    {
        CffIndex names, tops;
        uint32_t header;
        uint64_t start, size;
        if (!sfnt_u8(f->cff, 2, &header) || !cff_index(f->cff, header, &names) ||
            !cff_index(f->cff, names.end, &tops) || !cff_item(f->cff, &tops, 0, &start, &size))
            return false;
        if (!cff_private_widths(f, start, size, &default_width, &nominal_width))
            return false;
    }
    uint64_t at, size;
    if (!cff_item(f->cff, &f->char_strings, gid, &at, &size))
        return false;
    const uint64_t end = at + size;
    double first = 0;
    uint32_t depth = 0;
    while (at < end)
    {
        uint32_t b0 = f->cff.data[at];
        if (b0 == 28)
        {
            if (at + 3 > end)
                return false;
            if (depth == 0)
                first = (int16_t)((f->cff.data[at + 1] << 8) | f->cff.data[at + 2]);
            depth++;
            at += 3;
        }
        else if (b0 == 255)
        {
            if (at + 5 > end)
                return false;
            if (depth == 0)
                first = (int32_t)(((uint32_t)f->cff.data[at + 1] << 24) | ((uint32_t)f->cff.data[at + 2] << 16) |
                                  ((uint32_t)f->cff.data[at + 3] << 8) | f->cff.data[at + 4]) /
                        65536.0;
            depth++;
            at += 5;
        }
        else if (b0 >= 32)
        {
            double v;
            if (b0 <= 246)
            {
                v = (double)b0 - 139;
                at++;
            }
            else if (b0 <= 250)
            {
                if (at + 2 > end)
                    return false;
                v = (double)(b0 - 247) * 256 + f->cff.data[at + 1] + 108;
                at += 2;
            }
            else
            {
                if (at + 2 > end)
                    return false;
                v = -(double)(b0 - 251) * 256 - f->cff.data[at + 1] - 108;
                at += 2;
            }
            if (depth == 0)
                first = v;
            depth++;
        }
        else
        {
            bool has_width;
            switch (b0)
            {
            case 1: case 3: case 18: case 23: case 19: case 20: case 14: // stems, masks, endchar
                has_width = depth % 2 == 1;
                break;
            case 22: case 4: // hmoveto, vmoveto
                has_width = depth > 1;
                break;
            case 21: // rmoveto
                has_width = depth > 2;
                break;
            default:
                return false; // a segment before the first stack-clearing operator
            }
            *out = has_width ? nominal_width + first : default_width;
            return true;
        }
    }
    return false;
}

// Whether [needle] of [size] bytes occurs anywhere in [hay].
static bool sfnt_contains(SfntBytes hay, const void *needle, size_t size)
{
    if (size == 0 || size > hay.size)
        return false;
    for (uint64_t i = 0; i + size <= hay.size; i++)
        if (memcmp(hay.data + i, needle, size) == 0)
            return true;
    return false;
}

#endif // RBTTEXT_SFNT_READ_H
