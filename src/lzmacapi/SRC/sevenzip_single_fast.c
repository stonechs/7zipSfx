/* Single-file 7z parser adapted from smolnes lzmacapi. */
#include "sevenzip_single.h"
#include "7zCrc.h"
#include "Bra.h"
#include <stdlib.h>
#include <string.h>

enum { End, Header, ArchiveProperties, AdditionalStreams, MainStreams,
       Files, Pack, Unpack, SubStreams, Size, CRC, Folder, UnpackSize,
       NumUnpackStream, EmptyStream, EmptyFile, Anti, Name, EncodedHeader = 23 };
enum { BadArchive = 2, Unsupported = 4, BadCRC = 3, NoMemory = 8 };

typedef struct {
    const uint8_t *p;
    size_t left;
} Cursor;

typedef struct {
    size_t offset, packed, unpacked;
    uint32_t pack_crc, folder_crc, file_crc;
    unsigned pack_crc_defined, folder_crc_defined, file_crc_defined;
    unsigned props, bcj;
} FastFolder;

extern int __cdecl lzma_static_x86_run(const uint8_t *, uint8_t *, void *,
    size_t, unsigned, unsigned, unsigned, const uint8_t *, uint8_t *);

static const uint8_t *take(Cursor *c, size_t n)
{
    const uint8_t *p = c->p;
    if (n > c->left)
        return NULL;
    c->p += n;
    c->left -= n;
    return p;
}

static unsigned read_byte(Cursor *c)
{
    const uint8_t *p = take(c, 1);
    return p ? *p : 256;
}

/* Decode full 7z integers and reject values that cannot be represented on x86. */
static int number(Cursor *c, size_t *value)
{
    unsigned first = read_byte(c), mask = 128, shift = 0;
    uint64_t n = 0;
    if (first > 255)
        return 0;
    while (first & mask) {
        unsigned b = read_byte(c);
        if (b > 255)
            return 0;
        n |= (uint64_t)b << shift;
        shift += 8;
        mask >>= 1;
    }
    if (mask)
        n |= (uint64_t)(first & (mask - 1)) << shift;
    *value = (size_t)n;
    return n == *value;
}

static int expect(Cursor *c, size_t expected)
{
    size_t value;
    return number(c, &value) && value == expected;
}

static int skip_property(Cursor *c)
{
    size_t len;
    return number(c, &len) && take(c, len);
}

static uint32_t le32(const uint8_t *p)
{
    uint32_t n;
    memcpy(&n, p, 4);
    return n;
}

static int digest(Cursor *c, unsigned *defined, uint32_t *value)
{
    unsigned all = read_byte(c);
    const uint8_t *p;
    if (all > 1)
        return 0;
    *defined = all;
    if (!all) {
        unsigned bits = read_byte(c);
        if (bits > 255)
            return 0;
        *defined = bits >> 7;
    }
    if (!*defined)
        return 1;
    p = take(c, 4);
    if (!p)
        return 0;
    *value = le32(p);
    return 1;
}

static int streams(Cursor *c, FastFolder *f)
{
    size_t count, tag, filtered_size;
    const uint8_t *p;
    if (!expect(c, Pack) || !number(c, &f->offset) || !expect(c, 1) ||
        !expect(c, Size) || !number(c, &f->packed))
        return 0;
    if (!number(c, &tag))
        return 0;
    if (tag == CRC && digest(c, &f->pack_crc_defined, &f->pack_crc))
        tag = read_byte(c);
    if (tag != End || !expect(c, Unpack) || !expect(c, Folder) ||
        !expect(c, 1) || read_byte(c) != 0 || !number(c, &count) ||
        (count != 1 && count != 2))
        return 0;

    /* The LZMA1 coder has three method bytes and five property bytes. */
    if (read_byte(c) != 0x23 || !(p = take(c, 3)) ||
        memcmp(p, "\x03\x01\x01", 3) || !expect(c, 5) || !(p = take(c, 5)))
        return 0;
    f->props = *p;
    f->bcj = count == 2;
    if (f->bcj && (read_byte(c) != 4 || !(p = take(c, 4)) ||
        memcmp(p, "\x03\x03\x01\x03", 4) || !expect(c, 1) || !expect(c, 0)))
        return 0;
    if (!expect(c, UnpackSize) || !number(c, &f->unpacked))
        return 0;
    if (f->bcj && (!number(c, &filtered_size) || filtered_size != f->unpacked))
        return 0;
    if (!number(c, &tag))
        return 0;
    if (tag == CRC && digest(c, &f->folder_crc_defined, &f->folder_crc))
        tag = read_byte(c);
    if (tag != End || !number(c, &tag))
        return 0;
    if (tag != SubStreams)
        return tag == End;
    if (!number(c, &tag))
        return 0;
    if (tag == NumUnpackStream && (!expect(c, 1) || !number(c, &tag)))
        return 0;
    /* The single substream inherits the folder size and, if present, its CRC. */
    if (tag == Size && !number(c, &tag))
        return 0;
    if (tag == CRC) {
        if (f->folder_crc_defined) {
            if (read_byte(c) > 1)
                return 0;
        } else if (!digest(c, &f->file_crc_defined, &f->file_crc)) {
            return 0;
        }
        tag = read_byte(c);
    }
    return tag == End && expect(c, End);
}

static int exe_name(const uint8_t *p, size_t len)
{
    size_t i;
    if (len < 13 || !(len & 1) || *p++ != 0)
        return 0;
    --len;
    for (i = 0; i + 2 < len; i += 2) {
        unsigned ch = p[i] | ((unsigned)p[i + 1] << 8);
        if (!ch || ch == '/' || ch == '\\' || ch == ':')
            return 0;
    }
    return p[len - 2] == 0 && p[len - 1] == 0 &&
        p[len - 10] == '.' && (p[len - 8] | 32) == 'e' &&
        (p[len - 6] | 32) == 'x' && (p[len - 4] | 32) == 'e' &&
        !(p[len - 9] | p[len - 7] | p[len - 5] | p[len - 3]);
}

static int files(Cursor *c)
{
    size_t id = Name, len;
    int named = 0;
    if (!expect(c, Files) || !expect(c, 1))
        return 0;
    while (number(c, &id) && id != End) {
        const uint8_t *p;
        if (!number(c, &len) || !(p = take(c, len)))
            return 0;
        if (id == Name) {
            if (named || !exe_name(p, len))
                return 0;
            named = 1;
        } else if (id == EmptyStream || id == EmptyFile || id == Anti) {
            return 0;
        }
    }
    return named && id == End && expect(c, End) && !c->left;
}

static int decode_folder(const uint8_t *data, size_t limit, const FastFolder *f,
                         uint8_t **out, size_t max_output)
{
    const uint8_t *packed;
    uint8_t *output;
    void *prob;
    unsigned prop = f->props, crc;
    int ok;
    if (f->offset > limit || f->packed > limit - f->offset || f->packed < 5 ||
        !f->unpacked || f->unpacked > max_output || prop >= 225)
        return BadArchive;
    packed = data + f->offset;
    if (*packed)
        return BadArchive;
    if (f->pack_crc_defined && CrcCalc(packed, f->packed) != f->pack_crc)
        return BadCRC;
    output = malloc(f->unpacked);
    prob = malloc(6295552u);
    ok = NoMemory;
    if (output && prob) {
        ok = BadArchive;
        if (lzma_static_x86_run(packed, output, prob, f->unpacked, prop % 9,
                (prop / 9) % 5, prop / 45, packed + f->packed, output)) {
            if (f->bcj) {
                UInt32 state;
                x86_Convert_Init(state);
                x86_Convert(output, f->unpacked, 0, &state, 0);
            }
            crc = CrcCalc(output, f->unpacked);
            ok = ((f->folder_crc_defined && crc != f->folder_crc) ||
                  (f->file_crc_defined && crc != f->file_crc)) ? BadCRC : 0;
        }
    }
    free(prob);
    if (ok)
        free(output);
    else
        *out = output;
    return ok;
}

int sevenzip_extract_exe(const uint8_t *archive, size_t total,
                         uint8_t **output, size_t *output_size)
{
    Cursor head;
    FastFolder folder = {0};
    uint8_t *decoded_header = NULL;
    size_t offset, size, tag, data_limit;
    int res = BadArchive;
    *output = NULL;
    *output_size = 0;
    if (total < 32 || memcmp(archive, "7z\xbc\xaf\x27\x1c", 6) || archive[6] ||
        CrcCalc(archive + 12, 20) != le32(archive + 8) ||
        le32(archive + 16) || le32(archive + 24))
        return BadArchive;
    offset = le32(archive + 12);
    size = le32(archive + 20);
    total -= 32;
    archive += 32;
    if (offset > total || size > total - offset || !size)
        return BadArchive;
    head.p = archive + offset;
    head.left = size;
    if (CrcCalc(head.p, size) != le32(archive - 4))
        return BadCRC;
    data_limit = offset;
    if (!number(&head, &tag))
        return BadArchive;
    if (tag == EncodedHeader) {
        if (!streams(&head, &folder) || head.left || folder.bcj)
            return Unsupported;
        res = decode_folder(archive, offset, &folder, &decoded_header, 1u << 20);
        if (res)
            return res;
        data_limit = folder.offset;
        head.p = decoded_header;
        head.left = folder.unpacked;
        memset(&folder, 0, sizeof(folder));
        tag = read_byte(&head);
    }
    res = Unsupported;
    if (tag != Header || !number(&head, &tag))
        goto finish;
    if (tag == ArchiveProperties) {
        while (number(&head, &tag) && tag != End)
            if (!skip_property(&head))
                goto finish;
        if (tag != End || !number(&head, &tag))
            goto finish;
    }
    if (tag == MainStreams && streams(&head, &folder) && files(&head)) {
        res = decode_folder(archive, data_limit, &folder, output, 1u << 30);
        if (!res)
            *output_size = folder.unpacked;
    }
finish:
    free(decoded_header);
    return res;
}
