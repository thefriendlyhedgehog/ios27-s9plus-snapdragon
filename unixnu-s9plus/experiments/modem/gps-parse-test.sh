#!/bin/bash
# gpsParse (Sdm845Slpi.cpp) on the Mac, fed made-up position reports, and the struct's layout against s9gps.m's.
set -euo pipefail
cd "$(dirname "$0")/../../UniXNU-star2qlte/package"; T=$(mktemp -d)
{ cat <<'P'
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
static uint16_t le16(const uint8_t *p) {return (uint16_t)(p[0] | p[1] << 8);}
static uint32_t le32(const uint8_t *p) {return le16(p) | uint32_t(le16(p + 2)) << 16;}
static uint64_t le64(const uint8_t *p) {return le32(p) | uint64_t(le32(p + 4)) << 32;}
P
  sed -n '/^uint32_t qmiTlvAt(/,/^}/p' Sdm845Slpi.cpp
  sed -n '/s9gps-parse-begin/,/s9gps-parse-end/p' Sdm845Slpi.cpp
  echo 'namespace tool {'; sed -n '/^struct S9Gps {/,/^};/p' s9tools/s9gps.m; echo '}'
  cat <<'P'
struct Msg {
    std::vector<uint8_t> b = {4, 0, 0, 0x24, 0, 0, 0};
    template <class T> Msg &tlv(uint8_t type, T v) {
        b.push_back(type); b.push_back(sizeof v); b.push_back(0);
        uint8_t raw[sizeof v]; memcpy(raw, &v, sizeof v); b.insert(b.end(), raw, raw + sizeof v);
        return *this;
    }
};
static Msg base(uint32_t status = 0, double lat = -12.5, double lon = 130.25, float unc = 7.5f) {
    Msg m; return m.tlv<uint32_t>(1, status).tlv<uint8_t>(2, 1).tlv(0x10, lat).tlv(0x11, lon).tlv(0x12, unc).tlv(0x13, 3.f);
}
static bool ok(const Msg &m, S9Gps *g) {return gpsParse(m.b.data(), (uint32_t)m.b.size(), g);}
int main() {
    static_assert(sizeof(S9Gps) == sizeof(tool::S9Gps));
#define SAME(f) static_assert(__builtin_offsetof(S9Gps, f) == __builtin_offsetof(tool::S9Gps, f))
    SAME(fixes); SAME(ns); SAME(lat); SAME(lon); SAME(utcMs); SAME(horUnc); SAME(alt); SAME(vertUnc); SAME(speed); SAME(speedUnc);
    SAME(heading); SAME(headingUnc); SAME(have); SAME(reports); SAME(lastStatus); SAME(searched); SAME(heard);
    S9Gps g = {}; tool::S9Gps t;
    assert(ok(base().tlv(0x1a, 60.f).tlv(0x1b, 31.f).tlv(0x1c, 4.f).tlv(0x18, 1.5f).tlv(0x20, 270.f).tlv<uint64_t>(0x25, 1790000000000ull), &g));
    memcpy(&t, &g, sizeof t);
    assert(t.lat == -12.5 && t.lon == 130.25 && t.horUnc == 7.5f && t.alt == 31.f && t.vertUnc == 4.f && t.speed == 1.5f && t.heading == 270.f);
    assert(t.utcMs == 1790000000000ull && t.have == (1 | 2 | 8 | 32));
    assert(ok(base(1), &g) && g.have == 0);                                   // in progress, with nothing optional
    for (uint32_t s = 2; s < 9; s++) assert(!ok(base(s), &g));                // failures and timeouts
    assert(ok(base(0, 90, -180), &g) && ok(base(0, 0, 0), &g));
    assert(!ok(base(0, 90.0001, 0), &g) && !ok(base(0, 0, -180.0001), &g) && !ok(base(0, NAN, 0), &g) && !ok(base(0, 0, INFINITY), &g));
    assert(!ok(base(0, 1, 1, 0.f), &g) && !ok(base(0, 1, 1, NAN), &g) && !ok(base(0, 1, 1, -1.f), &g));
    Msg timeout; timeout.tlv<uint32_t>(1, 3); assert(!ok(timeout, &g));       // what the phone has sent so far
    Msg noUnc; noUnc.tlv<uint32_t>(1, 1).tlv(0x10, 1.0).tlv(0x11, 1.0); assert(!ok(noUnc, &g));
    Msg full = base(); for (size_t n = 0; n < full.b.size(); n++) gpsParse(std::vector<uint8_t>(full.b.begin(), full.b.begin() + n).data(), (uint32_t)n, &g);
    puts("gpsParse: all checks pass");
}
P
} > "$T/t.cpp"
xcrun clang++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined -o "$T/t" "$T/t.cpp" && "$T/t"
