/*
 * Copyright 2026 Michael Grunder.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */


#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * Includes the implementation to inspect slot positions and the generation
 * counters that ck_rhs_get() polls. Any time a writer moves a key to another
 * slot, the counter a concurrent reader of that key watches must change, or
 * the reader can miss a key that was present throughout (issue #299). Tables
 * under CK_RHS_G slots are the interesting case.
 */
#include "../../../src/ck_rhs.c"

#include "../../common.h"

#define CAPACITY 128
#define ACTIVE 56
#define OPERATIONS 200000

struct key {
	unsigned long hash;
};

static struct key keys[ACTIVE];
static long slot_before[ACTIVE];
static unsigned int gen_before[ACTIVE];

static void *
test_malloc(size_t size)
{

	return malloc(size);
}

static void
test_free(void *pointer, size_t size, bool defer)
{

	(void)size;
	(void)defer;
	free(pointer);
}

static struct ck_malloc allocator = {
	.malloc = test_malloc,
	.free = test_free
};

static unsigned long
key_hash(const void *object, unsigned long seed)
{

	(void)seed;
	return ((const struct key *)object)->hash;
}

static uint64_t
random_next(uint64_t *state)
{
	uint64_t z;

	z = (*state += UINT64_C(0x9e3779b97f4a7c15));
	z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
	z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
	return z ^ (z >> 31);
}

static long
slot_of(struct ck_rhs_map *map, const struct key *key)
{
	unsigned long i;

	for (i = 0; i < map->capacity; i++) {
		const void *entry = ck_rhs_entry(map, i);

#ifdef CK_RHS_PP
		/* Object mode packs hash bits above the VMA bits. */
		entry = CK_RHS_VMA(entry);
#endif
		if (entry == key)
			return i;
	}

	ck_error("ERROR: key %p is not in the map.\n", (const void *)key);
	return -1;
}

int
main(void)
{
	struct ck_rhs_map *map;
	uint64_t random = 1;
	unsigned long moves = 0, op;
	ck_rhs_t rhs;
	unsigned int i, victim;

	if (ck_rhs_init(&rhs, CK_RHS_MODE_SPMC | CK_RHS_MODE_OBJECT,
	    key_hash, NULL, &allocator, CAPACITY, 0) == false)
		ck_error("ERROR: Failed to initialize RHS.\n");

	for (i = 0; i < ACTIVE; i++) {
		keys[i].hash = random_next(&random);
		if (ck_rhs_put(&rhs, keys[i].hash, &keys[i]) == false)
			ck_error("ERROR: Failed to insert key %u.\n", i);
	}

	if (rhs.map->capacity >= CK_RHS_G)
		ck_error("ERROR: Table grew past CK_RHS_G slots.\n");

	for (op = 0; op < OPERATIONS; op++) {
		map = rhs.map;
		for (i = 0; i < ACTIVE; i++) {
			slot_before[i] = slot_of(map, &keys[i]);
			gen_before[i] = *ck_rhs_generation(map, keys[i].hash);
		}

		/* Replace a random key with a fresh hash. */
		victim = random_next(&random) % ACTIVE;
		if (ck_rhs_remove(&rhs, keys[victim].hash, &keys[victim]) !=
		    &keys[victim])
			ck_error("ERROR: Failed to remove key %u.\n", victim);
		keys[victim].hash = random_next(&random);
		if (ck_rhs_put(&rhs, keys[victim].hash, &keys[victim]) == false)
			ck_error("ERROR: Failed to insert key %u.\n", victim);

		/* A grow publishes a new map; readers restart on the map pointer. */
		if (rhs.map != map)
			continue;

		for (i = 0; i < ACTIVE; i++) {
			if (i == victim || slot_of(map, &keys[i]) == slot_before[i])
				continue;

			moves++;
			if (*ck_rhs_generation(map, keys[i].hash) == gen_before[i]) {
				ck_error("ERROR: key %u moved from slot %ld to %ld at "
				    "operation %lu without a generation change.\n",
				    i, slot_before[i], slot_of(map, &keys[i]), op);
			}
		}
	}

	if (moves == 0)
		ck_error("ERROR: No entries were moved; test is vacuous.\n");

	ck_rhs_destroy(&rhs);
	return 0;
}
