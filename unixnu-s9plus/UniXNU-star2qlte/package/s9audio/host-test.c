// The plug-in on the Mac, as the HAL asks it: cc -Wall host-test.c S9AudioPlugIn.c -framework CoreFoundation -framework IOKit && ./a.out. No sound: this Mac has no kernel
// side of ours, so what is played is counted as refused.
#include "S9AudioPlugIn.c"
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
static OSStatus changed(const Host *h, AudioObjectID o, UInt32 n, const Address *a) { (void)h; (void)o; (void)n; (void)a; return 0; }
static UInt32 ask(Ref r, UInt32 o, UInt32 s, UInt32 scope, void *out, UInt32 room) {
	const Address a = { s, scope, 0 };
	UInt32 size = 0, got = 0;
	assert((*r)->HasProperty(r, o, 0, &a));
	assert(!(*r)->GetPropertyDataSize(r, o, 0, &a, 0, NULL, &size) && size <= room);
	assert(!(*r)->GetPropertyData(r, o, 0, &a, 0, NULL, room, &got, out) && got == size);
	return size;
}
int main(void) {
	static const Host h = { .PropertiesChanged = changed };
	assert(!S9Audio_Create(NULL, INTERFACE_UUID));
	Ref r = S9Audio_Create(NULL, TYPE_UUID);
	void *same = NULL;
	assert((*r)->QueryInterface(r, CFUUIDGetUUIDBytes(INTERFACE_UUID), &same) == S_OK && same == r);
	assert(!(*r)->Initialize(r, &h));
	UInt32 list[8], w;
	assert(ask(r, PLUGIN, 'dev#', kGlobal, list, sizeof list) == 16 && list[0] == SPEAKER && list[1] == HAWKING && list[2] == ACTUATOR && list[3] == CODEC);
	CFStringRef uid;
	ask(r, SPEAKER, 'uid ', kGlobal, &uid, sizeof uid);
	assert(CFEqual(uid, CFSTR("Speaker")));
	const Address find = { 'uidd', kGlobal, 0 };
	CFStringRef hawking = CFSTR("Hawking");
	UInt32 got;
	assert(!(*r)->GetPropertyData(r, PLUGIN, 0, &find, sizeof hawking, &hawking, 4, &got, &w) && w == HAWKING);
	assert(ask(r, SPEAKER, 'stm#', kOutput, list, sizeof list) == 4 && list[0] == SPEAKER_OUT);
	assert(ask(r, HAWKING, 'stm#', kOutput, list, sizeof list) == 0);
	assert(ask(r, ACTUATOR, 'dflt', kOutput, &w, 4) == 4 && !w);
	AudioStreamBasicDescription f;
	ask(r, ACTUATOR_OUT, 'sfmt', kGlobal, &f, sizeof f);
	assert(f.mChannelsPerFrame == 1 && f.mBytesPerFrame == 2);
	ask(r, SPEAKER_OUT, 'sfmt', kGlobal, &f, sizeof f);
	assert(f.mSampleRate == 48000 && f.mChannelsPerFrame == 2 && f.mBytesPerFrame == 4);
	const Address fa = { 'sfmt', kGlobal, 0 }, va = { 'lcdv', kGlobal, 0 };
	assert(!(*r)->SetPropertyData(r, SPEAKER_OUT, 0, &fa, 0, NULL, sizeof f, &f));
	f.mSampleRate = 44100;
	assert((*r)->SetPropertyData(r, SPEAKER_OUT, 0, &fa, 0, NULL, sizeof f, &f) == kBadFormat);
	Float32 db = -12;
	assert(!(*r)->SetPropertyData(r, VOLUME, 0, &va, 0, NULL, 4, &db));
	assert(!(*r)->StartIO(r, SPEAKER, 1));
	int16_t s[2 * 512];
	for (int i = 0; i < 1024; i++) s[i] = 16000;
	assert(!(*r)->DoIOOperation(r, SPEAKER, SPEAKER_OUT, 1, 'rite', 512, NULL, s, NULL));
	assert(s[0] == 4019 && written == 512 && refused == 512);   // 16000 at -12 dB
	assert(!(*r)->DoIOOperation(r, HAWKING, HAWKING_IN, 1, 'read', 512, NULL, s, NULL) && !s[511] && s[512]);
	// the microphone: one source, one channel; silence here, asked of the kernel three times and no more, and not at all once stopped
	assert(ask(r, CODEC, 'stm#', kInput, list, sizeof list) == 4 && list[0] == CODEC_IN && ask(r, CODEC, 'stm#', kOutput, list, sizeof list) == 0);
	assert(ask(r, CODEC, 'ctrl', kGlobal, list, sizeof list) == 4 && list[0] == CODEC_SOURCE);
	assert(ask(r, CODEC, 'ownd', kGlobal, list, sizeof list) == 8 && list[0] == CODEC_IN && list[1] == CODEC_SOURCE);
	assert(ask(r, CODEC_SOURCE, 'scai', kGlobal, list, sizeof list) == 4 && list[0] == 'imic');
	assert(ask(r, CODEC_SOURCE, 'scci', kGlobal, list, sizeof list) == 16 && list[0] == 'imic' && list[3] == 'lmic' && ask(r, CODEC_SOURCE, 'cscp', kGlobal, &w, 4) == 4 && w == kInput);
	const Address name = { 'scin', kGlobal, 0 }, item = { 'scci', kGlobal, 0 };
	UInt32 source = 'imic', other = 'smic';
	CFStringRef bottom;
	assert(!(*r)->GetPropertyData(r, CODEC_SOURCE, 0, &name, 4, &source, sizeof bottom, &got, &bottom) && CFEqual(bottom, CFSTR("Bottom")));
	assert(!(*r)->SetPropertyData(r, CODEC_SOURCE, 0, &item, 0, NULL, 4, &source) && (*r)->SetPropertyData(r, CODEC_SOURCE, 0, &item, 0, NULL, 4, &other) == kIllegal);
	const UInt32 four[4] = { 'imic', 'smic', 'fmic', 'lmic' };
	assert(!(*r)->SetPropertyData(r, CODEC_SOURCE, 0, &item, 0, NULL, 16, four) && (*r)->SetPropertyData(r, CODEC_SOURCE, 0, &item, 0, NULL, 12, four + 1) == kIllegal);
	assert(ask(r, CODEC_SOURCE, 'scci', kGlobal, list, sizeof list) == 16 && !memcmp(list, four, 16));   // given back as picked
	assert(!(*r)->StartIO(r, CODEC, 1) && !tries);
	for (int n = 0; n < 5; n++) {
		s[0] = s[511] = 7; s[512] = 9;
		assert(!(*r)->DoIOOperation(r, CODEC, CODEC_IN, 1, 'read', 512, NULL, s, NULL) && !s[0] && !s[511] && s[512] == 9);
		listening = false;
	}
	assert(tries == 3 && asked == 5 * 512 && !heard);
	assert(!(*r)->StopIO(r, CODEC, 1) && !(*r)->DoIOOperation(r, CODEC, CODEC_IN, 1, 'read', 512, NULL, s, NULL) && !listening);
	Float64 at0, at1; UInt64 t0, t1, seed;
	(*r)->GetZeroTimeStamp(r, SPEAKER, 1, &at0, &t0, &seed);
	usleep(700000);
	(*r)->GetZeroTimeStamp(r, SPEAKER, 1, &at1, &t1, &seed);
	assert(at0 == 0 && at1 == 2 * PERIOD);
	mach_timebase_info_data_t tb; mach_timebase_info(&tb);
	assert(fabs((t1 - t0) * (double)tb.numer / tb.denom / 1e9 - 2 * PERIOD / RATE) < 1e-6);
	assert(!(*r)->StopIO(r, SPEAKER, 1) && !devices[0].running);
	for (UInt32 o = PLUGIN; o <= LAST; o++) {
		ask(r, o, 'clas', kGlobal, &w, 4);
		if (o == PLUGIN || o == SPEAKER || o == HAWKING || o == VOLUME || o == ACTUATOR || o == CODEC || o == CODEC_SOURCE) ask(r, o, 'ownd', kGlobal, list, sizeof list);
	}
	puts("ok");
}
