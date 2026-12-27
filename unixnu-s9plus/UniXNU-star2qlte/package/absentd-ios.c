// SPDX-License-Identifier: BSD-2-Clause-Patent
// The stand-in for a system daemon that cannot run on this board, for iPadOS 17.7.11: UniXNU's scripts/absent-service/absentd.c
// with plain Mach instead of an XPC listener (the iOS SDK withholds xpc_connection_create_mach_service). The kernel runs it in a
// denied daemon's place (deny-exec=, patches/xnu/s9-deny-exec.patch), so it runs as that launchd job. It checks in each of the
// job's Mach services and destroys every message that arrives. A MIG client's reply right then dies, so its call returns
// MIG_SERVER_DIED at once, and an XPC client sees its connection invalidated. Without a process behind the services, launchd keeps
// each request queued for the next start of the job, and a client waiting for the reply never returns.
//
// m5-usb3e: fairplayd.A2 exits at once on this board without answering, so lockdownd waited in FairPlayInitContext forever.
#include <CoreFoundation/CoreFoundation.h>
#include <dirent.h>
#include <mach/mach.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// libxpc's; servers/bootstrap.h isn't in the iOS SDK
extern mach_port_t bootstrap_port;
kern_return_t bootstrap_check_in(mach_port_t bp, const char *service_name, mach_port_t *service_port);

static mach_port_t set;

static void check_in(const void *key, const void *value, void *context)
{
    (void)value; (void)context;
    char name[256];
    mach_port_t port = MACH_PORT_NULL;
    if (CFGetTypeID(key) != CFStringGetTypeID() || !CFStringGetCString(key, name, sizeof name, kCFStringEncodingUTF8)) return;
    if (bootstrap_check_in(bootstrap_port, name, &port) == KERN_SUCCESS)
        mach_port_move_member(mach_task_self(), port, set);
}

static CFPropertyListRef load(const char *path)
{
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    CFReadStreamRef stream = url ? CFReadStreamCreateWithFile(NULL, url) : NULL;
    CFPropertyListRef job = NULL;
    if (stream && CFReadStreamOpen(stream)) {
        job = CFPropertyListCreateWithStream(NULL, stream, 0, kCFPropertyListImmutable, NULL, NULL);
        CFReadStreamClose(stream);
    }
    if (stream) CFRelease(stream);
    if (url) CFRelease(url);
    if (job && CFGetTypeID(job) != CFDictionaryGetTypeID()) {
        CFRelease(job);
        job = NULL;
    }
    return job;
}

// The job whose program is PROGRAM (its Program, else the first of its ProgramArguments), by file name
static bool runs(CFDictionaryRef job, const char *program)
{
    char name[512];
    CFTypeRef value = CFDictionaryGetValue(job, CFSTR("Program"));
    if (!value) {
        CFTypeRef args = CFDictionaryGetValue(job, CFSTR("ProgramArguments"));
        if (args && CFGetTypeID(args) == CFArrayGetTypeID() && CFArrayGetCount(args) > 0) value = CFArrayGetValueAtIndex(args, 0);
    }
    if (!value || CFGetTypeID(value) != CFStringGetTypeID() || !CFStringGetCString(value, name, sizeof name, kCFStringEncodingUTF8))
        return false;
    const char *a = strrchr(name, '/'), *b = strrchr(program, '/');
    return strcmp(a ? a + 1 : name, b ? b + 1 : program) == 0;
}

int main(int argc, char **argv)
{
    // launchd names the job in XPC_SERVICE_NAME on macOS; on iPadOS 17 xpcproxy doesn't (m5-usb3f: every start exited 78), so the
    // job is the LaunchDaemons description whose program is argv[0], the denied daemon's path.
    const char *label = getenv("XPC_SERVICE_NAME");
    char path[1024];
    CFPropertyListRef job = NULL;
    if (mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_PORT_SET, &set) != KERN_SUCCESS) return 71;
    if (label && snprintf(path, sizeof path, "/System/Library/LaunchDaemons/%s.plist", label) < (int)sizeof path) job = load(path);
    // The exit status says which step failed (the exec log prints it): 78 no argv[0], 77 the directory, 76 no job runs argv[0],
    // 75 the job names no Mach services.
    if (!job) {
        if (argc < 1 || !argv[0] || !argv[0][0]) return 78;
        DIR *dir = opendir("/System/Library/LaunchDaemons");
        if (!dir) return 77;
        struct dirent *entry;
        while (!job && (entry = readdir(dir))) {
            size_t len = strlen(entry->d_name);
            if (len < 7 || strcmp(entry->d_name + len - 6, ".plist") != 0) continue;
            if (snprintf(path, sizeof path, "/System/Library/LaunchDaemons/%s", entry->d_name) >= (int)sizeof path) continue;
            job = load(path);
            if (job && !runs(job, argv[0])) {
                CFRelease(job);
                job = NULL;
            }
        }
        closedir(dir);
        if (!job) return 76;
    }
    if (!CFDictionaryGetValue(job, CFSTR("MachServices"))) return 75;
    {
        CFTypeRef services = CFDictionaryGetValue(job, CFSTR("MachServices"));
        if (services && CFGetTypeID(services) == CFDictionaryGetTypeID()) CFDictionaryApplyFunction(services, check_in, NULL);
    }
    // Keep running, so launchd starts the job no more; every message is dropped with its rights.
    for (;;) {
        union { mach_msg_header_t header; char bytes[16384]; } buffer;
        mach_msg_return_t kr = mach_msg(&buffer.header, MACH_RCV_MSG | MACH_RCV_LARGE, 0, sizeof buffer, set, MACH_MSG_TIMEOUT_NONE,
                                        MACH_PORT_NULL);
        if (kr == MACH_MSG_SUCCESS) {
            mach_msg_destroy(&buffer.header);
        } else if (kr == MACH_RCV_TOO_LARGE) {
            // MACH_RCV_LARGE leaves a too-large message queued; take it with a buffer of its size, then drop it
            mach_msg_size_t size = buffer.header.msgh_size + MAX_TRAILER_SIZE;
            mach_msg_header_t *big = malloc(size);
            if (big && mach_msg(big, MACH_RCV_MSG, 0, size, set, MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL) == MACH_MSG_SUCCESS)
                mach_msg_destroy(big);
            free(big);
        }
    }
}
