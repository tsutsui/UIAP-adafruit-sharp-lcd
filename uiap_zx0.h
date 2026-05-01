/**
 * @file uiap_zx0.h
 * @brief ZX0 decompression wrapper interface for UIAP image blocks.
 *
 * This header exposes a stable decompression API used by uiap_image.c.
 * The implementation may wrap the official ZX0 C decompressor or be replaced
 * later by a smaller target-specific decoder.
 */

#ifndef UIAP_ZX0_H
#define UIAP_ZX0_H

#include <stdint.h>

/**
 * @brief Decompress one ZX0-compressed image block.
 *
 * @param src Pointer to compressed block data.
 * @param srclen Compressed block size in bytes.
 * @param dst Destination buffer.
 * @param dstlen Destination size in bytes.
 * @return 0 on success, non-zero on failure.
 *
 * @note Current intended dstlen is 192 bytes
 *       (12 bytes/line * 16 lines/block).
 */
int	uiap_zx0_decompress_block(const uint8_t *src, uint16_t srclen,
	    uint8_t *dst, uint16_t dstlen);

#endif /* UIAP_ZX0_H */
