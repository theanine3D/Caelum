"""caelum_update.py - the launcher's self-updater (pso_ep3_updater_plan.md).

    python caelum_update.py check    --dir <install> [--api URL]
    python caelum_update.py download --dir <install> [--api URL]
    python caelum_update.py apply    --dir <install> --wait-pid N [--relaunch]

check     asks the GitHub API for the newest release (GET <api>, default the Caelum repository's releases/latest) and
          compares its tag with the installed version (builder/release.json "version"); only a newer version (by its
          major.minor.patch numbers) is offered, never an older one, and download refuses one too. Also tidies what an earlier
          update left in <install>/update and reports its result. Prints:
            @last ok <version> | @last failed <text>      (once, after an update)
            @current <version>
            @update none <reason> | @update available <tag> <asset name> <bytes>
            @error check <text>
download  fetches the release's zip for this platform into <install>/update/download.zip (size and the API's sha256
          digest checked), unpacks it into <install>/update/new (paths checked, the release must hold the launcher and
          builder/release.json with the same version) and prepares <install>/update/runner (a copy of this script and,
          on Windows, of the private Python, so apply never runs from files it replaces). Prints @step download n total,
          @step extract n total, @error <stage> <text>, @done <version>.
apply     waits for the launcher (--wait-pid) to exit, then moves every top-level item of update/new into the install
          folder, the replaced ones into update/old; caelum.ini is merged (the player's settings stay, the
          [builder] command comes from the release). Any failure moves everything back. Writes update/result.txt and
          update/update.log, and with --relaunch starts the launcher again (which rebuilds the game when the release
          id changed, usually a relink of seconds).

Assets: a .zip whose name contains "windows-x64" (or the older "winx64") on Windows; on Linux a .tar.xz (or the older
.zip) whose name contains "linux", preferring the one that names this machine's architecture (x86_64 / amd64 / x64 or
arm64 / aarch64; a Linux archive that names no architecture counts as x86_64) and a .tar.xz over a .zip. Only https URLs on github.com / *.githubusercontent.com (or loopback, for tests) are fetched. Nothing about the
player is sent: a plain GET with a generic User-Agent.
"""
import stat
import hashlib, json, os, platform, shutil, ssl, subprocess, sys, time, urllib.error, urllib.parse, urllib.request
import tarfile, zipfile
from pathlib import Path

API = 'https://api.github.com/repos/theanine3d/caelum/releases/latest'
UA = 'Caelum-updater'
WIN = os.name == 'nt'
LAUNCHER = 'Caelum.exe' if WIN else 'Caelum'
KEEP_FILES = ('update',)            # never part of a release: the updater's own folder


def arg(name, default=None):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


def out(*fields):
    print('@' + ' '.join(str(f) for f in fields), flush=True)


def allowed(url):
    u = urllib.parse.urlparse(url)
    host = (u.hostname or '').lower()
    if host in ('127.0.0.1', 'localhost', '::1'):
        return u.scheme in ('http', 'https')
    return u.scheme == 'https' and (host == 'github.com' or host.endswith('.github.com') or
                                    host.endswith('.githubusercontent.com'))


class Guard(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not allowed(newurl):
            raise urllib.error.URLError('redirect to a host the updater does not trust: ' + newurl)
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def opener():
    return urllib.request.build_opener(urllib.request.HTTPSHandler(context=ssl.create_default_context()), Guard())


def get(url, accept):
    if not allowed(url):
        raise urllib.error.URLError('not a GitHub address: ' + url)
    req = urllib.request.Request(url, headers={'User-Agent': UA, 'Accept': accept})
    return opener().open(req, timeout=20)


def installed_version(d):
    try:
        return json.loads((d / 'builder' / 'release.json').read_text(encoding='utf-8')).get('version', 'dev')
    except (OSError, ValueError):
        return 'dev'


def version_key(v):
    """(major, minor, patch) of a release tag or version such as v1.0.2 / 1.0.2; None when it is not one"""
    import re
    m = re.fullmatch(r'v?(\d+)\.(\d+)\.(\d+)', (v or '').strip())
    return tuple(int(x) for x in m.groups()) if m else None


def is_newer(tag, cur):
    """whether release tag is newer than the installed version. Only a newer release is offered: a build ahead of the
    published release (a test build, a release not uploaded yet) must not be "updated" back to the older one. Tags
    that are not plain versions fall back to "different means newer"."""
    t, c = version_key(tag), version_key(cur)
    if t is None or c is None:
        return bool(tag) and tag != cur
    return t > c


def arch_tokens():
    m = platform.machine().lower()
    x86 = ('x86_64', 'amd64', 'x64')
    arm = ('arm64', 'aarch64')
    return (arm, x86) if m in arm else (x86, arm)


def is_tar(name):
    return name.lower().endswith('.tar.xz')


def pick_asset(assets):
    """the release's archive for this machine (release names: caelum-<v>-windows-x64.zip, caelum-<v>-linux-x86_64.tar.xz,
    caelum-<v>-linux-arm64.tar.xz; releases before RecompLauncher support: -winx64.zip and -linux-<arch>.zip)"""
    def low(a):
        return a.get('name', '').lower()
    if WIN:
        zips = [a for a in assets if low(a).endswith('.zip')]
        return next((a for a in zips if 'windows-x64' in low(a) or 'winx64' in low(a)), None)
    linux = [a for a in assets if 'linux' in low(a) and (low(a).endswith('.zip') or is_tar(low(a)))]
    linux.sort(key=lambda a: 0 if is_tar(low(a)) else 1)
    mine, other = arch_tokens()
    named = [a for a in linux if any(t in low(a) for t in mine)]
    if named:
        return named[0]
    if mine[0] == 'x86_64':        # an unmarked Linux archive is the x86_64 one
        return next((a for a in linux if not any(t in low(a) for t in other)), None)
    return None


def latest(api):
    """(release dict) or raises; a 404 (no release published yet) gives None"""
    try:
        with get(api, 'application/vnd.github+json') as r:
            return json.loads(r.read().decode('utf-8'))
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None
        raise


def tidy(d):
    """remove what an earlier update left (fixed names inside <install>/update only) and report its result"""
    u = d / 'update'
    if not u.is_dir():
        return
    res = u / 'result.txt'
    if res.exists():
        t = res.read_text(encoding='utf-8', errors='replace').strip()
        out('last', t)
        res.unlink()
    for name in ('old', 'new', 'runner'):
        p = u / name
        if p.is_dir() and p.parent == u:
            shutil.rmtree(p, ignore_errors=True)
    for name in ('download.zip', 'download.zip.part', 'download.tar.xz', 'download.tar.xz.part'):
        p = u / name
        if p.is_file():
            try:
                p.unlink()
            except OSError:
                pass


def check(d, api):
    tidy(d)
    cur = installed_version(d)
    out('current', cur)
    if cur == 'dev':
        out('update', 'none', 'development build')
        return 0
    try:
        rel = latest(api)
    except Exception as e:                       # offline, rate limit, ...: the launcher just shows nothing
        out('error', 'check', str(e).replace('\n', ' ')[:200])
        return 0
    if not rel:
        out('update', 'none', 'no release published')
        return 0
    tag = rel.get('tag_name', '')
    a = pick_asset(rel.get('assets', []))
    if not tag or tag == cur:
        out('update', 'none', 'up to date')
    elif not is_newer(tag, cur):
        out('update', 'none', 'installed version is newer than ' + tag)
    elif not a:
        out('update', 'none', 'no download for this platform in ' + tag)
    else:
        out('update', 'available', tag, a['name'], a.get('size', 0))
    return 0


def fail(stage, text):
    out('error', stage, text.replace('\n', ' ')[:300])
    return 2


def safe_members(z):
    """the zip's file names, refusing absolute paths and '..'; strips one common top folder"""
    names = [i for i in z.infolist() if not i.is_dir()]
    for i in names:
        p = Path(i.filename.replace('\\', '/'))
        if p.is_absolute() or '..' in p.parts or ':' in i.filename:
            raise ValueError('unsafe path in the zip: ' + i.filename)
    tops = {i.filename.replace('\\', '/').split('/')[0] for i in names}
    strip = ''
    if len(tops) == 1 and not any(i.filename == LAUNCHER for i in names):
        strip = tops.pop() + '/'
    return names, strip


def extract_tar(path, new):
    """A Linux release tarball into new/: one common top folder stripped, update/ left out. tarfile's 'data' filter
    refuses absolute paths, '..', links that point out of the release and device files, and keeps the file modes."""
    with tarfile.open(path, 'r:xz') as t:
        members = t.getmembers()
        tops = {m.name.split('/')[0] for m in members if m.name not in ('', '.')}
        strip = ''
        if len(tops) == 1 and not any(m.name == LAUNCHER and m.isfile() for m in members):
            strip = tops.pop() + '/'
        keep = []
        for m in members:
            if not m.name.startswith(strip) or m.name == strip.rstrip('/'):
                continue
            m.name = m.name[len(strip):]
            if not m.name or m.name.split('/')[0] in KEEP_FILES:
                continue
            keep.append(m)
        new.mkdir(parents=True, exist_ok=True)
        for k, m in enumerate(keep):
            t.extract(m, new, filter='data')
            if k % 20 == 0:
                out('step', 'extract', k, len(keep))
        out('step', 'extract', len(keep), len(keep))


def download(d, api):
    u = d / 'update'
    tidy(d)
    u.mkdir(exist_ok=True)
    try:
        rel = latest(api)
    except Exception as e:
        return fail('download', 'cannot reach GitHub: ' + str(e))
    if not rel:
        return fail('download', 'no release published')
    tag, a = rel.get('tag_name', ''), pick_asset(rel.get('assets', []))
    cur = installed_version(d)
    if cur != 'dev' and not is_newer(tag, cur):
        return fail('download', f'the installed version {cur} is not older than the release {tag}')
    if not a:
        return fail('download', 'the release has no download for this platform')
    size = int(a.get('size', 0))
    free = shutil.disk_usage(d).free
    if size and free < size * 4 + 300_000_000:
        return fail('download', f'not enough free space ({free // 1_000_000} MB free, about '
                                f'{(size * 4 + 300_000_000) // 1_000_000} MB needed)')
    want = (a.get('digest') or '')
    want = want[7:].lower() if want.lower().startswith('sha256:') else ''
    ext = '.tar.xz' if is_tar(a.get('name', '')) else '.zip'
    part, zpath = u / ('download' + ext + '.part'), u / ('download' + ext)
    h, n = hashlib.sha256(), 0
    try:
        with get(a['browser_download_url'], 'application/octet-stream') as r, part.open('wb') as f:
            total = int(r.headers.get('Content-Length') or size or 0)
            last = 0
            while True:
                blk = r.read(1 << 20)
                if not blk:
                    break
                f.write(blk)
                h.update(blk)
                n += len(blk)
                if time.monotonic() - last > 0.25:
                    out('step', 'download', n, total)
                    last = time.monotonic()
            out('step', 'download', n, total)
    except Exception as e:
        return fail('download', 'download failed: ' + str(e))
    if size and n != size:
        return fail('download', f'download incomplete ({n} of {size} bytes)')
    if want and h.hexdigest() != want:
        part.unlink()
        return fail('download', 'the download is damaged (sha256 does not match the release)')
    os.replace(part, zpath)
    new = u / 'new'
    if ext == '.tar.xz':
        try:
            extract_tar(zpath, new)
        except Exception as e:
            return fail('extract', 'the download cannot be unpacked: ' + str(e))
    else:
        try:
            with zipfile.ZipFile(zpath) as z:
                names, strip = safe_members(z)
                for k, i in enumerate(names):
                    rel_name = i.filename.replace('\\', '/')[len(strip):]
                    if not rel_name or rel_name.split('/')[0] in KEEP_FILES:
                        continue
                    dst = new / rel_name
                    dst.parent.mkdir(parents=True, exist_ok=True)
                    if not WIN and stat.S_ISLNK(i.external_attr >> 16):
                        # Linux release: a folder symlink of the builder's toolchain (sysroot lib64 -> lib); only a
                        # relative target that stays inside the release is accepted
                        target = z.read(i).decode('utf-8')
                        inside = os.path.normpath(os.path.join(os.path.dirname(rel_name), target))
                        if os.path.isabs(target) or inside == '..' or inside.startswith('../'):
                            raise ValueError('unsafe symlink in the zip: ' + i.filename + ' -> ' + target)
                        os.symlink(target, dst)
                        continue
                    with z.open(i) as src, dst.open('wb') as f:
                        shutil.copyfileobj(src, f, 1 << 20)
                    mode = (i.external_attr >> 16) & 0o777
                    if mode and not WIN:
                        os.chmod(dst, mode)
                    if k % 20 == 0:
                        out('step', 'extract', k, len(names))
                out('step', 'extract', len(names), len(names))
        except Exception as e:
            return fail('extract', 'the download cannot be unpacked: ' + str(e))
    if not (new / LAUNCHER).is_file():
        return fail('extract', 'the download holds no ' + LAUNCHER)
    ver = installed_version(new)
    if ver != tag:
        return fail('extract', f'the download says version {ver}, the release is {tag}')
    zpath.unlink()
    # the runner: apply must not run from files it replaces
    run = u / 'runner'
    run.mkdir()
    shutil.copy2(Path(__file__), run / 'caelum_update.py')
    if WIN:
        shutil.copytree(Path(sys.executable).parent, run / 'python')
    else:   # Linux: the whole private Python (<python>/bin/python3 + lib/), as launcher_boot.c expects it
        shutil.copytree(Path(sys.executable).resolve().parents[1], run / 'python', symlinks=True)
    out('done', tag)
    return 0


def merge_ini(user, release):
    """the player's ini with the release's [builder] section put in its place"""
    def sections(text):
        cur, res = '', {}
        for line in text.splitlines():
            s = line.strip()
            if s.startswith('[') and s.endswith(']'):
                cur = s[1:-1].strip().lower()
            res.setdefault(cur, []).append(line)
        return res
    def key(line):
        return line.split('=', 1)[0].strip().lower() if '=' in line and not line.lstrip().startswith((';', '#')) else None
    u, r = sections(user), sections(release)
    if 'builder' not in r:
        return user
    lines = []
    for name, body in u.items():
        if name != 'builder':
            lines += body
    while lines and not lines[-1].strip():
        lines.pop()
    if lines:
        lines.append('')
    rel_keys = {key(x) for x in r['builder']} - {None}
    lines += [x for x in r['builder'] if x.strip()]
    lines += [x for x in u.get('builder', []) if key(x) and key(x) not in rel_keys]   # e.g. rebuild=1 stays
    return '\r\n'.join(lines) + '\r\n'


def wait_pid(pid, timeout):
    t = time.monotonic()
    if WIN:
        import ctypes
        k = ctypes.windll.kernel32
        h = k.OpenProcess(0x00100000, False, pid)             # SYNCHRONIZE
        if not h:
            return True                                       # already gone
        r = k.WaitForSingleObject(h, int(timeout * 1000))
        k.CloseHandle(h)
        return r == 0
    while time.monotonic() - t < timeout:
        try:
            os.kill(pid, 0)
        except OSError:
            return True
        time.sleep(0.2)
    return False


def retry(fn, *a):
    for k in range(20):                                       # a virus scanner may hold a file for a moment
        try:
            return fn(*a)
        except PermissionError:
            if k == 19:
                raise
            time.sleep(0.5)


def apply(d, pid, relaunch):
    u = d / 'update'
    new, old = u / 'new', u / 'old'
    logf = (u / 'update.log').open('a', encoding='utf-8')

    def log(*t):
        logf.write(time.strftime('%Y-%m-%d %H:%M:%S ') + ' '.join(str(x) for x in t) + '\n')
        logf.flush()
    result = 'failed nothing to install'
    moved = []
    try:
        if pid and not wait_pid(pid, 60):
            raise RuntimeError('the launcher did not close')
        if not (new / LAUNCHER).is_file():
            raise RuntimeError('no unpacked release in update/new')
        ver = installed_version(new)
        # an install from before 2026-11-29 keeps its settings in pso_recomp.ini: merged the same way, and the old
        # file goes to update/old with the replaced files
        cur_ini = d / 'caelum.ini' if (d / 'caelum.ini').is_file() else d / 'pso_recomp.ini'
        if cur_ini.is_file() and (new / 'caelum.ini').is_file():
            merged = merge_ini(cur_ini.read_bytes().decode('utf-8', 'replace'),
                               (new / 'caelum.ini').read_bytes().decode('utf-8', 'replace'))
            (new / 'caelum.ini').write_bytes(merged.encode('utf-8'))
        if old.exists():
            shutil.rmtree(old)
        old.mkdir()
        if (d / 'pso_recomp.ini').is_file() and (new / 'caelum.ini').is_file():
            retry(os.replace, d / 'pso_recomp.ini', old / 'pso_recomp.ini')
            moved.append(('pso_recomp.ini', True))   # a failed update moves it back
            log('moved the old pso_recomp.ini to update/old (merged into caelum.ini)')
        for item in sorted(new.iterdir()):
            if item.name in KEEP_FILES:
                continue
            dst = d / item.name
            had = dst.exists()
            if had:
                retry(os.replace, dst, old / item.name)
            moved.append((item.name, had))
            retry(os.replace, item, dst)
            log('installed', item.name)
        result = 'ok ' + ver
        log('update to', ver, 'done')
    except Exception as e:
        log('FAILED:', e, '- moving everything back')
        for name, had in reversed(moved):
            try:
                if (d / name).exists():
                    retry(os.replace, d / name, new / name)
                if had:
                    retry(os.replace, old / name, d / name)
            except Exception as e2:
                log('rollback of', name, 'failed:', e2)
        result = 'failed ' + str(e).replace('\n', ' ')[:200]
    (u / 'result.txt').write_text(result + '\n', encoding='utf-8')
    log('result:', result)
    logf.close()
    if relaunch and (d / LAUNCHER).is_file():
        flags = 0x00000008 if WIN else 0                       # DETACHED_PROCESS
        subprocess.Popen([str(d / LAUNCHER)], cwd=str(d), creationflags=flags, close_fds=True,
                         stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return 0 if result.startswith('ok') else 3


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ('check', 'download', 'apply') or '--dir' not in sys.argv:
        print(__doc__)
        return 1
    d = Path(arg('--dir')).resolve()
    if not (d / LAUNCHER).is_file() and sys.argv[1] != 'apply':
        out('error', sys.argv[1], 'not a Caelum folder: ' + str(d))
        return 1
    api = arg('--api', API)
    if sys.argv[1] == 'check':
        return check(d, api)
    if sys.argv[1] == 'download':
        return download(d, api)
    return apply(d, int(arg('--wait-pid', '0')), '--relaunch' in sys.argv)


if __name__ == '__main__':
    sys.exit(main())
