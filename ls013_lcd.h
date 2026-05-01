/**
 * @file ls013_lcd.h
 * @brief LS013B7DH05 LCD low-level driver interface.
 *
 * This interface provides hardware initialization, display control,
 * multiple-line update helpers, and M1/VCOM timing service for EXTMODE=Lo.
 *
 * Design assumptions:
 * - LS013 memory LCD
 * - EXTMODE is tied low
 * - EXTCOMIN is unused
 * - M1 is carried in the serial command stream
 * - SCLK/SI are driven by hardware SPI
 * - SCS/DISP/EXTMODE are driven by GPIO
 */

#ifndef LS013_LCD_H
#define LS013_LCD_H

#include <stdint.h>

/** @brief LCD line width in bytes. */
#define LS013_WIDTH_BYTES    18
/** @brief LCD height in lines. */
#define LS013_HEIGHT         168

/**
 * @brief Initialize GPIO and SPI resources for the LCD.
 *
 * This function configures control GPIOs and SPI1 for LCD communication.
 *
 * @pre System clocks are already initialized.
 * @post LCD is not yet enabled for visible display.
 */
void	ls013_init(void);

/**
 * @brief Enable LCD output.
 *
 * This function sets EXTMODE=Lo and DISP=Hi, then waits for the required
 * settling time before SCS activity.
 *
 * @pre ls013_init() has been called.
 */
void	ls013_enable(void);

/**
 * @brief Send Display Mode command.
 *
 * This keeps the current panel memory contents displayed and applies the
 * current M1 state.
 *
 * @note Used for non-refresh VCOM keepalive.
 */
void	ls013_display_mode(void);

/**
 * @brief Clear panel memory to white.
 *
 * This sends the all-clear command with the current M1 state.
 */
void	ls013_all_clear(void);

/**
 * @brief Service VCOM polarity timing.
 *
 * If enough time has elapsed since the last polarity flip, this function
 * toggles internal M1 state. When no refresh is in progress, it also sends
 * Display Mode so the panel sees the new M1 level.
 *
 * @param now_ms Monotonic millisecond timestamp.
 */
void	ls013_vcom_service(uint32_t now_ms);

/**
 * @brief Notify the LCD driver that a refresh is starting.
 *
 * During refresh, VCOM changes are reflected in subsequent update commands
 * instead of separate Display Mode transactions.
 *
 * @param now_ms Monotonic millisecond timestamp.
 */
void	ls013_begin_refresh(uint32_t now_ms);

/**
 * @brief Notify the LCD driver that a refresh has ended.
 *
 * This clears refresh-in-progress state and may emit a keepalive transition
 * if needed.
 *
 * @param now_ms Monotonic millisecond timestamp.
 */
void	ls013_end_refresh(uint32_t now_ms);

/**
 * @brief Write one full LCD line.
 *
 * @param line LCD line number, 1..168.
 * @param data Pointer to 18 bytes of line pixel data.
 * @return 0 on success, -1 on invalid arguments.
 */
int	ls013_write_line(uint8_t line, const uint8_t data[LS013_WIDTH_BYTES]);

/**
 * @brief Write multiple consecutive full LCD lines.
 *
 * @param first_line First LCD line number, 1..168.
 * @param buf Pointer to count * 18 bytes of line data.
 * @param count Number of lines to write.
 * @return 0 on success, -1 on invalid arguments.
 */
int	ls013_write_lines(uint8_t first_line, const uint8_t *buf, uint8_t count);

/**
 * @brief Write multiple lines from 12-byte active image data.
 *
 * Each source line contains only the active 90-pixel image area packed into
 * 12 bytes. This function adds 3 zero bytes on the left and 3 zero bytes on
 * the right at transmission time and sends a full 18-byte LCD line.
 *
 * @param first_line First LCD line number, 1..168.
 * @param buf12 Pointer to count * 12 bytes of active image data.
 * @param count Number of lines to write.
 * @return 0 on success, -1 on invalid arguments.
 */
int	ls013_write_active12_lines(uint8_t first_line, const uint8_t *buf12,
	    uint8_t count);

/**
 * @brief Write multiple all-zero LCD lines.
 *
 * @param first_line First LCD line number, 1..168.
 * @param count Number of zero lines to write.
 * @return 0 on success, -1 on invalid arguments.
 */
int	ls013_write_zero_lines(uint8_t first_line, uint8_t count);

#endif /* LS013_LCD_H */
