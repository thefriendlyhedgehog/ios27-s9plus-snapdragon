// s9log: a "log stream" for the debug shell. iOS has no log(1); this asks diagnosticd for the live unified log through
// LoggingSupport's OSLogEventLiveStream (24B156: initWithLiveSource:, setEventHandler:, setFlags:, activate), which diagnosticd
// allows a client entitled com.apple.private.logging.stream (_diagd_peer_is_entitled). Signed with that entitlement by
// scripts/build-devtools-ios.py, and admitted by the devroot's trust bundle. No pairing needed, unlike idevicesyslog.
//
//   s9log [-l info|debug] [-P PREDICATE] [-p PROCESS] [-n COUNT] [-t SECONDS] [-F FLAGS]
//
// -P takes NSPredicate text as log(1)'s --predicate does (e.g. 'subsystem == "com.apple.UIKit"'); -p is a shortcut for
// 'process == "NAME"' (or processIdentifier for a number). -l info / debug also stream those levels (flags 1 / 3; -F sets
// the flags word itself). One line per event:  time pid process[subsystem:category] <type> message
#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

@interface S9Stream : NSObject
- (instancetype)initWithLiveSource:(id)source;
- (void)setFlags:(unsigned long long)flags;
- (void)setFilterPredicate:(NSPredicate *)predicate;
- (void)setEventHandler:(void (^)(id event))handler;
- (void)setInvalidationHandler:(void (^)(int reason, id stream))handler;
- (void)setDroppedEventHandler:(void (^)(id event))handler;
- (void)activate;
@end

@interface S9Event : NSObject
@property (readonly) NSString *composedMessage, *process, *subsystem, *category;
@property (readonly) int processIdentifier;
@property (readonly) unsigned long long logType, type;
@property (readonly) NSDate *date;
@end

static const char *typeName(unsigned long long t)
{
	switch (t) {
	case 0: return "Default";
	case 1: return "Info";
	case 2: return "Debug";
	case 16: return "Error";
	case 17: return "Fault";
	default: return "?";
	}
}

int main(int argc, char **argv)
{
	@autoreleasepool {
		unsigned long long flags = 0;
		const char *pred = NULL, *proc = NULL;
		long limit = 0, seconds = 0;
		int c;
		while ((c = getopt(argc, argv, "F:l:n:p:P:t:")) != -1) {
			switch (c) {
			case 'F': flags = strtoull(optarg, NULL, 0); break;
			case 'l': flags = !strcmp(optarg, "debug") ? 3 : !strcmp(optarg, "info") ? 1 : 0; break;
			case 'n': limit = atol(optarg); break;
			case 'p': proc = optarg; break;
			case 'P': pred = optarg; break;
			case 't': seconds = atol(optarg); break;
			default:
				fprintf(stderr, "usage: s9log [-l info|debug] [-P predicate] [-p process|pid] [-n count] [-t seconds] [-F flags]\n");
				return 2;
			}
		}
		if (!dlopen("/System/Library/PrivateFrameworks/LoggingSupport.framework/LoggingSupport", RTLD_NOW)) {
			fprintf(stderr, "s9log: LoggingSupport: %s\n", dlerror());
			return 1;
		}
		Class sourceClass = NSClassFromString(@"OSLogEventLiveSource"), streamClass = NSClassFromString(@"OSLogEventLiveStream");
		if (!sourceClass || !streamClass) {
			fprintf(stderr, "s9log: no OSLogEventLiveSource/OSLogEventLiveStream in LoggingSupport\n");
			return 1;
		}
		id source = [[sourceClass alloc] init];
		S9Stream *stream = [(S9Stream *)[streamClass alloc] initWithLiveSource:source];
		if (!stream) {
			fprintf(stderr, "s9log: initWithLiveSource: failed\n");
			return 1;
		}
		[stream setFlags:flags];
		NSString *text = nil;
		if (proc) {
			char *end;
			long pid = strtol(proc, &end, 10);
			text = *end ? [NSString stringWithFormat:@"process == \"%s\"", proc]
			            : [NSString stringWithFormat:@"processIdentifier == %ld", pid];
		}
		if (pred)
			text = text ? [NSString stringWithFormat:@"(%@) AND (%s)", text, pred] : @(pred);
		if (text) {
			@try {
				[stream setFilterPredicate:[NSPredicate predicateWithFormat:text]];
			} @catch (NSException *e) {
				fprintf(stderr, "s9log: predicate: %s\n", e.reason.UTF8String);
				return 2;
			}
		}
		NSDateFormatter *fmt = [NSDateFormatter new];
		fmt.dateFormat = @"HH:mm:ss.SSS";
		__block long count = 0;
		setvbuf(stdout, NULL, _IOLBF, 0);
		[stream setEventHandler:^(id event) {
			S9Event *e = event;
			NSString *msg = e.composedMessage ?: @"";
			NSString *sub = e.subsystem.length ? [NSString stringWithFormat:@"[%@:%@]", e.subsystem, e.category ?: @""] : @"";
			printf("%s %5d %s%s <%s> %s\n", [fmt stringFromDate:e.date ?: [NSDate date]].UTF8String, e.processIdentifier,
			       (e.process ?: @"?").UTF8String, sub.UTF8String, typeName(e.logType), msg.UTF8String);
			if (limit && ++count >= limit)
				exit(0);
		}];
		[stream setDroppedEventHandler:^(id event) {
			(void)event;
			printf("== s9log: events dropped ==\n");
		}];
		[stream setInvalidationHandler:^(int reason, id s) {
			(void)s;
			fprintf(stderr, "s9log: stream invalidated (reason %d)\n", reason);
			exit(reason ? 1 : 0);
		}];
		[stream activate];
		if (seconds)
			dispatch_after(dispatch_time(DISPATCH_TIME_NOW, seconds * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ exit(0); });
		dispatch_main();
	}
}
