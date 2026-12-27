// SPDX-License-Identifier: BSD-2-Clause-Patent
// S9Audio, the driver iOS's audio plug-in (package/s9audio) plays and listens through: one call takes whole 48 kHz 16-bit stereo frames for Sdm845Slpi.cpp's ring,
// another gives what the main microphone has heard.
//
// audiomxd's sandbox opens only Apple's named user clients. NativeSandboxGrantProcess (UniXNU's zzw-native-adreno-sandbox-grant.patch) makes one exception
// to it, approved by the user on 2026-12-26: this service, for audiomxd. The client also turns every other process away itself, sandboxed or not.
// The shape is UniXNU-sheng's package/ShengAudioService.cpp. Its static initializer leaves __mod_init_func in the build; s9_audio_service_start runs it.
#include <IOKit/IOLib.h>
#include <sys/errno.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOPlatformExpert.h>

extern "C" int s9_motor_write(const int16_t *samples, uint32_t frames);  // Sdm845Motor.cpp, the same way
extern "C" int s9_mic_listen(int on);                                    // Sdm845Slpi.cpp, the microphone
extern "C" int s9_mic_read(int16_t *out, uint32_t frames);
extern "C" void proc_selfname(char *buf, int size);
extern "C" int s9_audio_write(const void *frames, uint32_t bytes);   // Sdm845Slpi.cpp: never waits, what doesn't fit is dropped

class S9Audio : public IOService {
    OSDeclareDefaultStructors(S9Audio)
public:
    void publish() {
        setProperty("NativeSandboxGrantProcess", "audiomxd");
        setProperty("IOUserClientClass", "S9AudioUserClient");
        registerService();
    }
};
OSDefineMetaClassAndStructors(S9Audio, IOService)

class S9AudioUserClient : public IOUserClient {
    OSDeclareDefaultStructors(S9AudioUserClient)
public:
    bool initWithTask(task_t task, void *security, UInt32 type, OSDictionary *properties) override {
        char name[17] = {};
        proc_selfname(name, sizeof name);
        return !strcmp(name, "audiomxd") && IOUserClient::initWithTask(task, security, type, properties);
    }
    bool start(IOService *provider) override {return OSDynamicCast(S9Audio, provider) && IOUserClient::start(provider);}
    IOReturn clientClose() override {s9_mic_listen(0); terminate(); return kIOReturnSuccess;}   // the ring empties and the engine closes by itself
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *a, IOExternalMethodDispatch *, OSObject *, void *) override {
        // 2 the microphone's samples, out, one channel, inline; 3 listen (1) or stop (0)
        if (selector == 2) {
            if (a->scalarInputCount || a->structureInputSize || a->structureInputDescriptor || a->structureOutputDescriptor || !a->structureOutput || a->structureOutputSize < 2)
                return kIOReturnBadArgument;
            const int n = s9_mic_read((int16_t *)a->structureOutput, a->structureOutputSize / 2);
            if (n < 0) return kIOReturnNotOpen;
            a->structureOutputSize = (uint32_t)n * 2;
            return kIOReturnSuccess;
        }
        if (selector == 3) {
            if (a->scalarInputCount != 1 || a->structureInputSize || a->structureInputDescriptor || a->scalarInput[0] > 1) return kIOReturnBadArgument;
            return s9_mic_listen((int)a->scalarInput[0]) ? kIOReturnNotReady : kIOReturnSuccess;
        }
        // 0 the speakers (stereo), 1 the motor (one channel); inline only: at most 4096 bytes, already copied in
        if (selector > 1 || a->scalarInputCount || a->structureInputDescriptor || !a->structureInput || !a->structureInputSize || a->structureInputSize % 4)
            return kIOReturnBadArgument;
        if (selector == 1) return s9_motor_write((const int16_t *)a->structureInput, a->structureInputSize / 2) ? kIOReturnNotReady : kIOReturnSuccess;
        return s9_audio_write(a->structureInput, a->structureInputSize) ? kIOReturnNotReady : kIOReturnSuccess;
    }
};
OSDefineMetaClassAndStructors(S9AudioUserClient, IOUserClient)

// iOS's haptic server (in audiomxd) waits for a service of this class before it plays anything on the Actuator: on an iPhone, the haptics chip's firmware is up.
class AHSFirmwareReadyNotifier : public IOService {
    OSDeclareDefaultStructors(AHSFirmwareReadyNotifier)
};
OSDefineMetaClassAndStructors(AHSFirmwareReadyNotifier, IOService)

// From Sdm845Motor.cpp, once the motor is ready
extern "C" void s9_haptics_publish(void) {
    AHSFirmwareReadyNotifier *ready = OSTypeAlloc(AHSFirmwareReadyNotifier);
    IOService *platform = IOService::getPlatform();
    bool up = ready && ready->init() && ready->attach(platform);
    if (up && !ready->start(platform)) {ready->detach(platform); up = false;}
    if (up) ready->registerService();
    OSSafeReleaseNULL(ready);
    IOLog("s9motor: AHSFirmwareReadyNotifier %s\n", up ? "published" : "could not be published");
}

extern "C" void s9_audio_service_publish(void) {
    S9Audio *audio = OSTypeAlloc(S9Audio);
    IOService *platform = IOService::getPlatform();
    bool up = audio && audio->init() && audio->attach(platform);
    if (up && !audio->start(platform)) {audio->detach(platform); up = false;}
    if (up) audio->publish();
    OSSafeReleaseNULL(audio);   // the platform's attachment keeps it
    IOLog("s9adsp: play: S9Audio %s\n", up ? "published" : "could not be published");
}
