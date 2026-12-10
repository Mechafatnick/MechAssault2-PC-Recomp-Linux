"""Native Linux: the installer builds and installs the native Linux game (docs/linux-native.md).

On Windows, and under Wine or Proton (where Python reports win32), nothing here is used: NATIVE is False and install.py
is exactly the Windows installer. When the installer runs on Linux itself, install.py calls adapt() once, which returns
the Installer to use: the same engine and the same steps from the disc to the game, with the Windows parts swapped for
their Linux counterparts:

  check     the build programs and libraries (one install command for what is missing), then the libraries the game is
            built with, each fetched at a pinned commit and built once per user (data/linux-deps.json):
              DXVK native (SDL3 window system)  Direct3D 11 on Vulkan    ~/.cache/MechAssault2/deps/dxvk-<version>
              Wine's libs/vkd3d                 the HLSL compiler        ~/.cache/MechAssault2/deps/wine-vkd3d-<commit>
              capstone 5.0.7 (PyPI)             the toolkit's disassembler ~/.cache/MechAssault2/deps/python/...
  build     CMake + Ninja with the system's C/C++ compiler (GCC or Clang); FFmpeg and SDL3 are the system's
  install   MechAssault2 (the game), lib/ (DXVK, found through the game's $ORIGIN/lib), the licences, documents and defaults;
            MA2ScenarioEditor when the kit has the editor's source (editor/CMakeLists.txt; DirectXMath fetched for it);
            menu entries and a desktop icon (.desktop) instead of Windows shortcuts

The analysis, translation, generated code, PC fixes, PC menus and settings are the Windows installer's own code, run as
they are. The toolkit writes the generated code in text mode, which is CRLF on Windows: the patch set's checks are of
those bytes, so the Linux run writes the same CRLF text before the patches are applied (patch()).

Not yet on native Linux (said in the log, and the install goes on without them): the enhanced textures and videos, the
shaders built ahead of time, self-update and the problem-report helper. The window is gui.py, as on Windows.

Maintainers: MA2_DXVK_DIR=<prefix> and MA2_WINE_DIR=<checkout> use your own builds; MA2_DEPS_DIR=<folder> moves the cache.
"""
import ctypes.util, hashlib, json, os, re, shutil, subprocess, sys, time
from pathlib import Path

NATIVE = sys.platform.startswith('linux')
HERE = Path(__file__).resolve().parent
DEPS = json.loads((HERE / 'data' / 'linux-deps.json').read_text(encoding='utf-8'))
GAME_BIN = 'MechAssault2'                    # the game in the install folder ("MechAssault 2.exe" on Windows)
EDITOR_BIN = 'MA2ScenarioEditor'             # the Scenario Editor ("MA2 Scenario Editor.exe"; the game looks for this name)
BUILT_BIN = 'mechassault2_recomp'            # what the build makes (build/mechassault2_recomp)
DESKTOP_ID = 'mechassault2-expanded'         # <id>.desktop in the applications menu and on the desktop
ICON = 'mechassault2-expanded.png'           # beside the game: the 256 px picture inside data/app.ico
EDITOR_ICON = 'ma2-scenario-editor.png'      # the editor's (editor/res/ma2se.ico)
GB = 1024 ** 3


# ---------------------------------------------------------------------------------------------------- folders
def _xdg(var, fallback):
    v = os.environ.get(var, '')
    return Path(v) if v.startswith('/') else Path.home() / fallback


def data_dir():
    """~/.local/share/MechAssault2: the game's settings, saves and logs (its %LOCALAPPDATA%\\MechAssault2) and installer.json."""
    return _xdg('XDG_DATA_HOME', '.local/share') / 'MechAssault2'


def cache_dir():
    """~/.cache/MechAssault2/deps: the libraries built for the game, shared by every install of this user."""
    v = os.environ.get('MA2_DEPS_DIR', '')
    return Path(v) if v else _xdg('XDG_CACHE_HOME', '.cache') / 'MechAssault2' / 'deps'


def user_dir(key, fallback):
    """A folder from ~/.config/user-dirs.dirs (XDG_DESKTOP_DIR="$HOME/Desktop"), else ~/<fallback>."""
    try:
        for line in (_xdg('XDG_CONFIG_HOME', '.config') / 'user-dirs.dirs').read_text(encoding='utf-8').splitlines():
            m = re.match(r'\s*%s="(.*)"\s*$' % key, line)
            if m: return Path(m.group(1).replace('$HOME', str(Path.home())))
    except OSError:
        pass
    return Path.home() / fallback


def default_install_folder(keep_old=True):
    return str(Path.home() / 'Games' / 'MechAssault 2 Expanded')


# ---------------------------------------------------------------------------------------------------- this PC
def memory_info():
    """(total, available) bytes from /proc/meminfo."""
    try:
        info = dict(re.findall(r'(?m)^(\w+):\s+(\d+) kB', Path('/proc/meminfo').read_text()))
        return int(info['MemTotal']) * 1024, int(info.get('MemAvailable', info['MemFree'])) * 1024
    except (OSError, KeyError, ValueError):
        return 16 * GB, 8 * GB


def volume_fs(path):
    """The file system holding `path` ('ext4', 'btrfs', 'FAT32' for vfat, ...), from /proc/self/mounts; '' if unknown."""
    try:
        p = Path(path).resolve()
        while not p.exists(): p = p.parent
        best, fs = '', ''
        for line in Path('/proc/self/mounts').read_text().splitlines():
            parts = line.split()
            if len(parts) < 3: continue
            mnt = parts[1].replace('\\040', ' ')
            if (str(p) == mnt or str(p).startswith(mnt.rstrip('/') + '/')) and len(mnt) >= len(best):
                best, fs = mnt, parts[2]
        return {'vfat': 'FAT32', 'msdos': 'FAT'}.get(fs, fs)
    except OSError:
        return ''


def os_release():
    try:
        return dict(re.findall(r'(?m)^(\w+)="?([^"\n]*)"?$', Path('/etc/os-release').read_text(encoding='utf-8')))
    except OSError:
        return {}


def family():
    """'debian', 'fedora' or 'arch' (the package names to suggest), else ''."""
    r = os_release()
    ids = (r.get('ID', '') + ' ' + r.get('ID_LIKE', '')).lower().split()
    for fam, names in (('debian', ('debian', 'ubuntu')), ('fedora', ('fedora', 'rhel', 'centos')), ('arch', ('arch', 'manjaro'))):
        if any(n in ids for n in names): return fam
    return ''


def describe():
    """'Ubuntu 26.04 LTS, Linux 6.17.0-…' for the log."""
    r = os_release()
    return '%s, Linux %s' % (r.get('PRETTY_NAME') or r.get('NAME') or 'Linux', os.uname().release)


def home_redact(text):
    """The home folder as ~ (a pasted log carries no user name)."""
    h = str(Path.home()).rstrip('/')
    return text.replace(h + '/', '~/').replace(h, '~') if len(h) > 1 else text


# ---------------------------------------------------------------------------------------------------- requirements
def _program(spec):
    return next((shutil.which(n) for n in spec.split('|') if shutil.which(n)), None)


def _pkgconfig(module, minimum):
    if not shutil.which('pkg-config'): return False
    args = ['pkg-config', '--exists', module + (' >= ' + minimum if minimum else '')]
    return subprocess.run(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0


def missing_requirements():
    """The requirements that are not on this PC, as keys of linux-deps.json's package tables."""
    miss = [k for k, spec in DEPS['programs'].items() if not _program(spec)]
    miss += [m for m, v in DEPS['pkgconfig'].items() if not _pkgconfig(m, v)]
    if not ctypes.util.find_library('vulkan'): miss.append('vulkan')
    return miss


def requirements_text(miss):
    fam = family()
    names = DEPS['packages'].get(fam, {})
    pkgs = []
    for k in miss:
        p = names.get(k, k)
        if p not in pkgs: pkgs.append(p)
    what = ', '.join(miss)
    if fam:
        return ('The game is built on this PC, and these are missing: %s. Install them with:\n  %s %s\nthen run the installer again.'
                % (what, DEPS['packages']['install'][fam], ' '.join(pkgs)))
    return ('The game is built on this PC, and these are missing: %s. Install them with your distribution\'s package manager (the '
            'development packages for the libraries), then run the installer again.' % what)


def tool_line(exe):
    try:
        out = subprocess.run([exe, '--version'], capture_output=True, text=True, timeout=30).stdout
        return out.strip().splitlines()[0] if out.strip() else '?'
    except (OSError, subprocess.SubprocessError):
        return '?'


# ---------------------------------------------------------------------------------------------------- the libraries
class DepsError(Exception):
    pass


def _git_head(d):
    try:
        return subprocess.run(['git', '-C', str(d), 'rev-parse', 'HEAD'], capture_output=True, text=True).stdout.strip()
    except OSError:
        return ''


def _stamp_ok(path, want):
    try:
        return json.loads(Path(path).read_text(encoding='utf-8')) == want
    except (OSError, ValueError):
        return False


def _write_stamp(path, data):
    Path(path).write_text(json.dumps(data, indent=1), encoding='utf-8')


def _fresh(path):
    path = Path(path)
    if path.is_symlink() or path.is_file(): path.unlink()
    elif path.exists(): shutil.rmtree(path)
    return path


def ensure_dxvk(run, log):
    """DXVK native (d3d11 + dxgi, SDL3 window system) at the pinned commit: its install prefix (include/dxvk, lib/)."""
    own = os.environ.get('MA2_DXVK_DIR', '')
    if own:
        log('  DXVK: %s (MA2_DXVK_DIR)' % own)
        return Path(own)
    spec = DEPS['dxvk']
    prefix = cache_dir() / ('dxvk-' + spec['version'])
    want = {'commit': spec['commit'], 'meson': spec['meson']}
    if _stamp_ok(prefix / 'ma2-dxvk.json', want) and list((prefix / 'lib').glob('libdxvk_d3d11.so.*')):
        log('  DXVK %s: %s' % (spec['version'], home_redact(str(prefix))))
        return prefix
    log('  DXVK %s is built for this PC once (a few minutes)' % spec['version'])
    work = cache_dir() / 'work'
    work.mkdir(parents=True, exist_ok=True)
    src, build = _fresh(work / 'dxvk-src'), _fresh(work / 'dxvk-build')
    run(['git', 'clone', '--quiet', '--depth', '1', '--branch', spec['version'], '--recurse-submodules', '--shallow-submodules',
         spec['url'], src], title='fetch DXVK %s' % spec['version'])
    head = _git_head(src)
    if head != spec['commit']:
        raise DepsError('DXVK %s is commit %s, not the expected %s.' % (spec['version'], head or '?', spec['commit']))
    _fresh(prefix)
    run(['meson', 'setup', build, src, '--prefix', prefix] + spec['meson'], title='configure DXVK')
    run(['ninja', '-C', build, 'install'], title='build DXVK', quiet=r'^(\[\d+/\d+\] |Installing |Installing subdir )')
    lic = prefix / 'share' / 'licenses'
    lic.mkdir(parents=True, exist_ok=True)
    if (src / 'LICENSE').is_file(): shutil.copy2(src / 'LICENSE', lic / 'DXVK-LICENSE.txt')
    _write_stamp(prefix / 'ma2-dxvk.json', want)
    shutil.rmtree(src, ignore_errors=True); shutil.rmtree(build, ignore_errors=True)
    return prefix


def ensure_wine(run, log):
    """libs/vkd3d and include/wine of Wine at the pinned commit (a sparse checkout): the folder MA2_WINE_DIR names."""
    own = os.environ.get('MA2_WINE_DIR', '')
    if own:
        log('  vkd3d-shader: %s (MA2_WINE_DIR)' % own)
        return Path(own)
    spec = DEPS['wine']
    d = cache_dir() / ('wine-vkd3d-' + spec['commit'][:12])
    want = {'commit': spec['commit'], 'paths': spec['paths']}
    if _stamp_ok(d / 'ma2-wine.json', want) and (d / 'libs/vkd3d/libs/vkd3d-shader/hlsl.y').is_file():
        log('  vkd3d-shader (%s): %s' % (spec['version'], home_redact(str(d))))
        return d
    tmp = _fresh(d.with_name(d.name + '.part'))
    tmp.mkdir(parents=True)
    g = ['git', '-C', tmp]
    run(['git', 'init', '--quiet', tmp], title='fetch vkd3d-shader (%s, two folders of Wine)' % spec['version'])
    run(g + ['remote', 'add', 'origin', spec['url']])
    run(g + ['sparse-checkout', 'set'] + spec['paths'])
    run(g + ['fetch', '--quiet', '--depth', '1', '--filter=blob:none', 'origin', spec['commit']])
    run(g + ['checkout', '--quiet', 'FETCH_HEAD'])
    head = _git_head(tmp)
    if head != spec['commit']:
        raise DepsError('Wine was fetched at commit %s, not the expected %s.' % (head or '?', spec['commit']))
    shutil.rmtree(tmp / '.git', ignore_errors=True)
    _write_stamp(tmp / 'ma2-wine.json', want)
    _fresh(d)
    tmp.rename(d)
    return d


def ensure_directxmath(run, log):
    """DirectXMath's headers at the pinned commit (the Scenario Editor): the folder holding DirectXMath.h."""
    spec = DEPS['directxmath']
    d = cache_dir() / ('directxmath-' + spec['version'])
    want = {'commit': spec['commit']}
    if _stamp_ok(d / 'ma2-directxmath.json', want) and (d / 'Inc' / 'DirectXMath.h').is_file():
        return d / 'Inc'
    tmp = _fresh(d.with_name(d.name + '.part'))
    run(['git', 'clone', '--quiet', '--depth', '1', '--branch', spec['version'], spec['url'], tmp],
        title='fetch DirectXMath %s' % spec['version'])
    head = _git_head(tmp)
    if head != spec['commit']:
        raise DepsError('DirectXMath %s is commit %s, not the expected %s.' % (spec['version'], head or '?', spec['commit']))
    shutil.rmtree(tmp / '.git', ignore_errors=True)
    _write_stamp(tmp / 'ma2-directxmath.json', want)
    _fresh(d)
    tmp.rename(d)
    return d / 'Inc'


def _capstone_ok(site):
    env = dict(os.environ, PYTHONPATH=str(site))
    r = subprocess.run([sys.executable, '-c', 'import capstone,sys; sys.stdout.write(capstone.__version__)'],
                       capture_output=True, text=True, env=env)
    return r.returncode == 0 and r.stdout.strip() == DEPS['capstone']['version']


def ensure_capstone(run, log):
    """capstone (the toolkit's disassembler) at the Windows installer's version, in a folder of its own put on PYTHONPATH."""
    spec = DEPS['capstone']
    site = cache_dir() / 'python' / ('capstone-' + spec['version'])
    if (site / 'capstone').is_dir() and _capstone_ok(site):
        log('  capstone %s: %s' % (spec['version'], home_redact(str(site))))
        return site
    tmp = _fresh(site.with_name(site.name + '.part'))
    pip = None
    if subprocess.run([sys.executable, '-m', 'pip', '--version'], capture_output=True).returncode == 0:
        pip = [sys.executable, '-m', 'pip']
    else:
        venv = cache_dir() / 'python' / 'venv'
        if not (venv / 'bin' / 'python').is_file():
            r = subprocess.run([sys.executable, '-m', 'venv', str(_fresh(venv))], capture_output=True, text=True)
            if r.returncode != 0:
                fam = family()
                pkg = DEPS['packages'].get(fam, {}).get('venv', 'python3-venv')
                raise DepsError('Python cannot make the small environment the disassembler is installed into. Install %s (%s), '
                                'then run the installer again.' % (pkg, DEPS['packages']['install'].get(fam, 'your package manager')))
        pip = [venv / 'bin' / 'python', '-m', 'pip']
    run(pip + ['install', '--disable-pip-version-check', '--no-input', '--quiet', '--target', tmp, spec['pip']],
        title='fetch capstone %s' % spec['version'])
    if not _capstone_ok(tmp):
        raise DepsError('capstone %s did not install correctly.' % spec['version'])
    _fresh(site)
    tmp.rename(site)
    return site


# ---------------------------------------------------------------------------------------------------- line endings
def crlf(gen, log=lambda s: None):
    """The generated code as the Windows toolkit writes it: every text file's lines end in CRLF. Files already in CRLF are left.
    Returns the number of files changed."""
    n = 0
    for p in sorted(Path(gen).rglob('*')):
        if not p.is_file() or p.suffix.lower() not in ('.c', '.h', '.cpp', '.inc', '.txt'): continue
        data = p.read_bytes()
        if b'\n' not in data: continue
        new = data.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
        if new != data:
            tmp = p.with_name(p.name + '.tmp'); tmp.write_bytes(new); tmp.replace(p); n += 1
    log('  line endings: %d generated file(s) written with CRLF, as on Windows' % n)
    return n


# ---------------------------------------------------------------------------------------------------- one installer per folder
class FolderGuard:
    """One installer at a time per install folder (install.FolderGuard's job): an flock on a file named after the folder."""
    def __init__(self, dest):
        self.dest, self.fd = dest, None

    def acquire(self):
        import fcntl
        try:
            d = data_dir() / 'locks'; d.mkdir(parents=True, exist_ok=True)
            key = hashlib.sha1(os.path.abspath(str(self.dest)).encode('utf-8', 'surrogatepass')).hexdigest()[:24]
            fd = os.open(str(d / (key + '.lock')), os.O_RDWR | os.O_CREAT, 0o644)
        except OSError:
            return True                                  # (no lock at all counts as free, as on Windows)
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            os.close(fd); return False
        self.fd = fd
        return True

    def release(self):
        fd, self.fd = self.fd, None
        if fd is not None:
            try: os.close(fd)
            except OSError: pass

    def __enter__(self):
        if not self.acquire(): raise RuntimeError('busy')
        return self

    def __exit__(self, *exc):
        self.release()


# ---------------------------------------------------------------------------------------------------- the installer
def icon_png(ico):
    """The largest PNG picture inside a .ico (Vista-style icons hold PNGs), or None."""
    try:
        data = Path(ico).read_bytes()
        count = int.from_bytes(data[4:6], 'little')
        best = None
        for i in range(count):
            e = data[6 + 16 * i: 22 + 16 * i]
            w = e[0] or 256
            size, off = int.from_bytes(e[8:12], 'little'), int.from_bytes(e[12:16], 'little')
            blob = data[off:off + size]
            if blob.startswith(b'\x89PNG') and (best is None or w > best[0]): best = (w, blob)
        return best[1] if best else None
    except (OSError, IndexError):
        return None


def desktop_entry(name, exe, folder, icon, comment):
    q = lambda s: '"%s"' % str(s).replace('\\', '\\\\').replace('"', '\\"').replace('`', '\\`').replace('$', '\\$')
    return '\n'.join(['[Desktop Entry]', 'Type=Application', 'Version=1.0', 'Name=%s' % name, 'Comment=%s' % comment,
                      'Exec=%s' % q(exe), 'Path=%s' % folder, 'Icon=%s' % icon, 'Terminal=false', 'Categories=Game;ActionGame;',
                      'StartupNotify=true', ''])


def adapt(m):
    """Make install.py (module `m`) the native Linux installer: Linux answers for the precheck questions, and the Installer
    subclass below. Returns the class install.py then uses as its Installer."""
    import precheck
    precheck.local_dir = data_dir
    precheck.memory_info = memory_info
    precheck.installed_memory = lambda: None
    precheck.volume_fs = volume_fs
    precheck.long_paths_enabled = lambda: True
    precheck.ensure_temp = lambda log=lambda s: None, fallback=None: os.environ.get('TMPDIR') or '/tmp'
    precheck.INSTALL_FILES = (GAME_BIN,) + tuple(p for p in precheck.INSTALL_FILES if not p.lower().endswith('.exe'))
    precheck.default_install_folder = default_install_folder
    _redact = precheck.redact
    precheck.redact = lambda text: _redact(home_redact(text))
    m.FolderGuard = FolderGuard
    m.GAME_EXE = GAME_BIN
    _manifest_files = m.manifest_files

    def manifest_files(dest):
        dest = Path(dest)
        out = _manifest_files(dest)
        out += [n for n in (GAME_BIN, EDITOR_BIN, ICON, EDITOR_ICON) if (dest / n).is_file()]
        if (dest / 'lib').is_dir(): out += sorted(p.relative_to(dest).as_posix() for p in (dest / 'lib').rglob('*') if p.is_file())
        return out
    m.manifest_files = manifest_files

    def known_folder(which):
        return user_dir('XDG_DESKTOP_DIR', 'Desktop') if which == 'desktop' else _xdg('XDG_DATA_HOME', '.local/share') / 'applications'
    m.known_folder = known_folder

    Stop, KIT = m.Stop, m.KIT

    class NativeInstaller(m.Installer):
        """install.Installer on Linux: see the module's notes. Steps, resume, updates and rollback are the base class's."""
        NOT_YET = ('The enhanced textures and videos are not made on native Linux yet: the game is installed without them '
                   '(the Windows installer under Proton makes them).')

        def __init__(self, *a, **kw):
            super().__init__(*a, **kw)
            self.keep_build = False                     # (the kept-build quick rebuild is the Windows build's; Linux builds clean)
            self.pending = []
            if self.opts['textures'] or self.opts['videos']:
                self.opts = {'textures': [], 'videos': False}; self.pending.append(self.NOT_YET)
            if self.shaders:
                self.shaders = False
                self.pending.append('Shaders are not built ahead of time on native Linux yet; the game builds them as it plays.')

        # -- plumbing
        def cancel(self):
            self.cancelled = True
            p = self.proc
            if p and p.poll() is None:
                try: p.terminate()                       # (ninja, cmake and git end their own children on SIGTERM)
                except OSError: pass

        def toolkit_env(self):
            env = super().toolkit_env()
            site = getattr(self, 'pysite', None)
            if site: env['PYTHONPATH'] = env['PYTHONPATH'] + os.pathsep + str(site)
            return env

        def run_tool(self, args, cwd=None, env=None, title=None, quiet=None):
            self.run_cmd([str(a) for a in args], cwd=cwd, env=env, title=title, quiet_pattern=quiet)

        def plan_reuse(self): self.state['reuse'] = None
        def record_cache(self): pass
        def ffmpeg_dir(self): return None
        def build_root(self): return self.work

        def stale_done(self):
            done = self.state.get('done', [])
            if self.game_installed(): return []
            outputs = {'extract': self.dest / 'game_files' / m.RELEASE['xbe'], 'assets': self.dest / 'pc_assets',
                       'install': self.dest / GAME_BIN}
            if 'install' not in done: outputs['build'] = self.work / 'build' / BUILT_BIN
            stale = [n for n in done if n in outputs and not outputs[n].exists()]
            if stale:
                self.state['done'] = [n for n in done if n not in stale]; self.save()
                for n in stale: self.log('  "%s" was marked done, but its result is missing; it runs again' % n)
            return stale

        # -- steps
        def check(self):
            if sys.version_info < (3, 10):
                raise Stop('The installer needs Python 3.10 or newer.', 'compiler')
            if self.need_disc() and (not self.xiso or not self.xiso.exists()):
                raise Stop('Choose your MechAssault 2 disc image (.xiso/.iso), or the folder copied from the disc.', 'disc')
            self.log('  %s, %d CPU threads, %.0f GB RAM' % (describe(), os.cpu_count() or 0, memory_info()[0] / GB))
            for note in self.pending:
                self.log('  NOTE: ' + note)
                if note not in self.notes: self.notes.append(note)
            self.pending = []
            if not self.game_installed():
                miss = missing_requirements()
                if miss:
                    raise Stop(requirements_text(miss), 'compiler')
                self.cc = os.environ.get('CC') or 'cc'; self.cmake, self.ninja = shutil.which('cmake'), shutil.which('ninja')
                self.log('  C/C++ compiler: %s' % tool_line(shutil.which(self.cc) or self.cc))
                self.log('  CMake: %s; Ninja: %s; Meson: %s' % (tool_line(self.cmake), tool_line(self.ninja), tool_line('meson')))
                try:
                    self.dxvk = ensure_dxvk(self.run_tool, self.log)
                    self.wine = ensure_wine(self.run_tool, self.log)
                    self.pysite = ensure_capstone(self.run_tool, self.log)
                except DepsError as e:
                    raise Stop(str(e), 'compiler')
                except Stop as e:
                    if e.kind == 'unexpected' and any(w in ' '.join(getattr(e, 'tail', [])) for w in
                                                      ('Could not resolve host', 'unable to access', 'Failed to connect')):
                        raise Stop('The libraries the game is built with could not be downloaded (no internet?). %s' % e, 'network')
                    raise
                self.state['toolchain'] = 'linux: %s' % tool_line(shutil.which(self.cc) or self.cc); self.save()
                self.remember_install(toolchain=self.state['toolchain'])
                self.plan_reuse()
                try: self.check_manifest()
                except Exception as e: self.log('  (the installed files were not checked: %s)' % e)
            if not ctypes.util.find_library('vulkan'):
                self.log('  WARNING: no Vulkan loader (libvulkan.so.1) was found; the game draws through Vulkan.')
            done = set(self.state.get('done', []))
            if self.game_ok: done.add('extract')
            if self.game_installed(): done |= {'extract', 'build'}
            fs = volume_fs(self.dest)
            if fs.upper().startswith('FAT') and not self.game_installed():
                raise Stop('%s is on a %s drive, which cannot hold the game\'s files. Install to a Linux drive (ext4, btrfs, ...).'
                           % (self.dest, fs), 'disk_full')
            near = self.dest
            while not near.exists() and near != near.parent: near = near.parent
            free = shutil.disk_usage(near).free
            need = m.needed_space(self.opts, done)
            self.log('  Free space for %s (%s): %.1f GB (needs about %.1f GB)' % (self.dest, fs or '?', free / GB, need / GB))
            if free < need:
                raise Stop('Not enough free space: %.1f GB free, about %.1f GB needed in %s.' % (free / GB, need / GB, self.dest), 'disk_full')

        def generate(self):
            super().generate()
            crlf(self.project() / 'src' / 'recomp' / 'gen', self.log)

        def patch(self):
            gen = self.project() / 'src' / 'recomp' / 'gen'
            crlf(gen, self.log)                         # (also a resumed run, whose files an earlier version left in LF)
            super().patch()

        def recompile(self):
            super().recompile()
            if self.stage == 'patch':                   # patch() translating again after a stop half-way: CRLF before the patches
                crlf(self.project() / 'src' / 'recomp' / 'gen', self.log)

        def build_step(self):
            return self.build()

        def build(self, incremental=False):
            if not hasattr(self, 'dxvk'):               # (a resumed run that starts at build: check() set these)
                self.dxvk = ensure_dxvk(self.run_tool, self.log); self.wine = ensure_wine(self.run_tool, self.log)
            root = self.work
            src, build = root / 'src', root / 'build'
            if src.exists(): m.retry_io(lambda: m._rmtree_owned(src), 'remove the earlier source copy', self.log)
            self.log('  copying the source tree')
            shutil.copytree(KIT / 'source' / 'runtime', src / 'runtime')
            shutil.copytree(KIT / 'source' / 'game', src / 'game', ignore=shutil.ignore_patterns('bringup'))
            gen = src / 'game' / 'src' / 'recomp' / 'gen'
            m.clear_owned(gen, self.log)
            shutil.copytree(self.project() / 'src' / 'recomp' / 'gen', gen)
            if build.exists(): m.retry_io(lambda: m._rmtree_owned(build), 'remove the earlier build', self.log)
            cpus = os.cpu_count() or 4
            total, avail = memory_info()
            jobs = self.jobs or precheck.build_jobs(cpus, avail, total)
            if self.state.get('oom_jobs'): jobs = max(1, min(jobs, self.state['oom_jobs']))
            if avail < 6 * GB: self.log('  only %.1f GB of memory is free; close other programs if the build fails' % (avail / GB))
            self.log('  %d parallel compiles (%d CPU threads, %.0f GB RAM); usually 5-40 minutes' % (jobs, cpus, total / GB))
            configure = ['cmake', '-S', src / 'game', '-B', build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
                         '-DXBOXRECOMP_DIR=%s' % (src / 'runtime'), '-DMA2_DXVK_DIR=%s' % self.dxvk, '-DMA2_WINE_DIR=%s' % self.wine]
            self.run_tool(configure, cwd=root, title='CMake')
            while True:
                try:
                    self.run_tool(['ninja', '-C', build, '-j', str(jobs), BUILT_BIN], cwd=root, title='Ninja: compiling the game')
                    break
                except Stop as e:
                    tail = '\n'.join(getattr(e, 'tail', []))
                    oom = e.kind == 'out_of_memory' or re.search(r'Killed signal terminated program|virtual memory exhausted|'
                                                                r'[Cc]annot allocate memory|out of memory allocating', tail)
                    if oom and jobs > 1:
                        jobs = max(1, jobs // 2) if jobs > 2 and not self.state.get('oom_jobs') else 1
                        self.state['oom_jobs'] = jobs; self.save()
                        self.log('  RECOVERY: the build ran out of memory; building again with %d parallel compile(s), keeping the finished files' % jobs)
                        self.event('recovery', 'out of memory: build again with %d job(s)' % jobs)
                        self.on_status('taking longer: low memory, building more slowly')
                        continue
                    first = next((l.strip() for l in getattr(e, 'tail', []) if re.search(r'\berror\b', l)), '')
                    if first and 'first error' not in str(e):
                        raise Stop('%s The first error: %s' % (e, first[:300]), 'out_of_memory' if oom else 'compile_error',
                                   code=e.code) from e
                    raise
            if not (build / BUILT_BIN).is_file():
                raise Stop('The build finished, but the game program it made (%s) is not there.' % (build / BUILT_BIN))
            self.build_editor(root, jobs)

        def build_editor(self, root, jobs):
            """The Scenario Editor (editor/CMakeLists.txt), when this kit has its source (a checkout of the repository). Optional:
            a failure is noted and the game is installed without it."""
            src = KIT.parent / 'editor'
            ebuild = root / 'build-editor'
            self.state.pop('editor_built', None)
            if not (src / 'CMakeLists.txt').is_file():
                self.log('  (the Scenario Editor\'s source is not in this kit: the game is installed without the editor)')
                return
            try:
                dxm = ensure_directxmath(self.run_tool, self.log)
                if ebuild.exists(): shutil.rmtree(ebuild, ignore_errors=True)
                self.run_tool(['cmake', '-S', src, '-B', ebuild, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
                               '-DMA2_DXVK_DIR=%s' % self.dxvk, '-DMA2_WINE_DIR=%s' % self.wine, '-DMA2_DXMATH_DIR=%s' % dxm],
                              cwd=root, title='CMake: the Scenario Editor')
                self.run_tool(['ninja', '-C', ebuild, '-j', str(jobs), 'ma2_scenario_editor'], cwd=root, title='Ninja: the Scenario Editor')
                if (ebuild / EDITOR_BIN).is_file(): self.state['editor_built'] = True
            except (Stop, DepsError) as e:
                if isinstance(e, Stop) and e.kind == 'cancelled': raise
                msg = 'The Scenario Editor was not built (%s); the game is installed without it.' % str(e)[:300]
                self.log('  NOTE: ' + msg); self.notes.append(msg)
            self.save()

        def install(self):
            build = self.work / 'build'
            exe = self.dest / GAME_BIN
            same = False
            try: same = exe.is_file() and m.same_bytes(build / BUILT_BIN, exe)
            except Exception: same = False
            if same: self.unchanged += 1
            else:
                self.keep_previous(exe)
                tmp = self.dest / (GAME_BIN + '.new')
                try:
                    self.copy_in(build / BUILT_BIN, tmp)
                    os.chmod(tmp, 0o755)
                    tmp.replace(exe)
                except BaseException:
                    try: tmp.unlink(missing_ok=True)
                    except OSError: pass
                    raise
            lib = self.dest / 'lib'
            lib.mkdir(exist_ok=True)
            libs = sorted((build / 'lib').glob('*.so*'))
            if not libs: raise Stop('The build made no lib/ folder (DXVK\'s libraries); build again.')
            for f in libs:
                self.place(f, lib / f.name)
                self.log('  lib/%s' % f.name)
            licences = self.dest / 'Licenses'
            m.clear_owned(licences, self.log)
            shutil.copytree(KIT / 'defaults' / 'Licenses', licences)
            for name in ('ImGui-MIT-LICENSE.txt', 'libsamplerate-LICENSE.txt', 'DSP-GPL-LICENSE.txt', 'runtime-LGPL-LICENSE.txt'):
                if (build / name).is_file() and not (licences / name).is_file(): shutil.copy2(build / name, licences / name)
            dxvk_lic = Path(self.dxvk) / 'share' / 'licenses' / 'DXVK-LICENSE.txt'
            if dxvk_lic.is_file(): shutil.copy2(dxvk_lic, licences / 'DXVK-LICENSE.txt')
            for rel, name in (('libs/vkd3d/COPYING', 'vkd3d-LGPL-LICENSE.txt'), ('libs/vkd3d/AUTHORS', 'vkd3d-AUTHORS.txt')):
                if (Path(self.wine) / rel).is_file(): shutil.copy2(Path(self.wine) / rel, licences / name)
            self.install_docs()
            self.install_defaults_ini()
            ed = self.work / 'build-editor' / EDITOR_BIN
            if ed.is_file():
                self.place(ed, self.dest / EDITOR_BIN); os.chmod(self.dest / EDITOR_BIN, 0o755)
                self.log('  %s (the Scenario Editor)' % EDITOR_BIN)
                epng = icon_png(KIT.parent / 'editor' / 'res' / 'ma2se.ico')
                if epng: (self.dest / EDITOR_ICON).write_bytes(epng)
            png = icon_png(HERE / 'data' / 'app.ico')
            if png: (self.dest / ICON).write_bytes(png)
            if self.unchanged: self.log('  %d file(s) were already up to date and were left as they are' % self.unchanged)
            self.make_shortcuts()

        def make_shortcuts(self):
            made = []
            want = set(self.shortcuts)
            entry = desktop_entry('MechAssault 2 Expanded', self.dest / GAME_BIN, self.dest, self.dest / ICON, m.GAME_TITLE)
            for where in [w for w in ('start', 'desktop') if w in want]:
                try:
                    base = known_folder(where)
                    base.mkdir(parents=True, exist_ok=True)
                    f = base / (DESKTOP_ID + '.desktop')
                    m.write_whole(f, entry)
                    os.chmod(f, 0o755)                   # (a desktop shows an executable .desktop as a launcher it trusts)
                    made.append(str(f))
                except OSError as e:
                    self.log('  (the %s entry was not made: %s)' % ('menu' if where == 'start' else 'desktop', e))
            if 'editor' in want and (self.dest / EDITOR_BIN).is_file():
                editor = desktop_entry('MA2 Scenario Editor', self.dest / EDITOR_BIN, self.dest,
                                       self.dest / (EDITOR_ICON if (self.dest / EDITOR_ICON).is_file() else ICON),
                                       'MechAssault 2 Scenario Editor')
                try:
                    base = known_folder('start'); base.mkdir(parents=True, exist_ok=True)
                    f = base / (DESKTOP_ID + '-editor.desktop')
                    m.write_whole(f, editor); os.chmod(f, 0o755); made.append(str(f))
                except OSError as e:
                    self.log('  (the editor\'s menu entry was not made: %s)' % e)
            for f in made: self.log('  shortcut: %s' % home_redact(f))
            self.state['shortcuts'] = made; self.save()

        def write_stamp(self, ini):
            super().write_stamp(ini)
            try:
                st = precheck.read_stamp(self.dest) or {}
                exe = self.dest / GAME_BIN
                if exe.is_file() and not st.get('built_sha256'): st['built_sha256'] = m.sha256(exe)
                st['host'] = 'linux'
                m.write_whole(self.dest / precheck.STAMP, json.dumps(st, indent=1))
            except OSError as e:
                self.log('  (could not write %s: %s)' % (precheck.STAMP, e))

    return NativeInstaller
