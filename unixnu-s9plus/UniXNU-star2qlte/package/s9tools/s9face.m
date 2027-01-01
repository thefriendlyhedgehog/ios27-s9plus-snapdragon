/*
 * s9face: what each version of Apple's face finder costs on this phone, which has neither a neural engine nor the matrix unit of Apple's processors.
 * It looks at a picture it makes up, 1280 x 720 as iOS's camera service does, and prints processor and real time in ms a search. SPDX: BSD-2-Clause-Patent
 */
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <Vision/Vision.h>
#include <objc/message.h>
#include <sys/resource.h>

static double
spent(void)
{
	struct rusage r;

	getrusage(RUSAGE_SELF, &r);
	return (double)(r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1e3 + (double)(r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e3;
}
static CGImageRef
made_up(size_t w, size_t h)
{
	CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
	CGContextRef c = CGBitmapContextCreate(NULL, w, h, 8, w * 4, rgb, (uint32_t)kCGImageAlphaPremultipliedLast);
	uint8_t *p = CGBitmapContextGetData(c);
	uint32_t seed = 7;

	for (size_t i = 0; i < w * h; i++) {
		seed = seed * 1664525 + 1013904223;
		uint8_t v = (uint8_t)((i % w) * 200 / w + (seed >> 27));
		p[i * 4] = p[i * 4 + 1] = v;
		p[i * 4 + 2] = v / 2;
		p[i * 4 + 3] = 255;
	}
	CGContextSetRGBFillColor(c, 0.9, 0.7, 0.6, 1);
	CGContextFillEllipseInRect(c, CGRectMake(w * 0.4, h * 0.3, w * 0.17, h * 0.4));
	CGImageRef image = CGBitmapContextCreateImage(c);
	CGContextRelease(c);
	CGColorSpaceRelease(rgb);
	return image;
}
int
main(void)
{
	static const NSUInteger versions[] = { 1, 2, 3, 0xdecaf004, 0xdecaf005, 0xdecaf006 /* what CMCapture asks for: ANODv5 */ };

	for (size_t i = 0; i < sizeof versions / sizeof *versions; i++) {
		@autoreleasepool {
			VNDetectFaceRectanglesRequest *q = [VNDetectFaceRectanglesRequest new];
			CGImageRef image = made_up(1280, 720);
			NSError *e = nil;
			@try {
				if (!((BOOL (*)(id, SEL, NSUInteger, NSError **))objc_msgSend)(q, sel_registerName("setRevision:error:"), versions[i], &e)) {
					printf("%lx: %s\n", versions[i], e.localizedDescription.UTF8String);
					continue;
				}
				double cost = 0, time = 0;
				int n = 0, failed = 0;
				for (int k = 0; k < 6 && !failed; k++) {	/* the first one loads it */
					VNImageRequestHandler *h = [[VNImageRequestHandler alloc] initWithCGImage:image options:@{}];
					double a = spent(), t = CFAbsoluteTimeGetCurrent();
					failed = ![h performRequests:@[q] error:&e];
					if (k > 0) {
						cost += spent() - a;
						time += (CFAbsoluteTimeGetCurrent() - t) * 1e3;
						n++;
					}
				}
				if (failed) {
					printf("%lx: %s\n", versions[i], e.localizedDescription.UTF8String);
				} else {
					printf("%lx: processor %.0f ms, %.0f ms long, found %lu\n", versions[i], cost / n, time / n, (unsigned long)q.results.count);
				}
			} @catch (NSException *x) {
				printf("%lx: %s\n", versions[i], x.reason.UTF8String);
			}
			CGImageRelease(image);
		}
	}
	return 0;
}
