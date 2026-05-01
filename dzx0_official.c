/**
 * @file zx0_official.c
 * @brief ZX0 v2 memory-to-memory decompressor specialized for UIAP image blocks.
 *
 * This implementation is a simplified, target-oriented adaptation of the
 * upstream ZX0 decompressor.
 *
 * Specialization points:
 * - ZX0 v2 only
 * - no classic mode support
 * - no file I/O
 * - no malloc
 * - no 64KB circular buffer
 * - fixed caller-supplied input and output buffers
 *
 * Intended use:
 * - CH32V003 target
 * - one UIAP image block at a time
 * - typical output size is 192 bytes
 *
 * The external entry point is:
 *   zx0_decompress_memory(src, srclen, dst, dstlen)
 *
 * Return codes:
 *   0   success
 *  -1   invalid argument
 *  -2   truncated input
 *  -3   invalid stream or output overflow
 *  -4   trailing input remains after EOF marker
 */

#include <stdint.h>
#include <stddef.h>

#define	ZX0_INITIAL_OFFSET	1

#ifdef DZX0_DEBUG
/**
 * @struct zx0_state
 * @brief Internal decoder state for one memory-to-memory decompression run.
 *
 * All state is kept in fixed-width integer fields to better match the
 * constrained output and input sizes expected by this application.
 */
struct zx0_state {
	const uint8_t	*src;		/**< Compressed input buffer. */
	uint16_t	srclen;		/**< Compressed input size in bytes. */
	uint16_t	srcpos;		/**< Current input cursor. */

	uint8_t		*dst;		/**< Output buffer. */
	uint16_t	dstlen;		/**< Output buffer size in bytes. */
	uint16_t	dstpos;		/**< Current output cursor. */

	uint8_t		bit_mask;	/**< Current bit mask for bitstream. */
	uint8_t		bit_value;	/**< Current bit container byte. */
	uint8_t		backtrack;	/**< Non-zero if next bit comes from last byte LSB. */
	uint8_t		last_byte;	/**< Last raw input byte read. */
};

/**
 * @brief Read one compressed input byte.
 *
 * @param st Decoder state.
 * @param value Returned byte value.
 * @return 0 on success, -1 if input is truncated.
 */
static int
zx0_read_byte(struct zx0_state *st, uint8_t *value)
{
	if (st->srcpos >= st->srclen) {
		return -1;
	}

	st->last_byte = st->src[st->srcpos++];
	*value = st->last_byte;

	return 0;
}

/**
 * @brief Read one bit from the ZX0 bitstream.
 *
 * This helper handles the "backtrack" mechanism used by the upstream format
 * logic. When backtrack is set, the next bit is taken from bit 0 of the last
 * byte read.
 *
 * @param st Decoder state.
 * @param bit Returned bit value, 0 or 1.
 * @return 0 on success, -1 if input is truncated.
 */
static int
zx0_read_bit(struct zx0_state *st, uint8_t *bit)
{
	uint8_t v;

	if (st->backtrack != 0) {
		st->backtrack = 0;
		*bit = st->last_byte & 1U;
		return 0;
	}

	st->bit_mask >>= 1;
	if (st->bit_mask == 0) {
		st->bit_mask = 0x80;
		if (zx0_read_byte(st, &v) != 0) {
			return -1;
		}
		st->bit_value = v;
	}

	*bit = ((st->bit_value & st->bit_mask) != 0) ? 1U : 0U;
	return 0;
}

/**
 * @brief Read one interlaced Elias gamma coded value.
 *
 * This is the value decoder used by ZX0 for literal lengths, match lengths,
 * and parts of offset decoding.
 *
 * @param st Decoder state.
 * @param inverted Non-zero if payload bits are XOR-inverted while decoding.
 * @param value Returned decoded value.
 * @return 0 on success, -1 if input is truncated.
 *
 * @note In this specialized implementation:
 * - ZX0 v2 "new offset" calls this with inverted = 1
 * - normal literal/length paths call this with inverted = 0
 */
static int
zx0_read_interlaced_elias_gamma(struct zx0_state *st, uint8_t inverted,
    uint16_t *value)
{
	uint16_t v;
	uint8_t bit;

	v = 1;

	for (;;) {
		if (zx0_read_bit(st, &bit) != 0) {
			return -1;
		}
		if (bit != 0) {
			break;
		}

		if (zx0_read_bit(st, &bit) != 0) {
			return -1;
		}
		v = (uint16_t)((v << 1) | (bit ^ inverted));
	}

	*value = v;
	return 0;
}

/**
 * @brief Write one output byte.
 *
 * @param st Decoder state.
 * @param value Byte to append to output.
 * @return 0 on success, -1 on output overflow.
 */
static int
zx0_write_byte(struct zx0_state *st, uint8_t value)
{
	if (st->dstpos >= st->dstlen) {
		return -1;
	}

	st->dst[st->dstpos++] = value;
	return 0;
}

/**
 * @brief Copy previously produced output bytes using a backward offset.
 *
 * This implements the LZ-style match copy used by ZX0. Overlapping copies are
 * handled naturally by reading from already produced output as dstpos grows.
 *
 * @param st Decoder state.
 * @param offset Backward distance from current output position.
 * @param length Number of bytes to copy.
 * @return 0 on success, -1 on invalid offset or output overflow.
 */
static int
zx0_write_bytes(struct zx0_state *st, uint16_t offset, uint16_t length)
{
	uint16_t pos;

	if (offset == 0 || offset > st->dstpos) {
		return -1;
	}

	while (length-- != 0) {
		pos = (uint16_t)(st->dstpos - offset);
		if (zx0_write_byte(st, st->dst[pos]) != 0) {
			return -1;
		}
	}

	return 0;
}

/**
 * @brief Decompress one ZX0 v2 block from a fixed input buffer to a fixed output buffer.
 *
 * This function is a target-oriented replacement for the upstream file-based
 * decompressor. It expects trusted, host-generated ZX0 v2 data, but still
 * keeps basic truncation and bounds checks.
 *
 * @param src Pointer to compressed input bytes.
 * @param srclen Length of compressed input in bytes.
 * @param dst Pointer to output buffer.
 * @param dstlen Output buffer size in bytes.
 * @return 0 on success.
 *
 * @retval -1 Invalid argument.
 * @retval -2 Truncated input stream.
 * @retval -3 Invalid compressed stream or output overflow.
 * @retval -4 Trailing compressed input remains after EOF marker.
 *
 * @note For the UIAP image pipeline, dstlen is typically 192 bytes
 *       (12 bytes/line * 16 lines).
 */
int
zx0_decompress_memory(const uint8_t *src, uint16_t srclen,
    uint8_t *dst, uint16_t dstlen)
{
	struct zx0_state st;
	uint16_t last_offset;
	uint16_t length;
	uint16_t value;
	uint8_t bit;
	uint8_t b;

	if (src == NULL || dst == NULL) {
		return -1;
	}

	st.src = src;
	st.srclen = srclen;
	st.srcpos = 0;
	st.dst = dst;
	st.dstlen = dstlen;
	st.dstpos = 0;
	st.bit_mask = 0;
	st.bit_value = 0;
	st.backtrack = 0;
	st.last_byte = 0;

	last_offset = ZX0_INITIAL_OFFSET;

	/*
	 * Initial literal block.
	 */
COPY_LITERALS:
	if (zx0_read_interlaced_elias_gamma(&st, 0, &length) != 0) {
		return -2;
	}
	for (uint16_t i = 0; i < length; i++) {
		if (zx0_read_byte(&st, &b) != 0) {
			return -2;
		}
		if (zx0_write_byte(&st, b) != 0) {
			return -3;
		}
	}

	if (zx0_read_bit(&st, &bit) != 0) {
		return -2;
	}
	if (bit != 0) {
		goto COPY_FROM_NEW_OFFSET;
	}

/*COPY_FROM_LAST_OFFSET:*/
	if (zx0_read_interlaced_elias_gamma(&st, 0, &length) != 0) {
		return -2;
	}
	if (zx0_write_bytes(&st, last_offset, length) != 0) {
		return -3;
	}

	if (zx0_read_bit(&st, &bit) != 0) {
		return -2;
	}
	if (bit == 0) {
		goto COPY_LITERALS;
	}

COPY_FROM_NEW_OFFSET:
	if (zx0_read_interlaced_elias_gamma(&st, 1, &value) != 0) {
		return -2;
	}
	if (value == 256) {
		if (st.srcpos != st.srclen) {
			return -4;
		}
		return (st.dstpos == dstlen) ? 0 : -3;
	}

	if (zx0_read_byte(&st, &b) != 0) {
		return -2;
	}

	last_offset = (uint16_t)(value * 128U - ((uint16_t)b >> 1));
	st.backtrack = 1;

	if (zx0_read_interlaced_elias_gamma(&st, 0, &length) != 0) {
		return -2;
	}
	length = (uint16_t)(length + 1U);

	if (zx0_write_bytes(&st, last_offset, length) != 0) {
		return -3;
	}

	if (zx0_read_bit(&st, &bit) != 0) {
		return -2;
	}
	if (bit != 0) {
		goto COPY_FROM_NEW_OFFSET;
	} else {
		goto COPY_LITERALS;
	}
}
#else /* DZX0_DEBUG */

/*
 * @brief optimized ZX0 v2 memory-to-memory decompressor with no sanity checks.
 */
struct zx0_state {
	const uint8_t *src;
	uint8_t *dst;
	unsigned int bit_mask;
	unsigned int bit_value;
	unsigned int backtrack;
	unsigned int last_byte;
};

static inline unsigned int
zx0_read_byte(struct zx0_state *st)
{
	return st->last_byte = *st->src++;
}

static inline unsigned int
zx0_read_bit(struct zx0_state *st)
{
	if (st->backtrack) {
		st->backtrack = 0;
		return st->last_byte & 1;
	}
	if ((st->bit_mask >>= 1) == 0) {
		st->bit_value = zx0_read_byte(st);
		st->bit_mask = 0x80;
	}
	return (st->bit_value & st->bit_mask) != 0;
}

static inline unsigned int
zx0_read_interlaced_elias_gamma(struct zx0_state *st, unsigned int inv)
{
	unsigned int out;

	out = 1;
	for (;;) {
		if (zx0_read_bit(st))
			break;
		out = (out << 1) | (zx0_read_bit(st) ^ inv);
	}
	return out;
}

static inline void
zx0_write_literals(struct zx0_state *st, unsigned int len)
{

	do {
		*st->dst++ = *st->src++;
	} while (--len != 0);
}

static inline void
zx0_write_match(struct zx0_state *st, uint8_t *cp, unsigned int len)
{

	do {
		*st->dst++ = *cp++;
	} while (--len != 0);
}

int
zx0_decompress_memory(const uint8_t *src, uint16_t srclen,
    uint8_t *dst, uint16_t dstlen)
{
	struct zx0_state st;
	uint8_t *cp;
	unsigned int last_offset;
	unsigned int len;
	unsigned int val;
	unsigned int bit;

	(void)srclen;
	(void)dstlen;

	st.src = src;
	st.dst = dst;
	st.bit_mask = 0;
	st.bit_value = 0;
	st.last_byte = 0;
	last_offset = ZX0_INITIAL_OFFSET;
	bit = 0;
	st.backtrack = 0;

COPY_LITERALS:
	len = zx0_read_interlaced_elias_gamma(&st, 0);
	zx0_write_literals(&st, len);

	bit = zx0_read_bit(&st);
	if (bit)
		goto COPY_FROM_NEW_OFFSET;

/*COPY_FROM_LAST_OFFSET:*/
	len = zx0_read_interlaced_elias_gamma(&st, 0);
	cp = st.dst - last_offset;
	zx0_write_match(&st, cp, len);

	bit = zx0_read_bit(&st);
	if (!bit)
		goto COPY_LITERALS;

COPY_FROM_NEW_OFFSET:
	val = zx0_read_interlaced_elias_gamma(&st, 1);
	if (val == 256)
		return 0;
	bit = zx0_read_byte(&st);
	last_offset = (val << 7) - (bit >> 1);
	st.backtrack = 1;
	len = zx0_read_interlaced_elias_gamma(&st, 0) + 1;
	cp = st.dst - last_offset;
	zx0_write_match(&st, cp, len);

	bit = zx0_read_bit(&st);
	if (bit)
		goto COPY_FROM_NEW_OFFSET;
	goto COPY_LITERALS;
}
#endif /* DZX0_DEBUG */