/**
 * @file uiap_image.c
 * @brief UIAP compressed image display flow.
 *
 * This module validates image metadata, decompresses each 16-line ZX0 block,
 * and streams it to the LCD driver as 12-byte active lines.
 *
 * The LCD driver is responsible for:
 * - runtime left/right zero padding
 * - top/bottom blank lines
 * - VCOM / M1 timing
 */

#include <stdint.h>
#include <stddef.h>

#include "ls013_lcd.h"
#include "uiap_image.h"
#include "uiap_zx0.h"

#define UIAP_BLOCK_RAW_BYTES \
	(UIAP_IMG_WIDTH_BYTES * UIAP_IMG_BLOCK_LINES)

/**
 * @brief Get current monotonic time in milliseconds.
 *
 * This function must be provided by the application.
 *
 * A typical implementation on this project is:
 * @code
 * return tick_2ms_count * 2U;
 * @endcode
 *
 * @return Monotonic millisecond count.
 */
uint32_t uiap_get_time_ms(void);

/**
 * @brief Display one compressed image on the LCD.
 *
 * Refresh sequence:
 * - validate image header
 * - notify LCD driver that refresh begins
 * - send top blank lines
 * - for each compressed block:
 *   - service VCOM timing
 *   - decompress one 192-byte block
 *   - service VCOM timing again
 *   - send 16 active lines
 * - send bottom blank lines
 * - notify LCD driver that refresh ends
 *
 * @param img Pointer to image container.
 * @return 0 on success, -1 on error.
 *
 * @retval -1 Invalid header fields, decompression failure,
 *            LCD write failure, or line count mismatch.
 *
 * @note This function uses one 192-byte stack buffer for block output.
 */
int
uiap_show_image(const struct uiap_zx0_image *img)
{
	uint8_t blockbuf[UIAP_BLOCK_RAW_BYTES];
	const uint8_t *cp;
	uint8_t block;
	uint8_t lcd_line;
	uint32_t now_ms;

	if (img == NULL) {
		return -1;
	}

	if (img->magic[0] != UIAP_IMG_MAGIC0 ||
	    img->magic[1] != UIAP_IMG_MAGIC1 ||
	    img->magic[2] != UIAP_IMG_MAGIC2 ||
	    img->magic[3] != UIAP_IMG_MAGIC3) {
		return -1;
	}

	if (img->width_bytes != UIAP_IMG_WIDTH_BYTES ||
	    img->height_lines != UIAP_IMG_HEIGHT_LINES ||
	    img->block_lines != UIAP_IMG_BLOCK_LINES ||
	    img->block_count != UIAP_IMG_BLOCK_COUNT) {
		return -1;
	}

	cp = img->data;
	lcd_line = 1;

	now_ms = uiap_get_time_ms();
	ls013_begin_refresh(now_ms);

	if (img->top_pad_lines != 0) {
		now_ms = uiap_get_time_ms();
		ls013_vcom_service(now_ms);

		if (ls013_write_zero_lines(lcd_line, img->top_pad_lines) != 0) {
			now_ms = uiap_get_time_ms();
			ls013_end_refresh(now_ms);
			return -1;
		}
		lcd_line += img->top_pad_lines;
	}

	for (block = 0; block < img->block_count; block++) {
		uint16_t packed_len;

		now_ms = uiap_get_time_ms();
		ls013_vcom_service(now_ms);

		packed_len = img->packed_size[block];
		if (packed_len == 0) {
			now_ms = uiap_get_time_ms();
			ls013_end_refresh(now_ms);
			return -1;
		}

		if (uiap_zx0_decompress_block(cp, packed_len,
		    blockbuf, sizeof(blockbuf)) != 0) {
			now_ms = uiap_get_time_ms();
			ls013_end_refresh(now_ms);
			return -1;
		}
		cp += packed_len;

		now_ms = uiap_get_time_ms();
		ls013_vcom_service(now_ms);

		if (ls013_write_active12_lines(lcd_line, blockbuf,
		    UIAP_IMG_BLOCK_LINES) != 0) {
			now_ms = uiap_get_time_ms();
			ls013_end_refresh(now_ms);
			return -1;
		}
		lcd_line += UIAP_IMG_BLOCK_LINES;
	}

	if (img->bottom_pad_lines != 0) {
		now_ms = uiap_get_time_ms();
		ls013_vcom_service(now_ms);

		if (ls013_write_zero_lines(lcd_line,
		    img->bottom_pad_lines) != 0) {
			now_ms = uiap_get_time_ms();
			ls013_end_refresh(now_ms);
			return -1;
		}
		lcd_line += img->bottom_pad_lines;
	}

	now_ms = uiap_get_time_ms();
	ls013_end_refresh(now_ms);

	if (lcd_line != (UIAP_LCD_HEIGHT_LINES + 1)) {
		return -1;
	}

	return 0;
}
