/**
 * @file ls013_lcd.c
 * @brief LS013B7DH05 LCD driver for CH32V003 / ch32fun.
 *
 * This implementation uses:
 * - hardware SPI1 for SCLK/SI
 * - GPIO direct register access for SCS
 * - EXTMODE=Lo operation
 * - M1-controlled VCOM inversion via serial command stream
 *
 * The driver maintains an internal M1 phase and a timestamp of the last
 * polarity flip. During active image refresh, M1 changes are applied through
 * subsequent update commands. During idle periods, Display Mode commands are
 * emitted as keepalive transactions.
 */

#include <stdint.h>

#include "ch32fun.h"
#include "ls013_lcd.h"

#define GPIO_BIT(n)              (1U << (n))

/** @brief Set one GPIO output bit. */
#define GPIO_SET(port, bit)      do { (port)->BSHR = GPIO_BIT(bit); } while (0)
/** @brief Clear one GPIO output bit. */
#define GPIO_CLR(port, bit)      do { (port)->BCR = GPIO_BIT(bit); } while (0)

/*
 * Adjust these pin assignments to your actual UIAPduino wiring.
 *
 * EXTMODE=Lo configuration:
 *   EXTCOMIN is unused.
 */
#define LS013_SCS_PIN            PC0
#define LS013_SCS_PORT           GPIOC
#define LS013_SCS_BIT            0

#define LS013_SCK_PIN            PC5
#define LS013_MOSI_PIN           PC6

#define LS013_LEFT_PAD_BYTES     3
#define LS013_RIGHT_PAD_BYTES    3

/*
 * LS013 command bits
 */
#define LS013_MODE_M0            0x01U
#define LS013_MODE_M1            0x02U
#define LS013_MODE_M2            0x04U

/*
 * 2ms ticker based system:
 * 16ms is close enough and easy to manage.
 */
#define LS013_VCOM_PERIOD_MS     16U

/** @brief Enalbe LS013 multiline display commands */
#define LS013_USE_MULTILINE

/** @brief Use 6 MHz SPI (over)clock instead 750 kHz */
#define LS013_USE_6M

#ifdef LS013_USE_6M
/* 010: F_HCLK/8 -> 6 MHz at 48 MHz */
#define SPI_CTLR1_BR_LS013	(SPI_CTLR1_BR_1)
#else
/* 101: F_HCLK/64 -> 750 kHz at 48 MHz */
#define SPI_CTLR1_BR_LS013	(SPI_CTLR1_BR_2 | SPI_CTLR1_BR_0)
#endif

/** @brief Current M1 phase carried in outgoing command bytes. */
static uint8_t  ls013_m1_state;
/** @brief Non-zero while an update refresh is in progress. */
static uint8_t  ls013_refresh_in_progress;
/** @brief Timestamp of last polarity flip in milliseconds. */
static uint32_t ls013_last_flip_ms;

/**
 * @brief Assert SCS and begin one serial transfer.
 *
 * This function drives the LCD chip select active.
 */
static inline void
ls013_scs_begin(void)
{
	GPIO_SET(LS013_SCS_PORT, LS013_SCS_BIT);
	Delay_Us(6);
}

/**
 * @brief Wait until SPI communication is complete.
 *
 */
static inline void
ls013_spi1_drain(void)
{
	while ((SPI1->STATR & SPI_STATR_BSY) != 0)
		;
}

/**
 * @brief Deassert SCS and end one serial transfer.
 */
static inline void
ls013_scs_end(void)
{
	ls013_spi1_drain();
	Delay_Us(2);
	GPIO_CLR(LS013_SCS_PORT, LS013_SCS_BIT);
}

/**
 * @brief Send one byte through SPI1 in blocking mode.
 *
 * @param v Byte to send.
 *
 * @note The received byte is discarded.
 */
static inline void
ls013_spi1_tx8(uint8_t v)
{
	while ((SPI1->STATR & SPI_STATR_TXE) == 0)
		;
	SPI1->DATAR = v;
}

/**
 * @brief Send a buffer through SPI1 in blocking mode.
 *
 * @param buf Source byte buffer.
 * @param len Number of bytes to send.
 */
static void
ls013_spi1_txbuf(const uint8_t *buf, uint16_t len)
{
	for (uint16_t i = 0; i < len; i++) {
		ls013_spi1_tx8(buf[i]);
	}
}

/**
 * @brief Build update mode command byte.
 *
 * Bit layout:
 *   M0 M1 M2 DMY DMY DMY DMY DMY
 *
 * In EXTMODE=Lo operation:
 * - M0=1 for update
 * - M1 is taken from ls013_m1_state
 * - M2=0
 *
 * @return Encoded mode byte.
 */
static inline uint8_t
ls013_mode_update_byte(void)
{
	return LS013_MODE_M0 | ls013_m1_state;
}

/**
 * @brief Build display mode command byte using current M1 state.
 *
 * @return Encoded mode byte.
 */
static inline uint8_t
ls013_mode_display_byte(void)
{
	return 0x00U | ls013_m1_state;
}

/**
 * @brief Build all-clear command byte using current M1 state.
 *
 * @return Encoded mode byte.
 */
static inline uint8_t
ls013_mode_clear_byte(void)
{
	return LS013_MODE_M2 | ls013_m1_state;
}

/**
 * @brief Check whether the VCOM period has elapsed.
 *
 * @param now_ms Current monotonic timestamp in milliseconds.
 * @param last_ms Timestamp of last flip.
 * @return Non-zero if a polarity flip is due, zero otherwise.
 */
static inline uint8_t
ls013_time_elapsed(uint32_t now_ms, uint32_t last_ms)
{
	return (uint32_t)(now_ms - last_ms) >= LS013_VCOM_PERIOD_MS;
}

/**
 * @brief Flip internal M1 state without sending any command.
 *
 * @param now_ms Current monotonic timestamp in milliseconds.
 */
static void
ls013_flip_phase_only(uint32_t now_ms)
{
	ls013_m1_state ^= LS013_MODE_M1;
	ls013_last_flip_ms = now_ms;
}

/**
 * @brief Initialize LCD GPIO and SPI hardware.
 *
 * This function:
 * - configures LCD control GPIOs
 * - initializes SPI1
 * - resets internal VCOM state bookkeeping
 */
void
ls013_init(void)
{
	funGpioInitAll();

	funPinMode(LS013_SCS_PIN, GPIO_Speed_50MHz | GPIO_CNF_OUT_PP);

	GPIO_CLR(LS013_SCS_PORT, LS013_SCS_BIT);

	/*
	 * SPI1
	 */
	funPinMode(LS013_SCK_PIN, GPIO_Speed_50MHz | GPIO_CNF_OUT_PP_AF);
	funPinMode(LS013_MOSI_PIN, GPIO_Speed_50MHz | GPIO_CNF_OUT_PP_AF);

	RCC->APB2PCENR |= RCC_APB2Periph_SPI1;

	SPI1->CTLR1 = 0;
	SPI1->CTLR1 =
	    SPI_CTLR1_MSTR |           /* master */
	    SPI_CTLR1_SSM  |           /* software NSS */
	    SPI_CTLR1_SSI  |           /* internal NSS high */
	    SPI_CTLR1_BIDIMODE |       /* 1-wire bidirectional */
	    SPI_CTLR1_BIDIOE |         /* output enable in bidirectional mode */
	    SPI_CTLR1_LSBFIRST |       /* LSB first for LS013 */
	    SPI_CTLR1_BR_LS013;        /* baud rate prescaler */

	SPI1->CTLR2 = 0;
	SPI1->CTLR1 |= SPI_CTLR1_SPE;

	ls013_m1_state = 0;
	ls013_refresh_in_progress = 0;
	ls013_last_flip_ms = 0;
}

/**
 * @brief Enable LCD output after initialization.
 *
 * Just waits for the required startup delay before serial access.
 */
void
ls013_enable(void)
{
	Delay_Us(30);
}

/**
 * @brief Send Display Mode command using current M1 state.
 *
 * This keeps the current memory contents visible while updating only
 * the COM polarity state.
 */
void
ls013_display_mode(void)
{
	uint8_t buf[3];

	buf[0] = ls013_mode_display_byte();
	buf[1] = 0x00;
	buf[2] = 0x00;

	ls013_scs_begin();
	ls013_spi1_txbuf(buf, sizeof(buf));
	ls013_scs_end();
}

/**
 * @brief Send All Clear command using current M1 state.
 *
 * The panel memory is cleared to white.
 */
void
ls013_all_clear(void)
{
	uint8_t buf[3];

	buf[0] = ls013_mode_clear_byte();
	buf[1] = 0x00;
	buf[2] = 0x00;

	ls013_scs_begin();
	ls013_spi1_txbuf(buf, sizeof(buf));
	ls013_scs_end();
}

/**
 * @brief Service VCOM inversion scheduling.
 *
 * If the configured polarity interval has elapsed:
 * - flip internal M1 state
 * - if no refresh is in progress, also send Display Mode immediately
 *
 * @param now_ms Current monotonic timestamp in milliseconds.
 */
void
ls013_vcom_service(uint32_t now_ms)
{
	if (ls013_time_elapsed(now_ms, ls013_last_flip_ms) == 0) {
		return;
	}

	ls013_flip_phase_only(now_ms);

	if (ls013_refresh_in_progress == 0) {
		ls013_display_mode();
	}
}

/**
 * @brief Mark the beginning of a refresh transaction sequence.
 *
 * This allows VCOM changes to be carried by subsequent update commands
 * instead of separate Display Mode keepalive writes.
 *
 * @param now_ms Current monotonic timestamp in milliseconds.
 */
void
ls013_begin_refresh(uint32_t now_ms)
{
	ls013_refresh_in_progress = 1;
	ls013_vcom_service(now_ms);
}

/**
 * @brief Mark the end of a refresh transaction sequence.
 *
 * This clears the refresh-in-progress state and services VCOM once more.
 *
 * @param now_ms Current monotonic timestamp in milliseconds.
 */
void
ls013_end_refresh(uint32_t now_ms)
{
	ls013_refresh_in_progress = 0;
	ls013_vcom_service(now_ms);
}

#ifndef LS013_USE_MULTILINE
/**
 * @brief Write a single full 18-byte LCD line.
 *
 * @param line LCD line number, 1..168.
 * @param data Pointer to 18 bytes of pixel data.
 * @return 0 on success, -1 on invalid arguments.
 */
int
ls013_write_line(uint8_t line, const uint8_t data[LS013_WIDTH_BYTES])
{
	uint8_t hdr[2];
	uint8_t tail[2];

	if (line < 1 || line > LS013_HEIGHT) {
		return -1;
	}

	hdr[0] = ls013_mode_update_byte();
	hdr[1] = line;
	tail[0] = 0x00;
	tail[1] = 0x00;

	ls013_scs_begin();
	ls013_spi1_txbuf(hdr, 2);
	ls013_spi1_txbuf(data, LS013_WIDTH_BYTES);
	ls013_spi1_txbuf(tail, 2);
	ls013_scs_end();

	return 0;
}
#endif

/**
 * @brief Write multiple consecutive full 18-byte LCD lines.
 *
 * @param first_line First LCD line number, 1..168.
 * @param buf Pointer to count * 18 bytes of line data.
 * @param count Number of lines to send.
 * @return 0 on success, -1 on invalid arguments.
 */
int
ls013_write_lines(uint8_t first_line, const uint8_t *buf, uint8_t count)
{
#ifdef LS013_USE_MULTILINE
	uint8_t line;
	uint8_t dummy;
	const uint8_t *p;
#else
	uint8_t n;
#endif

	if (count == 0) {
		return 0;
	}
	if (first_line < 1 || first_line > LS013_HEIGHT) {
		return -1;
	}
	if ((uint16_t)first_line + count - 1 > LS013_HEIGHT) {
		return -1;
	}

#ifdef LS013_USE_MULTILINE
	dummy = 0x00;

	ls013_scs_begin();
	ls013_spi1_tx8(ls013_mode_update_byte());

	for (line = first_line, p = buf;
	    line < first_line + count;
	    line++, p += LS013_WIDTH_BYTES) {
		ls013_spi1_tx8(line);
		ls013_spi1_txbuf(p, LS013_WIDTH_BYTES);
		ls013_spi1_tx8(dummy);
	}

	ls013_spi1_tx8(dummy);
	ls013_scs_end();
#else
	for (n = 0; n < count; n++) {
		if (ls013_write_line(first_line + n,
		    buf + (uint16_t)n * LS013_WIDTH_BYTES) != 0) {
			return -1;
		}
	}
#endif

	return 0;
}

/**
 * @brief Write multiple lines from active 12-byte image data.
 *
 * This function does not allocate a temporary 18-byte line buffer.
 * Instead it sends:
 * - 3 '0xff' (white) bytes
 * - 12 active bytes
 * - 3 '0xff' (white) bytes
 * directly over SPI for each line.
 *
 * @param first_line First LCD line number, 1..168.
 * @param buf12 Pointer to count * 12 bytes of active image data.
 * @param count Number of lines to send.
 * @return 0 on success, -1 on invalid arguments.
 */
int
ls013_write_active12_lines(uint8_t first_line, const uint8_t *buf12,
    uint8_t count)
{
#ifdef LS013_USE_MULTILINE
	static const uint8_t whites3[3] = { 0xff, 0xff, 0xff };
	uint8_t line;
	uint8_t dummy;
	const uint8_t *p;
#else
	uint8_t n;
	uint8_t linebuf[LS013_WIDTH_BYTES];
	uint8_t i;
#endif

	if (count == 0) {
		return 0;
	}
	if (first_line < 1 || first_line > LS013_HEIGHT) {
		return -1;
	}
	if ((uint16_t)first_line + count - 1 > LS013_HEIGHT) {
		return -1;
	}

#ifdef LS013_USE_MULTILINE
	dummy = 0x00;

	ls013_scs_begin();
	ls013_spi1_tx8(ls013_mode_update_byte());

	for (line = first_line, p = buf12;
	    line < first_line + count;
	    line++, p += 12) {
		ls013_spi1_tx8(line);
		ls013_spi1_txbuf(whites3, LS013_LEFT_PAD_BYTES);
		ls013_spi1_txbuf(p, 12);
		ls013_spi1_txbuf(whites3, LS013_RIGHT_PAD_BYTES);
		ls013_spi1_tx8(dummy);
	}

	ls013_spi1_tx8(dummy);
	ls013_scs_end();
#else
	for (n = 0; n < count; n++) {
		for (i = 0; i < LS013_LEFT_PAD_BYTES; i++) {
			linebuf[i] = 0x00;
		}
		for (i = 0; i < 12; i++) {
			linebuf[LS013_LEFT_PAD_BYTES + i] =
			    buf12[(uint16_t)n * 12 + i];
		}
		for (i = 0; i < LS013_RIGHT_PAD_BYTES; i++) {
			linebuf[LS013_LEFT_PAD_BYTES + 12 + i] = 0x00;
		}

		if (ls013_write_line(first_line + n, linebuf) != 0) {
			return -1;
		}
	}
#endif

	return 0;
}

/**
 * @brief Write multiple zero-filled lines.
 *
 * @param first_line First LCD line number, 1..168.
 * @param count Number of zero lines.
 * @return 0 on success, -1 on invalid arguments.
 */
int
ls013_write_zero_lines(uint8_t first_line, uint8_t count)
{
	static const uint8_t white18[LS013_WIDTH_BYTES] = {
	    0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	    0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	    0xff, 0xff, 0xff, 0xff, 0xff, 0xff
	};
#ifdef LS013_USE_MULTILINE
	uint8_t line;
	uint8_t dummy;
#else
	uint8_t n;
#endif

	if (count == 0) {
		return 0;
	}
	if (first_line < 1 || first_line > LS013_HEIGHT) {
		return -1;
	}
	if ((uint16_t)first_line + count - 1 > LS013_HEIGHT) {
		return -1;
	}

#ifdef LS013_USE_MULTILINE
	dummy = 0x00;

	ls013_scs_begin();
	ls013_spi1_tx8(ls013_mode_update_byte());

	for (line = first_line; line < first_line + count; line++) {
		ls013_spi1_tx8(line);
		ls013_spi1_txbuf(white18, sizeof(white18));
		ls013_spi1_tx8(dummy);
	}

	ls013_spi1_tx8(dummy);
	ls013_scs_end();
#else
	for (n = 0; n < count; n++) {
		if (ls013_write_line(first_line + n, white18) != 0) {
			return -1;
		}
	}
#endif

	return 0;
}
