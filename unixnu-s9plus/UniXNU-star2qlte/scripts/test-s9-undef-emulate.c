/*
 * Checks s9_undef_emulate.c (from s9-undef-emulate.patch) against the real FJCVTZS/FCMLA/FCADD of an Apple-silicon
 * Mac: random encodings and register contents, each run once on the CPU (from a MAP_JIT page) and once through the
 * emulator; every V register, FPSR, NZCV and the GPR result must match. Built and run by test-s9-undef-emulate.sh.
 */
#include <libkern/OSCacheControl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#define S9_UNDEF_EMULATE_HOST 1
#include S9_EMULATE_SOURCE

struct cpu {
	unsigned __int128 v[32];  /* 0 */
	uint32_t fpsr;            /* 512 */
	uint32_t fpcr;            /* 516 */
	uint32_t pad;             /* 520 */
	uint32_t nzcv;            /* 524 */
	uint64_t x[9];            /* 528: x0-x8 */
} __attribute__((aligned(16)));

extern char stub_begin[], stub_insn[], stub_end[];
__asm__(
	"	.text\n	.p2align 2\n"
	"_stub_begin:\n"
	"	stp	d8, d9, [sp, #-64]!\n	stp	d10, d11, [sp, #16]\n	stp	d12, d13, [sp, #32]\n	stp	d14, d15, [sp, #48]\n"
	"	mov	x9, x0\n	add	x11, x9, #512\n"
	"	ldr	w10, [x9, #516]\n	msr	fpcr, x10\n	ldr	w10, [x9, #512]\n	msr	fpsr, x10\n"
	"	ldp	q0, q1, [x9, #0]\n	ldp	q2, q3, [x9, #32]\n	ldp	q4, q5, [x9, #64]\n	ldp	q6, q7, [x9, #96]\n"
	"	ldp	q8, q9, [x9, #128]\n	ldp	q10, q11, [x9, #160]\n	ldp	q12, q13, [x9, #192]\n	ldp	q14, q15, [x9, #224]\n"
	"	ldp	q16, q17, [x9, #256]\n	ldp	q18, q19, [x9, #288]\n	ldp	q20, q21, [x9, #320]\n	ldp	q22, q23, [x9, #352]\n"
	"	ldp	q24, q25, [x9, #384]\n	ldp	q26, q27, [x9, #416]\n	ldp	q28, q29, [x9, #448]\n	ldp	q30, q31, [x9, #480]\n"
	"	ldp	x0, x1, [x11, #16]\n	ldp	x2, x3, [x11, #32]\n	ldp	x4, x5, [x11, #48]\n	ldp	x6, x7, [x11, #64]\n	ldr	x8, [x11, #80]\n"
	"	msr	nzcv, xzr\n"
	"_stub_insn:\n"
	"	nop\n"
	"	mrs	x10, nzcv\n	str	w10, [x9, #524]\n	mrs	x10, fpsr\n	str	w10, [x9, #512]\n"
	"	stp	x0, x1, [x11, #16]\n	stp	x2, x3, [x11, #32]\n	stp	x4, x5, [x11, #48]\n	stp	x6, x7, [x11, #64]\n	str	x8, [x11, #80]\n"
	"	stp	q0, q1, [x9, #0]\n	stp	q2, q3, [x9, #32]\n	stp	q4, q5, [x9, #64]\n	stp	q6, q7, [x9, #96]\n"
	"	stp	q8, q9, [x9, #128]\n	stp	q10, q11, [x9, #160]\n	stp	q12, q13, [x9, #192]\n	stp	q14, q15, [x9, #224]\n"
	"	stp	q16, q17, [x9, #256]\n	stp	q18, q19, [x9, #288]\n	stp	q20, q21, [x9, #320]\n	stp	q22, q23, [x9, #352]\n"
	"	stp	q24, q25, [x9, #384]\n	stp	q26, q27, [x9, #416]\n	stp	q28, q29, [x9, #448]\n	stp	q30, q31, [x9, #480]\n"
	"	msr	fpcr, xzr\n"
	"	ldp	d10, d11, [sp, #16]\n	ldp	d12, d13, [sp, #32]\n	ldp	d14, d15, [sp, #48]\n	ldp	d8, d9, [sp], #64\n"
	"	ret\n"
	"_stub_end:\n");

static uint64_t rng_state;
static uint64_t
rnd(void)
{
	rng_state ^= rng_state << 13;
	rng_state ^= rng_state >> 7;
	rng_state ^= rng_state << 17;
	return rng_state;
}

/* A value of esize bits, biased towards the interesting ones. */
static uint64_t
fpvalue(unsigned esize)
{
	unsigned ebits = esize == 64 ? 11 : esize == 32 ? 8 : 5, mbits = esize - 1 - ebits;
	uint64_t sign = (rnd() & 1) << (esize - 1), emax = (1ULL << ebits) - 1, mant = rnd() & ((1ULL << mbits) - 1);
	uint64_t bias = emax >> 1;
	switch (rnd() % 10) {
	case 0: return sign;                                              /* +-0 */
	case 1: return sign | emax << mbits;                              /* +-inf */
	case 2: return sign | emax << mbits | (mant ? mant : 1);          /* NaN (quiet or signalling) */
	case 3: return sign | (mant ? mant : 1);                          /* subnormal */
	case 4: return sign | (bias + rnd() % (esize == 64 ? 40 : 12)) << mbits | (mant & ~((1ULL << (mbits > 20 ? mbits - 20 : 0)) - 1)); /* near-integers */
	case 5: if (esize == 64) {                                        /* around 2^31 and 2^32 */
			int64_t k = (int64_t)(rnd() % 5) - 2;
			double d = (rnd() & 1 ? 2147483648.0 : 4294967296.0) + (double)k + (rnd() & 1 ? 0.5 : 0);
			uint64_t b; memcpy(&b, &d, 8); return sign | b;
		}
		/* fallthrough */
	default: return esize == 64 ? rnd() : rnd() & ((1ULL << esize) - 1);
	}
}

static unsigned __int128
vecvalue(void)
{
	unsigned esize = (unsigned[]){16, 32, 64}[rnd() % 3];
	unsigned __int128 v = 0;
	for (unsigned i = 0; i < 128 / esize; i++) {
		v |= (unsigned __int128)fpvalue(esize) << (esize * i);
	}
	return v;
}

static uint32_t
random_insn(int kind)
{
	uint32_t q = rnd() & 1, rd = rnd() % 32, rn = rnd() % 32, rm = rnd() % 32;
	switch (kind) {
	case S9_EMU_FJCVTZS:
		return 0x1E7E0000 | rn << 5 | (uint32_t)(rnd() % 9);
	case S9_EMU_FCADD: {
		uint32_t size = 1 + rnd() % 3;
		if (size == 3) q = 1;
		return 0x2E00E400 | q << 30 | size << 22 | rm << 16 | (uint32_t)(rnd() & 1) << 12 | rn << 5 | rd;
	}
	case S9_EMU_FCMLA:
		if (rnd() & 1) {
			uint32_t size = 1 + rnd() % 3;
			if (size == 3) q = 1;
			return 0x2E00C400 | q << 30 | size << 22 | rm << 16 | (uint32_t)(rnd() & 3) << 11 | rn << 5 | rd;
		} else {
			uint32_t size = 1 + rnd() % 2, h = rnd() & 1, l = rnd() & 1;
			if (size == 2) { q = 1; l = 0; }
			if (size == 1 && !q) h = 0;
			return 0x2F001000 | q << 30 | size << 22 | l << 21 | rm << 16 | (uint32_t)(rnd() & 3) << 13 | h << 11 | rn << 5 | rd;
		}
	}
	return 0;
}

int
main(int argc, char **argv)
{
	unsigned long iterations = argc > 1 ? strtoul(argv[1], NULL, 0) : 200000;
	rng_state = argc > 2 ? strtoull(argv[2], NULL, 0) : 0x5339555345ULL;
	size_t len = (size_t)(stub_end - stub_begin), at = (size_t)(stub_insn - stub_begin);
	uint8_t *page = mmap(NULL, 16384, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
	if (page == MAP_FAILED) { perror("mmap"); return 2; }
	pthread_jit_write_protect_np(0);
	memcpy(page, stub_begin, len);
	pthread_jit_write_protect_np(1);
	void (*run)(struct cpu *) = (void (*)(struct cpu *))page;
	static const uint32_t fpcrs[] = { 0, 1u << 24, 1u << 25, 1u << 22, 2u << 22, 3u << 22, 1u << 19, (1u << 24) | (1u << 25) | (3u << 22) };
	unsigned long tested[S9_EMU_KINDS] = {0}, failed = 0;

	for (unsigned long it = 0; it < iterations; it++) {
		int kind = 1 + (int)(rnd() % 3);
		uint32_t insn = random_insn(kind);
		if (s9_undef_classify(insn) != kind) {
			printf("classify 0x%08x: %d, expected %d\n", insn, s9_undef_classify(insn), kind);
			failed++;
			continue;
		}
		struct cpu in, hw, em;
		for (int i = 0; i < 32; i++) {
			in.v[i] = vecvalue();
			if (kind == S9_EMU_FJCVTZS && (rnd() & 1)) in.v[i] = fpvalue(64);
		}
		for (int i = 0; i < 9; i++) in.x[i] = rnd();
		in.fpcr = fpcrs[rnd() % 8];
		in.fpsr = (rnd() & 3) ? 0 : (uint32_t)(rnd() & 0x9F);
		in.nzcv = in.pad = 0;

		hw = in;
		pthread_jit_write_protect_np(0);
		memcpy(page + at, &insn, 4);
		pthread_jit_write_protect_np(1);
		sys_icache_invalidate(page, len);
		run(&hw);

		em = in;
		struct s9_emu_regs r = { .v = em.v, .fpsr = &em.fpsr, .fpcr = em.fpcr };
		if (s9_undef_execute(insn, &r) != kind) {
			printf("execute 0x%08x refused\n", insn);
			failed++;
			continue;
		}
		if (r.gpr >= 0) em.x[r.gpr] = r.gpr_value;
		em.nzcv = r.set_nzcv ? r.nzcv : 0;
		tested[kind]++;
		if (memcmp(hw.v, em.v, sizeof(hw.v)) || hw.fpsr != em.fpsr || hw.nzcv != em.nzcv || memcmp(hw.x, em.x, sizeof(hw.x))) {
			if (failed++ < 20) {
				printf("MISMATCH insn 0x%08x fpcr 0x%08x: fpsr hw %#x em %#x, nzcv hw %#x em %#x\n", insn, in.fpcr,
				    hw.fpsr, em.fpsr, hw.nzcv, em.nzcv);
				for (int i = 0; i < 32; i++) {
					if (hw.v[i] != em.v[i]) {
						printf("  v%d in %016llx%016llx hw %016llx%016llx em %016llx%016llx\n", i,
						    (unsigned long long)(in.v[i] >> 64), (unsigned long long)in.v[i],
						    (unsigned long long)(hw.v[i] >> 64), (unsigned long long)hw.v[i],
						    (unsigned long long)(em.v[i] >> 64), (unsigned long long)em.v[i]);
					}
				}
				for (int i = 0; i < 9; i++) {
					if (hw.x[i] != em.x[i]) printf("  x%d hw %llx em %llx\n", i, hw.x[i], em.x[i]);
				}
			}
		}
	}
	printf("fjcvtzs %lu, fcmla %lu, fcadd %lu tested; %lu mismatches\n", tested[1], tested[2], tested[3], failed);
	return failed != 0;
}
