/* 固定为单文件、普通 7z Header 的 BCJ / BCJ2 SFX 解码入口。 */
#include "sevenzip_single.h"
#ifdef SFX_BCJ2
#include "Bcj2.h"
#define STREAMS_MAX 4
#else
#define STREAMS_MAX 1
#endif
#include <stdlib.h>
#include <string.h>

#ifdef SFX_DEBUG
#define SFX_CHECK(condition, error) do { if (!(condition)) return (error); } while (0)
#else
#define SFX_CHECK(condition, error) ((void)0)
#endif
#ifdef SFX_TRACE
int sfx_parser_stage;
size_t sfx_parser_offset;
#endif

extern int __cdecl lzma_static_x86_run(const uint8_t *, size_t, uint8_t *,
    size_t, unsigned, void *);
extern void __cdecl x86_Decode(uint8_t *, size_t);

static uint32_t le32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

extern uint64_t __cdecl sevenzip_read_number_asm(const uint8_t **cursor);

/* 按固定规格直接调用汇编读取器，不做逐字段长度或范围检查。 */
#define VAR32(cursor) ((size_t)sevenzip_read_number_asm(&(cursor)))

/* CRC 只跳过；tag 和 End 固定紧邻本字段。 */
static int crc_end(const uint8_t **p, const uint8_t *end,
                   unsigned streams, int *has_crc)
{
    unsigned present = 0, bits;
#ifdef SFX_CRC_BITMAP
    unsigned i;
#endif
    SFX_CHECK(*p != end, 0);
    if (*(*p)++ == 0) {
        *has_crc = 0;
        return 1;
    }
    SFX_CHECK((*p)[-1] == 10 && *p != end, 0);
    if (*(*p)++)
        present = streams;
    else {
#ifdef SFX_CRC_BITMAP
        SFX_CHECK(*p != end, 0);
        bits = *(*p)++;
        for (i = 0; i < streams; ++i, bits <<= 1)
            present += bits >> 7;
#else
        SFX_CHECK(0, 0);
        ++*p; /* 未启用位图时，仅为 Release 的约定布局越过位图字节。 */
#endif
    }
    SFX_CHECK(present <= (size_t)(end - *p) / 4, 0);
    *p += present * 4;
    SFX_CHECK(*p != end, 0);
    bits = *(*p)++;
    SFX_CHECK(bits == 0, 0);
    *has_crc = 1;
    return 1;
}

static int lzma_props(const uint8_t **p, const uint8_t *end, unsigned *prop)
{
    /* 固定 LZMA1 coder ID/属性长度位于 +1..+4，属性字节位于 +5。 */
    SFX_CHECK((size_t)(end - *p) >= 10 && le32(*p) == 0x01010323 &&
              (*p)[4] == 5 && (*p)[5] < 225, 0);
    *prop = (*p)[5];
    *p += 10;
    return 1;
}

#ifdef SFX_BCJ2
static int bcj2_decode_streams(const uint8_t *data, const size_t *packed,
                              const size_t *sizes, const unsigned *props,
                              unsigned coders, uint8_t *out, size_t total,
                              void *prob)
{
    const uint8_t *s1 = data + packed[0];
    const uint8_t *s2 = s1 + packed[1];
    const uint8_t *s3 = s2 + packed[2];
    const uint8_t *call = s1, *jump = s2, *control = s3;
    size_t main = coders == 4 ? sizes[2] : sizes[0];
    size_t calls = coders == 4 ? sizes[1] : packed[1];
    size_t jumps = coders == 4 ? sizes[0] : packed[2];
    size_t control_size = coders == 4 ? packed[1] : packed[3];
    uint8_t *scratch = NULL, *main_out;
    int result = SZ_OK;
    SFX_CHECK(main <= total && calls <= (size_t)-1 - jumps &&
              control_size >= 5,
              SZ_ERROR_DATA);
    main_out = out + (total - main);
    SFX_CHECK(packed[0] >= 5 && !*data, SZ_ERROR_DATA);
    result = lzma_static_x86_run(data, packed[0], main_out, main,
                                 props[coders == 4 ? 2 : 0], prob);
    SFX_CHECK(result, SZ_ERROR_DATA);
    if (coders == 4) {
        scratch = malloc(calls + jumps ? calls + jumps : 1);
        SFX_CHECK(scratch != NULL, SZ_ERROR_MEM);
        result = lzma_static_x86_run(s2, packed[2], scratch, calls,
                                     props[1], prob);
        SFX_CHECK(result, SZ_ERROR_DATA);
        result = lzma_static_x86_run(s3, packed[3], scratch + calls, jumps,
                                     props[0], prob);
        SFX_CHECK(result, SZ_ERROR_DATA);
        call = scratch;
        jump = scratch + calls;
        control = s1;
    }
    result = Bcj2_Decode(main_out, main, call, calls, jump, jumps,
                         control, control_size, out, total);
#ifdef SFX_DEBUG
    if (result != SZ_OK) {
        free(scratch);
        return result;
    }
#else
    result = SZ_OK;
#endif
    free(scratch);
    return result;
}
#endif

#ifdef SFX_DEBUG
int sevenzip_extract_exe(const uint8_t *archive, size_t total,
                         uint8_t **output, size_t *output_size,
                         const uint8_t **file_name, size_t *file_name_size)
{
    const uint8_t *p, *end, *packed_data, *name_data;
    uint32_t next_offset, next_size;
    size_t pack_pos, num_packed, packed[STREAMS_MAX];
    size_t sizes[4], unpacked, count, name_bytes, units, i;
    unsigned prop[3];
    int has_crc, result = SZ_ERROR_DATA, ok;
    unsigned tag;
    uint8_t *out;
    void *prob;

    *output = NULL;
    *output_size = *file_name_size = 0;
    *file_name = NULL;
#ifdef SFX_TRACE
    sfx_parser_stage = 1;
#endif
    SFX_CHECK(total >= 32 && archive[6] == 0, SZ_ERROR_DATA);
    SFX_CHECK(le32(archive + 16) == 0 && le32(archive + 24) == 0,
              SZ_ERROR_DATA);
    next_offset = le32(archive + 12);
    next_size = le32(archive + 20);
    SFX_CHECK(next_offset <= total - 32 &&
              next_size <= total - 32 - (size_t)next_offset, SZ_ERROR_DATA);
    p = archive + 32 + (size_t)next_offset;
    end = p + (size_t)next_size;
#ifdef SFX_TRACE
    sfx_parser_stage = 2;
#endif

    /* Header/MainStreams/PackInfo/PackPos/NumPackStreams/Size。 */
    SFX_CHECK((size_t)(end - p) >= 3 && p[0] == 1 && p[1] == 4 && p[2] == 6,
              SZ_ERROR_UNSUPPORTED);
    p += 3;
    pack_pos = VAR32(p);
    num_packed = VAR32(p);
#ifdef SFX_BCJ2
    SFX_CHECK((num_packed == 1 || num_packed == 4) && p != end &&
              *p == 9 && pack_pos <= next_offset, SZ_ERROR_UNSUPPORTED);
#else
    if (num_packed != 1)
        return SZ_ERROR_UNSUPPORTED;
    SFX_CHECK(p != end && *p == 9 && pack_pos <= next_offset,
              SZ_ERROR_UNSUPPORTED);
#endif
    ++p;
    {
        size_t remaining = (size_t)next_offset - pack_pos;
        for (i = 0; i < num_packed; ++i) {
            packed[i] = VAR32(p);
            SFX_CHECK(packed[i] <= remaining, SZ_ERROR_DATA);
            remaining -= packed[i];
        }
    }
#ifdef SFX_TRACE
    sfx_parser_stage = 3;
#endif
    ok = crc_end(&p, end, (unsigned)num_packed, &has_crc);
    SFX_CHECK(ok && p != end && *p == 7, SZ_ERROR_UNSUPPORTED); ++p;
    SFX_CHECK(p != end && *p == 11, SZ_ERROR_UNSUPPORTED); ++p;
    SFX_CHECK(p != end && *p == 1, SZ_ERROR_UNSUPPORTED); ++p;
    SFX_CHECK(p != end && *p == 0, SZ_ERROR_UNSUPPORTED); ++p;
    count = VAR32(p);
    ok = lzma_props(&p, end, prop);
    SFX_CHECK(ok, SZ_ERROR_UNSUPPORTED);
#ifdef SFX_TRACE
    sfx_parser_stage = 4;
#endif

#ifdef SFX_BCJ2
    if (num_packed == 4) {
        SFX_CHECK(count == 2 || count == 4, SZ_ERROR_UNSUPPORTED);
        if (count == 4) {
            /* 额外两个 LZMA coder 属性分别位于两个 10 字节描述块的 +5。 */
            SFX_CHECK((size_t)(end - p) >= 37 &&
                      le32(p) == 0x01010323 && p[4] == 5 && p[5] < 225 &&
                      le32(p + 10) == 0x01010323 && p[14] == 5 &&
                      p[15] < 225, SZ_ERROR_UNSUPPORTED);
            prop[1] = p[5];
            prop[2] = p[15];
            p += 20;
        }
        /* BCJ2 coder ID 后按该已知拓扑跳过其流数/连接信息。 */
        SFX_CHECK((size_t)(end - p) >= (count == 2 ? 13 : 17), SZ_ERROR_DATA);
        SFX_CHECK(le32(p) == 0x01030314 && p[4] == 0x1b && p[5] == 4 &&
                  p[6] == 1, SZ_ERROR_UNSUPPORTED);
        p += count == 2 ? 13 : 17;
    } else
#endif
    {
        SFX_CHECK(count == 1 || count == 2, SZ_ERROR_UNSUPPORTED);
        if (count == 2) {
            SFX_CHECK((size_t)(end - p) >= 7, SZ_ERROR_DATA);
            SFX_CHECK(le32(p) == 0x01030304 && p[4] == 3 && p[5] == 1 &&
                      p[6] == 0, SZ_ERROR_UNSUPPORTED);
            p += 7;
        }
    }
#ifdef SFX_TRACE
    sfx_parser_stage = 5;
#endif

    /* UnpackSize list: one output per coder, then optional substream CRCs. */
    SFX_CHECK(p != end && *p == 12, SZ_ERROR_DATA); ++p;
    sizes[0] = VAR32(p);
#ifdef SFX_BCJ2
    if (num_packed == 4 && count == 4) {
        sizes[1] = VAR32(p);
        sizes[2] = VAR32(p);
    }
#endif
    unpacked = sizes[0];
    if (count > 1) {
        unpacked = VAR32(p);
    }
    ok = crc_end(&p, end, 1, &has_crc);
    SFX_CHECK(ok && p != end, SZ_ERROR_DATA);
    if (*p == 8) {
        ++p;
        SFX_CHECK(p != end, SZ_ERROR_DATA);
        if (*p == 10) {
            ++p;
            SFX_CHECK(p != end, SZ_ERROR_DATA);
            tag = *p++;
            if (tag) {
                if (!has_crc) {
                    SFX_CHECK((size_t)(end - p) >= 4, SZ_ERROR_DATA);
                    p += 4;
                }
            } else {
#ifdef SFX_CRC_BITMAP
                SFX_CHECK(p != end, SZ_ERROR_DATA);
                tag = *p++;
                if ((tag & 0x80) && !has_crc) {
                    SFX_CHECK((size_t)(end - p) >= 4, SZ_ERROR_DATA);
                    p += 4;
                }
#else
                SFX_CHECK(0, SZ_ERROR_UNSUPPORTED);
                ++p; /* 位图格式在该构建中不支持。 */
#endif
            }
            SFX_CHECK(p != end && *p == 0, SZ_ERROR_DATA); ++p;
        } else {
            tag = *p++;
            SFX_CHECK(tag == 0, SZ_ERROR_UNSUPPORTED);
        }
        SFX_CHECK(p != end && *p == 0, SZ_ERROR_DATA); ++p;
    } else {
        tag = *p++;
        SFX_CHECK(tag == 0, SZ_ERROR_DATA);
    }
#ifdef SFX_TRACE
    sfx_parser_stage = 6;
    sfx_parser_offset = (size_t)(p - archive);
#endif

    /* FilesInfo：固定单文件 Name 属性；其后属性不影响解压，故不解释。 */
    SFX_CHECK((size_t)(end - p) >= 2 && *p == 5, SZ_ERROR_UNSUPPORTED); ++p;
    i = VAR32(p);
    SFX_CHECK(i == 1, SZ_ERROR_UNSUPPORTED);
    /* 7-Zip 会在 Name 前写 Dummy(0x19) 填充；长度随头部对齐变化。 */
    if (p != end && *p == 0x19) {
        ++p;
        i = VAR32(p);
        SFX_CHECK(i <= (size_t)(end - p), SZ_ERROR_DATA);
        p += i;
    }
    SFX_CHECK(p != end && *p == 17, SZ_ERROR_UNSUPPORTED); ++p;
    name_bytes = VAR32(p);
    SFX_CHECK(name_bytes >= 11 && name_bytes <= (size_t)(end - p) &&
              p[0] == 0 && !((name_bytes - 1) & 1) &&
              !p[name_bytes - 2] && !p[name_bytes - 1], SZ_ERROR_UNSUPPORTED);
    units = name_bytes / 2 - 1;
    name_data = p + 1;
#ifdef SFX_DEBUG
    for (i = 0; i < units; ++i) {
        uint16_t ch;
        memcpy(&ch, name_data + i * 2, sizeof(ch));
        SFX_CHECK(ch && ch != L'\\' && ch != L'/' && ch != L':',
                  SZ_ERROR_UNSUPPORTED);
    }
    {
        uint16_t ext[4];
        SFX_CHECK(units >= 4, SZ_ERROR_UNSUPPORTED);
        memcpy(ext, name_data + (units - 4) * 2, sizeof(ext));
        SFX_CHECK((ext[0] | 32) == '.' && (ext[1] | 32) == 'e' &&
                  (ext[2] | 32) == 'x' && (ext[3] | 32) == 'e',
                  SZ_ERROR_UNSUPPORTED);
    }
#endif
    *file_name = name_data;
    *file_name_size = units;
#ifdef SFX_TRACE
    sfx_parser_stage = 7;
#endif
    SFX_CHECK(unpacked >= 2 && unpacked <= (1u << 30), SZ_ERROR_DATA);

    packed_data = archive + 32 + pack_pos;
    out = malloc(unpacked);
    prob = malloc(6295552u);
#ifdef SFX_DEBUG
    if (!out || !prob)
        result = SZ_ERROR_MEM;
    else
#endif
#ifdef SFX_BCJ2
    if (num_packed == 4)
        result = bcj2_decode_streams(packed_data, packed, sizes, prop,
                                     (unsigned)count, out, unpacked, prob);
    else
#endif
    {
        SFX_CHECK(packed[0] >= 5 && !*packed_data, SZ_ERROR_DATA);
        ok = lzma_static_x86_run(packed_data, packed[0], out,
                                 sizes[0], prop[0], prob);
        SFX_CHECK(ok, SZ_ERROR_DATA);
        if (count == 2) {
            x86_Decode(out, unpacked);
        }
        result = SZ_OK;
    }
#ifdef SFX_DEBUG
    if (result == SZ_OK && (out[0] != 'M' || out[1] != 'Z'))
        result = SZ_ERROR_DATA;
#endif
    free(prob);
#ifdef SFX_DEBUG
    if (result)
        free(out);
    else {
        *output = out;
        *output_size = unpacked;
    }
#else
    *output = out;
    *output_size = unpacked;
    result = SZ_OK;
#endif
    return result;
}
#else
/* Release 专用的定布局解析：只面向单文件、LZMA/BCJ/BCJ2 默认 Header。 */
int sevenzip_extract_exe(const uint8_t *archive, size_t total,
                         uint8_t **output, size_t *output_size,
                         const uint8_t **file_name, size_t *file_name_size)
{
    const uint8_t *p, *end, *packed_data, *name_data;
    size_t next_offset, next_size, num_packed, packed[4];
    size_t sizes[4], unpacked, count, name_bytes, i;
    unsigned prop[3];
    int ok, result = SZ_ERROR_DATA;
    uint8_t *out;
    void *prob;

    *output = NULL;
    *output_size = *file_name_size = 0;
    *file_name = NULL;
    SFX_CHECK(total >= 32 && archive[6] == 0, SZ_ERROR_DATA);
    next_offset = le32(archive + 12);
    next_size = le32(archive + 20);
    p = archive + 32 + next_offset;
    end = p + next_size;

    /* 固定 Header: PackPos=0, PackInfo, PackSize 列表。 */
    p += 3;
    ++p;
    num_packed = *p++;
    ++p;
    for (i = 0; i < num_packed; ++i)
        packed[i] = VAR32(p);
    if (*p == 0) ++p;
    ++p;

    /* UnpackInfo 的固定 coder 顺序：LZMA，可能接 BCJ 或 BCJ2。 */
    p += 3;
    count = *p++;
    ok = lzma_props(&p, end, prop);
    SFX_CHECK(ok, SZ_ERROR_UNSUPPORTED);
#ifdef SFX_BCJ2
    if (num_packed == 4) {
        if (count == 4) {
            prop[1] = p[5];
            prop[2] = p[15];
            p += 20;
        }
        p += count == 2 ? 13 : 17;
    } else
#endif
    if (count == 2) {
        p += 7;
    }

    /* 读取 coder 的输出长度，再跳过本布局的 StreamsInfo CRC 字段。 */
    ++p;
    sizes[0] = VAR32(p);
#ifdef SFX_BCJ2
    if (num_packed == 4 && count == 4) {
        sizes[1] = VAR32(p);
        sizes[2] = VAR32(p);
    }
#endif
    unpacked = count > 1 ? VAR32(p) : sizes[0];
    p += 12;
    if (*p == 0x19) {
        ++p;
        name_bytes = VAR32(p);
        p += name_bytes;
    }
    ++p;
    name_bytes = VAR32(p);
    name_data = p + 1;
    *file_name = name_data;
    *file_name_size = name_bytes / 2 - 1;

    packed_data = archive + 32;
    out = malloc(unpacked);
    prob = malloc(6295552u);
#ifdef SFX_BCJ2
    if (num_packed == 4)
        result = bcj2_decode_streams(packed_data, packed, sizes, prop,
                                     (unsigned)count, out, unpacked, prob);
    else
#endif
    {
        ok = lzma_static_x86_run(packed_data, packed[0], out,
                                 sizes[0], prop[0], prob);
        SFX_CHECK(ok, SZ_ERROR_DATA);
        if (count == 2)
            x86_Decode(out, unpacked);
        result = SZ_OK;
    }
    *output = out;
    *output_size = unpacked;
    return result;
}
#endif
