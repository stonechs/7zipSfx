#ifndef SEVENZIP_SINGLE_H
#define SEVENZIP_SINGLE_H
#include <stddef.h>
#include <stdint.h>

/* 成功时调用方用 free() 释放 *output；file_name 指向 archive 内的 UTF-16LE 名称。 */
/* file_name 在调用方解除 archive 映射前有效；archive 从 7z 签名开始。 */
int sevenzip_extract_exe(const uint8_t *archive, size_t archive_size,
                         uint8_t **output, size_t *output_size,
                         const uint8_t **file_name, size_t *file_name_size);
#endif
