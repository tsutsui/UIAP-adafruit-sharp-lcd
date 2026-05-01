/*
 * ZX0-derived in-memory compression helper for pbm2uiap_zx0.
 *
 * This file is adapted from the official ZX0 sources:
 *   zx0.c, optimize.c, memory.c, compress.c, zx0.h
 * by Einar Saukas.
 *
 * Original license:
 *
 * (c) Copyright 2021 by Einar Saukas. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above copyright
 *       notice, this list of conditions and the following disclaimer in the
 *       documentation and/or other materials provided with the distribution.
 *     * The name of its author may not be used to endorse or promote products
 *       derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL <COPYRIGHT HOLDER> BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include <err.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ZX0_INITIAL_OFFSET	1
#define ZX0_FALSE		0
#define ZX0_TRUE		1
#define ZX0_MAX_OFFSET_ZX0	32640
#define ZX0_MAX_OFFSET_ZX7	2176
#define ZX0_QTY_BLOCKS		10000

typedef struct zx0_block {
	struct zx0_block *chain;
	struct zx0_block *ghost_chain;
	int bits;
	int index;
	int offset;
	int references;
} ZX0_BLOCK;

static ZX0_BLOCK *zx0_ghost_root = NULL;
static ZX0_BLOCK *zx0_dead_array = NULL;
static int zx0_dead_array_size = 0;

static void
zx0_reset_pool(void)
{
	free(zx0_dead_array);
	zx0_dead_array = NULL;
	zx0_dead_array_size = 0;
	zx0_ghost_root = NULL;
}

static ZX0_BLOCK *
zx0_allocate(int bits, int index, int offset, ZX0_BLOCK *chain)
{
	ZX0_BLOCK *ptr;

	if (zx0_ghost_root != NULL) {
		ptr = zx0_ghost_root;
		zx0_ghost_root = ptr->ghost_chain;
		if (ptr->chain != NULL && --ptr->chain->references == 0) {
			ptr->chain->ghost_chain = zx0_ghost_root;
			zx0_ghost_root = ptr->chain;
		}
	} else {
		if (zx0_dead_array_size == 0) {
			zx0_dead_array = malloc(ZX0_QTY_BLOCKS * sizeof(*zx0_dead_array));
			if (zx0_dead_array == NULL) {
				err(1, "malloc");
			}
			zx0_dead_array_size = ZX0_QTY_BLOCKS;
		}
		ptr = &zx0_dead_array[--zx0_dead_array_size];
	}

	ptr->bits = bits;
	ptr->index = index;
	ptr->offset = offset;
	if (chain != NULL) {
		chain->references++;
	}
	ptr->chain = chain;
	ptr->references = 0;

	return ptr;
}

static void
zx0_assign(ZX0_BLOCK **ptr, ZX0_BLOCK *chain)
{
	chain->references++;
	if (*ptr != NULL && --(*ptr)->references == 0) {
		(*ptr)->ghost_chain = zx0_ghost_root;
		zx0_ghost_root = *ptr;
	}
	*ptr = chain;
}

static int
zx0_offset_ceiling(int index, int offset_limit)
{

	if (index > offset_limit) {
		return offset_limit;
	}
	if (index < ZX0_INITIAL_OFFSET) {
		return ZX0_INITIAL_OFFSET;
	}
	return index;
}

static int
zx0_elias_gamma_bits(int value)
{
	int bits;

	bits = 1;
	while ((value >>= 1) != 0) {
		bits += 2;
	}

	return bits;
}

static ZX0_BLOCK *
zx0_optimize(const uint8_t *input_data, size_t input_size, int skip,
    int offset_limit)
{
	ZX0_BLOCK **last_literal;
	ZX0_BLOCK **last_match;
	ZX0_BLOCK **optimal;
	ZX0_BLOCK *result;
	int *match_length;
	int *best_length;
	int best_length_size;
	int bits;
	int bits2;
	int index;
	int length;
	int max_offset;
	int offset;

	if (input_size == 0 || (size_t)skip >= input_size) {
		return NULL;
	}

	max_offset = zx0_offset_ceiling((int)input_size - 1, offset_limit);
	last_literal = calloc((size_t)max_offset + 1, sizeof(*last_literal));
	last_match = calloc((size_t)max_offset + 1, sizeof(*last_match));
	optimal = calloc(input_size, sizeof(*optimal));
	match_length = calloc((size_t)max_offset + 1, sizeof(*match_length));
	best_length = malloc(input_size * sizeof(*best_length));
	if (last_literal == NULL || last_match == NULL || optimal == NULL ||
	    match_length == NULL || best_length == NULL) {
		err(1, "calloc/malloc");
	}
	if (input_size > 2) {
		best_length[2] = 2;
	}

	zx0_assign(&last_match[ZX0_INITIAL_OFFSET],
	    zx0_allocate(-1, skip - 1, ZX0_INITIAL_OFFSET, NULL));

	for (index = skip; (size_t)index < input_size; index++) {
		best_length_size = 2;
		max_offset = zx0_offset_ceiling(index, offset_limit);
		for (offset = 1; offset <= max_offset; offset++) {
			if (index != skip && index >= offset &&
			    input_data[index] == input_data[index - offset]) {
				if (last_literal[offset] != NULL) {
					length = index - last_literal[offset]->index;
					bits = last_literal[offset]->bits + 1 +
					    zx0_elias_gamma_bits(length);
					zx0_assign(&last_match[offset],
					    zx0_allocate(bits, index, offset,
					    last_literal[offset]));
					if (optimal[index] == NULL ||
					    optimal[index]->bits > bits) {
						zx0_assign(&optimal[index],
						    last_match[offset]);
					}
				}
				if (++match_length[offset] > 1) {
					if (best_length_size < match_length[offset]) {
						bits = optimal[index -
						    best_length[best_length_size]]->bits +
						    zx0_elias_gamma_bits(
						    best_length[best_length_size] - 1);
						do {
							best_length_size++;
							bits2 = optimal[index -
							    best_length_size]->bits +
							    zx0_elias_gamma_bits(
							    best_length_size - 1);
							if (bits2 <= bits) {
								best_length[best_length_size] =
								    best_length_size;
								bits = bits2;
							} else {
								best_length[best_length_size] =
								    best_length[
								    best_length_size - 1];
							}
						} while (best_length_size <
						    match_length[offset]);
					}
					length = best_length[match_length[offset]];
					bits = optimal[index - length]->bits + 8 +
					    zx0_elias_gamma_bits((offset - 1) / 128 + 1) +
					    zx0_elias_gamma_bits(length - 1);
					if (last_match[offset] == NULL ||
					    last_match[offset]->index != index ||
					    last_match[offset]->bits > bits) {
						zx0_assign(&last_match[offset],
						    zx0_allocate(bits, index, offset,
						    optimal[index - length]));
						if (optimal[index] == NULL ||
						    optimal[index]->bits > bits) {
							zx0_assign(&optimal[index],
							    last_match[offset]);
						}
					}
				}
			} else {
				match_length[offset] = 0;
				if (last_match[offset] != NULL) {
					length = index - last_match[offset]->index;
					bits = last_match[offset]->bits + 1 +
					    zx0_elias_gamma_bits(length) + length * 8;
					zx0_assign(&last_literal[offset],
					    zx0_allocate(bits, index, 0,
					    last_match[offset]));
					if (optimal[index] == NULL ||
					    optimal[index]->bits > bits) {
						zx0_assign(&optimal[index],
						    last_literal[offset]);
					}
				}
			}
		}
	}

	result = optimal[input_size - 1];
	free(last_literal);
	free(last_match);
	free(optimal);
	free(match_length);
	free(best_length);

	return result;
}

struct zx0_writer {
	uint8_t *output_data;
	size_t output_size;
	size_t output_capacity;
	int output_index;
	int input_index;
	int bit_index;
	int bit_mask;
	int diff;
	int backtrack;
};

static void
zx0_read_bytes(struct zx0_writer *wr, int n, int *delta)
{

	wr->input_index += n;
	wr->diff += n;
	if (*delta < wr->diff) {
		*delta = wr->diff;
	}
}

static void
zx0_write_byte(struct zx0_writer *wr, int value)
{

	if ((size_t)wr->output_index >= wr->output_capacity) {
		errx(1, "zx0 output buffer too small");
	}
	wr->output_data[wr->output_index++] = (uint8_t)value;
	wr->output_size = (size_t)wr->output_index;
	wr->diff--;
}

static void
zx0_write_bit(struct zx0_writer *wr, int value)
{

	if (wr->backtrack != 0) {
		if (value != 0) {
			wr->output_data[wr->output_index - 1] |= 1;
		}
		wr->backtrack = ZX0_FALSE;
	} else {
		if (wr->bit_mask == 0) {
			wr->bit_mask = 128;
			wr->bit_index = wr->output_index;
			zx0_write_byte(wr, 0);
		}
		if (value != 0) {
			wr->output_data[wr->bit_index] |= wr->bit_mask;
		}
		wr->bit_mask >>= 1;
	}
}

static void
zx0_write_interlaced_elias_gamma(struct zx0_writer *wr, int value,
    int backwards_mode, int invert_mode)
{
	int i;

	for (i = 2; i <= value; i <<= 1)
		;
	i >>= 1;
	while ((i >>= 1) != 0) {
		zx0_write_bit(wr, backwards_mode);
		zx0_write_bit(wr,
		    invert_mode != 0 ? !(value & i) : (value & i));
	}
	zx0_write_bit(wr, !backwards_mode);
}

static size_t
zx0_compress_to_buffer(ZX0_BLOCK *optimal, const uint8_t *input_data,
    size_t input_size, int skip, int backwards_mode, int invert_mode,
    uint8_t *output_data, size_t output_capacity)
{
	struct zx0_writer wr;
	ZX0_BLOCK *next;
	ZX0_BLOCK *prev;
	int delta;
	int i;
	int last_offset;
	int length;

	if (optimal == NULL) {
		errx(1, "zx0_compress_to_buffer: NULL optimal chain");
	}

	prev = NULL;
	while (optimal != NULL) {
		next = optimal->chain;
		optimal->chain = prev;
		prev = optimal;
		optimal = next;
	}

	memset(&wr, 0, sizeof(wr));
	wr.output_data = output_data;
	wr.output_capacity = output_capacity;
	wr.output_size = 0;
	wr.input_index = skip;
	wr.diff = skip - (int)input_size;
	wr.backtrack = ZX0_TRUE;
	delta = 0;
	last_offset = ZX0_INITIAL_OFFSET;

	for (optimal = prev->chain; optimal != NULL;
	    prev = optimal, optimal = optimal->chain) {
		length = optimal->index - prev->index;

		if (optimal->offset == 0) {
			zx0_write_bit(&wr, 0);
			zx0_write_interlaced_elias_gamma(&wr, length,
			    backwards_mode, ZX0_FALSE);
			for (i = 0; i < length; i++) {
				zx0_write_byte(&wr, input_data[wr.input_index]);
				zx0_read_bytes(&wr, 1, &delta);
			}
		} else if (optimal->offset == last_offset) {
			zx0_write_bit(&wr, 0);
			zx0_write_interlaced_elias_gamma(&wr, length,
			    backwards_mode, ZX0_FALSE);
			zx0_read_bytes(&wr, length, &delta);
		} else {
			zx0_write_bit(&wr, 1);
			zx0_write_interlaced_elias_gamma(&wr,
			    (optimal->offset - 1) / 128 + 1,
			    backwards_mode, invert_mode);
			if (backwards_mode != 0) {
				zx0_write_byte(&wr,
				    ((optimal->offset - 1) % 128) << 1);
			} else {
				zx0_write_byte(&wr,
				    (127 - (optimal->offset - 1) % 128) << 1);
			}
			wr.backtrack = ZX0_TRUE;
			zx0_write_interlaced_elias_gamma(&wr, length - 1,
			    backwards_mode, ZX0_FALSE);
			zx0_read_bytes(&wr, length, &delta);
			last_offset = optimal->offset;
		}
	}

	zx0_write_bit(&wr, 1);
	zx0_write_interlaced_elias_gamma(&wr, 256,
	    backwards_mode, invert_mode);

	return wr.output_size;
}

static size_t
uiap_zx0_compress(const uint8_t *input_data, size_t input_size, int quick_mode,
    uint8_t *output_data, size_t output_capacity)
{
	ZX0_BLOCK *optimal;
	size_t output_size;
	int offset_limit;

	if (input_size == 0) {
		return 0;
	}

	offset_limit = quick_mode != 0 ? ZX0_MAX_OFFSET_ZX7 : ZX0_MAX_OFFSET_ZX0;
	optimal = zx0_optimize(input_data, input_size, 0, offset_limit);
	output_size = zx0_compress_to_buffer(optimal, input_data, input_size, 0,
	    0, 1, output_data, output_capacity);
	zx0_reset_pool();

	return output_size;
}
