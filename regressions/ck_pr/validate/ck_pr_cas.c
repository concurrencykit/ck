/*
 * Copyright 2009 Samy Al Bahra.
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

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

#include <ck_pr.h>

#include "../../common.h"
#ifndef R_REPEAT
#define R_REPEAT 200000
#endif

#define W(w, x) (uint##w##_t)((x) & (uint##w##_t)~0)

#define CK_PR_CAS_T(w, v, c, s) 										\
		{												\
			uint##w##_t t = v;									\
			bool r;											\
			r = ck_pr_cas_##w(&t, c, s);								\
			if (((c == v) && (r == false)) || ((c != v) && (r == true)) ||				\
					((r == true) && (W(w, s) != t))) {					\
				printf("FAIL [");								\
				printf("%" PRIu##w " (%" PRIu##w " -> %" PRIu##w ")"				\
					" -> %" PRIu##w "]\n",							\
						(uint##w##_t)(v), (uint##w##_t)(c), W(w, s), (uint##w##_t)(t));	\
			}											\
		}

#define CK_PR_CAS_B(w)							\
	{								\
		unsigned int __ck_i;					\
		printf("ck_pr_cas_" #w ": ");				\
		if (w < 10)						\
			printf(" ");					\
		for (__ck_i = 0; __ck_i < R_REPEAT; __ck_i++) {		\
			uint##w##_t a = common_rand() % (uint##w##_t)-1;	\
			CK_PR_CAS_T(w, a, a + 1, (a - 1));		\
			CK_PR_CAS_T(w, a, a, (a - 1));			\
			CK_PR_CAS_T(w, a, a + 1, a);			\
		}							\
		rg_width(w);						\
		printf("  SUCCESS\n");					\
	}

#define CK_PR_CAS_W(m, w)							\
	{									\
		uint##m##_t t = -1, r = -1 & ~(uint##m##_t)(uint##w##_t)-1;	\
		ck_pr_cas_##w((uint##w##_t *)(void *)&t, (uint##w##_t)t, 0);	\
		if (t != r) {							\
			printf("FAIL [%#" PRIx##m " != %#" PRIx##m "]\n",	\
					(uint##m##_t)t, (uint##m##_t)r);	\
		}								\
	}

static void
rg_width(int m)
{

	/* Other architectures are bi-endian. */
#if !defined(__x86__) && !defined(__x86_64__)
	return;
#endif

#ifdef CK_F_PR_CAS_64
	if (m == 64) {
#if defined(CK_F_PR_CAS_32)
		CK_PR_CAS_W(64, 32);
#endif
#if defined(CK_PR_CAS_16)
		CK_PR_CAS_W(64, 16);
#endif
#if defined(CK_PR_CAS_8)
		CK_PR_CAS_W(64, 8);
#endif
	}
#endif /* CK_PR_CAS_64 */

#ifdef CK_F_PR_CAS_32
	if (m == 32) {
#if defined(CK_F_PR_CAS_16)
		CK_PR_CAS_W(32, 16);
#endif
#if defined(CK_PR_CAS_8)
		CK_PR_CAS_W(32, 8);
#endif
	}
#endif /* CK_PR_CAS_32 */

#if defined(CK_F_PR_CAS_16) && defined(CK_PR_CAS_8)
	if (m == 16) {
		CK_PR_CAS_W(16, 8);
	}
#endif /* CK_PR_CAS_16 && CK_PR_CAS_8 */

	return;
}

#ifdef CK_F_PR_CAS_64_2
/*
 * A double-width CAS returns true and installs set exactly when the target
 * held compare, and the value form always reports what the target held.
 */
static void
cas_64_2(void)
{
	uint64_t target[2] CK_CC_ALIGN(16);
	uint64_t compare[2] = { 0x1111111111111111ULL, 0x2222222222222222ULL };
	uint64_t set[2] = { 0x3333333333333333ULL, 0x4444444444444444ULL };
	uint64_t other[2] = { 0x5555555555555555ULL, 0x6666666666666666ULL };
	bool r;

	printf("ck_pr_cas_64_2: ");

	target[0] = compare[0];
	target[1] = compare[1];
	r = ck_pr_cas_64_2(target, compare, set);
	if (r != true || target[0] != set[0] || target[1] != set[1])
		ck_error("ERROR: matching CAS returned %d, target %" PRIx64 ":%" PRIx64 "\n",
		    r, target[0], target[1]);

	r = ck_pr_cas_64_2(target, compare, other);
	if (r != false || target[0] != set[0] || target[1] != set[1])
		ck_error("ERROR: mismatching CAS returned %d, target %" PRIx64 ":%" PRIx64 "\n",
		    r, target[0], target[1]);

	/* Only one half differs: still a mismatch. */
	compare[1] = set[1];
	r = ck_pr_cas_64_2(target, compare, other);
	if (r != false || target[0] != set[0] || target[1] != set[1])
		ck_error("ERROR: half-matching CAS returned %d\n", r);
	compare[1] = 0x2222222222222222ULL;

	printf("SUCCESS\n");

#ifdef CK_F_PR_CAS_64_2_VALUE
	{
		uint64_t value[2];

		printf("ck_pr_cas_64_2_value: ");

		target[0] = compare[0];
		target[1] = compare[1];
		r = ck_pr_cas_64_2_value(target, compare, set, value);
		if (r != true || target[0] != set[0] || target[1] != set[1] ||
		    value[0] != compare[0] || value[1] != compare[1])
			ck_error("ERROR: matching CAS returned %d, value %" PRIx64 ":%" PRIx64 "\n",
			    r, value[0], value[1]);

		r = ck_pr_cas_64_2_value(target, compare, other, value);
		if (r != false || target[0] != set[0] || target[1] != set[1] ||
		    value[0] != set[0] || value[1] != set[1])
			ck_error("ERROR: mismatching CAS returned %d, value %" PRIx64 ":%" PRIx64 "\n",
			    r, value[0], value[1]);

		printf("SUCCESS\n");
	}
#endif /* CK_F_PR_CAS_64_2_VALUE */

#ifdef CK_F_PR_CAS_PTR_2
	{
		void *pt[2] CK_CC_ALIGN(16);
		void *pc[2], *ps[2];
		bool rp;

		printf("ck_pr_cas_ptr_2: ");

		pc[0] = &pt[0];
		pc[1] = &pt[1];
		ps[0] = &pc[0];
		ps[1] = &pc[1];
		pt[0] = pc[0];
		pt[1] = pc[1];
		rp = ck_pr_cas_ptr_2(pt, pc, ps);
		if (rp != true || pt[0] != ps[0] || pt[1] != ps[1])
			ck_error("ERROR: matching CAS returned %d\n", rp);

		rp = ck_pr_cas_ptr_2(pt, pc, pc);
		if (rp != false || pt[0] != ps[0] || pt[1] != ps[1])
			ck_error("ERROR: mismatching CAS returned %d\n", rp);

#ifdef CK_F_PR_CAS_PTR_2_VALUE
		{
			void *pv[2];

			rp = ck_pr_cas_ptr_2_value(pt, ps, pc, pv);
			if (rp != true || pt[0] != pc[0] || pv[0] != ps[0] || pv[1] != ps[1])
				ck_error("ERROR: matching CAS value returned %d\n", rp);

			rp = ck_pr_cas_ptr_2_value(pt, ps, ps, pv);
			if (rp != false || pt[0] != pc[0] || pv[0] != pc[0] || pv[1] != pc[1])
				ck_error("ERROR: mismatching CAS value returned %d\n", rp);
		}
#endif /* CK_F_PR_CAS_PTR_2_VALUE */

		printf("SUCCESS\n");
	}
#endif /* CK_F_PR_CAS_PTR_2 */

	return;
}
#endif /* CK_F_PR_CAS_64_2 */

int
main(void)
{

	common_srand((unsigned int)getpid());

#ifdef CK_F_PR_CAS_64
	CK_PR_CAS_B(64);
#endif

#ifdef CK_F_PR_CAS_32
	CK_PR_CAS_B(32);
#endif

#ifdef CK_F_PR_CAS_16
	CK_PR_CAS_B(16);
#endif

#ifdef CK_F_PR_CAS_8
	CK_PR_CAS_B(8);
#endif

#ifdef CK_F_PR_CAS_64_2
	cas_64_2();
#endif

#ifdef CK_F_PR_CAS_64_VALUE
	uint64_t a = 0xffffffffaaaaaaaa, b = 0x8888888800000000;

	printf("%" PRIx64 " (%" PRIx64 ") -> ", b, a);
	ck_pr_cas_64_value(&a, a, b, &b);
	printf("%" PRIx64 " (%" PRIx64 ")\n", b, a);
#endif

	return (0);
}

