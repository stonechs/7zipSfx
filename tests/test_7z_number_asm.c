#include <stdint.h>
#include <stdio.h>

extern uint64_t __cdecl sevenzip_read_number_asm(const uint8_t **cursor);

static int check(unsigned extra, uint64_t value)
{
    uint8_t bytes[9];
    const uint8_t *cursor = bytes;
    uint64_t got;
    unsigned i;

    if (extra == 8) {
        bytes[0] = 0xff;
        for (i = 0; i < 8; ++i)
            bytes[i + 1] = (uint8_t)(value >> (8 * i));
    } else {
        unsigned payload_bits = 7 - extra;
        uint64_t payload_mask = payload_bits
            ? ((UINT64_C(1) << payload_bits) - 1) : 0;

        bytes[0] = (uint8_t)((0xffu << (8 - extra)) |
                             ((value >> (8 * extra)) & payload_mask));
        for (i = 0; i < extra; ++i)
            bytes[i + 1] = (uint8_t)(value >> (8 * i));
    }

    got = sevenzip_read_number_asm(&cursor);
    if (got != value || cursor != bytes + extra + 1) {
        printf("FAIL: extra=%u expected=%08x%08x got=%08x%08x advance=%u\n",
               extra, (unsigned)(value >> 32), (unsigned)value,
               (unsigned)(got >> 32), (unsigned)got,
               (unsigned)(cursor - bytes));
        return 1;
    }
    return 0;
}

int main(void)
{
    unsigned extra;
    const uint64_t pattern = UINT64_C(0x0123456789abcdef);

    for (extra = 0; extra <= 8; ++extra) {
        unsigned bits = extra == 8 ? 64 : 7 + 7 * extra;
        uint64_t maximum = bits == 64
            ? UINT64_MAX : ((UINT64_C(1) << bits) - 1);

        if (check(extra, 0) || check(extra, maximum) ||
            check(extra, pattern & maximum))
            return 1;
    }

    puts("PASS: all 1..9-byte 7z UINT64 forms and cursor advances");
    return 0;
}
