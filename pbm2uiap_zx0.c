/**
 * @file pbm2uiap_zx0.c
 * @brief Host-side PBM to UIAP ZX0 image converter.
 *
 * This tool converts a monochrome PBM P4 image into a C array
 * compatible with struct uiap_zx0_image.  The input image may be either
 * 160x90 or 90x160.
 *
 * Processing steps:
 * - read PBM P4
 * - rotate 160x90 input clockwise to 90x160, or keep 90x160 input as-is
 * - pack each 90-dot line to 12 bytes
 * - split into 16-line / 192-byte blocks
 * - compress each block with in-memory ZX0 helper
 * - emit C source
 */

#include <ctype.h>
#include <err.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "zx0_official.c"

#define SRC_W                    160
#define SRC_H                    90

#define ROT_W                    90
#define ROT_H                    160

#define PBM_MAX_W                SRC_W
#define PBM_MAX_H                ROT_H

#define UIAP_IMG_WIDTH_BYTES     12
#define UIAP_IMG_HEIGHT_LINES    160
#define UIAP_IMG_BLOCK_LINES     40
#define UIAP_IMG_BLOCK_COUNT     4
#define UIAP_BLOCK_RAW_BYTES \
	(UIAP_IMG_WIDTH_BYTES * UIAP_IMG_BLOCK_LINES)

#define UIAP_TOP_PAD_LINES       4
#define UIAP_BOTTOM_PAD_LINES    4
#define UIAP_LEFT_PAD_BYTES      3
#define UIAP_RIGHT_PAD_BYTES     3

/**
 * @struct packed_block
 * @brief Temporary host-side compressed block buffer.
 */
#define UIAP_BLOCK_COMP_MAX      (UIAP_BLOCK_RAW_BYTES * 2)

struct packed_block {
	uint8_t data[UIAP_BLOCK_COMP_MAX];
	size_t len;
};

/**
 * @brief Print usage and terminate.
 *
 * @param progname Program name used in the usage message.
 */
static void
usage(const char *progname)
{
	fprintf(stderr,
	    "usage: %s [-q] -n symbol_name input.pbm\n"
	    "       input.pbm must be raw PBM (P4), either %dx%d or %dx%d\n",
	    progname, SRC_W, SRC_H, ROT_W, ROT_H);
	exit(1);
}

/**
 * @brief Read one PBM header token.
 *
 * This helper skips whitespace and '#' comment lines.
 *
 * @param fp Input file.
 * @param buf Destination buffer for the token.
 * @param buflen Size of destination buffer.
 * @return 0 on success, -1 on EOF or parse failure.
 */
static int
read_token(FILE *fp, char *buf, size_t buflen)
{
	int ch;
	size_t len;

	len = 0;

	for (;;) {
		ch = fgetc(fp);
		if (ch == EOF) {
			return -1;
		}
		if (isspace((unsigned char)ch) == 0) {
			break;
		}
	}

	if (ch == '#') {
		do {
			ch = fgetc(fp);
			if (ch == EOF) {
				return -1;
			}
		} while (ch != '\n');
		return read_token(fp, buf, buflen);
	}

	do {
		if (len + 1 >= buflen) {
			return -1;
		}
		buf[len++] = (char)ch;
		ch = fgetc(fp);
	} while (ch != EOF && isspace((unsigned char)ch) == 0);

	buf[len] = '\0';
	return 0;
}

/**
 * @brief Read a raw PBM P4 image into a 1-bit-per-pixel matrix.
 *
 * @param path Input PBM file path.
 * @param pixels Output pixel matrix, values 0 or 1.
 * @param wp Returned image width.
 * @param hp Returned image height.
 *
 * @note The image size must be exactly 160x90 or 90x160.
 * @note This function terminates the process on error.
 */
static void
pbm_read_p4(const char *path, uint8_t pixels[PBM_MAX_H][PBM_MAX_W],
    int *wp, int *hp)
{
	FILE *fp;
	char tok[64];
	int w;
	int h;
	int x;
	int y;
	size_t rowbytes;
	uint8_t rowbuf[(PBM_MAX_W + 7) / 8];

	fp = fopen(path, "rb");
	if (fp == NULL) {
		err(1, "fopen: %s", path);
	}

	if (read_token(fp, tok, sizeof(tok)) != 0 || strcmp(tok, "P4") != 0) {
		errx(1, "%s: not a raw PBM (P4)", path);
	}
	if (read_token(fp, tok, sizeof(tok)) != 0) {
		errx(1, "%s: missing width", path);
	}
	w = atoi(tok);
	if (read_token(fp, tok, sizeof(tok)) != 0) {
		errx(1, "%s: missing height", path);
	}
	h = atoi(tok);

	if (!((w == SRC_W && h == SRC_H) || (w == ROT_W && h == ROT_H))) {
		errx(1, "%s: must be %dx%d or %dx%d",
		    path, SRC_W, SRC_H, ROT_W, ROT_H);
	}

	rowbytes = (size_t)(w + 7) / 8;

	for (y = 0; y < h; y++) {
		if (fread(rowbuf, 1, rowbytes, fp) != rowbytes) {
			errx(1, "%s: short read", path);
		}
		for (x = 0; x < w; x++) {
			uint8_t b;
			uint8_t m;

			b = rowbuf[x >> 3];
			m = (uint8_t)(0x80 >> (x & 7));
			pixels[y][x] = ((b & m) != 0) ? 1 : 0;
		}
	}

	fclose(fp);

	*wp = w;
	*hp = h;
}

/**
 * @brief Rotate a 160x90 bitmap clockwise into 90x160.
 *
 * @param src Source pixel matrix [90][160].
 * @param dst Destination pixel matrix [160][90].
 */
static void
rotate_cw_160x90_to_90x160(const uint8_t src[SRC_H][SRC_W],
    uint8_t dst[ROT_H][ROT_W])
{
	int sx;
	int sy;
	int dx;
	int dy;

	for (dy = 0; dy < ROT_H; dy++) {
		for (dx = 0; dx < ROT_W; dx++) {
			dst[dy][dx] = 0;
		}
	}

	for (sy = 0; sy < SRC_H; sy++) {
		for (sx = 0; sx < SRC_W; sx++) {
			dx = SRC_H - 1 - sy;
			dy = sx;
			dst[dy][dx] = src[sy][sx];
		}
	}
}

/**
 * @brief Pack 90x160 bitmap into 12 bytes per line.
 *
 * @param img Source bitmap [160][90].
 * @param packed Output packed buffer [160][12].
 */
static void
pack_90x160(const uint8_t img[ROT_H][ROT_W],
    uint8_t packed[UIAP_IMG_HEIGHT_LINES][UIAP_IMG_WIDTH_BYTES])
{
	int x;
	int y;

	for (y = 0; y < UIAP_IMG_HEIGHT_LINES; y++) {
		memset(packed[y], 0, UIAP_IMG_WIDTH_BYTES);
		for (x = 0; x < ROT_W; x++) {
			if (img[y][x] != 0) {
#if MSB_FIRST
				packed[y][x >> 3] |= (uint8_t)(0x80 >> (x & 7));
#else /* LSB_FIRST */
				packed[y][x >> 3] |= (uint8_t)(1U << (x & 7));
#endif
			}
		}
	}
	/* Flip pixels for LS013 LCD (black is 0 and white is 1) */
	for (y = 0; y < UIAP_IMG_HEIGHT_LINES; y++) {
		for (x = 0; x < UIAP_IMG_WIDTH_BYTES; x++) {
			packed[y][x] ^= 0xffU;
		}
	}
}

/**
 * @brief Compress one raw block with the in-memory ZX0 helper.
 *
 * @param raw Pointer to raw block bytes.
 * @param rawlen Raw block length in bytes.
 * @param quick Non-zero to use ZX7-style quick offset limit.
 * @param out Returned compressed block.
 */
static void
compress_block_with_zx0(const uint8_t *raw, size_t rawlen, int quick,
    struct packed_block *out)
{

	out->len = uiap_zx0_compress(raw, rawlen, quick, out->data,
	    sizeof(out->data));
}


/**
 * @brief Emit one C array containing a complete uiap_zx0_image blob.
 *
 * @param fp Output stream.
 * @param symname Symbol name to generate.
 * @param blocks Compressed blocks.
 */
static void
emit_c_array(FILE *fp, const char *symname,
    struct packed_block blocks[UIAP_IMG_BLOCK_COUNT])
{
	size_t i;
	size_t j;
	uint16_t n;

	fprintf(fp, "#include <stdint.h>\n\n");
	fprintf(fp, "const uint8_t %s[] = {\n", symname);

	fprintf(fp, "\t0x%02x, 0x%02x, 0x%02x, 0x%02x,\n",
	    'U', 'Z', 'I', '1');

	fprintf(fp, "\t0x%02x,\n", UIAP_IMG_WIDTH_BYTES);
	fprintf(fp, "\t0x%02x,\n", UIAP_IMG_HEIGHT_LINES);
	fprintf(fp, "\t0x%02x,\n", UIAP_IMG_BLOCK_LINES);
	fprintf(fp, "\t0x%02x,\n", UIAP_IMG_BLOCK_COUNT);
	fprintf(fp, "\t0x%02x,\n", UIAP_TOP_PAD_LINES);
	fprintf(fp, "\t0x%02x,\n", UIAP_BOTTOM_PAD_LINES);
	fprintf(fp, "\t0x%02x,\n", UIAP_LEFT_PAD_BYTES);
	fprintf(fp, "\t0x%02x,\n", UIAP_RIGHT_PAD_BYTES);

	for (i = 0; i < UIAP_IMG_BLOCK_COUNT; i++) {
		if (blocks[i].len > 65535) {
			errx(1, "compressed block too large");
		}
		n = (uint16_t)blocks[i].len;
		fprintf(fp, "\t0x%02x, 0x%02x,%s",
		    n & 0xff, (n >> 8) & 0xff,
		    (i == UIAP_IMG_BLOCK_COUNT - 1) ? "\n" :
		    ((i & 3) == 3 ? "\n" : " "));
	}

	for (i = 0; i < UIAP_IMG_BLOCK_COUNT; i++) {
		fprintf(fp, "\t/* block %zu, %zu bytes */\n",
		    i, blocks[i].len);
		for (j = 0; j < blocks[i].len; j++) {
			if ((j & 7) == 0) {
				fprintf(fp, "\t");
			}
			fprintf(fp, "0x%02x,", blocks[i].data[j]);
			if ((j & 7) == 7 || j == blocks[i].len - 1) {
				fprintf(fp, "\n");
			} else {
				fprintf(fp, " ");
			}
		}
	}

	fprintf(fp, "};\n");
	fprintf(fp, "const unsigned int %s_len = sizeof(%s);\n",
	    symname, symname);
}

/**
 * @brief Tool entry point.
 *
 * Options:
 * - @c -n symbol_name : output C symbol name
 * - @c -q             : pass quick mode to zx0
 *
 * @param argc Argument count.
 * @param argv Argument vector.
 * @return 0 on success.
 */
int
main(int argc, char *argv[])
{
	uint8_t pixels[PBM_MAX_H][PBM_MAX_W];
	uint8_t img[ROT_H][ROT_W];
	uint8_t packed[UIAP_IMG_HEIGHT_LINES][UIAP_IMG_WIDTH_BYTES];
	struct packed_block blocks[UIAP_IMG_BLOCK_COUNT];
	const char *symname;
	const char *infile;
	int quick;
	int ch;
	int i;
	int w;
	int h;

	quick = 0;
	symname = NULL;

	while ((ch = getopt(argc, argv, "n:q")) != -1) {
		switch (ch) {
		case 'n':
			symname = optarg;
			break;
		case 'q':
			quick = 1;
			break;
		default:
			usage(argv[0]);
		}
	}

	argc -= optind;
	argv += optind;

	if (symname == NULL || argc != 1) {
		usage(argv[0]);
	}
	infile = argv[0];

	memset(blocks, 0, sizeof(blocks));

	pbm_read_p4(infile, pixels, &w, &h);
	if (w == SRC_W && h == SRC_H) {
		rotate_cw_160x90_to_90x160(pixels, img);
	} else {
		int x;
		int y;

		for (y = 0; y < ROT_H; y++) {
			for (x = 0; x < ROT_W; x++) {
				img[y][x] = pixels[y][x];
			}
		}
	}
	pack_90x160(img, packed);

	for (i = 0; i < UIAP_IMG_BLOCK_COUNT; i++) {
		const uint8_t *raw;

		raw = &packed[i * UIAP_IMG_BLOCK_LINES][0];
		compress_block_with_zx0(raw, UIAP_BLOCK_RAW_BYTES,
		    quick, &blocks[i]);
	}

	emit_c_array(stdout, symname, blocks);

	return 0;
}
