// SPDX-License-Identifier: BSD-2-Clause-Patent
// iOS's side of the BCM4361 station (Sdm845Wifi.cpp, s9wifi=7): the interface en0, the registry entries by which wifid and configd find a
// Wi-Fi interface, and the Apple80211 requests (ioctls on en0) wifid uses to switch the radio, scan, join and read the state. Nothing
// here talks to the chip. Adapted from UniXNU-sheng's package/WifiNet.cpp (BSD-2-Clause-Patent), whose layouts and event order were
// checked on iPadOS 27 and match 24B156's; evb10's notes (UniXNU docs/devices/evb10.md) add the packet filter's tap and the requests wifid
// makes once it's joined.
//
// The log has request types, lengths and result codes, and counts: never a network's name, a key, a MAC or an IP address.
//
// IONetworkStack, IONetworkInterface and the two IO80211 classes are stand-ins with the names user space looks for. Apple's
// IONetworkingFamily defines the first two itself, so it must not be a kext root (profiles/os/ios-27.2.1-24B156/profile.toml).
#include <IOKit/IOLib.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOService.h>
#include <IOKit/IORegistryEntry.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>
#include <sys/kern_event.h>
#include <sys/kauth.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_media.h>
#include <net/if_ether.h>
#include <net/if_types.h>
#include <net/kpi_interface.h>
extern "C" {
#include <net/bpf.h>
}
#include <netinet/in.h>
#include <sys/kpi_mbuf.h>
#include <sys/systm.h>
#include "S9Wifi.h"

#define SIOCSA80211 0x802869c8UL   // _IOW('i', 200, struct apple80211req)
#define SIOCGA80211 0xc02869c9UL   // _IOWR('i', 201, struct apple80211req)

// (the header declares it without C linkage; the symbol is the C one)
extern "C" int s9_kev_post(struct kev_msg *) __asm__("_kev_post_msg");

namespace {

struct apple80211req {
  char req_if_name[16];
  int32_t req_type, req_val;
  uint32_t req_len, unused;
  user_addr_t req_data;
};
static_assert(sizeof(apple80211req) == 40 && __builtin_offsetof(apple80211req, req_data) == 32, "request layout");

enum {
  kSsid = 1, kAuthType = 2, kCipherKey = 3, kChannel = 4, kPowerSave = 5, kTxPower = 7, kRate = 8, kBssid = 9, kScanReq = 10, kScanResult = 11,
  kCardCaps = 12, kState = 13, kPhyMode = 14, kOpMode = 15, kRssi = 16, kNoise = 17, kPower = 19, kAssociate = 20, kAssociateResult = 21,
  kDisassociate = 22, kSupportedChannels = 27, kLocale = 28, kDeauth = 29, kDriverVersion = 43, kHardwareVersion = 44, kCountryCode = 51,
  kScanReqMultiple = 86, kScanCacheClear = 90, kCurrentNetwork = 103, kHwSupportedChannels = 254, kAbortScan = 382,
  kRssiBounds = 106, kStateLists = 383, kStateFlagA = 470, kStateFlagB = 471, kEventFilter = 564,   // what wifid sets at every change of state (evb10)
};
enum { kScanTypeCached = 3 };   // the scan request's type field: the results already held
enum { kEvPowerChanged = 1, kEvSsidChanged = 2, kEvBssidChanged = 3, kEvLinkChanged = 4, kEvAssocDone = 9, kEvScanDone = 10, kEvLinkQuality = 39 };
enum { kAssocPending = 0, kAssocOk = 1, kAssocFailed = 2, kAssocTimeout = 9, kAssocBadKey = 21 };
enum { kCipherPmk = 6, kCipherPassphrase = 10 };

struct assoc_event { uint8_t attempts[10][52]; uint32_t reserved[2], reason, result, has_result; };
struct channel { uint32_t version, channel, flags; };
struct channels_list { uint32_t version, count; channel list[401]; uint32_t unused; };
struct scan_result {
  uint32_t version; channel ch; uint16_t noise_known; int16_t noise, snr, rssi; uint16_t beacon_interval, capability; uint8_t bssid[6];
  uint8_t rate_count, unused0; uint32_t rates[15]; uint8_t ssid_length, ssid[32], unused1[3]; uint32_t age_ms; uint8_t flags, unused2;
  uint16_t elements_length; uint8_t elements[2048];
  // 24B156's record is longer than 24A446's 1164 bytes: the elements' room doubled, then the scan's UUID (iOS fills it in to say which scan
  // it reads; one list serves them all here), a time and flags. Read out of IO80211's __addScanResultToList and __dispatchAsyncScanEvent.
  uint8_t uuid[64], unused3[4];
  uint64_t seen_ns;   // CLOCK_MONOTONIC_RAW. CoreWiFi's age is now less this, not age_ms: at 0 every result was too old for auto-join
  uint8_t tail[2280 - 0x8d8];
};
struct assoc_parameters {
  uint32_t ssid_length; uint8_t ssid[32], bssid[6], unused[2];
  uint32_t key_version, key_length, key_cipher; uint16_t key_flags, key_index; uint8_t key[64];
};
struct assoc_request {
  uint32_t version; uint16_t mode, unused; uint32_t auth_lower, auth_upper;
  assoc_parameters network; uint8_t rest[0x290 - 0x8c];
};
struct link_event {
  uint8_t down, unused0[3]; int32_t rssi; uint16_t snr, noise; uint8_t unused1[4]; uint8_t involuntary, unused2[3];
  uint32_t reason, subreason; uint8_t unused3[4];
};
struct quality_event {   // each value behind its own "has" byte; the rest (rates, beacons, channel use) stays out
  uint8_t has_rssi, unused0[3]; int32_t rssi; uint8_t has_chains; int8_t chains[2]; uint8_t has_snr; int16_t snr; uint8_t rest[0x250 - 0xe];
};
static_assert(sizeof(quality_event) == 0x250 && __builtin_offsetof(quality_event, snr) == 0xc, "link quality event");
static_assert(sizeof(assoc_event) == 540 && __builtin_offsetof(assoc_event, result) == 0x214, "association event");
static_assert(sizeof(scan_result) == 2280 && __builtin_offsetof(scan_result, uuid) == 0x88c && __builtin_offsetof(scan_result, seen_ns) == 0x8d0 && __builtin_offsetof(scan_result, ssid_length) == 0x60 &&
              __builtin_offsetof(scan_result, age_ms) == 0x84 && __builtin_offsetof(scan_result, elements) == 0x8c, "scan result");
static_assert(sizeof(assoc_parameters) == 0x7c && __builtin_offsetof(assoc_parameters, key) == 0x3c, "association's network");
static_assert(sizeof(assoc_request) == 656 && __builtin_offsetof(assoc_request, network) == 0x10, "association request");
static_assert(sizeof(channels_list) == 4824 && sizeof(link_event) == 32, "channel list, link event");

ifnet_t gIf;
uint8_t gMac[6];
bool gPower = true;
int gAssocResult = kAssocPending;
bool gJoinPending;                // wifid waits for an association's result
unsigned gScanCursor;
uint32_t gIn, gOut, gDropped;
unsigned gRefused;

// ---- events to the framework: class IEEE 802.11 (6), subclass 1, the interface's name first ----
void postEvent(uint32_t code, const void *payload = nullptr, size_t length = 0)
{
  char name[16] = "en0";
  struct kev_msg msg = {};
  msg.vendor_code = KEV_VENDOR_APPLE;
  msg.kev_class = 6;
  msg.kev_subclass = 1;
  msg.event_code = code;
  msg.dv[0].data_length = sizeof name;
  msg.dv[0].data_ptr = name;
  msg.dv[1].data_length = (uint32_t) length;
  msg.dv[1].data_ptr = const_cast<void *>(payload);
  const int error = s9_kev_post(&msg);
  if (error) IOLog("s9wifi: net: event %u was not posted (%d)\n", code, error);
}
// The link for configd: the interface's flag and the stack's own link event
void postLink(bool up)
{
  if (!gIf) return;
  ifnet_set_flags(gIf, up ? IFF_RUNNING : 0, IFF_RUNNING);
  struct net_event_data data = {};
  data.if_family = IFNET_FAMILY_ETHERNET;
  strlcpy(data.if_name, "en", sizeof data.if_name);
  struct kev_msg msg = {};
  msg.vendor_code = KEV_VENDOR_APPLE;
  msg.kev_class = KEV_NETWORK_CLASS;
  msg.kev_subclass = KEV_DL_SUBCLASS;
  msg.event_code = up ? KEV_DL_LINK_ON : KEV_DL_LINK_OFF;
  msg.dv[0].data_length = sizeof data;
  msg.dv[0].data_ptr = &data;
  s9_kev_post(&msg);
}
void postLinkUp()
{
  s9wl_status st;
  s9wl_status_get(&st);
  if (st.state != S9WL_UP) return;
  link_event ev = {};
  ev.rssi = st.rssi;
  ev.noise = (uint16_t) -95;
  ev.snr = (uint16_t) (st.rssi && st.rssi > -95 ? st.rssi + 95 : 0);
  postEvent(kEvLinkChanged, &ev, sizeof ev);
}
// The signal moved. Not the link event: wifid takes every one of those for a new connection (m4-ios27-wfake7).
void postSignal()
{
  s9wl_status st;
  s9wl_status_get(&st);
  if (st.state != S9WL_UP || !st.rssi) return;
  static_assert(sizeof(quality_event) <= 600, "on the stack");
  quality_event ev = {};
  ev.has_rssi = ev.has_chains = ev.has_snr = 1;
  ev.rssi = st.rssi;
  ev.chains[0] = ev.chains[1] = (int8_t) st.rssi;
  ev.snr = (int16_t) (st.rssi > -95 ? st.rssi + 95 : 0);
  postEvent(kEvLinkQuality, &ev, sizeof ev);
}
void postLinkDown(bool involuntary, int reason)
{
  postLink(false);
  link_event ev = {};
  ev.down = 1;
  ev.involuntary = involuntary;
  ev.reason = (uint32_t) reason;
  postEvent(kEvLinkChanged, &ev, sizeof ev);
  postEvent(kEvSsidChanged);
  postEvent(kEvBssidChanged);
}
void postAssociation()
{
  assoc_event ev = {};
  s9wl_status st;
  s9wl_status_get(&st);
  memcpy(ev.attempts[0], st.bssid, 6);
  ev.result = (uint32_t) gAssocResult;
  ev.has_result = 1;
  postEvent(kEvAssocDone, &ev, sizeof ev);
}
// iOS leaves the network: told at once, before the chip has finished
void leave()
{
  const bool pending = __atomic_exchange_n(&gJoinPending, false, __ATOMIC_ACQ_REL);
  s9wl_status st;
  s9wl_status_get(&st);
  gAssocResult = kAssocFailed;
  s9wl_disconnect();
  if (st.state >= S9WL_ASSOC) postLinkDown(false, 0);
  if (pending) postAssociation();
}

// ---- what the station tells us, on its thread ----
void onScanDone() { gScanCursor = 0; postEvent(kEvScanDone); }
void onConnectDone(int result)
{
  gAssocResult = result == S9WL_OK ? kAssocOk : result == S9WL_BADKEY ? kAssocBadKey : result == S9WL_TIMEOUT ? kAssocTimeout : kAssocFailed;
  const bool pending = __atomic_exchange_n(&gJoinPending, false, __ATOMIC_ACQ_REL);
  postLink(result == S9WL_OK);
  // The link first, the join's result last: wifid holds a WPA network's link-up back "until 4 way completes" and lets it go when the join is
  // done. The other way round it was held for good, and Settings' row said "Not Connected" (m4-ios27-wfake3).
  if (result == S9WL_OK) {
    postEvent(kEvSsidChanged);
    postEvent(kEvBssidChanged);
    postLinkUp();
  }
  if (pending) postAssociation();
}
void onLinkLost(int reason) { gAssocResult = kAssocFailed; postLinkDown(true, reason); }
void onRx(const uint8_t *frame, size_t len)
{
  mbuf_t m = nullptr;
  if (!gIf || len < 14 || len > 2000) { gDropped++; return; }
  if (mbuf_getpacket(MBUF_DONTWAIT, &m) || !m) { gDropped++; return; }
  // Two bytes ahead of the Ethernet header put the IP header on a 4-byte boundary
  if (mbuf_maxlen(m) < len + 2 || mbuf_setdata(m, static_cast<uint8_t *>(mbuf_datastart(m)) + 2, len)) { mbuf_freem(m); gDropped++; return; }
  uint8_t *data = static_cast<uint8_t *>(mbuf_data(m));
  memcpy(data, frame, len);
  mbuf_pkthdr_setlen(m, len);
  mbuf_pkthdr_setrcvif(m, gIf);
  mbuf_pkthdr_setheader(m, data);
  // The packet filter sees every frame whole: iOS's address configuration reads the router's ARP replies there
  bpf_tap_in(gIf, DLT_EN10MB, m, nullptr, 0);
  mbuf_adj(m, 14);
  gIn++;
  struct ifnet_stat_increment_param stats = {};
  stats.packets_in = 1;
  stats.bytes_in = (uint32_t) len;
  if (ifnet_input(gIf, m, &stats)) gDropped++;
}
const s9wl_events gEvents = {onScanDone, onConnectDone, onLinkLost, postSignal, onRx};

errno_t ifOutput(ifnet_t ifp, mbuf_t m)
{
  uint8_t frame[1600];
  const size_t len = mbuf_pkthdr_len(m);
  if (len >= 14 && len <= sizeof frame && !mbuf_copydata(m, 0, len, frame)) {
    bpf_tap_out(ifp, DLT_EN10MB, m, nullptr, 0);
    // A full ring drains within a millisecond or two; the stack's output thread can wait for that
    bool sent = s9wl_tx(frame, len);
    for (int i = 0; !sent && i < 5; i++) {
      s9wl_status st;
      s9wl_status_get(&st);
      if (st.state != S9WL_UP || !preemption_enabled()) break;
      IOSleep(1);
      sent = s9wl_tx(frame, len);
    }
    if (sent) { gOut++; ifnet_stat_increment_out(ifp, 1, (uint32_t) len, 0); }
    else ifnet_stat_increment_out(ifp, 0, 0, 1);
  }
  mbuf_freem(m);
  return 0;
}

// ---- Apple80211 ----
void fillChannel(channel &c, unsigned number, bool band5)
{
  c.version = 1;
  c.channel = number;
  c.flags = 0x2 | (band5 ? 0x10 : 0x8);   // 20 MHz, the band
}
void fillResult(scan_result &r, const s9wl_bss &b)
{
  bzero(&r, sizeof r);
  r.version = 1;
  fillChannel(r.ch, b.channel, b.band5);
  r.noise_known = 1;
  r.noise = b.noise;
  r.rssi = b.rssi;
  r.snr = b.rssi > b.noise ? (int16_t) (b.rssi - b.noise) : 0;
  r.beacon_interval = b.beacon;
  r.capability = b.caps;
  memcpy(r.bssid, b.bssid, 6);
  r.ssid_length = b.ssid_len;
  memcpy(r.ssid, b.ssid, 32);
  const uint64_t age = s9wl_uptime_us() - b.seen;
  uint64_t now = 0;
  absolutetime_to_nanoseconds(mach_continuous_time(), &now);
  r.age_ms = (uint32_t) (age / 1000);
  r.seen_ns = now > age * 1000 ? now - age * 1000 : 1;
  r.elements_length = b.ie_len;
  memcpy(r.elements, b.ie, b.ie_len);
}
int copyOut(const apple80211req &rq, const void *src, size_t size)
{
  if (!rq.req_len || !rq.req_data) return EINVAL;
  return copyout(src, rq.req_data, rq.req_len < size ? rq.req_len : size);
}
// A get without a buffer takes one value in req_val; one with a buffer gets {version, value}
int answerValue(apple80211req &rq, uint32_t value)
{
  if (!rq.req_len || !rq.req_data) { rq.req_val = (int32_t) value; return 0; }
  const uint32_t w[2] = {1, value};
  return copyOut(rq, w, sizeof w);
}
// The raw bytes, their length in req_len
int answerBytes(apple80211req &rq, const void *src, uint32_t size)
{
  if (!rq.req_data) return EINVAL;
  const uint32_t n = rq.req_len < size ? rq.req_len : size;
  rq.req_len = size;
  return copyout(src, rq.req_data, n);
}
int copyIn(const apple80211req &rq, void *dst, size_t size)
{
  if (!rq.req_data) return EINVAL;
  bzero(dst, size);
  return copyin(rq.req_data, dst, rq.req_len < size ? rq.req_len : size);
}
// The country the strongest access point announces (802.11d's element 7), else "XX"
void country(char cc[3])
{
  cc[0] = cc[1] = 'X';
  cc[2] = 0;
  s9wl_bss *b = static_cast<s9wl_bss *>(IOMallocData(sizeof(s9wl_bss)));
  if (!b) return;
  int best = -200;
  for (unsigned i = 0; s9wl_bss_get(i, b); i++) {
    if (b->rssi <= best) continue;
    for (unsigned o = 0; o + 2 <= b->ie_len && o + 2 + b->ie[o + 1] <= b->ie_len; o += 2u + b->ie[o + 1])
      if (b->ie[o] == 7 && b->ie[o + 1] >= 2 && b->ie[o + 2] >= 'A' && b->ie[o + 2] <= 'Z' && b->ie[o + 3] >= 'A' && b->ie[o + 3] <= 'Z') {
        cc[0] = (char) b->ie[o + 2];
        cc[1] = (char) b->ie[o + 3];
        best = b->rssi;
        break;
      }
  }
  IOFreeData(b, sizeof *b);
}

int associate(const apple80211req &rq)
{
  // Only the layout 24B156 sends is read; the key is wiped from every copy
  struct Secret {
    assoc_request wire;
    uint8_t pmk[32];
    ~Secret() { memset_s(this, sizeof *this, 0, sizeof *this); }
  } s;
  if (rq.req_len != sizeof s.wire) { IOLog("s9wifi: net: join request of %u bytes, not %zu\n", rq.req_len, sizeof s.wire); return EINVAL; }
  if (const int error = copyIn(rq, &s.wire, sizeof s.wire)) return error;
  const assoc_parameters &a = s.wire.network;
  IOLog("s9wifi: net: join request: version %u, auth %x/%x, cipher %u, key %s\n", s.wire.version, s.wire.auth_lower, s.wire.auth_upper,
        a.key_cipher, a.key_length ? "given" : "none");
  if (s.wire.version != 1 || !a.ssid_length || a.ssid_length > 32) return EINVAL;
  const uint8_t *key = nullptr;
  if (a.key_length) {
    // Anything but a PMK or a passphrase is refused, not guessed at
    if (a.key_cipher == kCipherPmk && a.key_length == 32) memcpy(s.pmk, a.key, 32);
    else if (a.key_cipher == kCipherPassphrase && a.key_length >= 8 && a.key_length <= 63) s9wl_derive_pmk(a.key, a.key_length, a.ssid, a.ssid_length, s.pmk);
    else return EINVAL;
    key = s.pmk;
  }
  bool hasBssid = false;
  for (uint8_t byte : a.bssid) hasBssid |= byte != 0;
  s9wl_status st;
  s9wl_status_get(&st);
  if (st.state == S9WL_OFF) return ENETDOWN;
  if (st.state >= S9WL_ASSOC) postLinkDown(false, 0);   // another network
  gAssocResult = kAssocPending;
  __atomic_store_n(&gJoinPending, true, __ATOMIC_RELEASE);
  const int error = s9wl_connect(a.ssid, a.ssid_length, hasBssid ? a.bssid : nullptr, key);
  if (error) { gAssocResult = kAssocFailed; __atomic_store_n(&gJoinPending, false, __ATOMIC_RELEASE); }
  return error;
}

int setRequest(apple80211req &rq)
{
  switch (rq.req_type) {
  case kPower: {
    uint32_t in[6];
    if (copyIn(rq, in, sizeof in)) return EFAULT;
    const bool on = in[2] != 0;
    IOLog("s9wifi: net: power %s\n", on ? "on" : "off");
    if (!on) leave();
    gPower = on;
    s9wl_power(on);
    postEvent(kEvPowerChanged);
    return 0;
  }
  case kScanReq: case kScanReqMultiple: {
    if (!gPower) return ENETDOWN;
    uint8_t in[0x80];
    if (copyIn(rq, in, sizeof in)) return EFAULT;
    uint32_t length = 0, type = 0;
    memcpy(&length, in + 16, 4);
    if (rq.req_type == kScanReq) memcpy(&type, in + 0x34, 4);
    gScanCursor = 0;
    // The scan-done event is owed here too: without it auto-join waited for good once a network was known, and wifid refused every other scan
    // meanwhile ("autojoin is busy", m4-ios27-wfake4)
    if (type == kScanTypeCached && s9wl_scan_held()) return 0;
    const bool named = rq.req_type == kScanReq && length && length <= 32;
    return s9wl_scan(named ? in + 20 : nullptr, named ? length : 0);
  }
  case kAssociate: return gPower ? associate(rq) : ENETDOWN;
  case kDisassociate: case kDeauth: IOLog("s9wifi: net: leave\n"); leave(); return 0;
  case kScanCacheClear: case kLocale: case kCountryCode: case kPowerSave: case kAuthType: case kCipherKey: case kAbortScan:
  case kStateLists: case kStateFlagA: case kStateFlagB:
    return 0;
  // Which events the client wants, a byte and a 256-bit map (Apple80211FilterMonitoringEvent). The few this driver posts are all asked for.
  // It must succeed: wifid gives up the rest of its set-up on an error, its SystemConfiguration store among it, never learns the
  // interface's address, and leaves every network after 60 s as "Not Primary Interface" (m4-ios27-uw12).
  case kEventFilter:
    return 0;
  default: return EOPNOTSUPP;
  }
}

int getRequest(apple80211req &rq)
{
  s9wl_status st;
  s9wl_status_get(&st);
  union Out { uint8_t raw[5120]; uint32_t w[1280]; channels_list chans; scan_result res; };
  struct Scratch {
    Out *out = static_cast<Out *>(IOMallocData(sizeof(Out)));
    s9wl_bss *bss = static_cast<s9wl_bss *>(IOMallocData(sizeof(s9wl_bss)));
    ~Scratch() { if (out) IOFreeData(out, sizeof(Out)); if (bss) IOFreeData(bss, sizeof(s9wl_bss)); }
  } s;
  if (!s.out || !s.bss) return ENOMEM;
  Out &out = *s.out;
  bzero(&out, sizeof out);
  uint32_t *w = out.w;
  const bool linked = st.state >= S9WL_KEYS;
  switch (rq.req_type) {
  case kPower: w[0] = 1; w[1] = 1; w[2] = gPower; return copyOut(rq, w, 24);
  case kState: return answerValue(rq, st.state == S9WL_UP ? 4 : st.state == S9WL_KEYS ? 3 : st.state == S9WL_ASSOC ? 2 : 0);
  case kOpMode: return answerValue(rq, 1);                       // station
  case kAuthType: w[0] = 1; w[1] = 1; w[2] = st.keyed ? 0x10 : 0; return copyOut(rq, w, 16);   // open system; WPA2 personal
  case kPowerSave: return answerValue(rq, 0);
  case kCardCaps: {
    // Bit n in byte n / 8: AES, AES-CCM, power management, short slot and preamble, WPA2, WME, short guard interval, and 46: a scan's end
    // comes as the scan-done event (without it the results are read as soon as the request returns)
    static const uint8_t has[] = {2, 3, 6, 9, 10, 14, 17, 19, 46};
    for (uint8_t b : has) out.raw[b / 8] |= (uint8_t) (1u << (b % 8));
    return answerBytes(rq, out.raw, 12);
  }
  case kPhyMode: w[0] = 1; w[1] = 0x7f; w[2] = st.state == S9WL_UP ? (st.band5 ? 0x80 : 0x10) : 0; return copyOut(rq, w, 12);
  case kSsid: return linked ? answerBytes(rq, st.ssid, st.ssid_len) : ENOENT;
  case kBssid: return st.state == S9WL_UP ? answerBytes(rq, st.bssid, 6) : ENOENT;
  case kChannel:
    if (st.state != S9WL_UP || !st.channel) return ENOENT;
    w[0] = 1;
    fillChannel(*reinterpret_cast<channel *>(w + 1), st.channel, st.band5);
    return copyOut(rq, w, 16);
  case kRssi: case kNoise: {   // version, radios, unit (0: dBm), per chain[4], aggregate, the extension's five
    if (rq.req_type == kRssi && (st.state != S9WL_UP || !st.rssi)) return ENOENT;
    const uint32_t v = (uint32_t) (rq.req_type == kRssi ? (int32_t) st.rssi : -95);
    w[0] = 1; w[1] = 1; w[2] = 0;
    for (int i = 3; i < 13; i++) w[i] = v;
    return copyOut(rq, w, 13 * 4);
  }
  case kRssiBounds: {   // version, min, max, and the least auto-join takes: wifid's own default is +7, which no network reaches
    const int32_t v[4] = {1, -95, -30, -85};
    return copyOut(rq, v, sizeof v);
  }
  case kRate: return answerValue(rq, st.state == S9WL_UP ? st.rate : 0);
  case kTxPower: return answerValue(rq, 15);
  case kDriverVersion: case kHardwareVersion:
    strlcpy(reinterpret_cast<char *>(out.raw), rq.req_type == kDriverVersion ? "s9wifi 7" : "BCM4361", 256);
    return copyOut(rq, out.raw, 256);
  case kCountryCode: { char cc[3]; country(cc); return answerBytes(rq, cc, 3); }
  case kAssociateResult: return answerValue(rq, (uint32_t) gAssocResult);
  case kSupportedChannels: case kHwSupportedChannels: {
    static const uint8_t known[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128,
                                    132, 136, 140, 144, 149, 153, 157, 161, 165};
    unsigned n = 0;
    out.chans.version = 1;
    for (uint8_t c : known) {
      fillChannel(out.chans.list[n], c, c > 14);
      out.chans.list[n++].flags |= c >= 52 && c <= 144 ? 0x100 : 0x80;   // radar channels (scanned passively), or active ones
    }
    out.chans.count = n;
    return copyOut(rq, &out.chans, sizeof out.chans);
  }
  case kScanResult: {
    // Networks this driver can't join stay out of the list: iOS offers them, takes the password and then says "This network requires a
    // password to join" without asking the driver (2026-12-22, met by the user). s9wifiall=1 lists them.
    uint32_t all = 0;
    PE_parse_boot_argn("s9wifiall", &all, sizeof all);
    do {
      if (!s9wl_bss_get(gScanCursor, s.bss)) { gScanCursor = 0; return EIO; }   // after the last one
    } while (!all && !s9wl_can_join(s.bss) && ++gScanCursor);
    gScanCursor++;
    fillResult(out.res, *s.bss);
    if (rq.req_len < sizeof out.res) return EINVAL;
    if (const int error = copyOut(rq, &out.res, __builtin_offsetof(scan_result, uuid))) return error;   // iOS's own UUID stays
    return copyout(&out.res.seen_ns, rq.req_data + __builtin_offsetof(scan_result, seen_ns), sizeof out.res.seen_ns);
  }
  case kCurrentNetwork: {
    if (st.state != S9WL_UP) return ENOENT;
    bool found = false;
    for (unsigned i = 0; !found && s9wl_bss_get(i, s.bss); i++) found = !memcmp(s.bss->bssid, st.bssid, 6);
    if (!found) {                                               // not in the list any more: what the link itself says
      bzero(s.bss, sizeof *s.bss);
      memcpy(s.bss->bssid, st.bssid, 6);
      s.bss->channel = st.channel;
      s.bss->band5 = st.band5;
      s.bss->beacon = 100;
      s.bss->caps = st.keyed ? 0x11 : 0x1;
      s.bss->noise = -95;
      s.bss->seen = s9wl_uptime_us();
    }
    s.bss->ssid_len = st.ssid_len;
    memcpy(s.bss->ssid, st.ssid, 32);
    if (st.rssi) s.bss->rssi = st.rssi;
    fillResult(out.res, *s.bss);
    return copyOut(rq, &out.res, sizeof out.res);
  }
  default: return EOPNOTSUPP;
  }
}

errno_t ifIoctl(ifnet_t, unsigned long cmd, void *data)
{
  switch (cmd) {
  case SIOCGA80211: case SIOCSA80211: {
    apple80211req &rq = *static_cast<apple80211req *>(data);
    const bool set = cmd == SIOCSA80211;
    const uint32_t len = rq.req_len;
    int e;
    if (set && !kauth_cred_issuser(kauth_cred_get())) e = EPERM;   // switching, joining and leaving are wifid's, which runs as root
    else e = set ? setRequest(rq) : getRequest(rq);
    // Each type's first request and each new refusal, so the log shows what iOS asks for that has no answer here
    static uint32_t seen[2][512 / 32];
    const unsigned type = (unsigned) rq.req_type;
    if (type < 512 && !(seen[set][type / 32] & 1u << (type % 32))) {
      seen[set][type / 32] |= 1u << (type % 32);
      IOLog("s9wifi: net: %s %u, %u bytes: %d\n", set ? "set" : "get", type, len, e);
    }
    if (e == EOPNOTSUPP) gRefused++;
    return e;
  }
  case SIOCGIFMEDIA: {
    struct ifmediareq *m = static_cast<struct ifmediareq *>(data);
    s9wl_status st;
    s9wl_status_get(&st);
    m->ifm_current = m->ifm_active = IFM_IEEE80211 | IFM_AUTO;   // how the framework tells a Wi-Fi interface
    m->ifm_mask = 0;
    m->ifm_status = IFM_AVALID | (st.state == S9WL_UP ? IFM_ACTIVE : 0);
    m->ifm_count = 1;
    return 0;
  }
  case SIOCSIFFLAGS: case SIOCSIFMTU: case SIOCADDMULTI: case SIOCDELMULTI: case SIOCSIFADDR: case SIOCSIFMEDIA: return 0;
  default: return EOPNOTSUPP;
  }
}
void ifEvent(ifnet_t, const struct kev_msg *) {}

}  // namespace

// ---- registry entries ----
class IO80211Controller : public IOService {
  OSDeclareDefaultStructors(IO80211Controller)
};
OSDefineMetaClassAndStructors(IO80211Controller, IOService)
class IONetworkInterface : public IOService {
  OSDeclareDefaultStructors(IONetworkInterface)
};
OSDefineMetaClassAndStructors(IONetworkInterface, IOService)
class IO80211Interface : public IONetworkInterface {
  OSDeclareDefaultStructors(IO80211Interface)
public:
  // Without a user client the framework sends its requests as ioctls on en0
  IOReturn newUserClient(task_t, void *, UInt32, OSDictionary *, IOUserClient **) APPLE_KEXT_OVERRIDE { return kIOReturnUnsupported; }
};
OSDefineMetaClassAndStructors(IO80211Interface, IONetworkInterface)

// configd's InterfaceNamer opens this service and only then publishes that IOKit is quiet, which everything that lists interfaces waits
// for (Settings was killed there: m4-ios27-g5a). en0 has its name from the start, so the namer's commands need no work.
class IONetworkStackUserClient : public IOUserClient {
  OSDeclareDefaultStructors(IONetworkStackUserClient)
public:
  IOReturn setProperties(OSObject *) APPLE_KEXT_OVERRIDE { return kIOReturnSuccess; }
  IOReturn clientClose() APPLE_KEXT_OVERRIDE { terminate(); return kIOReturnSuccess; }
};
OSDefineMetaClassAndStructors(IONetworkStackUserClient, IOUserClient)
class IONetworkStack : public IOService {
  OSDeclareDefaultStructors(IONetworkStack)
public:
  IOReturn newUserClient(task_t task, void *security, UInt32 type, OSDictionary *, IOUserClient **handler) APPLE_KEXT_OVERRIDE
  {
    IONetworkStackUserClient *client = OSTypeAlloc(IONetworkStackUserClient);
    if (!client || !client->initWithTask(task, security, type)) { OSSafeReleaseNULL(client); return kIOReturnNoMemory; }
    if (!client->attach(this)) { client->release(); return kIOReturnError; }
    if (!client->start(this)) { client->detach(this); client->release(); return kIOReturnError; }
    IOLog("s9wifi: net: the network stack was opened\n");
    *handler = client;
    return kIOReturnSuccess;
  }
};
OSDefineMetaClassAndStructors(IONetworkStack, IOService)

namespace {

bool publish(IOService *service, IOService *provider, const char *name)
{
  if (!service || !provider || !service->attach(provider)) return false;
  service->setName(name);
  if (!service->start(provider)) { service->detach(provider); return false; }
  service->registerService();
  return true;
}
void setNumber(IOService *service, const char *key, uint32_t value)
{
  if (OSNumber *n = OSNumber::withNumber(value, 32)) { service->setProperty(key, n); n->release(); }
}

}  // namespace

// Before launchd. The network stack service is for every boot. /arm-io/wlan (star2qlte.dts) makes launchd start wifid, and
// /chosen/mac-address-wifi0 gives Settings its Wi-Fi row (MobileGestalt keeps the answer on the Data volume): both only with the station.
extern "C" void s9_wifi_net_early(bool station, const uint8_t mac[6])
{
  IONetworkStack *stack = OSTypeAlloc(IONetworkStack);
  const bool up = stack && stack->init() && publish(stack, IOService::getPlatform(), "IONetworkStack");
  OSSafeReleaseNULL(stack);
  IORegistryEntry *chosen = IORegistryEntry::fromPath("/chosen", gIODTPlane), *wlan = IORegistryEntry::fromPath("/arm-io/wlan", gIODTPlane);
  OSData *address = OSData::withBytes(mac, 6);
  if (station) {
    if (chosen && address) chosen->setProperty("mac-address-wifi0", address);
    if (wlan && address) wlan->setProperty("local-mac-address", address);
  } else if (wlan) wlan->detachAll(gIODTPlane);
  IOLog("s9wifi: net: network stack service %s, wlan node %s%s\n", up ? "up" : "NOT up", wlan ? "there" : "MISSING",
        station ? "" : ", taken out (no station)");
  OSSafeReleaseNULL(address);
  OSSafeReleaseNULL(chosen);
  OSSafeReleaseNULL(wlan);
}

extern "C" void s9_wifi_net_counts(uint32_t *in, uint32_t *out, uint32_t *dropped) { *in = gIn; *out = gOut; *dropped = gDropped; }

extern "C" void s9_wifi_net_start(const uint8_t mac[6])
{
  if (gIf) return;
  memcpy(gMac, mac, 6);
  static const uint8_t broadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
  struct ifnet_init_eparams p = {};
  p.ver = IFNET_INIT_CURRENT_VERSION;
  p.len = sizeof p;
  // Without NX_NOAUTO the stack puts a compatibility nexus in front of a Wi-Fi "en" interface
  p.flags = IFNET_INIT_LEGACY | IFNET_INIT_NX_NOAUTO;
  p.name = "en";
  p.unit = 0;
  p.family = IFNET_FAMILY_ETHERNET;
  p.subfamily = IFNET_SUBFAMILY_WIFI;
  p.type = IFT_ETHER;
  p.output = ifOutput;
  p.demux = ether_demux;
  p.add_proto = ether_add_proto;
  p.del_proto = ether_del_proto;
  p.check_multi = ether_check_multi;
  p.framer_extended = ether_frameout_extended;
  p.ioctl = ifIoctl;
  p.event = ifEvent;
  p.broadcast_addr = broadcast;
  p.broadcast_len = 6;
  ifnet_t ifp = nullptr;
  errno_t e = ifnet_allocate_extended(&p, &ifp);
  if (e || !ifp) { IOLog("s9wifi: net: no interface (%d)\n", e); return; }
  ifnet_set_mtu(ifp, 1500);
  ifnet_set_flags(ifp, IFF_BROADCAST | IFF_SIMPLEX | IFF_MULTICAST, 0xffff);
  ifnet_set_baudrate(ifp, 433000000ULL);
  ifnet_set_hdrlen(ifp, 14);
  ifnet_set_addrlen(ifp, 6);
  if ((e = ifnet_attach(ifp, nullptr))) { IOLog("s9wifi: net: en0 was not attached (%d)\n", e); ifnet_release(ifp); return; }
  const errno_t address = ifnet_set_lladdr(ifp, mac, 6);
  // DHCP goes through the packet filter while en0 has no address
  const errno_t filter = bpf_attach(ifp, DLT_EN10MB, 14, nullptr, nullptr);
  gIf = ifp;
  ifnet_set_flags(ifp, IFF_UP, IFF_UP);
  s9wl_set_events(&gEvents);

  IO80211Controller *controller = OSTypeAlloc(IO80211Controller);
  IO80211Interface *wlan = OSTypeAlloc(IO80211Interface);
  bool there = false;
  if (controller && wlan && controller->init() && wlan->init()) {
    if (OSData *d = OSData::withBytes(mac, 6)) { controller->setProperty("IOMACAddress", d); d->release(); }
    controller->setProperty("IOBuiltin", true);
    wlan->setProperty("IOInterfaceName", "en0");
    wlan->setProperty("BSD Name", "en0");
    wlan->setProperty("IOInterfaceNamePrefix", "en");
    setNumber(wlan, "IOInterfaceType", IFT_ETHER);
    setNumber(wlan, "IOInterfaceUnit", 0);
    wlan->setProperty("IOBuiltin", true);
    wlan->setProperty("IOPrimaryInterface", true);
    wlan->setProperty("IO80211InterfaceRole", "Infrastructure");
    there = publish(controller, IOService::getPlatform(), "S9WLANController") && publish(wlan, controller, "S9WLAN");
  }
  OSSafeReleaseNULL(controller);
  OSSafeReleaseNULL(wlan);
  IOLog("s9wifi: net: en0 attached (address %d, packet filter %d), registry entries %s\n", address, filter, there ? "up" : "NOT up");
}
