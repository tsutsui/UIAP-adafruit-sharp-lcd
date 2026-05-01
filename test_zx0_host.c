/*
 * test_zx0_host.c
 *
 * Host-side UIAP ZX0 decode test.
 *
 * Intended environment:
 *   NetBSD/i386 (or any normal host C environment)
 *
 * Build example:
 *   cc -Wall -Wextra -O2 -o test_zx0_host \
 *       test_zx0_host.c uiap_zx0_wrap.c zx0_official.c image_data.c
 */

#include <sys/types.h>

#include <err.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "uiap_image.h"
#include "uiap_zx0.h"

extern const uint8_t image_data[];
extern const unsigned int image_data_len;

#define UIAP_TOTAL_RAW_BYTES \
	(UIAP_IMG_WIDTH_BYTES * UIAP_IMG_HEIGHT_LINES)

static void
dump_hex_rows(const uint8_t *buf, size_t width_bytes, size_t height)
{
	size_t y;
	size_t x;

	for (y = 0; y < height; y++) {
		(void)printf("%03zu:", y);
		for (x = 0; x < width_bytes; x++) {
			(void)printf(" %02x", buf[y * width_bytes + x]);
		}
		(void)printf("\n");
	}
}

static void
dump_ascii_rows_msb(const uint8_t *buf, size_t width_bytes, size_t height)
{
	size_t y;
	size_t xb;
	int bit;

	for (y = 0; y < height; y++) {
		for (xb = 0; xb < width_bytes; xb++) {
			uint8_t v;

			v = buf[y * width_bytes + xb];
			for (bit = 7; bit >= 0; bit--) {
				(void)putchar((v & (1U << bit)) != 0 ? '#' : '.');
			}
		}
		(void)putchar('\n');
	}
}

static void
dump_ascii_rows_lsb(const uint8_t *buf, size_t width_bytes, size_t height)
{
	size_t y;
	size_t xb;
	int bit;

	for (y = 0; y < height; y++) {
		for (xb = 0; xb < width_bytes; xb++) {
			uint8_t v;

			v = buf[y * width_bytes + xb];
			for (bit = 0; bit < 8; bit++) {
				(void)putchar((v & (1U << bit)) != 0 ? '#' : '.');
			}
		}
		(void)putchar('\n');
	}
}

static void
write_pbm_p4(const char *path, const uint8_t *buf, size_t width_bytes,
    size_t width_pixels, size_t height)
{
	FILE *fp;
	size_t y;

	fp = fopen(path, "wb");
	if (fp == NULL) {
		err(1, "fopen: %s", path);
	}

	(void)fprintf(fp, "P4\n%zu %zu\n", width_pixels, height);

	for (y = 0; y < height; y++) {
		if (fwrite(buf + y * width_bytes, 1, width_bytes, fp) !=
		    width_bytes) {
			(void)fclose(fp);
			err(1, "fwrite: %s", path);
		}
	}

	if (fclose(fp) != 0) {
		err(1, "fclose: %s", path);
	}
}

static int
decode_all_blocks(const struct uiap_zx0_image *img, uint8_t *raw)
{
	uint8_t blockbuf[UIAP_IMG_WIDTH_BYTES * UIAP_IMG_BLOCK_LINES];
	const uint8_t *cp;
	size_t rawpos;
	unsigned int block;

	cp = img->data;
	rawpos = 0;

	for (block = 0; block < img->block_count; block++) {
		uint16_t packed_len;
		int rv;

		packed_len = img->packed_size[block];
		if (packed_len == 0) {
			warnx("block %u: packed size is zero", block);
			return -1;
		}

		rv = uiap_zx0_decompress_block(cp, packed_len,
		    blockbuf, sizeof(blockbuf));
		if (rv != 0) {
			warnx("block %u: decode failed: %d", block, rv);
			return -1;
		}

		memcpy(raw + rawpos, blockbuf, sizeof(blockbuf));
		rawpos += sizeof(blockbuf);
		cp += packed_len;
	}

	if (rawpos != UIAP_TOTAL_RAW_BYTES) {
		warnx("decoded size mismatch: got %zu expected %u",
		    rawpos, (unsigned int)UIAP_TOTAL_RAW_BYTES);
		return -1;
	}

	return 0;
}

static int
validate_image_header(const struct uiap_zx0_image *img)
{
	if (img == NULL) {
		warnx("img is NULL");
		return -1;
	}

	if (img->magic[0] != UIAP_IMG_MAGIC0 ||
	    img->magic[1] != UIAP_IMG_MAGIC1 ||
	    img->magic[2] != UIAP_IMG_MAGIC2 ||
	    img->magic[3] != UIAP_IMG_MAGIC3) {
		warnx("bad magic: %02x %02x %02x %02x",
		    img->magic[0], img->magic[1],
		    img->magic[2], img->magic[3]);
		return -1;
	}

	if (img->width_bytes != UIAP_IMG_WIDTH_BYTES) {
		warnx("bad width_bytes: %u", img->width_bytes);
		return -1;
	}
	if (img->height_lines != UIAP_IMG_HEIGHT_LINES) {
		warnx("bad height_lines: %u", img->height_lines);
		return -1;
	}
	if (img->block_lines != UIAP_IMG_BLOCK_LINES) {
		warnx("bad block_lines: %u", img->block_lines);
		return -1;
	}
	if (img->block_count != UIAP_IMG_BLOCK_COUNT) {
		warnx("bad block_count: %u", img->block_count);
		return -1;
	}

	return 0;
}

int
main(int argc, char *argv[])
{
	const struct uiap_zx0_image *img;
	uint8_t *raw;
	size_t i;

	img = (const struct uiap_zx0_image *)image_data;

	(void)argc;
	(void)argv;

	if (validate_image_header(img) != 0) {
		return 1;
	}

	(void)printf("image_data_len = %u\n", image_data_len);
	(void)printf("width_bytes     = %u\n", img->width_bytes);
	(void)printf("height_lines    = %u\n", img->height_lines);
	(void)printf("block_lines     = %u\n", img->block_lines);
	(void)printf("block_count     = %u\n", img->block_count);
	(void)printf("top_pad_lines   = %u\n", img->top_pad_lines);
	(void)printf("bottom_pad_lines= %u\n", img->bottom_pad_lines);
	(void)printf("left_pad_bytes  = %u\n", img->left_pad_bytes);
	(void)printf("right_pad_bytes = %u\n", img->right_pad_bytes);

	for (i = 0; i < UIAP_IMG_BLOCK_COUNT; i++) {
		(void)printf("packed_size[%zu] = %u\n",
		    i, img->packed_size[i]);
	}

	raw = malloc(UIAP_TOTAL_RAW_BYTES);
	if (raw == NULL) {
		err(1, "malloc");
	}
	memset(raw, 0, UIAP_TOTAL_RAW_BYTES);

	if (decode_all_blocks(img, raw) != 0) {
		free(raw);
		return 1;
	}

	(void)printf("\n== HEX DUMP (all rows) ==\n");
	dump_hex_rows(raw, UIAP_IMG_WIDTH_BYTES, UIAP_IMG_HEIGHT_LINES);

	(void)printf("\n== ASCII DUMP (MSB-first within each byte) ==\n");
	dump_ascii_rows_msb(raw, UIAP_IMG_WIDTH_BYTES, UIAP_IMG_HEIGHT_LINES);

	(void)printf("\n== ASCII DUMP (LSB-first within each byte) ==\n");
	dump_ascii_rows_lsb(raw, UIAP_IMG_WIDTH_BYTES, UIAP_IMG_HEIGHT_LINES);

	write_pbm_p4("decoded_image_data.pbm",
	    raw, UIAP_IMG_WIDTH_BYTES, UIAP_IMG_WIDTH_BYTES * 8,
	    UIAP_IMG_HEIGHT_LINES);

	free(raw);

	return 0;
}
