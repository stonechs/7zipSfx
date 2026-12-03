#ifndef SEVENZIP_SINGLE_H
#define SEVENZIP_SINGLE_H
#include <stddef.h>
#include <stdint.h>

/* Caller owns *output via free() on success. The input starts at the 7z signature. */
int sevenzip_extract_exe(const uint8_t *archive, size_t archive_size,
                         uint8_t **output, size_t *output_size,
                         uint16_t *file_name, size_t name_capacity,
                         size_t *file_name_size);
#endif
