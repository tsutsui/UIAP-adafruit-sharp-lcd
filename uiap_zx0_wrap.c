/**
 * @file uiap_zx0_wrap.c
 * @brief Thin wrapper around ZX0 memory-to-memory decompression.
 *
 * This module isolates the rest of the program from the exact ZX0
 * decompressor implementation details.
 *
 * Current configuration:
 * - zx0_official.c provides zx0_decompress_memory()
 * - this wrapper exposes uiap_zx0_decompress_block()
 * - destination buffers are expected to be fixed-size UIAP block buffers
 *   (typically 192 bytes)
 */

#include <stdint.h>
#include <string.h>

#include "uiap_zx0.h"

/**
 * @brief Low-level ZX0 memory-to-memory decompressor.
 *
 * This symbol is provided by zx0_official.c.
 *
 * @param src Pointer to compressed data.
 * @param srclen Compressed size in bytes.
 * @param dst Destination buffer.
 * @param dstlen Destination buffer size in bytes.
 * @return 0 on success, non-zero on failure.
 */
int	zx0_decompress_memory(const uint8_t *src, uint16_t srclen,
	    uint8_t *dst, uint16_t dstlen);

/**
 * @brief Application-facing block decompression wrapper.
 *
 * This wrapper performs basic argument validation, clears the destination
 * buffer for easier debugging, and forwards to the actual ZX0 backend.
 *
 * @param src Pointer to compressed block.
 * @param srclen Compressed size in bytes.
 * @param dst Destination buffer.
 * @param dstlen Destination buffer size in bytes.
 * @return 0 on success, -1 on invalid arguments, or backend error code.
 *
 * @note For UIAP image display, dstlen is normally 192 bytes.
 */
int
uiap_zx0_decompress_block(const uint8_t *src, uint16_t srclen,
    uint8_t *dst, uint16_t dstlen)
{
	int rv;

	if (src == NULL || dst == NULL) {
		return -1;
	}
	if (dstlen == 0) {
		return -1;
	}

	/*
	 * This memset is useful while bringing the pipeline up and when
	 * debugging partially decoded output. If code size becomes critical,
	 * this is one of the first things that can be removed.
	 */
	memset(dst, 0, dstlen);

	rv = zx0_decompress_memory(src, srclen, dst, dstlen);
	if (rv != 0) {
		return rv;
	}

	return 0;
}

