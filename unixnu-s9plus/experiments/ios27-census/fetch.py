import sys, zipfile, os, shutil
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../UniXNU/scripts'))
from unixnu.ipsw import RangeFile
url, out = sys.argv[1], sys.argv[2]
z = zipfile.ZipFile(RangeFile(url))
for name in sys.argv[3:]:
    dest = os.path.join(out, name.replace('/', '__'))
    i = z.getinfo(name)
    if os.path.exists(dest) and os.path.getsize(dest) == i.file_size:
        print('have', name); continue
    with z.open(name) as src, open(dest + '.part', 'wb') as dst:
        shutil.copyfileobj(src, dst, 8 << 20)
    os.rename(dest + '.part', dest); print('got', name, i.file_size, flush=True)
