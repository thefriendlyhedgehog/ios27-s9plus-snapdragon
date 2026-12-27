#!/usr/bin/env python3
"""Build the debug shell's tree for iPadOS 17.7.11 on this board (HANDOFF "The debug loop"), and the owner trust bundle that admits it.

    python3 scripts/build-devroot-ios.py OWNER_TRUST_IN OUT_DIR

OUT_DIR/root is what goes on the Data volume as /private/var/s9dev (data-put.sh OUT_DIR/root s9dev):
  bin/bash, bin/sh (bash 5.3), bin/coreutils and its symlinks (coreutils 9.11, one binary), bin/dropbearkey, bin/scp,
  sbin/dropbear (dropbear 2026.94), grep 3.12, sed 4.9, findutils 4.10.0 (find, xargs), tar 1.35, bin/s9devd (package/s9devd-ios.c, the launcher), etc/authorized_keys, etc/profile.
All arm64 (not arm64e: the A630's CPUs have no pointer authentication), for iOS 17, built from source with Xcode's iPhoneOS SDK
following jprx/darwin-vm's sysroot/ios_compile.sh (MIT). Every Mach-O is signed ad hoc with 4K pages (the board's kernel validates
4K code pages) and the entitlements below, and OUT_DIR/owner-trust.bundle is OWNER_TRUST_IN (out/absentd/owner-trust.bundle, so
absentd stays admitted) plus one module with all their CDHashes. The kernel (s9-exec-dev.patch, exec-waive=/private/var/s9dev/)
waives Sandbox's exec refusal and launch constraints under that prefix; the trust cache is still what lets each image run.

dropbear is patched for this system: root's shell in /etc/passwd is /bin/sh, which iOS doesn't have, so every login gets
/private/var/s9dev/bin/bash; and files put on the Data volume from the Mac are owned by uid 501, so the authorized_keys ownership
check is off. It runs on 127.0.0.1:22 only, keys only (-s); the Mac reaches it through usbmux (dev-ssh.sh).
The Mac's key is OUT_DIR/ssh/id_ed25519 (made once; out/ is git-ignored).
"""
import hashlib
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tarfile
import urllib.request
from pathlib import Path

if len(sys.argv) != 3:
    sys.exit(__doc__)
trust_in, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
board = Path(__file__).resolve().parents[1]
project = next(d for d in board.parents if (d / 'UniXNU').is_dir())
PREFIX = '/private/var/s9dev'
SOURCES = {
    'bash-5.3': ('https://ftp.gnu.org/gnu/bash/bash-5.3.tar.gz',
                 '0d5cd86965f869a26cf64f4b71be7b96f90a3ba8b3d74e27e8e9d9d5550f31ba'),
    'coreutils-9.11': ('https://ftp.gnu.org/gnu/coreutils/coreutils-9.11.tar.xz',
                       '394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3'),
    'dropbear-2026.94': ('https://matt.ucc.asn.au/dropbear/releases/dropbear-2026.94.tar.bz2',
                         'e098034a843699200c8c977a991fff73159735bf795d5f72ef672c41a6b1ae81'),
    'grep-3.12': ('https://ftp.gnu.org/gnu/grep/grep-3.12.tar.xz', '2649b27c0e90e632eadcd757be06c6e9a4f48d941de51e7c0f83ff76408a07b9'),
    'sed-4.9': ('https://ftp.gnu.org/gnu/sed/sed-4.9.tar.xz', '6e226b732e1cd739464ad6862bd1a1aba42d7982922da7a53519631d24975181'),
    'findutils-4.10.0': ('https://ftp.gnu.org/gnu/findutils/findutils-4.10.0.tar.xz',
                         '1387e0b67ff247d2abde998f90dfbf70c1491391a59ddfecb8ae698789f0a4f5'),
    'tar-1.35': ('https://ftp.gnu.org/gnu/tar/tar-1.35.tar.xz', '4d62ff37342ec7aed748535323930c7cf94acf71c3591882b26a7ea50f3edc16'),
}
ENTITLEMENTS = {
    # m5-usb3j: a binary on the Data volume outside an app container needs it (as absentd and adrenoprobed have)
    'com.apple.private.security.no-container': True,
    'com.apple.private.security.no-sandbox': True,
}
dl, src, stage = out / 'dl', out / 'src', out / 'root'
jobs = str(max(1, os.cpu_count() - 2))
sdk = subprocess.check_output(['xcrun', '--sdk', 'iphoneos', '--show-sdk-path'], text=True).strip()
cc = subprocess.check_output(['xcrun', '--sdk', 'iphoneos', '--find', 'clang'], text=True).strip()
mac_sdk = subprocess.check_output(['xcrun', '--sdk', 'macosx', '--show-sdk-path'], text=True).strip()
cflags = f'-isysroot {sdk} -target arm64-apple-ios17.0 -Os'
host = 'aarch64-apple-darwin'
env = dict(os.environ, CC=cc, CFLAGS=cflags, LDFLAGS=f'-isysroot {sdk} -target arm64-apple-ios17.0')


def sh(cmd, cwd, **kw):
    print('+', ' '.join(map(str, cmd)), flush=True)
    subprocess.run(cmd, cwd=cwd, env=kw.get('env', env), check=True)


def fetch(name):
    url, want = SOURCES[name]
    dl.mkdir(parents=True, exist_ok=True)
    archive = dl / url.rsplit('/', 1)[1]
    if not archive.exists():
        # a generic agent: matt.ucc.asn.au (dropbear) answers Python's default User-Agent with 403
        request = urllib.request.Request(url, headers={'User-Agent': 'curl/8.7.1'})
        with urllib.request.urlopen(request) as r, open(archive, 'wb') as f:
            shutil.copyfileobj(r, f)
    got = hashlib.sha256(archive.read_bytes()).hexdigest()
    if got != want:
        sys.exit(f'{archive}: sha256 {got}, expected {want}')
    tree = src / name
    if not tree.exists():
        src.mkdir(parents=True, exist_ok=True)
        with tarfile.open(archive) as t:
            t.extractall(src, filter='tar')
    return tree


def replace(path, old, new):
    text = path.read_text()
    if new in text:
        return
    if old not in text:
        sys.exit(f'{path}: no {old!r}')
    path.write_text(text.replace(old, new))


def build_coreutils():
    tree = fetch('coreutils-9.11')
    if not (tree / 'src/coreutils').exists():
        sh(['./configure', f'--host={host}', f'--prefix={PREFIX}', '--disable-nls', '--enable-single-binary=symlinks',
            '--without-libgmp', '--without-openssl', '--without-selinux', '--disable-libcap', '--disable-acl', '--disable-xattr',
            'ac_cv_func_clock_settime=no', 'gl_cv_have_unlimited_file_name_length=no'], tree)
        sh(['make', f'-j{jobs}'], tree)
    sh(['make', f'DESTDIR={stage.parent / "install"}', 'install-exec'], tree)


def build_bash():
    tree = fetch('bash-5.3')
    # A login shell reads this profile (iOS has no /etc/profile)
    replace(tree / 'pathnames.h.in', '#define SYS_PROFILE "/etc/profile"', f'#define SYS_PROFILE "{PREFIX}/etc/profile"')
    if not (tree / 'bash').exists():
        sh(['./configure', f'--host={host}', f'--prefix={PREFIX}', '--disable-nls', '--without-bash-malloc',
            'bash_cv_sys_siglist=yes', 'bash_cv_type_clock_t=yes', 'ac_cv_type_uintmax_t=yes', 'ac_cv_type_intmax_t=yes',
            'ac_cv_sizeof_intmax_t=yes', 'bash_cv_type_sigset_t=yes', 'bash_cv_type_socklen_t=yes', 'ac_cv_func_getentropy=no',
            'bash_cv_termcap_lib=gnutermcap'], tree, env=dict(env, CFLAGS_FOR_BUILD=f'-isysroot {mac_sdk}'))
        sh(['make', f'-j{jobs}'], tree)
    sh(['make', f'DESTDIR={stage.parent / "install"}', 'install'], tree)


def build_gnu(name, built, *extra):
    """grep, sed, findutils, tar: plain autoconf packages"""
    tree = fetch(name)
    # gnulib's stackvma.c (c-stack) includes macOS's <libc.h> and <nlist.h>, which the iPhoneOS SDK lacks; it needs neither
    stub = out / 'stub-include'
    stub.mkdir(exist_ok=True)
    for h in ('libc.h', 'nlist.h'):
        (stub / h).write_text('/* empty: build-devroot-ios.py */\n#include <unistd.h>\n')
    genv = dict(env, CFLAGS=f'{cflags} -I{stub}')
    if not (tree / built).exists():
        sh(['./configure', f'--host={host}', f'--prefix={PREFIX}', '--disable-nls', '--without-selinux', '--disable-acl',
            'ac_cv_func_clock_settime=no', 'gl_cv_have_unlimited_file_name_length=no', 'ac_cv_type_uid_t=yes', 'ac_cv_type_getgroups=gid_t', 'ac_cv_func_getgroups_works=yes', *extra], tree, env=genv)
        sh(['make', f'-j{jobs}'], tree, env=genv)
    sh(['make', f'DESTDIR={stage.parent / "install"}', 'install-exec'], tree, env=genv)


def build_dropbear():
    tree = fetch('dropbear-2026.94')
    opts = tree / 'src/default_options.h'
    replace(opts, '#define DROPBEAR_SVR_LOCALSTREAMFWD 1', '#define DROPBEAR_SVR_LOCALSTREAMFWD 0')
    replace(opts, '#define DROPBEAR_SVR_DROP_PRIVS DROPBEAR_SVR_MULTIUSER', '#define DROPBEAR_SVR_DROP_PRIVS 0')
    path = f'{PREFIX}/bin:{PREFIX}/sbin:/usr/bin:/bin:/usr/sbin:/sbin:/usr/libexec'
    replace(opts, '#define DEFAULT_PATH "/usr/bin:/bin"', f'#define DEFAULT_PATH "{path}"')
    # root's sessions get DEFAULT_ROOT_PATH (dev2: "bash: command not found" from ssh 'bash -s')
    replace(opts, '#define DEFAULT_ROOT_PATH "/usr/sbin:/usr/bin:/sbin:/bin"', f'#define DEFAULT_ROOT_PATH "{path}"')
    replace(opts, '#define DROPBEAR_PATH_SSH_PROGRAM "/usr/bin/dbclient"', f'#define DROPBEAR_PATH_SSH_PROGRAM "{PREFIX}/bin/dbclient"')
    # Every login gets our bash: root's /bin/sh doesn't exist on iOS, and it isn't in an /etc/shells (there is none)
    replace(tree / 'src/common-session.c', '	ses.authstate.pw_shell = m_strdup(pw->pw_shell);',
            f'	ses.authstate.pw_shell = m_strdup("{PREFIX}/bin/bash"); /* S9+: iOS has no /bin/sh */')
    replace(tree / 'src/svr-auth.c', '	setusershell();\n	while ((listshell',
            '	goto goodshell; /* S9+: the shell is ours (common-session.c) */\n	setusershell();\n	while ((listshell')
    # Files put on #32 from the Mac belong to uid 501 (hdiutil -owners off), so authorized_keys can't be root's
    replace(tree / 'src/svr-authpubkey.c', '	TRACE(("enter checkpubkeyperms"))',
            '	TRACE(("enter checkpubkeyperms"))\n	m_free(path); return DROPBEAR_SUCCESS; /* S9+: uid 501 owns #32\'s files */')
    if not (tree / 'dropbear').exists():
        sh(['./configure', f'--host={host}', f'--prefix={PREFIX}', '--disable-zlib', '--disable-lastlog', '--disable-utmp',
            '--disable-utmpx', '--disable-wtmp', '--disable-wtmpx', '--disable-pututline', '--disable-pututxline',
            'ac_cv_type_uid_t=yes'], tree)
        sh(['make', f'-j{jobs}', 'PROGRAMS=dropbear dropbearkey scp'], tree)
    sh(['make', f'DESTDIR={stage.parent / "install"}', 'PROGRAMS=dropbear dropbearkey scp', 'install'], tree)


shutil.rmtree(out / 'install', ignore_errors=True)
shutil.rmtree(stage, ignore_errors=True)
build_coreutils()
build_bash()
build_dropbear()
build_gnu('grep-3.12', 'src/grep', '--disable-perl-regexp')
build_gnu('sed-4.9', 'sed/sed')
build_gnu('findutils-4.10.0', 'find/find')
build_gnu('tar-1.35', 'src/tar', '--without-xattrs', 'LIBS=-liconv')
# make install put everything under install/private/var/s9dev; that is the tree
shutil.move(out / 'install' / PREFIX.lstrip('/'), stage)
shutil.rmtree(out / 'install')
# bash's loadable builtins and coreutils' libstdbuf are dylibs nothing here needs
for junk in ('share', 'include', 'lib', 'libexec', 'bin/bashbug', 'bin/stdbuf'):
    p = stage / junk
    shutil.rmtree(p, ignore_errors=True) if p.is_dir() else p.unlink(missing_ok=True)
(stage / 'bin/sh').unlink(missing_ok=True)
(stage / 'bin/sh').symlink_to('bash')
subprocess.run([cc, '-isysroot', sdk, '-target', 'arm64-apple-ios17.0', '-Os', '-Wall', '-Wextra', '-Werror',
                '-o', stage / 'bin/s9devd', board / 'package/s9devd-ios.c'], check=True)
(stage / 'etc').mkdir(exist_ok=True)
(stage / 'log').mkdir(exist_ok=True)
(stage / 'run').mkdir(exist_ok=True)
(stage / 'etc/profile').write_text(f'''# S9+ debug shell (build-devroot-ios.py)
export PATH={PREFIX}/bin:{PREFIX}/sbin:/usr/bin:/bin:/usr/sbin:/sbin:/usr/libexec
export HOME=${{HOME:-/var/root}}
case $TERM in ""|unknown) TERM=vt100 ;; esac
export TERM
PS1='\\u@s9-ios:\\w\\$ '
alias ls='ls --color=auto' ll='ls -la --color=auto'
''')
ssh_dir = out / 'ssh'
ssh_dir.mkdir(exist_ok=True)
if not (ssh_dir / 'id_ed25519').exists():
    subprocess.run(['ssh-keygen', '-q', '-t', 'ed25519', '-N', '', '-C', 's9-ios-debug', '-f', ssh_dir / 'id_ed25519'], check=True)
(stage / 'etc/authorized_keys').write_text((ssh_dir / 'id_ed25519.pub').read_text())
os.chmod(stage / 'etc/authorized_keys', 0o644)

entitlements = out / 'entitlements.plist'
entitlements.write_bytes(plistlib.dumps(ENTITLEMENTS))
hashes, files = {}, {}
for path in sorted(stage.rglob('*')):
    if path.is_symlink() or not path.is_file():
        continue
    if not path.read_bytes()[:4] in (b'\xcf\xfa\xed\xfe', b'\xca\xfe\xba\xbe'):
        continue
    rel = str(path.relative_to(stage))
    subprocess.run(['codesign', '--force', '--sign', '-', '--pagesize', '4096', '--identifier', f'org.unixnu.s9dev.{path.name}',
                    '--entitlements', entitlements, path], check=True, capture_output=True)
    detail = subprocess.run(['codesign', '--display', '--verbose=4', path], check=True, capture_output=True, text=True).stderr
    match = re.search(r'^CDHash=([0-9a-f]{40})$', detail, re.M)
    archs = subprocess.run(['lipo', '-archs', path], check=True, capture_output=True, text=True).stdout.strip()
    if archs != 'arm64':
        sys.exit(f'{rel}: {archs}, not arm64')
    hashes[rel] = match[1]
    files[rel] = hashlib.sha256(path.read_bytes()).hexdigest()
subprocess.run([sys.executable, project / 'UniXNU/scripts/trust-append-module.py', trust_in, out / 'owner-trust.bundle',
                *sorted(set(hashes.values()))], check=True)
(out / 'report.json').write_text(json.dumps({'trust_in': str(trust_in), 'cdhashes': hashes, 'sha256': files}, indent=2) + '\n')
print(f'{stage}: {len(hashes)} Mach-O files signed; {out / "owner-trust.bundle"}')
