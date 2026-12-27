// s9ioreg: the IORegistry for the debug shell. iOS's /usr/sbin/ioreg is launch-constrained (AMFI kills it when our bash starts
// it, HANDOFF "Experiments"); this one lives under /private/var/s9dev, which exec-waive= covers. Part of build-devtools-ios.py.
//
//   s9ioreg [-l] [-p PLANE] [-d DEPTH] [-w WIDTH]   the tree (IOService by default), with -l every property
//   s9ioreg -c CLASS | -n NAME [-l] [-r]            entries of that class (IOObjectConformsTo) or name; -r: their subtrees
//   s9ioreg -k KEY ...                              only that property (repeatable), for every entry printed
//
// Output follows ioreg's: "+-o name  <class C, id 0x..., ...>", properties as  "key" = value. Data longer than WIDTH bytes
// (default 64) is cut.
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int props, recurse, maxDepth = -1, width = 64;
static const char *plane = kIOServicePlane, *byClass, *byName;
static const char *keys[32];
static int nkeys;

static void pad(int depth)
{
	for (int i = 0; i < depth; i++)
		fputs("  | ", stdout);
}

static void printValue(CFTypeRef v, int depth);

static void printString(CFStringRef s)
{
	char b[4096];
	if (CFStringGetCString(s, b, sizeof(b), kCFStringEncodingUTF8))
		printf("\"%s\"", b);
	else
		printf("<string>");
}

static void printDictBody(CFDictionaryRef d, int depth, int filter)
{
	CFIndex n = CFDictionaryGetCount(d);
	const void **k = calloc((size_t)n + 1, sizeof(void *)), **v = calloc((size_t)n + 1, sizeof(void *));
	CFDictionaryGetKeysAndValues(d, k, v);
	for (CFIndex i = 0; i < n; i++) {
		char name[512] = "?";
		if (CFGetTypeID(k[i]) == CFStringGetTypeID())
			CFStringGetCString(k[i], name, sizeof(name), kCFStringEncodingUTF8);
		if (filter && nkeys) {
			int want = 0;
			for (int j = 0; j < nkeys; j++)
				if (!strcmp(keys[j], name))
					want = 1;
			if (!want)
				continue;
		}
		pad(depth);
		printf("    \"%s\" = ", name);
		printValue(v[i], depth + 1);
		printf("\n");
	}
	free(k);
	free(v);
}

static void printValue(CFTypeRef v, int depth)
{
	CFTypeID t = CFGetTypeID(v);
	if (t == CFStringGetTypeID()) {
		printString(v);
	} else if (t == CFNumberGetTypeID()) {
		long long x = 0;
		CFNumberGetValue(v, kCFNumberLongLongType, &x);
		printf("%lld", x);
		if (x > 9 || x < 0)
			printf(" (0x%llx)", (unsigned long long)x);
	} else if (t == CFBooleanGetTypeID()) {
		printf("%s", CFBooleanGetValue(v) ? "Yes" : "No");
	} else if (t == CFDataGetTypeID()) {
		const UInt8 *p = CFDataGetBytePtr(v);
		CFIndex n = CFDataGetLength(v), show = n < width ? n : width;
		printf("<");
		for (CFIndex i = 0; i < show; i++)
			printf("%02x", p[i]);
		printf(show < n ? "...> (%ld bytes)" : ">", (long)n);
	} else if (t == CFArrayGetTypeID()) {
		CFIndex n = CFArrayGetCount(v);
		printf("(");
		for (CFIndex i = 0; i < n; i++) {
			if (i)
				printf(",");
			printValue(CFArrayGetValueAtIndex(v, i), depth);
		}
		printf(")");
	} else if (t == CFDictionaryGetTypeID()) {
		CFIndex n = CFDictionaryGetCount(v);
		const void **k = calloc((size_t)n + 1, sizeof(void *)), **vs = calloc((size_t)n + 1, sizeof(void *));
		CFDictionaryGetKeysAndValues(v, k, vs);
		printf("{");
		for (CFIndex i = 0; i < n; i++) {
			if (i)
				printf(",");
			if (CFGetTypeID(k[i]) == CFStringGetTypeID())
				printString(k[i]);
			printf("=");
			printValue(vs[i], depth);
		}
		printf("}");
		free(k);
		free(vs);
	} else {
		printf("<type %lu>", (unsigned long)t);
	}
}

static void printEntry(io_registry_entry_t e, int depth)
{
	io_name_t name = "", cls = "";
	uint64_t id = 0;
	IORegistryEntryGetNameInPlane(e, plane, name);
	IOObjectGetClass(e, cls);
	IORegistryEntryGetRegistryEntryID(e, &id);
	uint32_t busy = 0;
	IOServiceGetBusyState(e, &busy);
	pad(depth);
	printf("+-o %s  <class %s, id 0x%llx, %s, busy %u, retain %u>\n", name, cls, (unsigned long long)id,
	       IOObjectConformsTo(e, "IOService") ? (busy ? "registered, busy" : "registered") : "!registered", busy,
	       IOObjectGetKernelRetainCount(e));
	if (props || nkeys) {
		CFMutableDictionaryRef d = NULL;
		if (IORegistryEntryCreateCFProperties(e, &d, kCFAllocatorDefault, 0) == KERN_SUCCESS && d) {
			pad(depth);
			printf("    {\n");
			printDictBody(d, depth, 1);
			pad(depth);
			printf("    }\n");
			CFRelease(d);
		}
	}
}

static void walk(io_registry_entry_t e, int depth)
{
	printEntry(e, depth);
	if (maxDepth >= 0 && depth >= maxDepth)
		return;
	io_iterator_t it;
	if (IORegistryEntryGetChildIterator(e, plane, &it) != KERN_SUCCESS)
		return;
	io_registry_entry_t c;
	while ((c = IOIteratorNext(it))) {
		walk(c, depth + 1);
		IOObjectRelease(c);
	}
	IOObjectRelease(it);
}

static int matches(io_registry_entry_t e)
{
	if (byClass && !IOObjectConformsTo(e, byClass))
		return 0;
	if (byName) {
		io_name_t name = "";
		IORegistryEntryGetNameInPlane(e, plane, name);
		if (strcmp(name, byName))
			return 0;
	}
	return 1;
}

int main(int argc, char **argv)
{
	int c;
	while ((c = getopt(argc, argv, "c:d:k:ln:p:rw:")) != -1) {
		switch (c) {
		case 'c': byClass = optarg; break;
		case 'd': maxDepth = atoi(optarg); break;
		case 'k': if (nkeys < 32) keys[nkeys++] = optarg; break;
		case 'l': props = 1; break;
		case 'n': byName = optarg; break;
		case 'p': plane = optarg; break;
		case 'r': recurse = 1; break;
		case 'w': width = atoi(optarg) > 0 ? atoi(optarg) : 1 << 20; break;
		default:
			fprintf(stderr, "usage: s9ioreg [-l] [-p plane] [-d depth] [-w width] [-c class | -n name [-r]] [-k key]...\n");
			return 2;
		}
	}
	setvbuf(stdout, NULL, _IOFBF, 1 << 16);
	io_registry_entry_t root = IORegistryGetRootEntry(MACH_PORT_NULL);
	if (!root) {
		fprintf(stderr, "s9ioreg: no registry root\n");
		return 1;
	}
	if (!byClass && !byName) {
		walk(root, 0);
		return 0;
	}
	io_iterator_t it;
	if (IORegistryEntryCreateIterator(root, plane, kIORegistryIterateRecursively, &it) != KERN_SUCCESS) {
		fprintf(stderr, "s9ioreg: no iterator for plane %s\n", plane);
		return 1;
	}
	io_registry_entry_t e;
	int found = 0;
	while ((e = IOIteratorNext(it))) {
		if (matches(e)) {
			found++;
			if (recurse)
				walk(e, 0);
			else
				printEntry(e, 0);
		}
		IOObjectRelease(e);
	}
	IOObjectRelease(it);
	return found ? 0 : 1;
}
