/* 固定为单文件、普通 7z Header 的 BCJ / BCJ2 SFX 解码入口。 */
#include "sevenzip_single.h"
#include "Bra.h"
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

extern int __cdecl lzma_static_x86_run(const uint8_t *, uint8_t *, void *,
    size_t, unsigned, unsigned, unsigned, const uint8_t *, uint8_t *);

static uint64_t le64(const uint8_t *p)
{
    uint64_t v;
    memcpy(&v, p, 8);
    return v;
}

static uint32_t le32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

/* 按当前 x86 EXE 单文件档限制读取 32 位值；归档至少再有 4 字节可读。 */
static int var32(const uint8_t **p, const uint8_t *file_end, size_t *value)
{
    uint32_t raw;
    unsigned first;
    SFX_CHECK((size_t)(file_end - *p) >= 4, 0);
    memcpy(&raw, *p, 4);
    first = raw & 255;
    if (!(first & 128)) {
        *value = first;
        ++*p;
    } else if (!(first & 64)) {
        *value = ((raw >> 8) & 255) | ((size_t)(first & 63) << 8);
        *p += 2;
    } else if (!(first & 32)) {
        *value = ((raw >> 8) & 65535) | ((size_t)(first & 31) << 16);
        *p += 3;
    } else if (!(first & 16)) {
        *value = (raw >> 8) | ((size_t)(first & 15) << 24);
        *p += 4;
    } else {
        SFX_CHECK(!(first & 16), 0);
        *value = (raw >> 8) | ((size_t)(first & 15) << 24);
        *p += 4;
    }
    return 1;
}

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

static int lzma_decode(const uint8_t *in, size_t packed, uint8_t *out,
                       size_t unpacked, unsigned prop, void *prob)
{
    SFX_CHECK(packed >= 5 && !*in, 0);
    return lzma_static_x86_run(in, out, prob, unpacked,
        prop % 9, (prop / 9) % 5, prop / 45, in + packed, out);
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
    SFX_CHECK(!((calls | jumps) & 3) && main <= total &&
              calls <= total - main && jumps == total - main - calls &&
              control_size >= 5, SZ_ERROR_DATA);
    main_out = out + calls + jumps;
    result = lzma_decode(data, packed[0], main_out, main,
                         props[coders == 4 ? 2 : 0], prob);
    SFX_CHECK(result, SZ_ERROR_DATA);
    if (coders == 4) {
        scratch = malloc(calls + jumps ? calls + jumps : 1);
        SFX_CHECK(scratch != NULL, SZ_ERROR_MEM);
        result = lzma_decode(s2, packed[2], scratch, calls, props[1], prob);
#ifdef SFX_DEBUG
        if (!result) {
            result = SZ_ERROR_DATA;
            goto done;
        }
#endif
        result = lzma_decode(s3, packed[3], scratch + calls, jumps, props[0], prob);
#ifdef SFX_DEBUG
        if (!result) {
            result = SZ_ERROR_DATA;
            goto done;
        }
#endif
        call = scratch;
        jump = scratch + calls;
        control = s1;
        control_size = packed[1];
    }
    result = Bcj2_Decode(main_out, main, call, calls, jump, jumps,
                         control, control_size, out, total);
#ifdef SFX_DEBUG
    if (result != SZ_OK)
        goto done;
#endif
#ifndef SFX_DEBUG
    result = SZ_OK;
#endif
done:
    free(scratch);
    return result;
}
#endif

int sevenzip_extract_exe(const uint8_t *archive, size_t total,
                         uint8_t **output, size_t *output_size,
                         uint16_t *file_name, size_t name_capacity,
                         size_t *file_name_size)
{
    const uint8_t *p, *end, *file_end, *packed_data;
    uint64_t next_offset, next_size;
    size_t pack_pos, num_packed, packed[STREAMS_MAX] = {0};
    size_t sizes[STREAMS_MAX] = {0}, unpacked, count, name_bytes, units, i;
    unsigned prop[STREAMS_MAX] = {0};
    int has_crc, result = SZ_ERROR_DATA, ok;
    unsigned tag;
    uint8_t *out;
    void *prob;

    *output = NULL;
    *output_size = *file_name_size = 0;
#ifdef SFX_TRACE
    sfx_parser_stage = 1;
#endif
    if (name_capacity)
        file_name[0] = 0;
    SFX_CHECK(total >= 32 && archive[6] == 0, SZ_ERROR_DATA);
    file_end = archive + total;
    next_offset = le64(archive + 12);
    next_size = le64(archive + 20);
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
    ok = var32(&p, file_end, &pack_pos);
    SFX_CHECK(ok, SZ_ERROR_UNSUPPORTED);
    ok = var32(&p, file_end, &num_packed);
#ifdef SFX_BCJ2
    SFX_CHECK(ok && (num_packed == 1 || num_packed == 4) && p != end &&
              *p == 9 && pack_pos <= next_offset, SZ_ERROR_UNSUPPORTED);
#else
    if (num_packed != 1)
        return SZ_ERROR_UNSUPPORTED;
    SFX_CHECK(ok && p != end && *p == 9 && pack_pos <= next_offset,
              SZ_ERROR_UNSUPPORTED);
#endif
    ++p;
    {
        size_t remaining = (size_t)next_offset - pack_pos;
        for (i = 0; i < num_packed; ++i) {
            ok = var32(&p, file_end, packed + i);
            SFX_CHECK(ok && packed[i] <= remaining, SZ_ERROR_DATA);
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
    ok = var32(&p, file_end, &count);
    SFX_CHECK(ok, SZ_ERROR_UNSUPPORTED);
    ok = lzma_props(&p, end, prop);
    SFX_CHECK(ok, SZ_ERROR_UNSUPPORTED);
#ifdef SFX_TRACE
    sfx_parser_stage = 4;
#endif

#ifdef SFX_BCJ2
    if (num_packed == 4) {
        SFX_CHECK(count == 2 || count == 4, SZ_ERROR_UNSUPPORTED);
        if (count == 4) {
            /* 两个附加 LZMA coder 描述各 10 字节，属性位于 +5、+15。 */
            SFX_CHECK((size_t)(end - p) >= 33 && p[5] < 225 && p[15] < 225,
                      SZ_ERROR_DATA);
            prop[1] = p[5];
            prop[2] = p[15];
            p += 20;
        }
        /* 校验 BCJ2 方法 ID 和流数，再按已知 Folder 拓扑长度越过连接表。 */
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
    ok = var32(&p, file_end, sizes);
    SFX_CHECK(ok, SZ_ERROR_DATA);
#ifdef SFX_BCJ2
    if (num_packed == 4 && count == 4) {
        ok = var32(&p, file_end, sizes + 1); SFX_CHECK(ok, SZ_ERROR_DATA);
        ok = var32(&p, file_end, sizes + 2); SFX_CHECK(ok, SZ_ERROR_DATA);
    }
#endif
    unpacked = sizes[0];
    if (count > 1) {
        ok = var32(&p, file_end, &unpacked);
        SFX_CHECK(ok, SZ_ERROR_DATA);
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
    ok = var32(&p, file_end, &i);
    SFX_CHECK(ok && i == 1, SZ_ERROR_UNSUPPORTED);
    /* 7-Zip 会在 Name 前写 Dummy(0x19) 填充；长度随头部对齐变化。 */
    if (p != end && *p == 0x19) {
        ++p;
        ok = var32(&p, file_end, &i);
        SFX_CHECK(ok && i <= (size_t)(end - p), SZ_ERROR_DATA);
        p += i;
    }
    SFX_CHECK(p != end && *p == 17, SZ_ERROR_UNSUPPORTED); ++p;
    ok = var32(&p, file_end, &name_bytes);
    SFX_CHECK(ok && name_bytes >= 11 && name_bytes <= (size_t)(end - p) &&
              p[0] == 0 && !((name_bytes - 1) & 1) &&
              name_bytes - 1 <= name_capacity * 2 &&
              !p[name_bytes - 2] && !p[name_bytes - 1], SZ_ERROR_UNSUPPORTED);
    units = name_bytes / 2 - 1;
    memcpy(file_name, p + 1, name_bytes - 1);
    for (i = 0; i < units; ++i)
        SFX_CHECK(file_name[i] && file_name[i] != L'\\' &&
                  file_name[i] != L'/' && file_name[i] != L':',
                  SZ_ERROR_UNSUPPORTED);
    SFX_CHECK(units >= 4 && (file_name[units - 4] | 32) == '.' &&
              (file_name[units - 3] | 32) == 'e' &&
              (file_name[units - 2] | 32) == 'x' &&
              (file_name[units - 1] | 32) == 'e', SZ_ERROR_UNSUPPORTED);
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
        ok = lzma_decode(packed_data, packed[0], out, sizes[0], prop[0], prob);
        SFX_CHECK(ok, SZ_ERROR_DATA);
        if (count == 2) {
            UInt32 state;
            x86_Convert_Init(state);
            x86_Convert(out, unpacked, 0, &state, 0);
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
