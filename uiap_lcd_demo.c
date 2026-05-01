/**
 * @file uiap_lcd_demo.c
 * @brief UIAP LCD animation demo.
 *
 * This demo assumes:
 *
 * - The LCD is cleared once at startup.
 * - The main loop is driven by a 1ms tick source.
 *
 * Display policy:
 *
 * - Display one new frame every FRAME_INTERVAL_MS.
 * - While a frame refresh is active, call uiap_image_refresh_step()
 *   once per 1ms tick.
 */

#include <stdint.h>

#include "ch32fun.h"

#include "ls013_lcd.h"
#include "uiap_image.h"
#include "tick1m.h"

/** @brief Number of animation frames compiled into the demo. */
#define FRAME_COUNT		20

/** @brief Delay between frame starts in milliseconds. */
#define FRAME_INTERVAL_MS	70U

extern const uint8_t image_data0[];
extern const uint8_t image_data1[];
extern const uint8_t image_data2[];
extern const uint8_t image_data3[];
extern const uint8_t image_data4[];
extern const uint8_t image_data5[];
extern const uint8_t image_data6[];
extern const uint8_t image_data7[];
extern const uint8_t image_data8[];
extern const uint8_t image_data9[];

/**
 * @brief Table of animation frame images.
 */
static const struct uiap_zx0_image * const uiap_frames[FRAME_COUNT] = {
	(const struct uiap_zx0_image *)image_data0,
	(const struct uiap_zx0_image *)image_data0,
	(const struct uiap_zx0_image *)image_data1,
	(const struct uiap_zx0_image *)image_data2,
	(const struct uiap_zx0_image *)image_data3,
	(const struct uiap_zx0_image *)image_data4,
	(const struct uiap_zx0_image *)image_data5,
	(const struct uiap_zx0_image *)image_data6,
	(const struct uiap_zx0_image *)image_data7,
	(const struct uiap_zx0_image *)image_data8,
	(const struct uiap_zx0_image *)image_data9,
	(const struct uiap_zx0_image *)image_data9,
	(const struct uiap_zx0_image *)image_data7,
	(const struct uiap_zx0_image *)image_data6,
	(const struct uiap_zx0_image *)image_data5,
	(const struct uiap_zx0_image *)image_data4,
	(const struct uiap_zx0_image *)image_data3,
	(const struct uiap_zx0_image *)image_data2,
	(const struct uiap_zx0_image *)image_data1,
	(const struct uiap_zx0_image *)image_data0,
};

/**
 * @brief Return current monotonic time in milliseconds.
 *
 * This is the time source used by uiap_image.c and the LCD VCOM service.
 *
 * @return Current millisecond tick count.
 */
uint32_t
uiap_get_time_ms(void)
{
	return tick1m_count();
}

/**
 * @brief Demo entry point.
 *
 * Startup sequence:
 * - initialize 1ms tick source
 * - initialize LCD
 * - clear the entire display once
 *
 * Main loop behavior:
 * - wait for each new millisecond tick
 * - service LCD VCOM periodically
 * - display the next frame when FRAME_INTERVAL_MS has elapsed
 *
 * @return Never returns.
 */
int
main(void)
{
	uint32_t now_ms;
	uint32_t next_frame_ms;
	uint8_t frame_index;

	SystemInit();
	tick1m_init();
	tick1m_start();

	ls013_init();
	ls013_enable();
	ls013_all_clear();

	frame_index = 0;
	(void)uiap_show_image(uiap_frames[frame_index]);

	now_ms = uiap_get_time_ms();
	next_frame_ms = now_ms + FRAME_INTERVAL_MS;

	for (;;) {
		now_ms = uiap_get_time_ms();
		ls013_vcom_service(now_ms);

		if ((int32_t)(now_ms - next_frame_ms) >= 0) {
			frame_index++;
			if (frame_index >= FRAME_COUNT) {
				frame_index = 0;
			}

			(void)uiap_show_image(uiap_frames[frame_index]);
			next_frame_ms += FRAME_INTERVAL_MS;
		}
	}

	return 0;
}
