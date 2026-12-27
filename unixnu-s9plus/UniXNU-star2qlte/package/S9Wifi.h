// SPDX-License-Identifier: BSD-2-Clause-Patent
// The BCM4361 station (Sdm845Wifi.cpp, s9wifi=7) as iOS's side of it (Sdm845WifiNet.cpp) sees it. Every request is queued for the
// station's own thread and returns at once; the callbacks run on that thread.
#ifndef S9_WIFI_H
#define S9_WIFI_H
#include <stdint.h>
#include <stddef.h>

enum { S9WL_OFF, S9WL_IDLE, S9WL_ASSOC, S9WL_KEYS, S9WL_UP };             // station state
enum { S9WL_OK, S9WL_FAILED, S9WL_TIMEOUT, S9WL_BADKEY };                 // a join's result
enum { S9WL_MAX_BSS = 96, S9WL_MAX_IE = 1024 };

struct s9wl_status {
  unsigned state;
  uint8_t ssid_len, ssid[32], bssid[6];
  uint8_t channel;      // the control channel, 0 if not known
  bool band5, keyed;
  int16_t rssi;         // dBm, 0 if not known
  uint32_t rate;        // Mbit/s
};
struct s9wl_bss {
  uint8_t bssid[6], ssid_len, ssid[32];
  uint8_t channel;
  bool band5;
  int16_t rssi, noise;
  uint16_t beacon, caps, ie_len;
  uint64_t seen;        // microseconds of uptime
  uint8_t ie[S9WL_MAX_IE];
};
struct s9wl_events {
  void (*scan_done)(void);
  void (*connect_done)(int result);
  void (*link_lost)(int reason);
  void (*link_update)(void);
  void (*rx)(const uint8_t *frame, size_t length);
};

// Sdm845Wifi.cpp
extern "C" void s9wl_set_events(const s9wl_events *events);
extern "C" void s9wl_status_get(s9wl_status *status);
extern "C" unsigned s9wl_bss_count(void);
extern "C" bool s9wl_bss_get(unsigned index, s9wl_bss *bss);
extern "C" bool s9wl_can_join(const s9wl_bss *bss);                       // false: WPA3 only, WPA1, WEP or TKIP
extern "C" bool s9wl_scan_held(void);                                      // the list as it is, told by scan_done; false: nothing in it
extern "C" int s9wl_scan(const uint8_t *ssid, unsigned length);            // null for every network
extern "C" int s9wl_connect(const uint8_t *ssid, unsigned length, const uint8_t *bssid, const uint8_t *pmk);   // no pmk: open
extern "C" void s9wl_derive_pmk(const uint8_t *passphrase, unsigned passLength, const uint8_t *ssid, unsigned length, uint8_t pmk[32]);
extern "C" void s9wl_disconnect(void);
extern "C" void s9wl_power(bool on);
extern "C" bool s9wl_tx(const uint8_t *frame, size_t length);              // one Ethernet frame, from any thread
extern "C" uint64_t s9wl_uptime_us(void);

// Sdm845WifiNet.cpp
extern "C" void s9_wifi_net_early(bool station, const uint8_t mac[6]);     // before launchd: what iOS looks for at boot
extern "C" void s9_wifi_net_start(const uint8_t mac[6]);                   // the radio is up: en0 and its registry entries
extern "C" void s9_wifi_net_counts(uint32_t *in, uint32_t *out, uint32_t *dropped);
#endif
