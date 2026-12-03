/* Bounded fixed-layout reader derived from smolnes lzmacapi's fast reader. */
#include "sevenzip_single.h"
#include "Bra.h"
#ifdef SFX_BCJ2
#include "Bcj2.h"
#define MAX_PACK_STREAMS 4
#else
#define MAX_PACK_STREAMS 1
#endif
#include <stdlib.h>
#include <string.h>

enum { End, Header, ArchiveProperties, AdditionalStreams, MainStreams,
       Files, Pack, Unpack, SubStreams, Size, CRC, Folder, UnpackSize,
       NumUnpackStream, EmptyStream, EmptyFile, Anti, Name };

typedef struct {
    const uint8_t *p, *end;
} Reader;

extern int __cdecl lzma_static_x86_run(const uint8_t *, uint8_t *, void *,
    size_t, unsigned, unsigned, unsigned, const uint8_t *, uint8_t *);

static const uint8_t *take(Reader *r, size_t len)
{
    const uint8_t *p = r->p;
    if (len > (size_t)(r->end - p))
        return NULL;
    r->p += len;
    return p;
}

/* Consume every byte of a 7z integer. The x86 build rejects nonzero high bytes. */
static int number(Reader *r, size_t *value)
{
    const uint8_t *p = take(r, 1);
    unsigned first, mask = 128, shift = 0;
    size_t n = 0;
    if (!p)
        return 0;
    first = *p;
    while (first & mask) {
        p = take(r, 1);
        if (!p || (shift >= 32 && *p))
            return 0;
        if (shift < 32)
            n |= (size_t)*p << shift;
        shift += 8;
        mask >>= 1;
    }
    first &= mask ? mask - 1 : 0;
    if (shift < 32)
        n |= (size_t)first << shift;
    else if (first)
        return 0;
    *value = n;
    return 1;
}

static int expect(Reader *r, size_t wanted)
{
    size_t value;
    return number(r, &value) && value == wanted;
}

static int match(Reader *r, const char *bytes, size_t len)
{
    const uint8_t *p = take(r, len);
    return p && !memcmp(p, bytes, len);
}

/* Returns -1 on truncation, 0 if no digest was stored, or 1 after skipping it. */
static int skip_crc(Reader *r, int count)
{
    const uint8_t *flag = take(r, 1);
    if (!flag)
        return -1;
    if (!count)
        return 0;
    if (!*flag) {
        flag = take(r, 1);
        if (!flag)
            return -1;
        unsigned bits = *flag;
        int present = 0;
        for (; count; --count, bits <<= 1)
            present += (bits >> 7) & 1;
        count = present;
    }
    return take(r, (size_t)count * 4) ? count : -1;
}

static int end_with_crc(Reader *r, int count, int *has_crc)
{
    size_t tag;
    if (!number(r, &tag))
        return 0;
    *has_crc = 0;
    if (tag != CRC)
        return tag == End;
    *has_crc = skip_crc(r, count);
    return *has_crc >= 0 && expect(r, End);
}

static int single_file(Reader *r, uint16_t *name, size_t capacity, size_t *name_size)
{
    size_t tag, length;
    const uint8_t *p;
    int found = 0;
    *name_size = 0;
    if (!expect(r, Files) || !expect(r, 1))
        return 0;
    while (number(r, &tag)) {
        if (tag == End)
            return found && expect(r, End) && r->p == r->end;
        if (tag == EmptyStream || tag == EmptyFile || tag == Anti ||
            !number(r, &length) || !(p = take(r, length)))
            return 0;
        if (tag == Name) {
            size_t units, i;
            uint16_t c;
            if (found || length < 11 || p[0] != 0 || ((length - 1) & 1))
                return 0;
            units = (length - 1) / 2;
            if (units > capacity || p[length - 2] || p[length - 1])
                return 0;
            memcpy(name, p + 1, length - 1);
            --units;
            if (units < 4)
                return 0;
            for (i = 0; i < units; ++i)
                if (!name[i] || name[i] == L'\\' || name[i] == L'/' || name[i] == L':')
                    return 0;
            c = name[units - 4]; if (c >= 'A' && c <= 'Z') c |= 32;
            if (c != '.') return 0;
            c = name[units - 3]; if (c >= 'A' && c <= 'Z') c |= 32;
            if (c != 'e') return 0;
            c = name[units - 2]; if (c >= 'A' && c <= 'Z') c |= 32;
            if (c != 'x') return 0;
            c = name[units - 1]; if (c >= 'A' && c <= 'Z') c |= 32;
            if (c != 'e') return 0;
            *name_size = units;
            found = 1;
        }
    }
    return 0;
}

static int read_lzma_props(Reader *r, unsigned *props)
{
    const uint8_t *p;
    if (!match(r, "\x23\x03\x01\x01\x05", 5) || !(p = take(r, 5)) || *p >= 225)
        return 0;
    *props = *p;
    return 1;
}

static int decode_lzma(const uint8_t *in, size_t packed, uint8_t *out,
                       size_t unpacked, unsigned props, void *prob)
{
    return packed >= 5 && !*in && lzma_static_x86_run(in, out, prob, unpacked,
        props % 9, (props / 9) % 5, props / 45, in + packed, out);
}

#ifdef SFX_BCJ2
static int decode_bcj2(const uint8_t *data, const size_t *packed,
                       const size_t *sizes, const unsigned *props,
                       unsigned count, uint8_t *out, size_t total, void *prob)
{
    const uint8_t *stream[4];
    const uint8_t *call_out, *jump_out, *control;
    size_t i, main, calls, jumps, control_size;
    uint8_t *scratch = NULL, *main_out;
    int res = SZ_ERROR_DATA;
    stream[0] = data;
    for (i = 1; i < 4; ++i)
        stream[i] = stream[i - 1] + packed[i - 1];
    main = sizes[count == 4 ? 2 : 0];
    calls = count == 2 ? packed[1] : sizes[1];
    jumps = count == 2 ? packed[2] : sizes[count == 4 ? 0 : 2];
    control_size = packed[count == 4 ? 1 : 3];
    if ((jumps | calls) & 3 || main > total || calls > total - main ||
        jumps != total - main - calls || control_size < 5)
        return res;
    main_out = out + calls + jumps;
    if (!decode_lzma(data, packed[0], main_out, main, props[count == 4 ? 2 : 0], prob))
        return res;
    call_out = stream[1];
    jump_out = stream[2];
    control = stream[3];
    if (count == 4) {
        scratch = malloc(calls + jumps ? calls + jumps : 1);
        if (!scratch)
            return SZ_ERROR_MEM;
        if (!decode_lzma(stream[2], packed[2], scratch, calls, props[1], prob) ||
            !decode_lzma(stream[3], packed[3], scratch + calls, jumps, props[0], prob))
            goto done;
        call_out = scratch;
        jump_out = scratch + calls;
        control = stream[1];
    }
    if (!*control)
        res = Bcj2_Decode(main_out, main, call_out, calls, jump_out, jumps,
                          control, control_size, out, total);
done:
    free(scratch);
    return res;
}

static int read_bcj2_layout(Reader *r, size_t count, unsigned *props)
{
    static const char auto_bonds[] = "\x05\x00\x04\x01\x03\x02\x02\x06\x01\x00";
    static const char raw_bonds[] = "\x01\x00\x00\x02\x03\x04";
    size_t i;
    if (count != 2 && count != 4)
        return 0;
    for (i = 1; i < count - 1; ++i)
        if (!read_lzma_props(r, props + i))
            return 0;
    if (!match(r, "\x14\x03\x03\x01\x1b\x04\x01", 7))
        return 0;
    if (count == 2)
        return match(r, raw_bonds, sizeof(raw_bonds) - 1);
    return match(r, auto_bonds, sizeof(auto_bonds) - 1);
}
#endif

#ifdef SFX_BCJ2
static int skip_single_crc(Reader *r)
{
    const uint8_t *p = take(r, 1);
    if (!p)
        return 0;
    if (*p)
        return take(r, 4) != NULL;
    p = take(r, 1);
    return p && (!(*p & 0x80) || take(r, 4));
}

static int end_folder_info(Reader *r)
{
    size_t tag;
    if (!number(r, &tag))
        return 0;
    if (tag == CRC)
        return skip_single_crc(r) && expect(r, End);
    return tag == End;
}

static int extract_bcj2_exe(const uint8_t *archive, size_t total,
                            uint8_t **output, size_t *output_size,
                            uint16_t *file_name, size_t name_capacity,
                            size_t *file_name_size)
{
    Reader header;
    uint64_t next_offset, next_size;
    size_t offset, packed[4], sizes[4], unpacked, count, tag, i, remaining;
    unsigned props[4];
    uint8_t *out;
    void *prob;
    int result = SZ_ERROR_DATA;
    *output = NULL;
    *output_size = 0;
    *file_name_size = 0;
    if (name_capacity)
        file_name[0] = 0;
    if (total < 32 || archive[6] != 0)
        return SZ_ERROR_DATA;
    memcpy(&next_offset, archive + 12, 8);
    memcpy(&next_size, archive + 20, 8);
    archive += 32;
    total -= 32;
    if (next_offset > total || next_size > total - (size_t)next_offset)
        return SZ_ERROR_DATA;
    header.p = archive + (size_t)next_offset;
    header.end = header.p + (size_t)next_size;

    /* 7-Zip single-file BCJ2: four packed streams, one folder. */
    if (!match(&header, "\x01\x04\x06", 3) || !number(&header, &offset) ||
        !expect(&header, 4) || !expect(&header, Size) || offset > next_offset)
        return SZ_ERROR_UNSUPPORTED;
    remaining = (size_t)next_offset - offset;
    for (i = 0; i < 4; ++i) {
        if (!number(&header, packed + i) || packed[i] > remaining)
            return SZ_ERROR_DATA;
        remaining -= packed[i];
    }
    if (!expect(&header, End) || !match(&header, "\x07\x0b\x01\x00", 4) ||
        !number(&header, &count) || !read_lzma_props(&header, props) ||
        !read_bcj2_layout(&header, count, props))
        return SZ_ERROR_UNSUPPORTED;
    if (!expect(&header, UnpackSize) || !number(&header, sizes))
        return SZ_ERROR_DATA;
    for (i = 1; i < count - 1; ++i)
        if (!number(&header, sizes + i))
            return SZ_ERROR_DATA;
    unpacked = sizes[0];
    if (count > 1 && !number(&header, &unpacked))
        return SZ_ERROR_DATA;
    if (!end_folder_info(&header) || !number(&header, &tag))
        return SZ_ERROR_DATA;
    if (tag == SubStreams) {
        if (!number(&header, &tag))
            return SZ_ERROR_DATA;
        if (tag == CRC) {
            if (!skip_single_crc(&header) || !expect(&header, End))
                return SZ_ERROR_DATA;
        } else if (tag != End)
            return SZ_ERROR_UNSUPPORTED;
        if (!number(&header, &tag))
            return SZ_ERROR_DATA;
    }
    if (tag != End || !single_file(&header, file_name, name_capacity, file_name_size))
        return SZ_ERROR_UNSUPPORTED;
    if (unpacked < 2 || unpacked > (1u << 30))
        return SZ_ERROR_DATA;
    out = malloc(unpacked);
    prob = malloc(6295552u);
    if (!out || !prob)
        result = SZ_ERROR_MEM;
    else
        result = decode_bcj2(archive + offset, packed, sizes, props,
                             (unsigned)count, out, unpacked, prob);
    if (!result && (out[0] != 'M' || out[1] != 'Z'))
        result = SZ_ERROR_DATA;
    free(prob);
    if (result)
        free(out);
    else {
        *output = out;
        *output_size = unpacked;
    }
    return result;
}
#endif

int sevenzip_extract_exe(const uint8_t *archive, size_t total,
                         uint8_t **output, size_t *output_size,
                         uint16_t *file_name, size_t name_capacity,
                         size_t *file_name_size)
{
#ifdef SFX_BCJ2
    return extract_bcj2_exe(archive, total, output, output_size,
                           file_name, name_capacity, file_name_size);
#else
    Reader header;
    uint64_t next_offset, next_size;
    size_t offset, packed[MAX_PACK_STREAMS], sizes[MAX_PACK_STREAMS];
    size_t unpacked, count, tag, num_packed, i, remaining;
    int has_crc;
    unsigned props[MAX_PACK_STREAMS];
    uint8_t *out;
    void *prob;
    int result = SZ_ERROR_DATA;
    *output = NULL;
    *output_size = 0;
    *file_name_size = 0;
    if (name_capacity)
        file_name[0] = 0;
    if (total < 32 || archive[6] != 0)
        return SZ_ERROR_DATA;
    memcpy(&next_offset, archive + 12, 8);
    memcpy(&next_size, archive + 20, 8);
    archive += 32;
    total -= 32;
    if (next_offset > total || next_size > total - (size_t)next_offset)
        return SZ_ERROR_DATA;
    header.p = archive + (size_t)next_offset;
    header.end = header.p + (size_t)next_size;

    /* Plain Header and one folder with either one or four packed streams. */
    if (!match(&header, "\x01\x04\x06", 3) || !number(&header, &offset) ||
        !number(&header, &num_packed) ||
        (num_packed != 1 && num_packed != MAX_PACK_STREAMS) ||
        !expect(&header, Size) || offset > next_offset)
        return SZ_ERROR_UNSUPPORTED;
    remaining = (size_t)next_offset - offset;
    for (i = 0; i < num_packed; ++i) {
        if (!number(&header, &packed[i]) || packed[i] > remaining)
            return SZ_ERROR_DATA;
        remaining -= packed[i];
    }
    if (!end_with_crc(&header, (int)num_packed, &has_crc) ||
        !match(&header, "\x07\x0b\x01\x00", 4) ||
        !number(&header, &count) || !read_lzma_props(&header, props))
        return SZ_ERROR_UNSUPPORTED;
#ifdef SFX_BCJ2
    if (num_packed == 4) {
        if (!read_bcj2_layout(&header, count, props))
            return SZ_ERROR_UNSUPPORTED;
    } else
#endif
    if ((count != 1 && count != 2) ||
        (count == 2 && !match(&header, "\x04\x03\x03\x01\x03\x01\x00", 7)))
        return SZ_ERROR_UNSUPPORTED;
    if (!expect(&header, UnpackSize) || !number(&header, sizes))
        return SZ_ERROR_DATA;
#ifdef SFX_BCJ2
    if (num_packed == 4)
        for (i = 1; i < count - 1; ++i)
            if (!number(&header, sizes + i))
                return SZ_ERROR_DATA;
#endif
    unpacked = sizes[0];
    if ((count > 1 && !number(&header, &unpacked)) ||
        (num_packed == 1 && count == 2 && unpacked != sizes[0]) ||
        !end_with_crc(&header, 1, &has_crc) || !number(&header, &tag))
        return SZ_ERROR_UNSUPPORTED;
    if (tag == SubStreams) {
        if (!number(&header, &tag))
            return SZ_ERROR_DATA;
        if (tag == NumUnpackStream && (!expect(&header, 1) || !number(&header, &tag)))
            return 4;
        if (tag == Size && !number(&header, &tag))
            return SZ_ERROR_DATA;
        if (tag == CRC && (skip_crc(&header, !has_crc) < 0 || !number(&header, &tag)))
            return SZ_ERROR_DATA;
        if (tag != End || !number(&header, &tag))
            return SZ_ERROR_DATA;
    }
    if (tag != End || !single_file(&header, file_name, name_capacity, file_name_size))
        return 4;
    if (unpacked < 2 || unpacked > (1u << 30))
        return SZ_ERROR_DATA;
    out = malloc(unpacked);
    prob = malloc(6295552u);
    if (!out || !prob)
        result = SZ_ERROR_MEM;
    else {
#ifdef SFX_BCJ2
        if (num_packed == 4)
            result = decode_bcj2(archive + offset, packed, sizes, props, (unsigned)count,
                                  out, unpacked, prob);
        else
#endif
        if (decode_lzma(archive + offset, packed[0], out, unpacked, props[0], prob))
            result = SZ_OK;
    }
    if (result == SZ_OK) {
        if (num_packed == 1 && count == 2) {
            UInt32 state;
            x86_Convert_Init(state);
            x86_Convert(out, unpacked, 0, &state, 0);
        }
        if (out[0] != 'M' || out[1] != 'Z')
            result = SZ_ERROR_DATA;
    }
    free(prob);
    if (result)
        free(out);
    else {
        *output = out;
        *output_size = unpacked;
    }
    return result;
#endif
}
