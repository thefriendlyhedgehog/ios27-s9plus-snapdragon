// s9hid: button presses into iOS's HID event system from the debug shell (docs/ios26-27.md, the display work).
//
//   s9hid power | menu | volup | voldown          a press and release of that button
//   s9hid key PAGE USAGE                          any keyboard-type usage, e.g. "key 0x0c 0x30" (Consumer, Power)
//   s9hid tap X Y                                 a finger down and up at (X, Y), fractions of the panel (0..1, from top left)
//   s9hid swipe X1 Y1 X2 Y2 [MS]                  a finger down at (X1, Y1), moved to (X2, Y2) over MS ms (default 300), then up
//   options: -d MS (how long it's held, default 80), -S SENDER (the event's sender ID, hex; default 0 for buttons, the touch
//   screen's service for touches), -i MS (a swipe's step, default 8: 120 Hz, as the panel's controller reports), -n (dry run)
//
// Touches (2026-12-11, the scroll measurement): a hand event with one finger child, flagged display-integrated, from the sender ID of
// the panel's own digitizer service (ShengHidInput's NativeHidInput, PrimaryUsagePage 0x0d, PrimaryUsage 0x04), so backboardd routes
// it to the display's touch path as it does the panel's own touches. Down and up carry Range|Touch, a move Position.
//
// The lock screen turns the display off after its 6 s idle timeout (m4-ios27-disp1); a press of the side button (Consumer
// page 0x0c, usage 0x30, Power) wakes it, as on the phone itself. On 24B156 the kernel's own button path (Sdm845Buttons.cpp into
// NativeHidInput) isn't loaded, so this goes in from user space: IOHIDEventSystemClientDispatchEvent, which hidd and backboardd
// take as any other event. IOKit's IOHIDEvent functions are private, so they are looked up at run time. Signed with
// com.apple.private.hid.client.event-dispatch (scripts/build-devtools-ios.py).
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <mach/mach_time.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

typedef struct __IOHIDEventSystemClient *IOHIDEventSystemClientRef;
typedef struct __IOHIDEvent *IOHIDEventRef;

static IOHIDEventSystemClientRef (*ClientCreate)(CFAllocatorRef);
static IOHIDEventRef (*CreateKeyboardEvent)(CFAllocatorRef, uint64_t, uint32_t, uint32_t, Boolean, uint32_t);
static void (*SetSenderID)(IOHIDEventRef, uint64_t);
static void (*DispatchEvent)(IOHIDEventSystemClientRef, IOHIDEventRef);
// IOHIDFloat is a double on 64-bit
static IOHIDEventRef (*CreateDigitizerEvent)(CFAllocatorRef, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, double, double,
                                             double, double, double, Boolean, Boolean, uint32_t);
static IOHIDEventRef (*CreateFingerEvent)(CFAllocatorRef, uint64_t, uint32_t, uint32_t, uint32_t, double, double, double, double, double,
                                          Boolean, Boolean, uint32_t);
static void (*AppendEvent)(IOHIDEventRef, IOHIDEventRef, uint32_t);
static void (*SetIntegerValue)(IOHIDEventRef, uint32_t, long);
static void (*SetFloatValue)(IOHIDEventRef, uint32_t, double);

enum { kHand = 3, kRange = 1, kTouch = 2, kPosition = 4,
       kFieldIsDisplayIntegrated = 0xB0019, kFieldMajorRadius = 0xB0014, kFieldMinorRadius = 0xB0015 };

static int usage(void)
{
	fprintf(stderr, "usage: s9hid [-d MS] [-S SENDER] [-i MS] [-n] power|menu|volup|voldown | key PAGE USAGE | tap X Y |\n"
	                "             swipe X1 Y1 X2 Y2 [MS]\n");
	return 2;
}

static void send(IOHIDEventSystemClientRef client, uint32_t page, uint32_t use, int down, uint64_t sender)
{
	IOHIDEventRef ev = CreateKeyboardEvent(kCFAllocatorDefault, mach_absolute_time(), page, use, down ? 1 : 0, 0);
	if (!ev) { fprintf(stderr, "s9hid: no event\n"); exit(1); }
	if (sender && SetSenderID) SetSenderID(ev, sender);
	DispatchEvent(client, ev);
	CFRelease(ev);
}

// The registry ID of the panel's digitizer service (the touches' sender), 0 when none is found.
static uint64_t touchSender(void)
{
	io_iterator_t it = 0;
	if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOHIDEventService"), &it) != KERN_SUCCESS) return 0;
	uint64_t found = 0;
	for (io_service_t s; !found && (s = IOIteratorNext(it));) {
		int page = 0, use = 0;
		CFTypeRef p = IORegistryEntryCreateCFProperty(s, CFSTR("PrimaryUsagePage"), kCFAllocatorDefault, 0);
		CFTypeRef u = IORegistryEntryCreateCFProperty(s, CFSTR("PrimaryUsage"), kCFAllocatorDefault, 0);
		if (p && CFGetTypeID(p) == CFNumberGetTypeID()) CFNumberGetValue(p, kCFNumberIntType, &page);
		if (u && CFGetTypeID(u) == CFNumberGetTypeID()) CFNumberGetValue(u, kCFNumberIntType, &use);
		if (p) CFRelease(p);
		if (u) CFRelease(u);
		if (page == 0x0d && use == 0x04) IORegistryEntryGetRegistryEntryID(s, &found);
		IOObjectRelease(s);
	}
	IOObjectRelease(it);
	return found;
}

// One hand event with one finger: phase 0 down, 1 moved, 2 up
static void touch(IOHIDEventSystemClientRef client, double x, double y, int phase, uint64_t sender)
{
	const uint64_t now = mach_absolute_time();
	const uint32_t mask = phase == 1 ? kPosition : kRange | kTouch;
	const Boolean on = phase != 2;
	IOHIDEventRef hand = CreateDigitizerEvent(kCFAllocatorDefault, now, kHand, 0, 0, mask, 0, x, y, 0, 0, 0, on, on, 0);
	IOHIDEventRef finger = CreateFingerEvent(kCFAllocatorDefault, now, 1, 2, mask, x, y, 0, on ? 1.0 : 0, 0, on, on, 0);
	if (!hand || !finger) { fprintf(stderr, "s9hid: no digitizer event\n"); exit(1); }
	SetIntegerValue(hand, kFieldIsDisplayIntegrated, 1);
	SetIntegerValue(finger, kFieldIsDisplayIntegrated, 1);
	if (SetFloatValue) { SetFloatValue(finger, kFieldMajorRadius, 5.0); SetFloatValue(finger, kFieldMinorRadius, 5.0); }
	AppendEvent(hand, finger, 0);
	if (sender && SetSenderID) SetSenderID(hand, sender);
	DispatchEvent(client, hand);
	CFRelease(finger);
	CFRelease(hand);
}

static double frac(const char *s)
{
	char *end = NULL;
	const double v = strtod(s, &end);
	if (!end || *end || v < 0 || v > 1) { fprintf(stderr, "s9hid: %s is not a fraction of the panel (0..1)\n", s); exit(2); }
	return v;
}

int main(int argc, char **argv)
{
	unsigned hold = 80;
	uint64_t sender = 0;
	int dry = 0, c, senderSet = 0;
	unsigned step = 8;
	while ((c = getopt(argc, argv, "d:S:i:n")) != -1) {
		if (c == 'd') hold = (unsigned)strtoul(optarg, NULL, 0);
		else if (c == 'S') { sender = strtoull(optarg, NULL, 16); senderSet = 1; }
		else if (c == 'i') step = (unsigned)strtoul(optarg, NULL, 0);
		else if (c == 'n') dry = 1;
		else return usage();
	}
	argc -= optind;
	argv += optind;
	if (argc < 1) return usage();
	uint32_t page = 0, use = 0;
	int gesture = 0;   // 1 tap, 2 swipe
	double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
	unsigned span = 300;
	if (!strcmp(argv[0], "tap") && argc == 3) { gesture = 1; x1 = x2 = frac(argv[1]); y1 = y2 = frac(argv[2]); }
	else if (!strcmp(argv[0], "swipe") && (argc == 5 || argc == 6)) {
		gesture = 2; x1 = frac(argv[1]); y1 = frac(argv[2]); x2 = frac(argv[3]); y2 = frac(argv[4]);
		if (argc == 6) span = (unsigned)strtoul(argv[5], NULL, 0);
	}
	else if (!strcmp(argv[0], "power")) { page = 0x0c; use = 0x30; }
	else if (!strcmp(argv[0], "menu")) { page = 0x0c; use = 0x40; }
	else if (!strcmp(argv[0], "volup")) { page = 0x0c; use = 0xe9; }
	else if (!strcmp(argv[0], "voldown")) { page = 0x0c; use = 0xea; }
	else if (!strcmp(argv[0], "key") && argc == 3) { page = (uint32_t)strtoul(argv[1], NULL, 0); use = (uint32_t)strtoul(argv[2], NULL, 0); }
	else return usage();

	void *iokit = dlopen("/System/Library/Frameworks/IOKit.framework/IOKit", RTLD_NOW);
	if (!iokit) { fprintf(stderr, "s9hid: IOKit: %s\n", dlerror()); return 1; }
	ClientCreate = (IOHIDEventSystemClientRef (*)(CFAllocatorRef))dlsym(iokit, "IOHIDEventSystemClientCreate");
	CreateKeyboardEvent = (IOHIDEventRef (*)(CFAllocatorRef, uint64_t, uint32_t, uint32_t, Boolean, uint32_t))dlsym(iokit, "IOHIDEventCreateKeyboardEvent");
	SetSenderID = (void (*)(IOHIDEventRef, uint64_t))dlsym(iokit, "IOHIDEventSetSenderID");
	DispatchEvent = (void (*)(IOHIDEventSystemClientRef, IOHIDEventRef))dlsym(iokit, "IOHIDEventSystemClientDispatchEvent");
	CreateDigitizerEvent = (IOHIDEventRef (*)(CFAllocatorRef, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, double, double,
	                                          double, double, double, Boolean, Boolean, uint32_t))dlsym(iokit, "IOHIDEventCreateDigitizerEvent");
	CreateFingerEvent = (IOHIDEventRef (*)(CFAllocatorRef, uint64_t, uint32_t, uint32_t, uint32_t, double, double, double, double, double,
	                                       Boolean, Boolean, uint32_t))dlsym(iokit, "IOHIDEventCreateDigitizerFingerEvent");
	AppendEvent = (void (*)(IOHIDEventRef, IOHIDEventRef, uint32_t))dlsym(iokit, "IOHIDEventAppendEvent");
	SetIntegerValue = (void (*)(IOHIDEventRef, uint32_t, long))dlsym(iokit, "IOHIDEventSetIntegerValue");
	SetFloatValue = (void (*)(IOHIDEventRef, uint32_t, double))dlsym(iokit, "IOHIDEventSetFloatValue");
	if (gesture && (!CreateDigitizerEvent || !CreateFingerEvent || !AppendEvent || !SetIntegerValue)) {
		fprintf(stderr, "s9hid: missing digitizer functions (hand %p, finger %p, append %p, integer %p)\n", (void *)CreateDigitizerEvent,
		        (void *)CreateFingerEvent, (void *)AppendEvent, (void *)SetIntegerValue);
		return 1;
	}
	if (!ClientCreate || !CreateKeyboardEvent || !DispatchEvent) {
		fprintf(stderr, "s9hid: missing IOHIDEvent functions (create %p, keyboard %p, dispatch %p)\n", (void *)ClientCreate,
		        (void *)CreateKeyboardEvent, (void *)DispatchEvent);
		return 1;
	}
	if (gesture) {
		if (!senderSet) sender = touchSender();
		if (!sender) fprintf(stderr, "s9hid: no touch screen service found; sending with sender 0\n");
		printf("s9hid: %s (%.3f, %.3f) -> (%.3f, %.3f), %u ms, steps of %u ms, sender 0x%llx%s\n", gesture == 1 ? "tap" : "swipe", x1, y1,
		       x2, y2, gesture == 1 ? hold : span, step, (unsigned long long)sender, dry ? " (dry run)" : "");
	} else
		printf("s9hid: page 0x%02x usage 0x%02x, held %u ms, sender 0x%llx%s\n", page, use, hold, (unsigned long long)sender,
		       dry ? " (dry run)" : "");
	if (dry) return 0;
	IOHIDEventSystemClientRef client = ClientCreate(kCFAllocatorDefault);
	if (!client) { fprintf(stderr, "s9hid: no event system client\n"); return 1; }
	if (gesture) {
		touch(client, x1, y1, 0, sender);
		if (gesture == 1) usleep(hold * 1000);
		else {
			if (!step) step = 8;
			const unsigned n = span / step ? span / step : 1;
			for (unsigned i = 1; i <= n; i++) {
				usleep(step * 1000);
				touch(client, x1 + (x2 - x1) * i / n, y1 + (y2 - y1) * i / n, 1, sender);
			}
		}
		touch(client, x2, y2, 2, sender);
		usleep(50 * 1000);
		CFRelease(client);
		return 0;
	}
	send(client, page, use, 1, sender);
	usleep(hold * 1000);
	send(client, page, use, 0, sender);
	usleep(50 * 1000);   // let the client's queue drain before it goes away
	CFRelease(client);
	return 0;
}
