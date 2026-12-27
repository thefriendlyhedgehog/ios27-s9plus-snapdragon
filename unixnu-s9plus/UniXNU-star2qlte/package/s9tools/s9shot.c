// s9shot [-s STEP]: what the panel shows, from sysctl debug.s9fb (Sdm845UfsProbe.cpp, s9fbSysctl), for the Mac's fb-shot.sh.
// STEP 1, 2 (default), 4 or 8 keeps every STEP-th pixel of every STEP-th row (1440 x 2960 at 1; 720 x 1480 at 2).
// stdout: one text line "S9SHOT1 <width> <height> <step> <frames-before> <frames-after>\n", then width * height 32-bit pixels
// (B, G, R, x) in row order. frames-before/after are the display's copy counts around the read: if they differ, a new frame
// landed during the read and the picture may mix two frames. Exit 1 if the sysctl isn't there (an older kernel, or no display).
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/sysctl.h>

struct in_args { uint64_t first; uint32_t step, pad; };
struct hdr { uint32_t width, height, step, pad; uint64_t first, frames; };

static int read_chunk(uint64_t first, uint32_t step, struct hdr *h, uint32_t *px, size_t *n)
{
	enum { CHUNK = 65536 };
	static unsigned char buf[sizeof(struct hdr) + CHUNK];
	struct in_args in = { first, step, 0 };
	size_t len = sizeof(buf);
	if (sysctlbyname("debug.s9fb", buf, &len, &in, sizeof(in)) != 0) return -1;
	if (len < sizeof(struct hdr)) { errno = EIO; return -1; }
	memcpy(h, buf, sizeof(*h));
	*n = (len - sizeof(struct hdr)) / 4;
	if (px && *n) memcpy(px, buf + sizeof(struct hdr), *n * 4);
	return 0;
}

int main(int argc, char **argv)
{
	uint32_t step = 2;
	int c;
	while ((c = getopt(argc, argv, "s:")) != -1) {
		if (c == 's') step = (uint32_t)strtoul(optarg, NULL, 0);
		else { fprintf(stderr, "usage: s9shot [-s 1|2|4|8]\n"); return 2; }
	}
	struct hdr h;
	size_t n;
	if (read_chunk(0, step, &h, NULL, &n) != 0) { fprintf(stderr, "s9shot: debug.s9fb: %s\n", strerror(errno)); return 1; }
	const uint64_t total = (uint64_t)h.width * h.height;
	uint32_t *img = malloc(total * 4);
	if (!img) { fprintf(stderr, "s9shot: no memory for %llu pixels\n", (unsigned long long)total); return 1; }
	const uint64_t before = h.frames;
	uint64_t done = 0;
	while (done < total) {
		if (read_chunk(done, step, &h, img + done, &n) != 0) { fprintf(stderr, "s9shot: at %llu: %s\n", (unsigned long long)done, strerror(errno)); return 1; }
		if (!n) break;
		done += n;
	}
	if (done != total) { fprintf(stderr, "s9shot: %llu of %llu pixels\n", (unsigned long long)done, (unsigned long long)total); return 1; }
	printf("S9SHOT1 %u %u %u %llu %llu\n", h.width, h.height, h.step, (unsigned long long)before, (unsigned long long)h.frames);
	fflush(stdout);
	if (fwrite(img, 4, total, stdout) != total) return 1;
	return 0;
}
