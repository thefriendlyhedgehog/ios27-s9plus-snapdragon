#!/usr/bin/env python3
# Writes a .logarchive's Info.plist from its timesync files, so macOS's `log show --archive` opens a copied /private/var/db/diagnostics.
import glob, plistlib, struct, sys, uuid
a = sys.argv[1]
boots = []
for f in sorted(glob.glob(a + '/timesync/*.timesync')):
    d = open(f, 'rb').read()
    i = 0
    while i + 4 <= len(d):
        if struct.unpack_from('<H', d, i)[0] == 0xbbb0:
            size = struct.unpack_from('<H', d, i + 2)[0]
            boots.append([uuid.UUID(bytes=d[i + 8:i + 24]), struct.unpack_from('<q', d, i + 32)[0], []])
            i += size
        elif d[i:i + 2] == b'Ts':
            boots[-1][2].append(struct.unpack_from('<Qq', d, i + 8))
            i += 32
        else:
            break
def ref(b, ticks, wall):
    return {'ContinuousTime': ticks, 'UUID': str(b[0]).upper(), 'WallTime': wall}
first, last = boots[0], boots[-1]
ticks, wall = last[2][-1] if last[2] else (0, last[1])
day = 24 * 3600
old = {'OldestTimeRef': ref(first, 0, first[1])}
plistlib.dump({'OSArchiveVersion': 5, 'OSLoggingSupportProject': 'libtrace', 'OSLoggingSupportVersion': '1800',
               'ArchiveIdentifier': str(uuid.uuid4()).upper(), 'EndTimeRef': ref(last, ticks + day * 24000000, wall + day * 10**9),
               'PersistMetadata': old, 'SpecialMetadata': dict(old, TTL={}), 'SignpostMetadata': old, 'LiveMetadata': old,
               'HighVolumeMetadata': old}, open(a + '/Info.plist', 'wb'))
