// s9sysctl: a small sysctl(8) for the debug shell (iOS ships none). Part of scripts/build-devtools-ios.py.
//
//   s9sysctl NAME...          "NAME: VALUE" for each (a node prints everything under it)
//   s9sysctl -n NAME...       the values alone
//   s9sysctl -a [PREFIX]      every readable name (under PREFIX)
//   s9sysctl -w NAME=VALUE    set an integer or a string (root)
//   s9sysctl -r NAME          the value's raw bytes on stdout, whatever its type (e.g. debug.s9decmp's capture)
//
// Names are walked with the kernel's own {0,2} "next" and {0,3} "name to OID" nodes, and each value is printed from its format
// ({0,4}): integers and strings as they are, kern.boottime and other timevals as seconds, vm.loadavg, vm.swapusage and
// kern.clockrate decoded, any other structure as a short hex dump.
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static int bare;

static int name2oid(const char *name, int *oid, size_t *len)
{
	int q[2] = { 0, 3 };
	size_t bytes = CTL_MAXNAME * sizeof(int);
	if (sysctl(q, 2, oid, &bytes, (void *)name, strlen(name)) != 0)
		return -1;
	*len = bytes / sizeof(int);
	return 0;
}

static int oid2name(const int *oid, size_t len, char *name, size_t size)
{
	int q[CTL_MAXNAME + 2] = { 0, 1 };
	memcpy(q + 2, oid, len * sizeof(int));
	size_t n = size;
	if (sysctl(q, (u_int)(len + 2), name, &n, NULL, 0) != 0)
		return -1;
	return 0;
}

static int oidfmt(const int *oid, size_t len, unsigned *kind, char *fmt, size_t size)
{
	int q[CTL_MAXNAME + 2] = { 0, 4 };
	char b[1024];
	memcpy(q + 2, oid, len * sizeof(int));
	size_t n = sizeof(b);
	if (sysctl(q, (u_int)(len + 2), b, &n, NULL, 0) != 0)
		return -1;
	memcpy(kind, b, sizeof(*kind));
	snprintf(fmt, size, "%s", b + sizeof(*kind));
	return 0;
}

// the OID after `oid` in the kernel's walk; 0 when there is none
static int nextOid(const int *oid, size_t len, int *next, size_t *nlen)
{
	int q[CTL_MAXNAME + 2] = { 0, 2 };
	memcpy(q + 2, oid, len * sizeof(int));
	size_t n = CTL_MAXNAME * sizeof(int);
	if (sysctl(q, (u_int)(len + 2), next, &n, NULL, 0) != 0)
		return -1;
	*nlen = n / sizeof(int);
	return 0;
}

static void hexdump(const unsigned char *p, size_t n)
{
	size_t show = n < 64 ? n : 64;
	for (size_t i = 0; i < show; i++)
		printf("%02x", p[i]);
	if (show < n)
		printf("... (%zu bytes)", n);
}

static int show(const int *oid, size_t len, const char *name)
{
	unsigned kind;
	char fmt[256];
	if (oidfmt(oid, len, &kind, fmt, sizeof(fmt)) != 0)
		return -1;
	if ((kind & CTLTYPE) == CTLTYPE_NODE)
		return 1;
	size_t n = 0;
	if (sysctl((int *)oid, (u_int)len, NULL, &n, NULL, 0) != 0)
		return -1;
	n += n / 8 + 64;
	unsigned char *v = malloc(n + 1);
	if (!v)
		return -1;
	if (sysctl((int *)oid, (u_int)len, v, &n, NULL, 0) != 0) {
		free(v);
		return -1;
	}
	if (!bare)
		printf("%s: ", name);
	switch (kind & CTLTYPE) {
	case CTLTYPE_STRING:
		v[n] = 0;
		printf("%s", (char *)v);
		break;
	case CTLTYPE_INT:
		for (size_t i = 0; i + 4 <= n; i += 4) {
			int32_t x;
			memcpy(&x, v + i, 4);
			if (fmt[0] == 'I' && fmt[1] == 'U')
				printf(i ? " %" PRIu32 : "%" PRIu32, (uint32_t)x);
			else
				printf(i ? " %" PRId32 : "%" PRId32, x);
		}
		break;
	case CTLTYPE_QUAD:
		for (size_t i = 0; i + 8 <= n; i += 8) {
			int64_t x;
			memcpy(&x, v + i, 8);
			if (fmt[0] == 'Q' && fmt[1] == 'U')
				printf(i ? " %" PRIu64 : "%" PRIu64, (uint64_t)x);
			else
				printf(i ? " %" PRId64 : "%" PRId64, x);
		}
		break;
	default:
		if (!strcmp(fmt, "S,timeval") && n >= sizeof(struct timeval)) {
			struct timeval tv;
			memcpy(&tv, v, sizeof(tv));
			time_t s = tv.tv_sec;
			char when[64];
			strftime(when, sizeof(when), "%F %T %Z", localtime(&s));
			printf("{ sec = %ld, usec = %d } %s", (long)tv.tv_sec, (int)tv.tv_usec, when);
		} else if (!strcmp(fmt, "S,loadavg") && n >= sizeof(struct loadavg)) {
			struct loadavg l;
			memcpy(&l, v, sizeof(l));
			printf("{ %.2f %.2f %.2f }", (double)l.ldavg[0] / l.fscale, (double)l.ldavg[1] / l.fscale,
			       (double)l.ldavg[2] / l.fscale);
		} else if (!strcmp(fmt, "S,xsw_usage") && n >= sizeof(struct xsw_usage)) {
			struct xsw_usage s;
			memcpy(&s, v, sizeof(s));
			printf("total = %.2fM  used = %.2fM  free = %.2fM", s.xsu_total / 1048576.0, s.xsu_used / 1048576.0,
			       s.xsu_avail / 1048576.0);
		} else if (!strcmp(fmt, "S,clockinfo") && n >= sizeof(struct clockinfo)) {
			struct clockinfo c;
			memcpy(&c, v, sizeof(c));
			printf("{ hz = %d, tick = %d, profhz = %d, stathz = %d }", c.hz, c.tick, c.profhz, c.stathz);
		} else {
			printf("<%s> ", fmt);
			hexdump(v, n);
		}
	}
	printf("\n");
	free(v);
	return 0;
}

// everything at or under `prefix` (all of it when prefix is empty), in the kernel's order
static int walk(const char *prefix)
{
	int oid[CTL_MAXNAME], next[CTL_MAXNAME];
	size_t len = 0, plen = strlen(prefix);   // an empty OID: the walk starts at the first node
	int found = 0;
	if (plen) {
		if (name2oid(prefix, oid, &len) != 0) {
			fprintf(stderr, "s9sysctl: %s: %s\n", prefix, strerror(errno));
			return 1;
		}
		char name[1024];
		if (oid2name(oid, len, name, sizeof(name)) == 0 && show(oid, len, name) == 0)
			found = 1;
	}
	for (;;) {
		size_t nlen;
		if (nextOid(oid, len, next, &nlen) != 0)
			break;
		char name[1024];
		if (oid2name(next, nlen, name, sizeof(name)) != 0)
			break;
		if (plen && (strncmp(name, prefix, plen) || (name[plen] && name[plen] != '.')))
			break;
		show(next, nlen, name);
		found = 1;
		memcpy(oid, next, nlen * sizeof(int));
		len = nlen;
	}
	return found ? 0 : 1;
}

static int set(char *arg)
{
	char *eq = strchr(arg, '=');
	if (!eq)
		return 2;
	*eq = 0;
	const char *value = eq + 1;
	int oid[CTL_MAXNAME];
	size_t len;
	unsigned kind;
	char fmt[256];
	if (name2oid(arg, oid, &len) != 0 || oidfmt(oid, len, &kind, fmt, sizeof(fmt)) != 0) {
		fprintf(stderr, "s9sysctl: %s: %s\n", arg, strerror(errno));
		return 1;
	}
	char name[1024];
	snprintf(name, sizeof(name), "%s", arg);
	printf("%s: ", name);
	int saved = bare;
	bare = 1;
	show(oid, len, name);
	bare = saved;
	int r;
	switch (kind & CTLTYPE) {
	case CTLTYPE_INT: {
		int32_t x = (int32_t)strtol(value, NULL, 0);
		r = sysctl(oid, (u_int)len, NULL, NULL, &x, sizeof(x));
		break;
	}
	case CTLTYPE_QUAD: {
		int64_t x = strtoll(value, NULL, 0);
		r = sysctl(oid, (u_int)len, NULL, NULL, &x, sizeof(x));
		break;
	}
	case CTLTYPE_STRING:
		r = sysctl(oid, (u_int)len, NULL, NULL, (void *)value, strlen(value) + 1);
		break;
	default:
		fprintf(stderr, "s9sysctl: %s: can only set integers and strings\n", name);
		return 1;
	}
	if (r != 0) {
		fprintf(stderr, "s9sysctl: %s: %s\n", name, strerror(errno));
		return 1;
	}
	printf(" -> ");
	bare = 1;
	show(oid, len, name);
	return 0;
}

static int raw(const char *name)
{
	size_t len = 0;
	if (sysctlbyname(name, NULL, &len, NULL, 0) != 0) {
		fprintf(stderr, "s9sysctl: %s: %s\n", name, strerror(errno));
		return 1;
	}
	len += 4096;
	void *buf = malloc(len);
	if (!buf || sysctlbyname(name, buf, &len, NULL, 0) != 0) {
		fprintf(stderr, "s9sysctl: %s: %s\n", name, strerror(errno));
		return 1;
	}
	fwrite(buf, 1, len, stdout);
	free(buf);
	return 0;
}

int main(int argc, char **argv)
{
	int all = 0, write = 0, c, rc = 0;
	while ((c = getopt(argc, argv, "anwr:")) != -1) {
		switch (c) {
		case 'r': return raw(optarg);
		case 'a': all = 1; break;
		case 'n': bare = 1; break;
		case 'w': write = 1; break;
		default:
			fprintf(stderr, "usage: s9sysctl [-n] name... | -a [prefix] | -w name=value | -r name\n");
			return 2;
		}
	}
	if (all)
		return walk(optind < argc ? argv[optind] : "");
	if (optind >= argc) {
		fprintf(stderr, "usage: s9sysctl [-n] name... | -a [prefix] | -w name=value | -r name\n");
		return 2;
	}
	for (int i = optind; i < argc; i++) {
		if (write || strchr(argv[i], '=')) {
			rc |= set(argv[i]);
			continue;
		}
		int oid[CTL_MAXNAME];
		size_t len;
		if (name2oid(argv[i], oid, &len) != 0) {
			fprintf(stderr, "s9sysctl: %s: %s\n", argv[i], strerror(errno));
			rc = 1;
			continue;
		}
		int s = show(oid, len, argv[i]);
		if (s == 1)
			rc |= walk(argv[i]);
		else if (s < 0) {
			fprintf(stderr, "s9sysctl: %s: %s\n", argv[i], strerror(errno));
			rc = 1;
		}
	}
	return rc;
}
