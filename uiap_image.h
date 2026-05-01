/**
 * @file uiap_image.h
 * @brief UIAP ZX0 compressed image format definitions and image display API.
 *
 * This header defines the on-ROM image container format used by the UIAP
 * CH32V003 application.
 *
 * Image pipeline:
 * - host converts 160x90 monochrome image
 * - host rotates it to 90x160
 * - host packs each line into 12 bytes
 * - host splits data into 16-line blocks
 * - each block is ZX0-compressed
 * - target decompresses one 192-byte block at a time
 * - target sends each block to LS013 LCD with runtime left/right padding
 *
 * The image data blob is designed so that it can be cast directly to
 * struct uiap_zx0_image.
 */

#ifndef UIAP_IMAGE_H
#define UIAP_IMAGE_H

#include <stdint.h>

/** @brief Magic byte 0 of the image container. */
#define UIAP_IMG_MAGIC0          'U'
/** @brief Magic byte 1 of the image container. */
#define UIAP_IMG_MAGIC1          'Z'
/** @brief Magic byte 2 of the image container. */
#define UIAP_IMG_MAGIC2          'I'
/** @brief Magic byte 3 of the image container. */
#define UIAP_IMG_MAGIC3          '1'

/** @brief Active image width in bytes after rotation and packing. */
#define UIAP_IMG_WIDTH_BYTES     12
/** @brief Active image height in lines. */
#define UIAP_IMG_HEIGHT_LINES    160
/** @brief Number of lines in one compressed block. */
#define UIAP_IMG_BLOCK_LINES     40
/** @brief Number of compressed blocks in one image. */
#define UIAP_IMG_BLOCK_COUNT     4

/** @brief LCD width in bytes (144 pixels / 8). */
#define UIAP_LCD_WIDTH_BYTES     18
/** @brief LCD height in lines. */
#define UIAP_LCD_HEIGHT_LINES    168

/**
 * @struct uiap_zx0_image
 * @brief Header and packed block table for one compressed image.
 *
 * The data layout in memory is:
 * - fixed header
 * - packed_size[block_count]
 * - concatenated ZX0-compressed block data
 *
 * The block data is not aligned separately; it starts immediately after
 * packed_size[].
 */
struct uiap_zx0_image {
	uint8_t  magic[4];                           /**< Container magic "UZI1". */
	uint8_t  width_bytes;                        /**< Active bytes per line, normally 12. */
	uint8_t  height_lines;                       /**< Active height, normally 160. */
	uint8_t  block_lines;                        /**< Lines per block, normally 16. */
	uint8_t  block_count;                        /**< Number of blocks, normally 10. */
	uint8_t  top_pad_lines;                      /**< LCD top blank lines. */
	uint8_t  bottom_pad_lines;                   /**< LCD bottom blank lines. */
	uint8_t  left_pad_bytes;                     /**< LCD left blank bytes. */
	uint8_t  right_pad_bytes;                    /**< LCD right blank bytes. */
	uint16_t packed_size[UIAP_IMG_BLOCK_COUNT];  /**< Compressed size of each block. */
	uint8_t  data[];                             /**< Concatenated compressed block data. */
};

/**
 * @brief Display one compressed image on the LCD.
 *
 * This function validates the image header, decompresses each block, sends
 * the image to the LCD, and maintains VCOM polarity timing during refresh.
 *
 * @param img Pointer to image container data.
 * @return 0 on success, -1 on error.
 *
 * @retval -1 Invalid image metadata or transfer/decompression error.
 *
 * @pre ls013_init() and ls013_enable() have already been called.
 * @pre uiap_get_time_ms() is implemented by the application.
 * @pre uiap_zx0_decompress_block() is available.
 */
int	uiap_show_image(const struct uiap_zx0_image *img);

#endif /* UIAP_IMAGE_H */
