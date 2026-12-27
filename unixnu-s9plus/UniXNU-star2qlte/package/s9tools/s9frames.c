// s9frames: frame intervals from the display's swap ring (sysctl debug.s9swapring, Sdm845UfsProbe.cpp; GopFramebuffer's
// native_legacy_ring), for scroll measurements with no camera (docs/ios26-27.md G5, "the scroll measurement").
//
//   s9frames mark                 the ring's event count now (a mark for "since")
//   s9frames since MARK [-r]      every event after MARK: per event kind, how many and the intervals between them (ms: mean, median,
//                                 90th and 99th percentile, longest; how many over 8.3, 16.7, 33.3 and 50 ms), and the frames per
//                                 second over the span. -r prints the raw events too (microseconds since boot, kind, word).
//
// Kinds: 1 validated (iOS handed the display a swap), 2 fence wait begun, 3 fence passed, 4 flipped (direct scanout), 5 latched,
// 6 retired, 7 offered to the GPU copy (the half-float path), 8 blank. A frame on the panel is a latch (5) with direct scanout and a
// copy (7) without it; 1 is what the compositor produced either way.
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>

struct hdr { uint32_t count, cap; uint64_t first, n, now_us; };
enum { kMax = 4096 };

static int fetch(uint64_t first, struct hdr *h, uint64_t *ev)
{
	static unsigned char buf[sizeof(struct hdr) + kMax * 16];
	size_t len = sizeof(buf);
	if (sysctlbyname("debug.s9swapring", buf, &len, &first, sizeof(first)) != 0) return -1;
	if (len < sizeof(*h)) { errno = EIO; return -1; }
	memcpy(h, buf, sizeof(*h));
	if (ev && h->n) memcpy(ev, buf + sizeof(*h), h->n * 16);
	return 0;
}

static int cmp(const void *a, const void *b)
{
	const double x = *(const double *)a, y = *(const double *)b;
	return x < y ? -1 : x > y;
}

static const char *kName[9] = { "?", "validated", "fence-wait", "fence-pass", "flipped", "latched", "retired", "copy", "blank" };

int main(int argc, char **argv)
{
	struct hdr h;
	if (argc == 2 && !strcmp(argv[1], "mark")) {
		if (fetch(0, &h, NULL)) { fprintf(stderr, "s9frames: debug.s9swapring: %s\n", strerror(errno)); return 1; }
		printf("%u\n", h.count);
		return 0;
	}
	if (argc < 3 || strcmp(argv[1], "since")) {
		fprintf(stderr, "usage: s9frames mark | since MARK [-r]\n");
		return 2;
	}
	const uint64_t mark = strtoull(argv[2], NULL, 0);
	const int raw = argc > 3 && !strcmp(argv[3], "-r");
	// up to 65,536 events (the ring), fetched 4096 at a time
	static uint64_t all[65536 * 2];
	uint64_t got = 0, next = mark ? mark : 1, lost = 0;
	uint32_t count = 0;
	for (;;) {
		static uint64_t ev[kMax * 2];
		if (fetch(next, &h, ev)) { fprintf(stderr, "s9frames: debug.s9swapring: %s\n", strerror(errno)); return 1; }
		count = h.count;
		if (got == 0 && h.first > next) lost = h.first - next;
		if (!h.n) break;
		for (uint64_t i = 0; i < h.n && got < 65536; i++, got++) { all[got * 2] = ev[i * 2]; all[got * 2 + 1] = ev[i * 2 + 1]; }
		next = h.first + h.n;
		if (next >= count || got >= 65536) break;
	}
	printf("s9frames: events %llu..%u: %llu read%s", (unsigned long long)mark, count, (unsigned long long)got, lost ? "" : "\n");
	if (lost) printf(", %llu older ones already overwritten\n", (unsigned long long)lost);
	if (!got) return 0;
	const uint64_t t0 = all[0], t1 = all[(got - 1) * 2];
	printf("s9frames: span %.1f ms\n", (t1 - t0) / 1000.0);
	if (raw)
		for (uint64_t i = 0; i < got; i++) {
			const unsigned kind = (unsigned)(all[i * 2 + 1] >> 56);
			printf("  %llu %s %#llx\n", (unsigned long long)all[i * 2], kind < 9 ? kName[kind] : "?", (unsigned long long)all[i * 2 + 1]);
		}
	static double d[65536];
	for (unsigned kind = 1; kind < 9; kind++) {
		uint64_t n = 0, prev = 0, first = 0;
		unsigned over[4] = { 0 };
		for (uint64_t i = 0; i < got; i++) {
			if ((unsigned)(all[i * 2 + 1] >> 56) != kind) continue;
			const uint64_t t = all[i * 2];
			if (prev) {
				const double ms = (t - prev) / 1000.0;
				d[n - 1] = ms;
				over[0] += ms > 8.34; over[1] += ms > 16.7; over[2] += ms > 33.4; over[3] += ms > 50;
			} else first = t;
			prev = t;
			n++;
		}
		if (n < 2) { if (n) printf("%-10s 1\n", kName[kind]); continue; }
		const uint64_t m = n - 1;
		double sum = 0;
		for (uint64_t i = 0; i < m; i++) sum += d[i];
		qsort(d, m, sizeof(double), cmp);
		printf("%-10s %5llu  %5.1f/s  interval ms: mean %.1f median %.1f p90 %.1f p99 %.1f max %.1f; over 8.3: %u, 16.7: %u, 33.3: %u, "
		       "50: %u\n", kName[kind], (unsigned long long)n, m * 1e6 / (double)(prev - first), sum / m, d[m / 2], d[m * 9 / 10],
		       d[m * 99 / 100], d[m - 1], over[0], over[1], over[2], over[3]);
	}
	return 0;
}
