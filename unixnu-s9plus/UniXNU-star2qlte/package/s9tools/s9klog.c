// s9klog: the kernel's console, live, from the ring that s9-pmsg-console.patch keeps and sysctl debug.s9con reads
// (Sdm845UfsProbe.cpp, s9LiveStart). Part of the debug shell's tools (scripts/build-devtools-ios.py).
//
//   s9klog                 everything the ring still holds, then exit
//   s9klog -f              the same, then follow (every 200 ms) until killed
//   s9klog -f -s OFFSET    start at console byte OFFSET (for a reader that reconnects)
//   s9klog -t              only the total number of console bytes so far
//
// With -o, a line "@OFFSET" goes to stderr after each chunk: the console offset the next read starts at, so the Mac's side
// (klog-watch.sh) can reconnect without repeating or losing text. A part the ring has already dropped, or the gap between the
// kernel's 64 KiB linear copy and the ring's attach, is reported on stdout as "== s9klog: N bytes lost ==".
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>

struct in {
	uint64_t from, upto;
};
struct hdr {
	uint64_t from, total, gap_lo, gap_hi;
};

static char buf[sizeof(struct hdr) + 65536];

static int readChunk(uint64_t from, uint64_t upto, struct hdr *h, const char **data, size_t *n)
{
	struct in in = { from, upto };
	size_t len = sizeof(buf);
	if (sysctlbyname("debug.s9con", buf, &len, &in, sizeof(in)) != 0)
		return -1;
	if (len < sizeof(struct hdr)) {
		errno = EIO;
		return -1;
	}
	memcpy(h, buf, sizeof(*h));
	*data = buf + sizeof(*h);
	*n = len - sizeof(*h);
	return 0;
}

int main(int argc, char **argv)
{
	int follow = 0, offsets = 0, totalOnly = 0, c;
	uint64_t from = 0;
	while ((c = getopt(argc, argv, "fos:t")) != -1) {
		switch (c) {
		case 'f': follow = 1; break;
		case 'o': offsets = 1; break;
		case 's': from = strtoull(optarg, NULL, 0); break;
		case 't': totalOnly = 1; break;
		default:
			fprintf(stderr, "usage: s9klog [-f] [-o] [-s offset] [-t]\n");
			return 2;
		}
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	struct hdr h;
	const char *data;
	size_t n;
	// The first call only learns the total: every byte below a total seen on an earlier call has been stored
	if (readChunk(from, 0, &h, &data, &n) != 0) {
		fprintf(stderr, "s9klog: sysctl debug.s9con: %s (a kernel without the live console, or s9con=0)\n", strerror(errno));
		return 1;
	}
	if (totalOnly) {
		printf("%" PRIu64 "\n", h.total);
		return 0;
	}
	uint64_t upto = h.total;
	for (;;) {
		for (;;) {
			if (readChunk(from, upto, &h, &data, &n) != 0) {
				fprintf(stderr, "s9klog: %s\n", strerror(errno));
				return 1;
			}
			if (h.from > from)
				printf("\n== s9klog: %" PRIu64 " bytes lost ==\n", h.from - from);
			from = h.from + n;
			if (n)
				fwrite(data, 1, n, stdout);
			fflush(stdout);
			if (offsets)
				fprintf(stderr, "@%" PRIu64 "\n", from);
			if (!n && from >= upto)
				break;
			if (!n) {
				// stopped at the gap, or nothing yet: one more call moves past it
				if (h.from == from)
					break;
			}
		}
		if (!follow)
			return 0;
		usleep(200000);
		upto = h.total;
	}
}
