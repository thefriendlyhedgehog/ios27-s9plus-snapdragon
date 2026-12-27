// SPDX-License-Identifier: MIT
// S9Audio.driver: the S9+'s speakers, vibration motor and microphone for iOS 27. An AudioServerPlugIn, loaded by audiomxd from /System/Library/Audio/Plug-Ins/HAL, as Apple's own Bluetooth
// and AirPlay plug-ins are. What iOS plays goes to the kernel (Sdm845Slpi.cpp "Playback", s9adsp=5), through its
// S9Audio driver (Sdm845AudioService.cpp); the audio DSP and the two amplifiers do the rest.
//
// What iOS wants of such a plug-in is HakiOS's finding (Scion-Project/scion-kernel, userland/src/audio_plugin.c and docs/ios27/AUDIO-ROUTES.md, MIT,
// Copyright (c) 2025-2026 the HakiOS authors), and this is a smaller version of theirs: VirtualAudio.plugin makes the speaker's port (its volume, its
// place in Control Centre) of a device whose UID is "Speaker", and needs a second one, "Hawking", with a silent input, to build that route.
//
// A third device, "Actuator", carries the haptics: with a "closed-loop" haptics entry in the device tree iOS plays them as sound on it (also HakiOS's
// finding), and the kernel turns that into the vibration motor's strength (Sdm845Motor.cpp).
//
// A fourth, "Digital Mic", is the main microphone: one input whose data source control has the one source 'imic', of which VirtualAudio makes the
// built-in microphone's port (HakiOS's finding, on a device named "Codec"). Not "Codec": VirtualAudio picks all four of an iPhone 11's microphones, and
// refuses to record from more than two on a device of that name ("could not get input device"); newer iPhones have theirs on "Digital Mic", without that
// limit. The kernel listens only while this input is read, and stops by itself half a second after the last read.
//
// The devices' clock is mach_absolute_time at 48000 frames a second. iOS scales the samples by the volume itself; the control here is applied too,
// should iOS ever use it. Logged as org.blu-sharky.audio.
#include <CoreAudioTypes/CoreAudioTypes.h>
#include <CoreFoundation/CFPlugInCOM.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach_time.h>
#include <math.h>
#include <os/log.h>
#include <pthread.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>

// ---- AudioServerPlugIn.h and AudioHardwareBase.h, which the iOS SDK lacks (as macOS documents them) ----
typedef UInt32 AudioObjectID;
typedef struct { UInt32 selector, scope, element; } Address;
typedef struct { AudioStreamBasicDescription format; AudioValueRange rates; } RangedDescription;
typedef struct Host Host;
struct Host {
	OSStatus (*PropertiesChanged)(const Host *, AudioObjectID, UInt32, const Address *);
	void *rest[4];
};
typedef struct Driver Driver;
typedef Driver **Ref;
struct Driver {
	void *reserved;
	HRESULT (*QueryInterface)(void *, REFIID, LPVOID *);
	ULONG (*AddRef)(void *);
	ULONG (*Release)(void *);
	OSStatus (*Initialize)(Ref, const Host *);
	OSStatus (*CreateDevice)(Ref, CFDictionaryRef, const void *, AudioObjectID *);
	OSStatus (*DestroyDevice)(Ref, AudioObjectID);
	OSStatus (*AddDeviceClient)(Ref, AudioObjectID, const void *);
	OSStatus (*RemoveDeviceClient)(Ref, AudioObjectID, const void *);
	OSStatus (*PerformDeviceConfigurationChange)(Ref, AudioObjectID, UInt64, void *);
	OSStatus (*AbortDeviceConfigurationChange)(Ref, AudioObjectID, UInt64, void *);
	Boolean (*HasProperty)(Ref, AudioObjectID, pid_t, const Address *);
	OSStatus (*IsPropertySettable)(Ref, AudioObjectID, pid_t, const Address *, Boolean *);
	OSStatus (*GetPropertyDataSize)(Ref, AudioObjectID, pid_t, const Address *, UInt32, const void *, UInt32 *);
	OSStatus (*GetPropertyData)(Ref, AudioObjectID, pid_t, const Address *, UInt32, const void *, UInt32, UInt32 *, void *);
	OSStatus (*SetPropertyData)(Ref, AudioObjectID, pid_t, const Address *, UInt32, const void *, UInt32, const void *);
	OSStatus (*StartIO)(Ref, AudioObjectID, UInt32);
	OSStatus (*StopIO)(Ref, AudioObjectID, UInt32);
	OSStatus (*GetZeroTimeStamp)(Ref, AudioObjectID, UInt32, Float64 *, UInt64 *, UInt64 *);
	OSStatus (*WillDoIOOperation)(Ref, AudioObjectID, UInt32, UInt32, Boolean *, Boolean *);
	OSStatus (*BeginIOOperation)(Ref, AudioObjectID, UInt32, UInt32, UInt32, const void *);
	OSStatus (*DoIOOperation)(Ref, AudioObjectID, AudioObjectID, UInt32, UInt32, UInt32, const void *, void *, void *);
	OSStatus (*EndIOOperation)(Ref, AudioObjectID, UInt32, UInt32, UInt32, const void *);
};
#define TYPE_UUID CFUUIDGetConstantUUIDWithBytes(NULL, 0x44, 0x3A, 0xBA, 0xB8, 0xE7, 0xB3, 0x49, 0x1A, 0xB9, 0x85, 0xBE, 0xB9, 0x18, 0x70, 0x30, 0xDB)
#define INTERFACE_UUID CFUUIDGetConstantUUIDWithBytes(NULL, 0xEE, 0xA5, 0x77, 0x3D, 0xCC, 0x43, 0x49, 0xF1, 0x8E, 0x00, 0x8F, 0x96, 0xE7, 0xD2, 0x3B, 0x17)
enum { kUnknownProperty = 'who?', kBadSize = '!siz', kIllegal = 'nope', kBadObject = '!obj', kUnsupported = 'unop', kBadFormat = '!dat' };
enum { kGlobal = 'glob', kInput = 'inpt', kOutput = 'outp' };

enum { PLUGIN = 1, SPEAKER, SPEAKER_OUT, SPEAKER_IN, HAWKING, HAWKING_IN, VOLUME, ACTUATOR, ACTUATOR_OUT, CODEC, CODEC_IN, CODEC_SOURCE, LAST = CODEC_SOURCE };
#define RATE 48000.0
#define PERIOD 16384          // frames between time stamps, and the largest I/O buffer
#define RANGE_DB 48.0f        // the volume control's: a straight line of decibels, 0 is silence
#define CHUNK 4096            // the most a call carries inline

struct device {
	AudioObjectID object, out, in;
	CFStringRef uid;
	UInt32 outChannels, inChannels;
	unsigned running;
	UInt64 anchor, periods;
};
#define DEVICES 4
static struct device devices[DEVICES] = {
	{ .object = SPEAKER, .uid = CFSTR("Speaker"), .out = SPEAKER_OUT, .in = SPEAKER_IN, .outChannels = 2, .inChannels = 2 },
	{ .object = HAWKING, .uid = CFSTR("Hawking"), .in = HAWKING_IN, .inChannels = 1 },
	{ .object = ACTUATOR, .uid = CFSTR("Actuator"), .out = ACTUATOR_OUT, .outChannels = 1 },
	{ .object = CODEC, .uid = CFSTR("Digital Mic"), .in = CODEC_IN, .inChannels = 1 },
};
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static const Host *host;
static os_log_t logger;
static Float64 ticksPerFrame;
static Float32 volume = 1;
static Boolean inactive[LAST + 1];
// The microphones iOS picked last, 'imic' always among them, 0 past the end. It starts as iOS's own pick for an iPhone: when the pick changes,
// VirtualAudio waits for the stream to get one channel for each, which ours never does (one microphone, one channel), and that took 2 s.
static UInt32 picked[4] = { 'imic', 'smic', 'fmic', 'lmic' };
static io_connect_t kernel;
static kern_return_t kernelError;
static UInt64 written, refused;
static int peak;
static bool listening;        // the kernel was told to listen, for this run of the microphone
static unsigned tries;        // how often
static UInt64 asked, heard;   // frames
static int micPeak;

static struct device *deviceOf(AudioObjectID o) {
	for (int i = 0; i < DEVICES; i++)
		if (o && (o == devices[i].object || o == devices[i].out || o == devices[i].in)) return &devices[i];
	return NULL;
}
static AudioStreamBasicDescription formatOf(AudioObjectID stream) {
	const struct device *d = deviceOf(stream);
	const UInt32 n = stream == d->out ? d->outChannels : d->inChannels;
	return (AudioStreamBasicDescription) { .mSampleRate = RATE, .mFormatID = kAudioFormatLinearPCM,
		.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked, .mBytesPerPacket = 2 * n, .mFramesPerPacket = 1,
		.mBytesPerFrame = 2 * n, .mChannelsPerFrame = n, .mBitsPerChannel = 16 };
}
static Float32 toDb(Float32 v) { return -RANGE_DB * (1 - fminf(fmaxf(v, 0), 1)); }
static Float32 fromDb(Float32 db) { return fminf(fmaxf(1 + db / RANGE_DB, 0), 1); }

// ---- The kernel ----
static void openKernel(void) {
	const io_service_t service = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("S9Audio"));
	kernelError = service ? IOServiceOpen(service, mach_task_self(), 0, &kernel) : kIOReturnNoDevice;
	if (service) IOObjectRelease(service);
	if (kernelError) kernel = IO_OBJECT_NULL;
	os_log(logger, "kernel: S9Audio 0x%x", kernelError);
}
// Never waits: what the kernel has no room for is dropped there. The motor's one channel goes by method 1.
static void toMotor(const int16_t *samples, UInt32 frames) {
	for (UInt32 n; kernel && frames; samples += n, frames -= n) {
		n = frames < CHUNK / 2 ? frames : CHUNK / 2;
		if (IOConnectCallStructMethod(kernel, 1, samples, 2 * n, NULL, NULL)) return;   // no motor, or an odd count
	}
}
static void toKernel(const int16_t *samples, UInt32 frames) {
	const char *at = (const char *)samples;
	for (size_t left = (size_t)frames * 4; left;) {
		const size_t n = left < CHUNK ? left : CHUNK;
		const kern_return_t error = kernel ? IOConnectCallStructMethod(kernel, 0, at, n, NULL, NULL) : kernelError;
		if (error) {
			if (!refused) os_log_error(logger, "the kernel refused sound: 0x%x", error);
			refused += n / 4;
		}
		at += n; left -= n;
	}
	written += frames;
}

static void listen(bool on) {
	const uint64_t wanted = on;
	const kern_return_t error = kernel ? IOConnectCallScalarMethod(kernel, 3, &wanted, 1, NULL, NULL) : kernelError;
	if (on || error) os_log(logger, "microphone %{public}s: 0x%x", on ? "on" : "off", error);
}
// What has come; the rest is silence. Never waits. The kernel is told to listen at the first read of a run, not when the device starts.
static void fromKernel(int16_t *samples, UInt32 frames) {
	UInt32 at = 0;
	asked += frames;
	if (!listening && tries < 3) { listening = true; tries++; listen(true); }
	while (listening && kernel && at < frames) {
		size_t bytes = 2 * (size_t)(frames - at);
		if (bytes > CHUNK) bytes = CHUNK;
		const size_t wanted = bytes;
		const kern_return_t error = IOConnectCallStructMethod(kernel, 2, NULL, 0, samples + at, &bytes);
		if (error) { listening = false; break; }   // it had stopped by itself, or failed: asked again next time
		at += (UInt32)(bytes / 2);
		if (bytes < wanted) break;
	}
	for (UInt32 i = 0; i < at; i++) {
		const int v = samples[i] < 0 ? -samples[i] : samples[i];
		if (v > micPeak) micPeak = v;
	}
	heard += at;
	memset(samples + at, 0, 2 * (size_t)(frames - at));
}

// ---- Properties ----
struct value {
	UInt32 size;
	bool list, string;   // a list may be empty; a string is given with a reference
	union { UInt32 w[4]; Float64 d; Float32 f; CFStringRef s; AudioValueRange range; AudioStreamBasicDescription format; RangedDescription ranged; } u;
};
static struct value word(UInt32 w) { struct value v = { .size = 4 }; v.u.w[0] = w; return v; }
static struct value number(Float32 f) { struct value v = { .size = 4 }; v.u.f = f; return v; }
static struct value text(CFStringRef s) { struct value v = { .size = sizeof s, .string = true }; v.u.s = s; return v; }
static void add(struct value *v, UInt32 w) { v->list = true; if (w) { v->u.w[v->size / 4] = w; v->size += 4; } }

static struct value ofVolume(UInt32 selector) {
	struct value v = { 0 };
	switch (selector) {
	case 'bcls': return word('levl');
	case 'clas': return word('vlme');
	case 'stdv': return word(SPEAKER);
	case 'ownd': v.list = true; return v;
	case 'cscp': return word(kOutput);
	case 'celm': return word(0);
	case 'lcsv': return number(volume);
	case 'lcdv': return number(toDb(volume));
	case 'lcdr': v.u.range = (AudioValueRange) { -RANGE_DB, 0 }; v.size = sizeof v.u.range; return v;
	case 'lcsd': case 'lcds': return number(0);   // converted in getData
	}
	return v;
}
static struct value ofSource(UInt32 selector, UInt32 qualifierSize, const void *qualifier) {
	struct value v = { 0 };
	switch (selector) {
	case 'bcls': return word('slct');
	case 'clas': return word('dsrc');
	case 'stdv': return word(CODEC);
	case 'ownd': v.list = true; return v;
	case 'cscp': return word(kInput);
	case 'celm': return word(0);
	case 'scci': for (int i = 0; i < 4; i++) add(&v, picked[i]); return v;
	case 'scai': add(&v, 'imic'); return v;
	case 'scin': return text(qualifierSize == 4 && qualifier && *(const UInt32 *)qualifier == 'imic' ? CFSTR("Bottom") : CFSTR(""));
	}
	return v;
}
static struct value ofPlugIn(UInt32 selector, UInt32 qualifierSize, const void *qualifier) {
	struct value v = { 0 };
	switch (selector) {
	case 'bcls': return word('aobj');
	case 'clas': return word('aplg');
	case 'stdv': return word(0);
	case 'lmak': return text(CFSTR("UniXNU"));
	case 'ownd': case 'dev#': add(&v, SPEAKER); add(&v, HAWKING); add(&v, ACTUATOR); add(&v, CODEC); return v;
	case 'box#': v.list = true; return v;
	case 'uidb': return word(0);
	case 'uidd':
		for (int i = 0; i < DEVICES; i++)
			if (qualifierSize == sizeof(CFStringRef) && qualifier && *(const CFStringRef *)qualifier && CFEqual(*(const CFStringRef *)qualifier, devices[i].uid))
				return word(devices[i].object);
		return word(0);
	case 'rsrc': return text(CFSTR(""));
	}
	return v;
}
static struct value ofDevice(const struct device *d, UInt32 selector, UInt32 scope) {
	struct value v = { 0 };
	switch (selector) {
	case 'bcls': return word('aobj');
	case 'clas': return word('adev');
	case 'stdv': return word(PLUGIN);
	case 'lmak': return text(CFSTR("UniXNU"));
	case 'lnam': case 'uid ': case 'muid': return text(d->uid);
	case 'tran': return word('bltn');
	case 'akin': return word(d->object);
	case 'clkd': case 'ltnc': case 'saft': case 'hidn': return word(0);
	case 'livn': return word(1);
	case 'dflt': case 'sflt': return word(d->object == SPEAKER);
	case 'goin': return word(d->running != 0);
	case 'ownd': case 'stm#':
		if (scope != kInput) add(&v, d->out);
		if (scope != kOutput) add(&v, d->in);
		if (selector == 'ownd' && d->object == SPEAKER) add(&v, VOLUME);
		if (selector == 'ownd' && d->object == CODEC && scope != kOutput) add(&v, CODEC_SOURCE);
		v.list = true;
		return v;
	case 'ctrl': if (d->object == SPEAKER) add(&v, VOLUME); if (d->object == CODEC) add(&v, CODEC_SOURCE); v.list = true; return v;
	case 'nsrt': v.u.d = RATE; v.size = sizeof v.u.d; return v;
	case 'nsr#': v.u.range = (AudioValueRange) { RATE, RATE }; v.size = sizeof v.u.range; return v;
	case 'dch2': v.u.w[0] = 1; v.u.w[1] = 2; v.size = 8; return v;
	case 'ring': return word(PERIOD);
	}
	return v;
}
static struct value ofStream(const struct device *d, AudioObjectID stream, UInt32 selector) {
	struct value v = { 0 };
	switch (selector) {
	case 'bcls': return word('aobj');
	case 'clas': return word('astr');
	case 'stdv': return word(d->object);
	case 'sact': return word(!inactive[stream]);
	case 'sdir': return word(stream == d->in);
	case 'term': return word(stream == d->in ? 'micr' : 'spkr');
	case 'schn': return word(1);
	case 'ltnc': return word(0);
	case 'sfmt': case 'pft ': v.u.format = formatOf(stream); v.size = sizeof v.u.format; return v;
	case 'sfma': case 'pfta': v.u.ranged = (RangedDescription) { formatOf(stream), { RATE, RATE } }; v.size = sizeof v.u.ranged; return v;
	}
	return v;
}
static struct value property(AudioObjectID o, const Address *a, UInt32 qualifierSize, const void *qualifier) {
	const struct device *d = deviceOf(o);
	if (o == VOLUME) return ofVolume(a->selector);
	if (o == CODEC_SOURCE) return ofSource(a->selector, qualifierSize, qualifier);
	if (o == PLUGIN) return ofPlugIn(a->selector, qualifierSize, qualifier);
	if (!d) return (struct value) { 0 };
	return o == d->object ? ofDevice(d, a->selector, a->scope) : ofStream(d, o, a->selector);
}
static Boolean hasProperty(Ref r, AudioObjectID o, pid_t p, const Address *a) {
	(void)r; (void)p;
	if (!a) return false;
	const struct value v = property(o, a, 0, NULL);
	return v.size || v.list;
}
static OSStatus isSettable(Ref r, AudioObjectID o, pid_t p, const Address *a, Boolean *settable) {
	if (!settable || !hasProperty(r, o, p, a)) return kUnknownProperty;
	const UInt32 s = a->selector;
	const struct device *d = deviceOf(o);
	*settable = o == VOLUME ? s == 'lcsv' || s == 'lcdv' : o == CODEC_SOURCE ? s == 'scci' : !d ? false : o == d->object ? s == 'nsrt' : s == 'sact' || s == 'sfmt' || s == 'pft ';
	return 0;
}
static OSStatus getSize(Ref r, AudioObjectID o, pid_t p, const Address *a, UInt32 qn, const void *q, UInt32 *size) {
	if (!size || !hasProperty(r, o, p, a)) return o < PLUGIN || o > LAST ? kBadObject : kUnknownProperty;
	*size = property(o, a, qn, q).size;
	return 0;
}
static OSStatus getData(Ref r, AudioObjectID o, pid_t p, const Address *a, UInt32 qn, const void *q, UInt32 room, UInt32 *size, void *data) {
	if (!size || !data || !hasProperty(r, o, p, a)) return o < PLUGIN || o > LAST ? kBadObject : kUnknownProperty;
	if (o == VOLUME && (a->selector == 'lcsd' || a->selector == 'lcds')) {
		if (room < 4) return kBadSize;
		*(Float32 *)data = a->selector == 'lcsd' ? toDb(*(Float32 *)data) : fromDb(*(Float32 *)data);
		*size = 4;
		return 0;
	}
	pthread_mutex_lock(&lock);
	struct value v = property(o, a, qn, q);
	pthread_mutex_unlock(&lock);
	if (v.size > room) {
		if (!v.list) return kBadSize;
		v.size = room & ~3u;
	}
	memcpy(data, &v.u, v.size);
	if (v.string) CFRetain(v.u.s);
	*size = v.size;
	return 0;
}
static OSStatus setData(Ref r, AudioObjectID o, pid_t p, const Address *a, UInt32 qn, const void *q, UInt32 size, const void *data) {
	(void)qn; (void)q;
	Boolean settable = false;
	if (!data || isSettable(r, o, p, a, &settable)) return kUnknownProperty;
	if (!settable) return kIllegal;
	if (o == VOLUME) {
		if (size != 4) return kBadSize;
		const Float32 v = *(const Float32 *)data;
		pthread_mutex_lock(&lock);
		volume = a->selector == 'lcdv' ? fromDb(v) : fminf(fmaxf(v, 0), 1);
		pthread_mutex_unlock(&lock);
		os_log(logger, "volume control %.3f", volume);
		const Address changed[2] = { { 'lcsv', kGlobal, 0 }, { 'lcdv', kGlobal, 0 } };
		if (host) host->PropertiesChanged(host, VOLUME, 2, changed);
		return 0;
	}
	if (o == CODEC_SOURCE) {
		// iOS picks all of an iPhone's at once ('imic', 'smic', 'fmic', 'lmic'): taken if ours is among them, and given back as it was picked, with
		// word of the change: VirtualAudio waits 2 s for that before every recording otherwise (HALPropertySynchronizer.h)
		const UInt32 *w = data, n = size / 4;
		if (!size || size % 4 || n > 4) return kBadSize;
		bool ours = false;
		for (UInt32 i = 0; i < n; i++) ours |= w[i] == 'imic';
		if (!ours) return kIllegal;
		pthread_mutex_lock(&lock);
		for (UInt32 i = 0; i < 4; i++) picked[i] = i < n ? w[i] : 0;
		pthread_mutex_unlock(&lock);
		const Address changed = { 'scci', kGlobal, 0 };
		if (host) host->PropertiesChanged(host, CODEC_SOURCE, 1, &changed);
		return 0;
	}
	if (a->selector == 'sact') {
		if (size != 4) return kBadSize;
		inactive[o] = !*(const UInt32 *)data;
		return 0;
	}
	if (a->selector == 'nsrt') return size == 8 && *(const Float64 *)data == RATE ? 0 : kBadFormat;
	if (size != sizeof(AudioStreamBasicDescription)) return kBadSize;
	const AudioStreamBasicDescription *w = data, f = formatOf(o);
	return w->mSampleRate == f.mSampleRate && w->mFormatID == f.mFormatID && w->mChannelsPerFrame == f.mChannelsPerFrame &&
		w->mBitsPerChannel == f.mBitsPerChannel && (w->mFormatFlags & kAudioFormatFlagIsSignedInteger) ? 0 : kBadFormat;
}

// ---- I/O ----
static OSStatus startIO(Ref r, AudioObjectID o, UInt32 client) {
	(void)r; (void)client;
	struct device *d = deviceOf(o);
	if (!d || o != d->object) return kBadObject;
	pthread_mutex_lock(&lock);
	if (!d->running++) {
		d->anchor = mach_absolute_time();
		d->periods = 0;
		if (!kernel) openKernel();   // the DSP's part of the kernel may have come up after audiomxd
		if (o == SPEAKER) {
			written = refused = 0; peak = 0;
			os_log(logger, "playing");
		}
		if (o == CODEC) { listening = false; tries = 0; asked = heard = 0; micPeak = 0; }
	}
	pthread_mutex_unlock(&lock);
	return 0;
}
static OSStatus stopIO(Ref r, AudioObjectID o, UInt32 client) {
	(void)r; (void)client;
	struct device *d = deviceOf(o);
	if (!d || o != d->object) return kBadObject;
	pthread_mutex_lock(&lock);
	const bool last = d->running && !--d->running;
	if (last && o == SPEAKER) os_log(logger, "stopped after %.2f s, %llu frames refused, peak %d of 32768", written / RATE, refused, peak);
	if (last && o == CODEC) {
		if (tries) listen(false);
		listening = false; tries = 3;   // a late read doesn't start it again
		os_log(logger, "microphone: %.2f s asked for, %.2f s heard, peak %d of 32768", asked / RATE, heard / RATE, micPeak);
	}
	pthread_mutex_unlock(&lock);
	return 0;
}
static OSStatus zeroTime(Ref r, AudioObjectID o, UInt32 client, Float64 *sample, UInt64 *hostTime, UInt64 *seed) {
	(void)r; (void)client;
	const Float64 ticks = ticksPerFrame * PERIOD;
	struct device *d = deviceOf(o);
	if (!d) return kBadObject;
	pthread_mutex_lock(&lock);
	const UInt64 now = mach_absolute_time();
	if (now > d->anchor) d->periods = (UInt64)((Float64)(now - d->anchor) / ticks);
	*sample = (Float64)d->periods * PERIOD;
	*hostTime = d->anchor + (UInt64)((Float64)d->periods * ticks);
	*seed = 1;
	pthread_mutex_unlock(&lock);
	return 0;
}
static OSStatus willDo(Ref r, AudioObjectID o, UInt32 client, UInt32 operation, Boolean *will, Boolean *inPlace) {
	(void)r; (void)o; (void)client;
	*will = operation == 'read' || operation == 'rite';
	*inPlace = true;
	return 0;
}
static OSStatus beginEnd(Ref r, AudioObjectID o, UInt32 client, UInt32 operation, UInt32 frames, const void *cycle) {
	(void)r; (void)o; (void)client; (void)operation; (void)frames; (void)cycle;
	return 0;
}
static OSStatus doIO(Ref r, AudioObjectID o, AudioObjectID stream, UInt32 client, UInt32 operation, UInt32 frames, const void *cycle, void *buffer, void *second) {
	(void)r; (void)o; (void)client; (void)cycle; (void)second;
	const struct device *d = deviceOf(stream);
	if (!d) return kBadObject;
	if (operation == 'read' && stream == CODEC_IN) {
		pthread_mutex_lock(&lock);
		fromKernel(buffer, frames);
		pthread_mutex_unlock(&lock);
	} else if (operation == 'read') memset(buffer, 0, (size_t)frames * 2 * d->inChannels);
	if (operation == 'rite' && stream == ACTUATOR_OUT) toMotor(buffer, frames);
	if (operation == 'rite' && stream == SPEAKER_OUT) {
		int16_t *s = buffer;
		const Float32 gain = volume >= 1 ? 1 : volume <= 0 ? 0 : powf(10, toDb(volume) / 20);
		for (UInt32 i = 0; i < 2 * frames; i++) {
			if (gain < 1) s[i] = (int16_t)lrintf(s[i] * gain);
			const int v = s[i] < 0 ? -s[i] : s[i];
			if (v > peak) peak = v;
		}
		toKernel(s, frames);
	}
	return 0;
}

// ---- The driver ----
static HRESULT queryInterface(void *self, REFIID id, LPVOID *out) {
	CFUUIDRef u = CFUUIDCreateFromUUIDBytes(NULL, id);
	const Boolean ours = CFEqual(u, IUnknownUUID) || CFEqual(u, INTERFACE_UUID);
	CFRelease(u);
	if (!out || !ours) return E_NOINTERFACE;
	*out = self;
	return S_OK;
}
static ULONG one(void *self) { (void)self; return 1; }   // one driver, never freed
static OSStatus initialize(Ref r, const Host *h) {
	(void)r;
	mach_timebase_info_data_t t;
	mach_timebase_info(&t);
	host = h;
	ticksPerFrame = 1e9 * t.denom / t.numer / RATE;
	logger = os_log_create("org.blu-sharky.audio", "default");
	openKernel();
	return 0;
}
static OSStatus createDevice(Ref r, CFDictionaryRef c, const void *i, AudioObjectID *o) { (void)r; (void)c; (void)i; (void)o; return kUnsupported; }
static OSStatus destroyDevice(Ref r, AudioObjectID o) { (void)r; (void)o; return kUnsupported; }
static OSStatus deviceClient(Ref r, AudioObjectID o, const void *i) { (void)r; (void)o; (void)i; return 0; }
static OSStatus configuration(Ref r, AudioObjectID o, UInt64 a, void *i) { (void)r; (void)o; (void)a; (void)i; return 0; }
static Driver functions = { NULL, queryInterface, one, one, initialize, createDevice, destroyDevice, deviceClient, deviceClient, configuration, configuration,
	hasProperty, isSettable, getSize, getData, setData, startIO, stopIO, zeroTime, willDo, beginEnd, doIO, beginEnd };
static Driver *driver = &functions;

// The factory named in Info.plist
void *S9Audio_Create(CFAllocatorRef allocator, CFUUIDRef type);
__attribute__((visibility("default"))) void *S9Audio_Create(CFAllocatorRef allocator, CFUUIDRef type) {
	(void)allocator;
	return CFEqual(type, TYPE_UUID) ? &driver : NULL;
}
