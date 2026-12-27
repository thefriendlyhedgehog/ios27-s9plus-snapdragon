import os, sys, zipfile, plistlib
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../UniXNU/scripts'))
from unixnu.ipsw import RangeFile
url, out = sys.argv[1], sys.argv[2]
z = zipfile.ZipFile(RangeFile(url, block=256 << 10))
with open(out + '/listing.txt', 'w') as f:
    for i in sorted(z.infolist(), key=lambda i: -i.compress_size):
        f.write(f'{i.compress_size:>14} {i.file_size:>14} {i.compress_type} {i.filename}\n')
open(out + '/BuildManifest.plist', 'wb').write(z.read('BuildManifest.plist'))
print(len(z.infolist()), 'members')
