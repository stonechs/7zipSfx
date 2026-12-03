/* 有边界检查的精简 7z 头读取器；只实现本 SFX 需要的固定布局。 */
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

/* 这些序号就是 7z 的 NID 属性编号：Name=0x11，End=0。 */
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

/*
 * 读取 7z 变长 UINT64。首字节的高位个数表示后续字节数；
 * 本 x86 版只接受 size_t 可表示的值，并拒绝非零高位溢出。
 */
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

/* 返回 -1 表示截断，0 表示没有 CRC，1 表示已跳过 CRC。 */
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
        /* AllAreDefined=0 后跟位图；每条流占一位，按高位到低位读取。 */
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
    /* FilesInfo: 必须恰好一个文件。Name 数据为 External=0 + UTF-16LE。 */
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
            /* 拒绝外置名称、重复 Name、奇数字节长度；最后一个 UTF-16 单元须为 NUL。 */
            if (found || length < 11 || p[0] != 0 || ((length - 1) & 1))
                return 0;
            units = (length - 1) / 2;
            if (units > capacity || p[length - 2] || p[length - 1])
                return 0;
            memcpy(name, p + 1, length - 1);
            --units;
            if (units < 4)
                return 0;
            /* 只允许 basename，避免归档名称把输出重定向到临时目录之外。 */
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
    /*
     * 这 5 个固定字节描述一个简单 LZMA coder：
     *   23       = ID 长度 3 + 有属性；简单 coder 默认 1 入 1 出
     *   03 01 01 = LZMA 方法 ID（7z 按大端字节序列化，数值为 0x030101）
     *   05       = 后面有 5 字节 LZMA 属性，下一段代码读取属性值
     */
    if (!match(r, "\x23\x03\x01\x01\x05", 5) || !(p = take(r, 5)) || *p >= 225)
        return 0;
    *props = *p;
    return 1;
}

static int decode_lzma(const uint8_t *in, size_t packed, uint8_t *out,
                       size_t unpacked, unsigned props, void *prob)
{
    /* 7z LZMA 流前 5 字节是 range coder 初始化；其后才是压缩数据。 */
    return packed >= 5 && !*in && lzma_static_x86_run(in, out, prob, unpacked,
        props % 9, (props / 9) % 5, props / 45, in + packed, out);
}

#ifdef SFX_BCJ2
static int decode_bcj2(const uint8_t *data, const size_t *packed,
                       const size_t *sizes, const unsigned *props,
                       unsigned count, uint8_t *out, size_t total, void *prob)
{
    /* PackInfo 中四段数据按 main、CALL、JUMP、control 的固定顺序排列。 */
    const uint8_t *stream[4];
    const uint8_t *call_out, *jump_out, *control;
    size_t i, main, calls, jumps, control_size;
    uint8_t *scratch = NULL, *main_out;
    int res = SZ_ERROR_DATA;
    stream[0] = data;
    for (i = 1; i < 4; ++i)
        stream[i] = stream[i - 1] + packed[i - 1];
    /* 两种已验证布局：count=2 时仅 main 用 LZMA；count=4 时 CALL/JUMP 也用 LZMA。 */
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
    /*
     * Folder 里的 BCJ2 coder 描述：
     *   14             = 方法 ID 长度 4，非简单 coder（后面带流数量）
     *   03 03 01 1B    = BCJ2 方法 ID 0x0303011B
     *   04 01          = BCJ2 有 4 个输入流、1 个输出流
     * 接下来是 Folder 的绑定对和打包流索引。两组数组是 7-Zip
     * 已验证输出的完整连接布局签名，不是 BCJ2 压缩数据，也不代表通用拓扑。
     * raw_bonds 对应 count=2（CALL/JUMP/control 直存）；auto_bonds 对应
     * count=4（CALL/JUMP 另经 LZMA，control 直存）。
     */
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
    /*
     * 下面两个数组不是压缩流内容，而是 Folder 中编码器的连接描述。
     * C 字符串里的每个 \xNN 是一个十六进制字节。raw_bonds 展开为
     * 01 00 00 02 03 04：01 00 是 (InIndex=1, OutIndex=0) 绑定对，
     * 00 02 03 04 是四个 packed stream 的索引。绑定对数量由总输出流数推得，
     * 不单独写入。auto_bonds 的 05 00、04 01、03 02 是三个绑定对，
     * 02 06 01 00 是四个 packed stream 的索引。数组含有 00，因此必须用
     * 显式长度 match，不能用 strlen；这里整段匹配已验证布局，不构造任意编码器图。
     */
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

    /*
     * 7z 普通头的固定前缀：
     *   01 = Header，04 = MainStreamsInfo，06 = PackInfo
     * 后面依次是 PackPos、NumPackStreams=4、4 个长度、PackInfo 的 End。
     */
    if (!match(&header, "\x01\x04\x06", 3) || !number(&header, &offset) ||
        !expect(&header, 4) || !expect(&header, Size) || offset > next_offset)
        return SZ_ERROR_UNSUPPORTED;
    remaining = (size_t)next_offset - offset;
    for (i = 0; i < 4; ++i) {
        if (!number(&header, packed + i) || packed[i] > remaining)
            return SZ_ERROR_DATA;
        remaining -= packed[i];
    }
    /* 07=UnpackInfo，0B=Folder，01=一个 Folder，00=Folder 描述直接在头中。 */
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

    /* 普通 Header、MainStreamsInfo、PackInfo；Folder 中只接收单 Folder。 */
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
    /* 07=UnpackInfo，0B=Folder，01=Folder 数，00=内嵌 Folder。 */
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
    /* 04 03 03 01 03 = BCJ coder 描述；01 为 1 字节属性，00 是属性值。 */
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
