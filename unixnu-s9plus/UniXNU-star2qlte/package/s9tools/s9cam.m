/*
 * Cameras for iOS 27 made in user space (HANDOFF-ios27-usable.md, "Cameras"): a CMIOExtension provider with two devices of one stream each,
 * the main rear camera and the front one. iOS takes only a device's first stream; board.toml's fixups name them by the stream's position.
 * cameracaptured finds it through launchd's event stream com.apple.cmio.registerassistantservice.system-extensions.matching, so this
 * runs as the stand-in of a job that listens there (com.apple.cmio.ContinuityCaptureAgent). The pictures come from the
 * kernel's driver (s9camera.h) through s9raw.c; without the driver (s9cam= below 3) it is a moving test pattern.
 *
 * The iPhone SDK exports CoreMediaIO's classes without headers; the declarations below follow the macOS 27 SDK's CMIOExtension*.h.
 */
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <IOSurface/IOSurfaceRef.h>
#import <ImageIO/ImageIO.h>
#import <os/log.h>
#include <pthread.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <time.h>
#include <unistd.h>
#include "s9camera.h"
#include "s9raw.h"

typedef NSString *CMIOExtensionProperty;
extern CMIOExtensionProperty const CMIOExtensionPropertyProviderName;
extern CMIOExtensionProperty const CMIOExtensionPropertyProviderManufacturer;
extern CMIOExtensionProperty const CMIOExtensionPropertyDeviceModel;
extern CMIOExtensionProperty const CMIOExtensionPropertyDeviceTransportType;
extern CMIOExtensionProperty const CMIOExtensionPropertyStreamActiveFormatIndex;
extern CMIOExtensionProperty const CMIOExtensionPropertyStreamFrameDuration;
extern CMIOExtensionProperty const CMIOExtensionPropertyStreamPosition;	/* AVCaptureDevicePosition: 1 back, 2 front */

@interface CMIOExtensionClient : NSObject
@end
@interface CMIOExtensionProviderProperties : NSObject
- (instancetype)initWithDictionary:(NSDictionary *)d;
@property(atomic, strong) NSString *name;
@property(atomic, strong) NSString *manufacturer;
@end
@interface CMIOExtensionDeviceProperties : NSObject
- (instancetype)initWithDictionary:(NSDictionary *)d;
@property(atomic, strong) NSString *model;
@property(atomic, strong) NSNumber *transportType;
@end
@interface CMIOExtensionPropertyState : NSObject
+ (instancetype)propertyStateWithValue:(id)v;
@property(nonatomic, readonly) id value;
@end
@interface CMIOExtensionStreamProperties : NSObject
- (void)setPropertyState:(CMIOExtensionPropertyState *)s forProperty:(CMIOExtensionProperty)p;
- (instancetype)initWithDictionary:(NSDictionary *)d;
@property(atomic, copy) NSDictionary<CMIOExtensionProperty, CMIOExtensionPropertyState *> *propertiesDictionary;
@property(atomic, strong) NSNumber *activeFormatIndex;
@property(atomic, strong) NSDictionary *frameDuration;
@end
@interface CMIOExtensionStreamFormat : NSObject
- (instancetype)initWithFormatDescription:(CMFormatDescriptionRef)f maxFrameDuration:(CMTime)max minFrameDuration:(CMTime)min
    validFrameDurations:(NSArray *)valid;
@end
@interface CMIOExtensionStream : NSObject
- (instancetype)initWithLocalizedName:(NSString *)n streamID:(NSUUID *)i direction:(NSInteger)d clockType:(NSInteger)c source:(id)s;
- (void)sendSampleBuffer:(CMSampleBufferRef)b discontinuity:(uint32_t)d hostTimeInNanoseconds:(uint64_t)t;
- (id)source;
@end
@protocol S9Photos
- (void)captureAsyncStillImage:(int64_t)number options:(NSDictionary *)options completionHandler:(void (^)(CMSampleBufferRef, NSError *))reply;
@end
/* iOS asks the stream itself for a photo, not its source; Continuity Camera's stream is a class of its own for that */
@interface S9Stream : CMIOExtensionStream <S9Photos>
@end
@implementation S9Stream
- (void)captureAsyncStillImage:(int64_t)number options:(NSDictionary *)options completionHandler:(void (^)(CMSampleBufferRef, NSError *))reply
{
	[(id<S9Photos>)self.source captureAsyncStillImage:number options:options completionHandler:reply];
}
@end
@interface CMIOExtensionDevice : NSObject
- (instancetype)initWithLocalizedName:(NSString *)n deviceID:(NSUUID *)i source:(id)s;
- (BOOL)addStream:(CMIOExtensionStream *)s error:(NSError **)e;
@end
@interface CMIOExtensionProvider : NSObject
- (instancetype)initWithSource:(id)s clientQueue:(dispatch_queue_t)q;
- (BOOL)addDevice:(CMIOExtensionDevice *)d error:(NSError **)e;
+ (void)startServiceWithProvider:(CMIOExtensionProvider *)p;
@end

enum { W = 1280, H = 720, FPS = 30, IN_FLIGHT = 5, KEPT = 80 /* for Live Photos iOS keeps 47 */, EXPOSURE = 1500 /* lines, to begin with */, PHOTO_W = 1920, PHOTO_H = 1080 };
/* Of the noise s9raw_noise() finds, what is left to smooth away within a picture of the front camera: brightness and colours (experiments/s9raw/selfie.py) */
static const float ZOOM_BRIGHT = 0.9f, ZOOM_COLOUR = 1.1f;	/* the same for a zoomed picture of the rear ones (experiments/s9raw/zoomed.py) */
static const float LEFT_BRIGHT = 0.7f, LEFT_COLOUR = 0.9f, WORTH = 1.2f, TWICE = 4;	/* the brightness a second time only above this much noise */
#define SAY(...) os_log(OS_LOG_DEFAULT, "s9cam: " __VA_ARGS__)

/* A photo iOS asked for: it is made from a few of the sensor's pictures, larger than the stream's, with the light if it should be */
@interface S9Photo : NSObject {
@public
	enum { ASKED, LAMP, FLASH, TAKING } step;
	uint32_t frames;			/* seen in this step */
	uint32_t taken, wanted;			/* pictures put together */
	uint32_t turn;
	bool light, searched, front;
	uint32_t line_exposure, code;		/* exposure and gain for the flash */
	float dark;				/* the brightness without any light, for one line and no gain */
	float first;				/* and in the first picture taken */
	struct s9raw_auto before;		/* the stream's exposure and colours, for afterwards */
	uint32_t exposure, gain;
	NSMutableData *picture, *past;
	struct s9raw_sums sums;
	float noise[2];
	float zoom;				/* when it was asked for */
	size_t width, height;			/* what iOS wants at most; 0: anything */
}
@property(nonatomic, copy) void (^reply)(CMSampleBufferRef, NSError *);
@property(nonatomic) int flash;			/* AVCaptureFlashMode: 0 off, 1 on, 2 automatic */
@end
@implementation S9Photo
@end

/* one camera: the source of its stream (and, the rear one, of the provider and the device) */
@interface S9Camera : NSObject {
	uint32_t _lens;		/* s9camera.h's camera: 1 rear, 0 front */
	CMIOExtensionStream *_stream;
	CMIOExtensionStreamFormat *_format;
	CMFormatDescriptionRef _description;
	CVPixelBufferPoolRef _pool;	/* a new one each time the stream starts */
	NSDictionary *_pixels;
	unsigned _room, _refused;	/* how many pictures iOS may hold; how many in a row it left no room for */
	struct { IOSurfaceRef surface; uint64_t sent; } _lent[KEPT];	/* all of _pool's, and when iOS got them */
	unsigned _skipped;	/* how many in a row it didn't get, as it is behind */
	unsigned _skips;	/* and since the last line about it */
	uint64_t _longest;	/* ns, the longest it held one since then */
	bool _behind;
	_Atomic(uint64_t) _quick;	/* uptime in ns: no limit on the processors until then */
	dispatch_queue_t _queue;
	dispatch_source_t _timer;
	uint64_t _frame;
	unsigned _dropped;	/* pictures not sent since that line, as iOS was behind */
	uint64_t _spent;	/* ns spent on converting since the last line about it */
	dispatch_queue_t _reader;	/* the sensor's frames: a loop that waits in the kernel, so not on _queue */
	_Atomic(bool) _live;	/* iOS has the stream on */
	_Atomic(uint64_t) _until;	/* uptime in ns: how long the sensor stays on without it, see stopStream */
	_Atomic(uint32_t) _starts;	/* how often it was turned on again meanwhile */
	bool _reading;		/* readSensor goes on; behind `turns` */
	pthread_mutex_t _sending;	/* held while a picture is made and sent: none after iOS stopped the stream */
	_Atomic(float) _zoom;	/* what iOS asks for, if it leaves that to us; 0: nothing yet, which is 1 */
	NSMutableArray<S9Photo *> *_photos;	/* asked for; behind @synchronized */
}
@end

/* 0, or the errno of the driver's answer */
static int
control(uint32_t lens, uint32_t on, uint32_t exposure, uint32_t gain, uint32_t focus, uint32_t light)
{
	/* for tests: the sensor's own colour bars, which show nothing of the room */
	bool bars = access("/private/var/s9dev/cam-bars", F_OK) == 0;
	struct s9cam_control c = { S9CAM_VERSION, on, exposure, gain, bars, lens, focus, light };
	return sysctlbyname("debug.s9cam", NULL, NULL, &c, sizeof c) == 0 ? 0 : errno;
}

/* Is iOS recording a video? It writes it into this folder and moves it away when it is done. Names and times only, never what is in it. */
static bool
recording(void)
{
	const char *folder = "/private/var/mobile/Media/DCIM/.MISC/Incoming";
	DIR *d = opendir(folder);
	bool found = false;

	for (struct dirent *e; d != NULL && !found && (e = readdir(d)) != NULL;) {
		size_t n = strlen(e->d_name);
		struct stat s;
		found = n > 4 && strcasecmp(e->d_name + n - 4, ".MOV") == 0 && fstatat(dirfd(d), e->d_name, &s, AT_SYMLINK_NOFOLLOW) == 0 &&
		    time(NULL) - s.st_mtime < 5;
	}
	if (d != NULL) {
		closedir(d);
	}
	return found;
}
static int
number_in(NSDictionary *options, NSString *key)
{
	id v = [options isKindOfClass:NSDictionary.class] ? options[key] : nil;
	return [v isKindOfClass:NSNumber.class] ? [v intValue] : 0;
}
/* the names of properties that the SDK doesn't export */
static NSString *
property(const char *name)
{
	NSString *const __unsafe_unretained *p = (NSString *const __unsafe_unretained *)dlsym(RTLD_DEFAULT, name);
	return p != NULL ? *p : @"";
}
/* Photos of its own, unless iOS lacks the names or a file says no (then a photo is a picture of the stream, as until cam34). Asked once. */
static bool
photos(void)
{
	static int yes = -1;
	if (yes < 0) {
		yes = access("/private/var/s9dev/cam-nophotos", F_OK) != 0 && property("CMIOExtensionPropertyStreamAsyncStillCaptureEnabled").length != 0 &&
		    property("CMIOExtensionPropertyStreamAsyncStillCaptureConfigurations").length != 0 &&
		    property("CMIOExtensionPropertyStreamFlashSupported").length != 0;
	}
	return yes;
}

/* The rear camera's zoom is ours to do: iOS leaves all of it to a stream that has this property, for the preview, the videos and the photos alike
 * (-[BWFigVideoCaptureDevice setZoomFactor:continueExistingRamp:]). Only with a file yet, until it is known to work. Asked once. */
static NSString *
zoom_property(void)
{
	static NSString *name;
	if (name == nil) {
		name = access("/private/var/s9dev/cam-zoom", F_OK) == 0 ? property("CMIOExtensionPropertyStreamZoom") : @"";
	}
	return name;
}

/* the driver runs one camera at a time: both share the queues, and the one that is on is here (on the frames' queue) */
static dispatch_queue_t frames, sensor;
static S9Camera *running;
static pthread_mutex_t turns = PTHREAD_MUTEX_INITIALIZER;

@implementation S9Camera
- (instancetype)initWithLens:(uint32_t)lens
{
	if ((self = [super init]) == nil) {
		return nil;
	}
	_lens = lens;
	pthread_mutex_init(&_sending, NULL);
	_photos = [NSMutableArray new];
	_pixels = @{
		(id)kCVPixelBufferWidthKey: @(W), (id)kCVPixelBufferHeightKey: @(H), (id)kCVPixelBufferIOSurfacePropertiesKey: @{},
		(id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
	};
	/* In the dark the sensors go down to 15 (S9CAM_SLOWEST), and iOS has to know: Camera's time-lapse asks for 15 there without looking whether the
	 * format has it, and aborts when it hasn't */
	CMTime tick = CMTimeMake(1, FPS), slowest = CMTimeMake(S9CAM_SLOWEST, FPS);

	_queue = frames;
	_reader = sensor;
	if (CMVideoFormatDescriptionCreate(NULL, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, W, H, NULL, &_description) != noErr ||
	    ![self newPool]) {
		return nil;
	}
	_format = [[CMIOExtensionStreamFormat alloc] initWithFormatDescription:_description maxFrameDuration:slowest minFrameDuration:tick
	    validFrameDurations:nil];
	/* fixed IDs, the same on every phone: they name this program's cameras, not the hardware */
	_stream = [[S9Stream alloc] initWithLocalizedName:lens == 1 ? @"Back Camera" : @"Front Camera"
	    streamID:[[NSUUID alloc] initWithUUIDString:lens == 1 ? @"53394341-4D00-4000-8000-000000000002" : @"53394341-4D00-4000-8000-000000000003"]
	    direction:0 /* source */ clockType:0 /* host time */ source:self];
	return self;
}
/* before the stream starts: nobody makes pictures then */
- (bool)newPool
{
	CVPixelBufferPoolRef pool = NULL;

	if (CVPixelBufferPoolCreate(NULL, NULL, (__bridge CFDictionaryRef)_pixels, &pool) != kCVReturnSuccess) {
		return false;	/* the old one, if any, does too */
	}
	for (int i = 0; i < KEPT; i++) {
		if (_lent[i].surface != NULL) {
			CFRelease(_lent[i].surface);
			_lent[i].surface = NULL;
		}
	}
	_behind = false;
	_skipped = 0;
	CVPixelBufferPoolRelease(_pool);
	_pool = pool;
	_room = IN_FLIGHT;
	_refused = 0;
	return true;
}
/* Is iOS behind? For Live Photos it holds each picture for 1.6 s; while it makes one's movie it may hold them longer, and it doesn't catch up by itself, as
 * the next picture is there at once: its preview stayed 3 s behind (cam84). So then it doesn't get them all until it has. Never none at all: it gives one
 * back only when a newer one comes. */
- (bool)skip:(uint64_t)now
{
	uint64_t held = 0, longest = 0;	/* the longest but one: the face finder keeps one picture for as long as it looks at it */

	for (int i = 0; i < KEPT && _lent[i].surface != NULL; i++) {
		if (IOSurfaceIsInUse(_lent[i].surface) && now > _lent[i].sent) {
			uint64_t t = now - _lent[i].sent;
			held = MAX(held, MIN(t, longest));
			longest = MAX(longest, t);
		}
	}
	_longest = MAX(_longest, held);
	held /= NSEC_PER_MSEC;
	_behind = _room == KEPT && held > (_behind ? 1750 : 3200);
	if (!_behind || _skipped >= (held > 4000 ? 3 : held > 2300 ? 2 : 1)) {
		_skipped = 0;
		return false;
	}
	_skipped++;
	_skips++;
	return true;
}
- (void)lend:(CVPixelBufferRef)buffer at:(uint64_t)now
{
	IOSurfaceRef surface = CVPixelBufferGetIOSurface(buffer);

	for (int i = 0; i < KEPT && surface != NULL; i++) {
		if (_lent[i].surface == NULL) {
			_lent[i].surface = (IOSurfaceRef)CFRetain(surface);
		}
		if (_lent[i].surface == surface) {
			_lent[i].sent = now;
			return;
		}
	}
}
- (CMIOExtensionStream *)stream
{
	return _stream;
}

/* Eight grey steps with a bright bar moving across, and a slow change of colour: easy to tell from a frozen or garbled picture. */
- (void)draw:(CVPixelBufferRef)buffer
{
	CVPixelBufferLockBaseAddress(buffer, 0);
	uint8_t *luma = CVPixelBufferGetBaseAddressOfPlane(buffer, 0), *chroma = CVPixelBufferGetBaseAddressOfPlane(buffer, 1);
	size_t lumaRow = CVPixelBufferGetBytesPerRowOfPlane(buffer, 0), chromaRow = CVPixelBufferGetBytesPerRowOfPlane(buffer, 1);
	size_t bar = (size_t)(_frame * 8 % W);
	uint8_t row[W];

	for (size_t x = 0; x < W; x++) {
		row[x] = (x >= bar && x < bar + 32) ? 235 : (uint8_t)(40 + x * 8 / W * 20);
	}
	for (size_t y = 0; y < H; y++) {
		memcpy(luma + y * lumaRow, row, W);
	}
	for (size_t y = 0; y < H / 2; y++) {
		for (size_t x = 0; x < W; x += 2) {
			chroma[y * chromaRow + x] = (uint8_t)(96 + y * 64 / (H / 2));
			chroma[y * chromaRow + x + 1] = (uint8_t)(96 + _frame / 2 % 64);
		}
	}
	CVPixelBufferUnlockBaseAddress(buffer, 0);
}

- (void)send
{
	uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
	[self sendAt:now drawnBy:^(CVPixelBufferRef buffer) { [self draw:buffer]; }];
}

/* A finished photo as iOS wants it: a JPEG file in a sample buffer (as Continuity Camera's agent does) */
static void
deliver(S9Photo *photo, uint64_t uptime)
{
	@autoreleasepool {
		const uint8_t *l = photo->picture.bytes, *c = l + PHOTO_W * PHOTO_H;
		NSMutableData *pixels = [NSMutableData dataWithLength:PHOTO_W * PHOTO_H * 4], *sharp = [NSMutableData dataWithLength:PHOTO_W * PHOTO_H];
		uint8_t *out = pixels.mutableBytes;
		uint64_t start = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);

		if (photo->front && photo->noise[0] > WORTH) {	/* there and back; the third time for the colours ends in `other` */
			NSMutableData *other = [NSMutableData dataWithLength:photo->picture.length];
			uint8_t *a = photo->picture.mutableBytes, *b = other.mutableBytes;
			const float bright = LEFT_BRIGHT * photo->noise[0], coloured = LEFT_COLOUR * photo->noise[1];
			s9raw_smooth(a, b, PHOTO_W, PHOTO_W, PHOTO_H, 1, 1, bright, 0, PHOTO_H);
			s9raw_smooth(b, a, PHOTO_W, PHOTO_W, PHOTO_H, 1, 2, bright, 0, PHOTO_H);
			a += PHOTO_W * PHOTO_H;
			b += PHOTO_W * PHOTO_H;
			s9raw_smooth(a, b, PHOTO_W, PHOTO_W, PHOTO_H / 2, 2, 1, coloured, 0, PHOTO_H / 2);
			s9raw_smooth(b, a, PHOTO_W, PHOTO_W, PHOTO_H / 2, 2, 2, coloured, 0, PHOTO_H / 2);
			s9raw_smooth(a, b, PHOTO_W, PHOTO_W, PHOTO_H / 2, 2, 4, coloured, 0, PHOTO_H / 2);
			memcpy(a, b, PHOTO_W * PHOTO_H / 2);
			memset_s(other.mutableBytes, other.length, 0, other.length);
		}
		uint32_t rounds = photo->front || photo->noise[0] <= WORTH ? 0 : s9raw_rounds(photo->zoom);
		if (rounds != 0) {
			NSMutableData *other = [NSMutableData dataWithLength:photo->picture.length];
			uint8_t *a = photo->picture.mutableBytes, *b = other.mutableBytes;
			for (uint32_t round = 0; round < rounds; round++) {
				s9raw_smooth(a, b, PHOTO_W, PHOTO_W, PHOTO_H, 1, 1u << round, ZOOM_BRIGHT * photo->noise[0], 0, PHOTO_H);
				s9raw_smooth(a + PHOTO_W * PHOTO_H, b + PHOTO_W * PHOTO_H, PHOTO_W, PHOTO_W, PHOTO_H / 2, 2, 1u << round, ZOOM_COLOUR * photo->noise[1], 0,
				    PHOTO_H / 2);
				uint8_t *t = a;
				a = b;
				b = t;
			}
			if (rounds % 2 != 0) {
				memcpy(photo->picture.mutableBytes, a, photo->picture.length);
			}
			memset_s(other.mutableBytes, other.length, 0, other.length);
		}
		s9raw_sharpen(l, PHOTO_W, sharp.mutableBytes, PHOTO_W, PHOTO_W, PHOTO_H, photo->noise[0] / 2, 0, PHOTO_H);
		l = sharp.bytes;
		for (uint32_t y = 0; y < PHOTO_H; y++) {
			for (uint32_t x = 0; x < PHOTO_W; x++) {	/* BT.709, video range */
				const uint8_t *uv = c + (size_t)(y / 2) * PHOTO_W + (x & ~1u);
				int v = 298 * (l[(size_t)y * PHOTO_W + x] - 16) + 128, b = uv[0] - 128, r = uv[1] - 128;
				int rgb[3] = { (v + 459 * r) >> 8, (v - 55 * b - 136 * r) >> 8, (v + 541 * b) >> 8 };
				uint8_t *o = out + ((size_t)y * PHOTO_W + x) * 4;
				for (int i = 0; i < 3; i++) {
					o[i] = (uint8_t)(rgb[i] < 0 ? 0 : rgb[i] > 255 ? 255 : rgb[i]);
				}
				o[3] = 255;
			}
		}
		CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
		CGDataProviderRef from = CGDataProviderCreateWithCFData((__bridge CFDataRef)pixels);
		CGImageRef image = CGImageCreate(PHOTO_W, PHOTO_H, 8, 32, PHOTO_W * 4, space, (CGBitmapInfo)kCGImageAlphaNoneSkipLast, from, NULL, false,
		    kCGRenderingIntentDefault);
		/* a switch for tests: iOS's own size, should it not take a smaller one */
		if (image != NULL && photo->width >= PHOTO_W && access("/private/var/s9dev/cam-photosize", F_OK) == 0) {
			CGContextRef context = CGBitmapContextCreate(NULL, photo->width, photo->height, 8, 0, space, (CGBitmapInfo)kCGImageAlphaNoneSkipLast);
			if (context != NULL) {
				CGContextSetInterpolationQuality(context, kCGInterpolationHigh);
				CGContextDrawImage(context, CGRectMake(0, 0, photo->width, photo->height), image);
				CGImageRelease(image);
				image = CGBitmapContextCreateImage(context);
				CGContextRelease(context);
			}
		}
		NSMutableData *file = [NSMutableData new];
		bool made = false;
		int32_t width = image != NULL ? (int32_t)CGImageGetWidth(image) : 0, height = image != NULL ? (int32_t)CGImageGetHeight(image) : 0;
		if (image != NULL) {
			CGImageDestinationRef to = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)file, CFSTR("public.jpeg"), 1, NULL);
			if (to != NULL) {
				CGImageDestinationAddImage(to, image, (__bridge CFDictionaryRef)@{ (id)kCGImageDestinationLossyCompressionQuality: @0.92 });
				made = CGImageDestinationFinalize(to);
				CFRelease(to);
			}
		}
		CGImageRelease(image);
		CGDataProviderRelease(from);
		CGColorSpaceRelease(space);
		memset_s(pixels.mutableBytes, pixels.length, 0, pixels.length);
		memset_s(sharp.mutableBytes, sharp.length, 0, sharp.length);
		memset_s(photo->picture.mutableBytes, photo->picture.length, 0, photo->picture.length);
		memset_s(photo->past.mutableBytes, photo->past.length, 0, photo->past.length);

		CMBlockBufferRef block = NULL;
		CMFormatDescriptionRef format = NULL;
		CMSampleBufferRef sample = NULL;
		size_t size = file.length;
		CMSampleTimingInfo timing = { kCMTimeInvalid, CMTimeMake((int64_t)uptime, 1000000000), kCMTimeInvalid };
		OSStatus e = made ? noErr : -1;
		e = e ?: CMBlockBufferCreateWithMemoryBlock(NULL, NULL, size, NULL, NULL, 0, size, kCMBlockBufferAssureMemoryNowFlag, &block);
		e = e ?: CMBlockBufferReplaceDataBytes(file.bytes, block, 0, size);
		e = e ?: CMVideoFormatDescriptionCreate(NULL, kCMVideoCodecType_JPEG, width, height, NULL, &format);
		e = e ?: CMSampleBufferCreate(NULL, block, true, NULL, NULL, format, 1, 1, &timing, 1, &size, &sample);
		SAY("photo: %d x %d from %u pictures%s, %zu bytes, %llu ms to finish, result %d", width, height, photo->taken, photo->light ? " with flash" : "",
		    size, (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - start) / 1000000, (int)e);
		photo.reply(sample, e == noErr ? nil : [NSError errorWithDomain:NSOSStatusErrorDomain code:e userInfo:nil]);
		if (sample != NULL) {
			CFRelease(sample);
		}
		if (format != NULL) {
			CFRelease(format);
		}
		if (block != NULL) {
			CFRelease(block);
		}
	}
}

- (S9Photo *)photo
{
	@synchronized (_photos) {
		return _photos.firstObject;
	}
}
- (void)drop:(S9Photo *)photo
{
	@synchronized (_photos) {
		[_photos removeObject:photo];
	}
}

/* One of the sensor's pictures into a photo */
- (void)take:(const uint8_t *)raw header:(const struct s9cam_header *)h tone:(const struct s9raw_tone *)tone into:(S9Photo *)photo
{
	enum { BANDS = 4, AREA = PHOTO_W * PHOTO_H, ALL = AREA * 3 / 2 };
	static uint32_t counts[BANDS][2][S9RAW_OFFS];
	int turned = _lens == 0, dx = 0, dy = 0;
	struct s9raw_tone same = *tone;

	/* its pictures are put together, so all alike */
	same.zoom = h->camera == 2 ? photo->zoom / S9RAW_TELE : photo->zoom;
	tone = &same;

	if (photo->picture == nil) {
		photo->picture = [NSMutableData dataWithLength:ALL];
		photo->past = [NSMutableData dataWithLength:2 * ALL * sizeof(uint16_t)];
	}
	memset(counts, 0, sizeof counts);
	uint32_t (*count)[2][S9RAW_OFFS] = counts;
	uint8_t *l = photo->picture.mutableBytes, *c = l + AREA;
	uint16_t *all = photo->past.mutableBytes, *next = all + (1 - photo->turn) * ALL;
	const uint16_t *before = photo->taken == 0 ? NULL : all + photo->turn * ALL;
	dispatch_apply(BANDS, DISPATCH_APPLY_AUTO, ^(size_t i) {
		uint32_t from = (uint32_t)(i * (PHOTO_H / 8) / BANDS) * 8, to = (uint32_t)((i + 1) * (PHOTO_H / 8) / BANDS) * 8;
		s9raw_convert_rows(raw, h->width, h->height, h->line, tone, l, PHOTO_W, c, PHOTO_W, PHOTO_W, PHOTO_H, from, to, turned);
	});
	s9raw_moved(&photo->sums, l, PHOTO_W, PHOTO_W, PHOTO_H, &dx, &dy);
	float bright = photo->noise[0], coloured = photo->noise[1];
	dispatch_apply(BANDS, DISPATCH_APPLY_AUTO, ^(size_t i) {
		uint32_t from = (uint32_t)(i * (PHOTO_H / 8) / BANDS) * 8, to = (uint32_t)((i + 1) * (PHOTO_H / 8) / BANDS) * 8;
		uint32_t half = (uint32_t)(i * (PHOTO_H / 16) / BANDS) * 8, end = (uint32_t)((i + 1) * (PHOTO_H / 16) / BANDS) * 8;
		s9raw_steady(before, next, dx, dy, bright, count[i][0], l, PHOTO_W, PHOTO_W, PHOTO_H, from, to);
		s9raw_steady(before != NULL ? before + AREA : NULL, next + AREA, dx / 2 * 2, dy / 2, coloured, count[i][1], c, PHOTO_W, PHOTO_W, PHOTO_H / 2,
		    half, end);
	});
	float most = 0.75f * s9raw_louder(photo->zoom) * sqrtf(tone->digital * 1024 / (float)(1024 - (h->gain < 1000 ? h->gain : 1000)));
	for (int k = 0; k < 2; k++) {
		for (int i = 1; i < BANDS; i++) {
			for (int n = 0; n < S9RAW_OFFS; n++) {
				counts[0][k][n] += counts[i][k][n];
			}
		}
		photo->noise[k] = photo->taken == 0 ? most : fminf(s9raw_noise(counts[0][k]), most);
	}
	photo->turn = 1 - photo->turn;
	photo->taken++;
}

/* A photo's next step, once for each of the sensor's pictures. Returns the light it wants; *hold: exposure and focus are the photo's now. */
- (uint32_t)advance:(S9Photo *)photo header:(const struct s9cam_header *)h raw:(const uint8_t *)raw look:(const struct s9raw_look *)look
    automatic:(struct s9raw_auto *)automatic focus:(struct s9raw_focus *)focus tone:(const struct s9raw_tone *)tone hold:(bool *)hold change:(bool *)change
{
	enum { SETTLES = 4 };			/* pictures until the sensor shows new values */
	const float flash_is = 4.5f;		/* times as bright as the lamp: 1 A against 180 mA, less what an LED loses at that */
	float used = (float)h->exposure * 1024 / (float)(1024 - (h->gain < 1000 ? h->gain : 1000)), most = (float)h->max_exposure;

	photo->frames++;
	switch (photo->step) {
	case ASKED:
		if (s9raw_focusing(focus) && photo->frames < 60) {
			return 0;	/* not in the middle of a search */
		}
		photo->light = _lens == 1 && (photo.flash == 1 || (photo.flash == 2 && used > 6 * most));
		photo->front = _lens == 0;
		photo->before = *automatic;
		photo->exposure = h->exposure;
		photo->gain = h->gain;
		photo->dark = look->level / used;
		photo->wanted = used > 8 * most ? 8 : used > 2 * most ? 5 : 3;
		if (photo->zoom > 1.5f && used > most) {
			photo->wanted = 8;	/* enlarged noise is worse */
		}
		photo->step = photo->light ? LAMP : TAKING;
		photo->frames = 0;
		if (photo->light) {
			automatic->frames = 0;	/* the lamp's colour, quickly */
			SAY("photo: the lamp first");
		}
		*hold = !photo->light;
		return photo->light;
	case LAMP:	/* the exposure finds its way, then the focus */
		if (photo->frames < 14) {
			focus->state = 0;
			*hold = false;
			return 1;
		}
		if (!photo->searched) {
			photo->searched = true;
			focus->state = focus->count = focus->still = 0;
			focus->last = 0;
		}
		if (photo->frames < 100 && (photo->frames < 18 || !s9raw_settled(focus))) {
			return 1;
		}
		/* the flash is so much brighter than the lamp; what the room gives by itself stays */
		{
			float lamp = fmaxf(look->level / used - photo->dark, 0), each = photo->dark + lamp * flash_is;
			float total = fminf(fmaxf(140 / fmaxf(each, 1e-6f), 8), 8 * most);
			photo->line_exposure = (uint32_t)fminf(total, most / 2);	/* 1/60 s: it is hand-held */
			photo->code = (uint32_t)fmaxf(1024 - 1024 * (float)photo->line_exposure / total, 0);
			SAY("photo: level %.0f by the lamp; the flash at %u lines, gain code %u", look->level, photo->line_exposure, photo->code);
		}
		photo->step = FLASH;
		photo->frames = 0;
		photo->wanted = 6;
		automatic->exposure = photo->line_exposure;
		automatic->gain = photo->code;
		automatic->digital = 1;
		*hold = *change = true;
		return 2;
	case FLASH:
		*hold = true;
		if (photo->frames < SETTLES) {
			return 2;
		}
		photo->step = TAKING;
		photo->frames = 0;
		SAY("photo: level %.0f by the flash", look->level);
		break;
	case TAKING:
		break;
	}
	*hold = true;
	if (photo->taken == 0) {
		photo->first = look->level;
	}
	struct s9raw_tone own = *tone;
	if (photo->light) {	/* what the guess was off by */
		own.digital = photo->taken == 0 ? fminf(fmaxf(140 / fmaxf(look->level, 1), 1), 6) : automatic->digital;
		automatic->digital = own.digital;
	}
	bool over = photo->light && photo->taken != 0 && look->level < 0.7f * photo->first;	/* the flash has ended: what there is must do */
	if (!over) {
		[self take:raw header:h tone:&own into:photo];
	}
	if (!over && photo->taken < photo->wanted) {
		return photo->light ? 2 : 0;
	}
	if (photo->light) {	/* back to what it was */
		*automatic = photo->before;
		automatic->exposure = photo->exposure;
		automatic->gain = photo->gain;
		*change = true;
	}
	uint64_t uptime = h->uptime_ns;
	[self drop:photo];
	dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ deliver(photo, uptime); });
	return 0;
}

/* Does the sensor stay on? The answer no is final: whoever starts the stream after it starts the sensor too. */
- (bool)staysOn
{
	pthread_mutex_lock(&turns);
	_reading = _reading && (_live || clock_gettime_nsec_np(CLOCK_UPTIME_RAW) < _until);
	bool yes = _reading;
	pthread_mutex_unlock(&turns);
	return yes;
}

/* The sensor's frames until the stream stops, and a moment longer. Nothing of a picture is logged but its brightness numbers. */
- (void)readSensor
{
	size_t size = sizeof(struct s9cam_header) + S9CAM_MAX_BYTES;
	uint8_t *data = malloc(size);
	const struct s9cam_header *h = (const struct s9cam_header *)data;
	const uint8_t *raw = data + sizeof *h;
	struct s9raw_auto automatic = { .front = _lens == 0 };
	uint32_t lens = _lens;			/* the one in use: the rear camera is two, the telephoto from twice on */
	uint32_t coming = lens;			/* asked for, and not there yet: until then the pictures are the other's */
	struct s9raw_auto its = { 0 };		/* what it was asked for with */
	bool no_tele = access("/private/var/s9dev/cam-notele", F_OK) == 0;
	struct s9raw_focus focus = { .lens = _lens == 0 };
	struct s9raw_auto other = { 0 };	/* what the lens not in use had */
	uint64_t since = 0;			/* pictures since the lens changed */
	uint32_t main_lines = 0;		/* the main lens's max_exposure */
	uint16_t *past = calloc(W * H * 3, sizeof *past);	/* s9raw_steady: brightness, then colours, of the last picture and of this one */
	struct s9raw_sums *sums = calloc(1, sizeof *sums);
	uint8_t *work = calloc(W * H * 3, 1);	/* the picture before it is copied out; and again, for s9raw_smooth */
	static _Atomic(uint64_t) spent[4];	/* processor time since the last line about it: convert, steady, sharpen and copy out, read and measure */
	__block struct { float of[2]; bool first; int dx, dy; unsigned moves; uint32_t turn; } state = { { 0, 0 }, true, 0, 0, 0, 0 };
	uint32_t exposure = EXPOSURE, gain = 0, light = 0;	/* what the sensor was last asked for */
	unsigned missed = 0, waited = 0, looked = 0;
	uint32_t on = S9CAM_QUICK, was_on = on;	/* S9CAM_RECORDING while iOS records a video; what the driver knows */
	bool video = false;
	uint32_t starts = _starts;
	float before_zoom = _zoom;

	while (data != NULL && past != NULL && work != NULL && sums != NULL && [self staysOn]) {
		size_t got = size;
		uint64_t began = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
		@autoreleasepool {
			if (sysctlbyname("debug.s9cam", data, &got, NULL, 0) != 0) {
				int e = errno;
				if (e == EAGAIN && ++missed < 6) {
					continue;	/* it is still starting */
				}
				if (lens == 2 || coming == 2) {	/* then without it */
					SAY("the telephoto doesn't start: error %d", e);
					no_tele = true;
					missed = 0;
					automatic = lens == 2 ? other : automatic;
					lens = coming = 1;
					focus = (struct s9raw_focus){ 0 };
					exposure = automatic.exposure;
					gain = automatic.gain;
					since = 0;
					before_zoom = -1;
					if (control(lens, on, exposure, gain, 0, 0) == 0) {
						continue;
					}
				}
				SAY("no frame: error %d", e);
				break;
			}
			if (got < sizeof *h || h->version != S9CAM_VERSION || got != sizeof *h + h->bytes || h->width < W || h->height < H ||
			    h->line < h->width * 5 / 4 || (uint64_t)h->line * h->height > h->bytes) {
				SAY("a frame this program doesn't know");
				break;
			}
			missed = 0;
			if (h->camera == coming && coming != lens) {
				SAY("lens %u is there, after %u more pictures of lens %u", coming, waited, lens);
				other = automatic;
				automatic = its;
				lens = coming;
				focus = (struct s9raw_focus){ .lens = lens == 2 ? 2 : 0 };
				exposure = automatic.exposure;
				gain = automatic.gain;
				since = 0;
				before_zoom = -1;
			}
			if (h->camera != lens) {
				continue;	/* the last ones of the lens before */
			}
			if (!_live) {	/* iOS changes Camera's mode, or closes it: the picture isn't looked at */
				if (was_on != S9CAM_QUICK && coming == lens) {
					on = was_on = S9CAM_QUICK;
					(void)control(lens, on, exposure, gain, focus.position, 0);
				}
				continue;
			}
			if (starts != _starts) {	/* on again: with the exposure, colours and focus it had */
				starts = _starts;
				state.first = true;
				before_zoom = -1;
			}
			waited++;
			if (++looked % FPS == 0 && recording() != video) {
				video = !video;
				SAY("a video is %s", video ? "being recorded" : "done");
			}
			on = _frame < FPS || h->uptime_ns < _quick ? S9CAM_QUICK : video ? S9CAM_RECORDING : 1;
			since++;
			struct s9raw_look look;
			s9raw_measure(raw, h->width, h->height, h->line, &look);
			/* less colour above four times the sensor's gain, down to half at its sixteen */
			float more = log2f(1024.0f / (float)(1024 - (h->gain < 1000 ? h->gain : 1000))) - 2;
			more = fminf(fmaxf(more, 0), 2);
			struct s9raw_tone tones = { automatic.red, automatic.blue, automatic.digital, _lens == 0 ? 1 - more * 0.175f : 1 - more / 4, _lens == 0,
			    /* the corners' noise grows with it */
			    _lens == 0 ? 1 - more / 4 : (1 - more / 4) / (1 + log2f(fmaxf(automatic.digital, 1)) / 2), lens == 2 ? _zoom / S9RAW_TELE : _zoom, lens == 2 };
			bool zoomed = tones.zoom != before_zoom;	/* what the last picture showed is somewhere else now */
			before_zoom = tones.zoom;
			S9Photo *photo = _frame > 8 && coming == lens ? [self photo] : nil;	/* one asked for in between waits for the lens */
			float light_used = (float)h->exposure * 1024 / (float)(1024 - (h->gain < 1000 ? h->gain : 1000)) / (float)h->max_exposure;
			uint32_t better = _lens == 1 && !no_tele && zoom_property().length != 0 && photo == nil && since > 15 && light == 0 && coming == lens ?
			    s9raw_lens(lens, _zoom, light_used * fmaxf(automatic.digital, 1)) : lens;
			if (better != lens && _live) {	/* the driver goes on with this one until the other gives pictures */
				/* the same light on the other one's pixels, for a start; its colours are its own */
				float total = light_used * fmaxf(automatic.digital, 1) * (better == 2 ? 5 : 0.2f), most = (float)(better == 2 ? S9CAM_TELE_LINES : main_lines);
				main_lines = lens == 1 ? h->max_exposure : main_lines;
				its = other;
				its.exposure = (uint32_t)fmaxf(fminf(total < 16 ? fminf(total, 1) : total / 16, S9CAM_SLOWEST) * most, 4);
				its.gain = total > 1 ? (uint32_t)fminf(1024 - 1024 / total, 960) : 0;
				its.frames = 0;
				if (its.digital == 0) {
					its.red = automatic.red;
					its.blue = automatic.blue;
				}
				its.digital = fminf(fmaxf(total / (16 * S9CAM_SLOWEST), 1), 8);
				SAY("zoom %.2f: from lens %u to %u", (double)_zoom, lens, better);
				int e = control(better, on, its.exposure, its.gain, 0, 0);
				if (e != 0) {
					SAY("no lens %u: error %d", better, e);
					no_tele = true;
				} else {
					coming = better;
					waited = 0;
				}
			}
			bool hold = coming != lens, change = false;	/* nothing new for this one: that would call the other off */
			uint32_t wanted = photo == nil ? 0 : [self advance:photo header:h raw:raw look:&look automatic:&automatic focus:&focus tone:&tones hold:&hold
			    change:&change];
			/* not both at once: the search compares frames, which have to be equally bright */
			if (!hold && !s9raw_focusing(&focus)) {
				change |= s9raw_adjust(&automatic, &look, h->exposure, h->gain, h->max_exposure,
				    photo != nil && photo->light ? h->max_exposure :
				    /* nothing steadies the front one, and it is held in one hand: 1/24 s, not 1/15 */
				    _lens == 0 ? h->max_exposure * 5 / 4 : S9CAM_SLOWEST * h->max_exposure);
			}
			if (change) {
				exposure = automatic.exposure;
				gain = automatic.gain;
			}
			bool searching = s9raw_focusing(&focus);
			if (!hold) {
				change |= s9raw_refocus(&focus, h->frame, h->focus, s9raw_sharpness(raw, h->width, h->height, h->line), look.level);
			}
			if (searching && !s9raw_focusing(&focus)) {
				SAY("focus at %u, contrast %.1f times the lowest", focus.position, focus.best / fmaxf(focus.lowest, 1e-9f));
			}
			if ((change || wanted != light || (on != was_on && coming == lens)) && _live) {
				was_on = on;
				(void)control(lens, on, exposure, gain, focus.position, wanted);
				light = wanted;
			}
			atomic_fetch_add(&spent[3], clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - began);
			if (_frame % (FPS * 10) == 0) {
				uint64_t us[4];
				for (int i = 0; i < 4; i++) {
					us[i] = atomic_exchange(&spent[i], 0) / 1000 / (_frame == 0 ? 1 : FPS * 10);
				}
				SAY("processor us a picture: read and measure %llu, convert %llu, steady %llu, sharpen %llu", us[3], us[0], us[1], us[2]);
				SAY("exposure %u lines, gain code %u, level %.0f; brightened %.1f, white balance %.2f %.2f, noise %.1f %.1f, %u pictures moved", h->exposure,
				    h->gain, look.level, automatic.digital, automatic.red, automatic.blue, state.of[0], state.of[1], state.moves);
				state.moves = 0;
			}
			if (photo != nil && photo->step == TAKING) {
				continue;	/* the photo has the processors */
			}
			pthread_mutex_lock(&_sending);
			if (_live) [self sendAt:h->uptime_ns drawnBy:^(CVPixelBufferRef buffer) {
				CVPixelBufferLockBaseAddress(buffer, 0);
				uint8_t *luma = CVPixelBufferGetBaseAddressOfPlane(buffer, 0), *chroma = CVPixelBufferGetBaseAddressOfPlane(buffer, 1);
				uint32_t lumaRow = (uint32_t)CVPixelBufferGetBytesPerRowOfPlane(buffer, 0),
				    chromaRow = (uint32_t)CVPixelBufferGetBytesPerRowOfPlane(buffer, 1);
				const struct s9raw_tone *tone = &tones;
				uint32_t offs[4][2][S9RAW_OFFS] = { 0 };
				uint32_t (*count)[2][S9RAW_OFFS] = offs;
				float bright = state.of[0], coloured = state.of[1];
				bool start = state.first;
				/* iOS turns both cameras' pictures by the same quarter, but the front sensor sits half a turn from the rear one
				 * (sensor-position-roll in Samsung's device tree: 90 and 270) */
				int turned = self->_lens == 0;
				/* one thread took 58 ms a frame (cam15); four bands at once, but the first frame alone (s9raw.h) */
				enum { BANDS = 4, PARTS = H / 16 };	/* a part: 16 rows, 8 of the colours */
				_Static_assert(W % 8 == 0 && H % 16 == 0, "the size fits s9raw_steady");
				/* in memory of our own, then copied: the picture's is shared with iOS, and s9raw_steady reads as much as it writes */
				uint8_t *l = work, *c = work + W * H;
				const uint16_t *before = start || zoomed ? NULL : past + state.turn * (W * H * 3 / 2);
				uint16_t *next = past + (1 - state.turn) * (W * H * 3 / 2);
				void (^convert)(size_t) = ^(size_t i) {
					uint32_t from = (uint32_t)(i * PARTS / BANDS) * 16, to = (uint32_t)((i + 1) * PARTS / BANDS) * 16;
					uint64_t t = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
					s9raw_convert_rows(raw, h->width, h->height, h->line, tone, l, W, c, W, W, H, from, to, turned);
					atomic_fetch_add(&spent[0], clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - t);
				};
				void (^steady)(size_t) = ^(size_t i) {
					uint32_t from = (uint32_t)(i * PARTS / BANDS) * 16, to = (uint32_t)((i + 1) * PARTS / BANDS) * 16;
					uint64_t t = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
					s9raw_steady(before, next, state.dx, state.dy, bright, count[i][0], l, W, W, H, from, to);
					/* one pair of colours for two pixels each way */
					s9raw_steady(before != NULL ? before + W * H : NULL, next + W * H, state.dx / 2 * 2, state.dy / 2, coloured, count[i][1], c, W, W,
					    H / 2, from / 2, to / 2);
					atomic_fetch_add(&spent[1], clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - t);
				};
				uint8_t *l2 = work + W * H * 3 / 2, *c2 = l2 + W * H;
				const bool front = self->_lens == 0;
				/* how often the brightness and the colours are smoothed: from the one picture into the other and back */
				const int rounds = bright <= WORTH ? 0 : front ? 3 : (int)s9raw_rounds(lens == 2 ? _zoom : tones.zoom), greys = front && rounds != 0 ? bright > TWICE ? 2 : 1 : rounds;
				const bool smooth = rounds != 0;
				const float less = (front ? LEFT_BRIGHT : ZOOM_BRIGHT) * bright, paler = (front ? LEFT_COLOUR : ZOOM_COLOUR) * coloured;
				const uint8_t *colours = rounds % 2 ? c2 : c, *grey = greys % 2 ? l2 : l;
				void (^calm)(size_t, int) = ^(size_t i, int round) {
					uint32_t from = (uint32_t)(i * PARTS / BANDS) * 16, to = (uint32_t)((i + 1) * PARTS / BANDS) * 16;
					uint64_t t = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
					if (round < greys) {
						s9raw_smooth(round % 2 ? l2 : l, round % 2 ? l : l2, W, W, H, 1, 1u << round, less, from, to);
					}
					s9raw_smooth(round % 2 ? c2 : c, round % 2 ? c : c2, W, W, H / 2, 2, 1u << round, paler, from / 2, to / 2);
					atomic_fetch_add(&spent[2], clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - t);
				};
				void (^finish)(size_t) = ^(size_t i) {
					uint32_t from = (uint32_t)(i * PARTS / BANDS) * 16, to = (uint32_t)((i + 1) * PARTS / BANDS) * 16;
					uint64_t t = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
					s9raw_sharpen(grey, W, luma, lumaRow, W, H, smooth ? bright * 0.4f : bright, from, to);
					for (uint32_t y = from / 2; y < to / 2; y++) {
						memcpy(chroma + (size_t)y * chromaRow, colours + y * W, W);
					}
					atomic_fetch_add(&spent[2], clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - t);
				};
				if (self->_frame == 0) {
					for (size_t i = 0; i < BANDS; i++) {
						convert(i);
					}
				} else {
					dispatch_apply(BANDS, DISPATCH_APPLY_AUTO, convert);
				}
				uint64_t t = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
				int dx, dy;
				sums->any = zoomed ? 0 : sums->any;
				s9raw_moved(sums, l, W, W, H, &dx, &dy);
				/* whole pixels only, which softens a clean picture more than it helps */
				state.dx = dx = bright > 1.5f ? dx : 0;
				state.dy = dy = bright > 1.5f ? dy : 0;
				state.moves += dx != 0 || dy != 0;
				atomic_fetch_add(&spent[1], clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - t);
				dispatch_apply(BANDS, DISPATCH_APPLY_AUTO, steady);
				for (int round = 0; round < rounds; round++) {
					dispatch_apply(BANDS, DISPATCH_APPLY_AUTO, ^(size_t i) { calm(i, round); });
				}
				dispatch_apply(BANDS, DISPATCH_APPLY_AUTO, finish);
				state.turn = 1 - state.turn;
				for (int k = 0; k < 2; k++) {
					for (int i = 1; i < BANDS; i++) {
						for (int n = 0; n < S9RAW_OFFS; n++) {
							offs[0][k][n] += offs[i][k][n];
						}
					}
					/* no more than the gains can make: a hand-held phone moves the whole picture, which counted as noise and smeared it (cam33) */
					state.of[k] = start ? 0 : zoomed ? state.of[k] : fminf(s9raw_noise(offs[0][k]), 0.75f * s9raw_louder(lens == 2 ? _zoom : tones.zoom) * sqrtf(tones.digital * 1024 / (float)(1024 - (h->gain < 1000 ? h->gain : 1000))));
				}
				state.first = false;
				CVPixelBufferUnlockBaseAddress(buffer, 0);
			}];
			pthread_mutex_unlock(&_sending);
		}
	}
	pthread_mutex_lock(&turns);
	_reading = false;	/* it may have failed */
	pthread_mutex_unlock(&turns);
	(void)control(lens, false, 0, 0, 0, 0);
	for (S9Photo *photo; (photo = [self photo]) != nil; ) {	/* none is left without an answer */
		[self drop:photo];
		photo.reply(NULL, [NSError errorWithDomain:NSPOSIXErrorDomain code:ECANCELED userInfo:nil]);
	}
	if (data != NULL) {
		memset_s(data, size, 0, size);
	}
	if (past != NULL) {
		memset_s(past, W * H * 3 * sizeof *past, 0, W * H * 3 * sizeof *past);
	}
	free(past);
	if (sums != NULL) {
		memset_s(sums, sizeof *sums, 0, sizeof *sums);
	}
	free(sums);
	if (work != NULL) {
		memset_s(work, W * H * 3, 0, W * H * 3);
	}
	free(work);
	free(data);
}

- (void)sendAt:(uint64_t)now drawnBy:(void (^)(CVPixelBufferRef))draw
{
	CVPixelBufferRef buffer = NULL;
	CMSampleBufferRef sample = NULL;
	CMSampleTimingInfo timing = { CMTimeMake(1, FPS), CMTimeMake((int64_t)now, 1000000000), kCMTimeInvalid };

	if ([self skip:now]) {
		return;
	}
	/* At most IN_FLIGHT pictures that iOS hasn't let go of: cameracaptured queues whatever comes, and fell 13 s behind (cam16). For Live Photos it
	 * keeps the last two seconds, and gives none back until a newer one comes. If it is only behind it gives them back one by one: so four
	 * refused in a row mean that it keeps them. */
	CVReturn made = CVPixelBufferPoolCreatePixelBufferWithAuxAttributes(NULL, _pool,
	    (__bridge CFDictionaryRef)@{ (id)kCVPixelBufferPoolAllocationThresholdKey: @(_room) }, &buffer);
	if (made == kCVReturnWouldExceedAllocationThreshold) {
		_dropped++;
		if (++_refused == 4 && _room < KEPT) {
			SAY("iOS keeps pictures: room for %d", KEPT);
			_room = KEPT;
			_refused = 0;
		}
		return;
	}
	_refused = 0;
	if (made != kCVReturnSuccess) {
		if (_frame++ % (FPS * 10) == 0) {
			SAY("no pixel buffer: %d", made);
		}
		return;
	}
	uint64_t before = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
	draw(buffer);
	_spent += clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - before;
	if (CMSampleBufferCreateReadyWithImageBuffer(NULL, buffer, _description, &timing, &sample) == noErr) {
		[_stream sendSampleBuffer:sample discontinuity:0 hostTimeInNanoseconds:now];
		CFRelease(sample);
	}
	[self lend:buffer at:now];
	CVPixelBufferRelease(buffer);
	if (_frame++ % (FPS * 10) == 0) {
		SAY("frame %llu, %llu us a picture, %u dropped, %u skipped, held for %llu ms at most", _frame - 1, _spent / 1000 / (_frame == 1 ? 1 : FPS * 10), _dropped,
		    _skips, _longest / NSEC_PER_MSEC);
		_skips = 0;
		_longest = 0;
		_spent = 0;
		_dropped = 0;
	}
}

/* CMIOExtensionProviderSource */
- (BOOL)connectClient:(CMIOExtensionClient *)client error:(NSError **)error
{
	(void)client; (void)error;
	SAY("a client connected");
	return YES;
}
- (void)disconnectClient:(CMIOExtensionClient *)client
{
	(void)client;
	SAY("a client left");
}
- (CMIOExtensionProviderProperties *)providerPropertiesForProperties:(NSSet *)wanted error:(NSError **)error
{
	(void)error;
	CMIOExtensionProviderProperties *p = [[CMIOExtensionProviderProperties alloc] initWithDictionary:@{}];
	if ([wanted containsObject:CMIOExtensionPropertyProviderName]) {
		p.name = @"S9+ cameras";
	}
	if ([wanted containsObject:CMIOExtensionPropertyProviderManufacturer]) {
		p.manufacturer = @"UniXNU";
	}
	return p;
}
- (BOOL)setProviderProperties:(CMIOExtensionProviderProperties *)p error:(NSError **)error
{
	(void)p; (void)error;
	return YES;
}

/* CMIOExtensionDeviceSource */
- (CMIOExtensionDeviceProperties *)devicePropertiesForProperties:(NSSet *)wanted error:(NSError **)error
{
	(void)error;
	CMIOExtensionDeviceProperties *p = [[CMIOExtensionDeviceProperties alloc] initWithDictionary:@{}];
	if ([wanted containsObject:CMIOExtensionPropertyDeviceModel]) {
		p.model = @"S9+ camera";
	}
	if ([wanted containsObject:CMIOExtensionPropertyDeviceTransportType]) {
		p.transportType = @((uint32_t)'bltn');
	}
	return p;
}
- (BOOL)setDeviceProperties:(CMIOExtensionDeviceProperties *)p error:(NSError **)error
{
	(void)p; (void)error;
	return YES;
}

/* CMIOExtensionStreamSource */
- (NSArray *)formats
{
	return @[ _format ];
}
- (CMIOExtensionStreamProperties *)streamPropertiesForProperties:(NSSet *)wanted error:(NSError **)error
{
	(void)error;
	CMIOExtensionStreamProperties *p = [[CMIOExtensionStreamProperties alloc] initWithDictionary:@{}];
	if ([wanted containsObject:CMIOExtensionPropertyStreamActiveFormatIndex]) {
		p.activeFormatIndex = @0;
	}
	if ([wanted containsObject:CMIOExtensionPropertyStreamFrameDuration]) {
		p.frameDuration = CFBridgingRelease(CMTimeCopyAsDictionary(CMTimeMake(1, FPS), NULL));
	}
	if ([wanted containsObject:CMIOExtensionPropertyStreamPosition]) {
		[p setPropertyState:[CMIOExtensionPropertyState propertyStateWithValue:_lens == 1 ? @1 : @2] forProperty:CMIOExtensionPropertyStreamPosition];
	}
	if (_lens == 1 && zoom_property().length != 0 && [wanted containsObject:zoom_property()]) {
		float z = _zoom;
		[p setPropertyState:[CMIOExtensionPropertyState propertyStateWithValue:@(z > 1 ? z : 1)] forProperty:zoom_property()];
	}
	if (photos()) {
		if ([wanted containsObject:property("CMIOExtensionPropertyStreamAsyncStillCaptureEnabled")]) {
			[p setPropertyState:[CMIOExtensionPropertyState propertyStateWithValue:@YES]
			    forProperty:property("CMIOExtensionPropertyStreamAsyncStillCaptureEnabled")];
		}
		if ([wanted containsObject:property("CMIOExtensionPropertyStreamFlashSupported")]) {
			[p setPropertyState:[CMIOExtensionPropertyState propertyStateWithValue:_lens == 1 ? @YES : @NO]
			    forProperty:property("CMIOExtensionPropertyStreamFlashSupported")];
		}
	}
	return p;
}
/* A photo: not a picture of the stream, but one of its own. iOS asks because of CMIOExtensionPropertyStreamAsyncStillCaptureEnabled. */
- (void)captureAsyncStillImage:(int64_t)number options:(NSDictionary *)options completionHandler:(void (^)(CMSampleBufferRef, NSError *))reply
{
	S9Photo *photo = [S9Photo new];

	photo.reply = reply;
	photo->zoom = _zoom;
	photo.flash = number_in(options, @"FlashMode");
	photo->width = (size_t)number_in(options, @"MaxPhotoDimensionsWidth");
	photo->height = (size_t)number_in(options, @"MaxPhotoDimensionsHeight");
	SAY("photo %lld asked for: flash %d, at most %zu x %zu, format %{public}@, quality %d", number, photo.flash, photo->width, photo->height,
	    [options isKindOfClass:NSDictionary.class] ? options[@"CompressedFormat"] : nil, number_in(options, @"PhotoQualityPrioritization"));
	if (!_live) {
		reply(NULL, [NSError errorWithDomain:NSPOSIXErrorDomain code:ENXIO userInfo:nil]);
		return;
	}
	if (_room == KEPT) {	/* its moving part: the encoder is software */
		_quick = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) + 5 * NSEC_PER_SEC;
	}
	@synchronized (_photos) {
		[_photos addObject:photo];
	}
}
- (BOOL)setStreamProperties:(CMIOExtensionStreamProperties *)p error:(NSError **)error
{
	(void)error;	/* one format, one rate */
	id zoom = zoom_property().length != 0 ? p.propertiesDictionary[zoom_property()].value : nil;
	if (_lens == 1 && [zoom isKindOfClass:NSNumber.class]) {
		float z = [zoom floatValue];
		_zoom = z >= 1 && z <= 32 ? z : 1;	/* not a number is no answer to either */
	}
	return YES;
}
- (BOOL)authorizedToStartStreamForClient:(CMIOExtensionClient *)client
{
	(void)client;		/* iOS's own camera permission is cameracaptured's to check */
	return YES;
}
- (BOOL)startStreamAndReturnError:(NSError **)error
{
	__block BOOL started = YES;
	dispatch_sync(_queue, ^{
		if (self->_timer != nil || self->_live) {
			return;
		}
		if (running != nil && running != self && (running->_live || running->_timer != nil)) {
			SAY("camera %u asked for while the other one is on", self->_lens);
			started = NO;
			return;
		}
		if (running == self) {	/* its sensor may still be on */
			pthread_mutex_lock(&turns);
			bool goes_on = self->_reading;
			if (goes_on) {
				[self newPool];
				self->_frame = self->_spent = self->_dropped = 0;
				self->_zoom = 0;
				self->_starts++;
				self->_live = true;
			}
			pthread_mutex_unlock(&turns);
			if (goes_on) {
				SAY("stream on again, sensor %u was still on", self->_lens);
				return;
			}
		}
		if (running != nil) {
			running->_until = 0;
			dispatch_sync(running->_reader, ^{});	/* half a second at most: then the sensor is off */
		}
		running = self;
		[self newPool];
		self->_frame = self->_spent = self->_dropped = 0;
		self->_zoom = 0;
		int e = control(self->_lens, S9CAM_QUICK, EXPOSURE, 0, 0, 0);
		if (e == 0) {
			SAY("stream on, from sensor %u", self->_lens);
			self->_until = 0;
			self->_reading = true;	/* nobody else looks at it now */
			self->_live = true;
			dispatch_async(self->_reader, ^{ [self readSensor]; });
			return;
		}
		SAY("stream on, the test picture (no driver: error %d)", e);
		self->_timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, self->_queue);
		dispatch_source_set_timer(self->_timer, DISPATCH_TIME_NOW, NSEC_PER_SEC / FPS, NSEC_PER_MSEC);
		dispatch_source_set_event_handler(self->_timer, ^{ [self send]; });
		dispatch_resume(self->_timer);
	});
	if (!started && error != NULL) {
		*error = [NSError errorWithDomain:NSPOSIXErrorDomain code:EBUSY userInfo:nil];
	}
	return started;
}
- (BOOL)stopStreamAndReturnError:(NSError **)error
{
	(void)error;
	dispatch_sync(_queue, ^{
		if (self->_timer != nil) {
			SAY("stream off after %llu frames", self->_frame);
			dispatch_source_cancel(self->_timer);
			self->_timer = nil;
		}
		if (self->_live) {
			/* Each time Camera changes its mode, iOS stops the stream and starts it again a tenth of a second later. To start the sensor takes
			 * half a second, and its exposure and focus seconds more: so it stays on for one. Its pictures aren't looked at until then, and
			 * the driver keeps none. With a photo under way (the light, an exposure of its own) it goes off at once. */
			self->_until = [self photo] != nil ? 0 : clock_gettime_nsec_np(CLOCK_UPTIME_RAW) + NSEC_PER_SEC;
			self->_live = false;
			pthread_mutex_lock(&self->_sending);	/* the picture under way */
			[self newPool];		/* frees up to 88 MB */
			self->_quick = 0;
			pthread_mutex_unlock(&self->_sending);
			SAY("stream off after %llu frames", self->_frame);
			if (self->_until != 0) {
				return;		/* `running` stays: the next start sees to it */
			}
			dispatch_sync(self->_reader, ^{});	/* half a second at most: then the sensor is off */
		}
		if (running == self && !self->_reading) {
			running = nil;
		}
	});
	return YES;
}

/* the available properties: one set answers for the provider, the device and the stream */
- (NSSet *)availableProperties
{
	NSSet *set = [NSSet setWithObjects:CMIOExtensionPropertyProviderName, CMIOExtensionPropertyProviderManufacturer,
	    CMIOExtensionPropertyDeviceModel, CMIOExtensionPropertyDeviceTransportType,
	    CMIOExtensionPropertyStreamActiveFormatIndex, CMIOExtensionPropertyStreamFrameDuration, CMIOExtensionPropertyStreamPosition, nil];
	if (photos()) {
		set = [set setByAddingObjectsFromArray:@[ property("CMIOExtensionPropertyStreamAsyncStillCaptureEnabled"),
		    property("CMIOExtensionPropertyStreamAsyncStillCaptureConfigurations"), property("CMIOExtensionPropertyStreamFlashSupported") ]];
	}
	return _lens == 1 && zoom_property().length != 0 ? [set setByAddingObject:zoom_property()] : set;
}
@end

int
main(void)
{
	static S9Camera *rear, *front;
	static CMIOExtensionProvider *provider;

	/* Never idle for iOS: launchd's limit for the program we stand in for is 6 MB, and a hard one once it has been idle for some minutes. The first
	 * picture takes more, so iOS killed us as Camera opened, and Camera stayed black (2026-12-28) */
	void (*begin)(void) = (void (*)(void))dlsym(RTLD_DEFAULT, "xpc_transaction_begin");	/* not in the iOS SDK, but there */
	if (begin != NULL) {
		begin();
	} else {
		SAY("no transaction");
	}
	@autoreleasepool {
		NSError *error = nil;
		frames = dispatch_queue_create("s9cam.frames", DISPATCH_QUEUE_SERIAL);
		sensor = dispatch_queue_create("s9cam.sensor", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL,
		    QOS_CLASS_USER_INTERACTIVE, 0));
		rear = [[S9Camera alloc] initWithLens:1];
		front = [[S9Camera alloc] initWithLens:0];
		if (rear == nil || front == nil) {
			return 1;
		}
		provider = [[CMIOExtensionProvider alloc] initWithSource:rear clientQueue:nil];
		for (S9Camera *camera in @[ rear, front ]) {
			bool back = camera == rear;
			CMIOExtensionDevice *device = [[CMIOExtensionDevice alloc] initWithLocalizedName:back ? @"Back Camera" : @"Front Camera"
			    deviceID:[[NSUUID alloc] initWithUUIDString:back ? @"53394341-4D00-4000-8000-000000000001" : @"53394341-4D00-4000-8000-000000000004"]
			    source:camera];
			if (![device addStream:camera.stream error:&error] || ![provider addDevice:device error:&error]) {
				SAY("no device: %{public}@", error);
				return 1;
			}
		}
		[CMIOExtensionProvider startServiceWithProvider:provider];
		SAY("waiting for cameracaptured");
	}
	dispatch_main();
}
