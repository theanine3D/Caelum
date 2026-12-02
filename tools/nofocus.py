"""Launch test windows without taking focus from the user's window (project rule: test windows never activate).

popen(cmd, env=..., **kw)  starts a GUI process that does not activate: SDL3 hints (the game reads them from the
                           environment), no console window, SW_SHOWNOACTIVATE, and a watcher that pushes each of the
                           process's top-level windows to the bottom of the z-order as soon as it appears.
windows(pid)               the process's visible top-level windows.
capture(pid, path)         PrintWindow capture of the process's largest window (works while it is behind others).
foreground()               the current foreground window handle (tests compare it before / after a launch).
On other platforms popen is plain subprocess.Popen with the SDL hints.
"""
import ctypes, os, subprocess, sys, threading, time

SDL_HINTS = {'SDL_WINDOW_ACTIVATE_WHEN_SHOWN': '0', 'SDL_WINDOW_ACTIVATE_WHEN_RAISED': '0'}
WIN = sys.platform == 'win32'
if WIN:
    from ctypes import wintypes
    user32 = ctypes.WinDLL('user32', use_last_error=True)
    gdi32 = ctypes.WinDLL('gdi32')
    EnumProc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user32.EnumWindows.argtypes = [EnumProc, wintypes.LPARAM]
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user32.SetWindowPos.argtypes = [wintypes.HWND, wintypes.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_uint]
    user32.GetForegroundWindow.restype = wintypes.HWND
    user32.IsWindowVisible.argtypes = [wintypes.HWND]
    user32.GetClientRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
    user32.GetDC.argtypes = [wintypes.HWND]; user32.GetDC.restype = ctypes.c_void_p
    user32.ReleaseDC.argtypes = [wintypes.HWND, ctypes.c_void_p]
    user32.PrintWindow.argtypes = [wintypes.HWND, ctypes.c_void_p, ctypes.c_uint]
    gdi32.CreateCompatibleDC.argtypes = [ctypes.c_void_p]; gdi32.CreateCompatibleDC.restype = ctypes.c_void_p
    gdi32.CreateCompatibleBitmap.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
    gdi32.CreateCompatibleBitmap.restype = ctypes.c_void_p
    gdi32.SelectObject.argtypes = [ctypes.c_void_p, ctypes.c_void_p]; gdi32.SelectObject.restype = ctypes.c_void_p
    gdi32.GetDIBits.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_void_p,
                                ctypes.c_void_p, ctypes.c_uint]
    gdi32.DeleteObject.argtypes = [ctypes.c_void_p]; gdi32.DeleteDC.argtypes = [ctypes.c_void_p]
    HWND_BOTTOM = wintypes.HWND(1)
    SWP_NOSIZE, SWP_NOMOVE, SWP_NOACTIVATE = 0x1, 0x2, 0x10


def foreground():
    return user32.GetForegroundWindow() if WIN else None


def windows(pid):
    if not WIN:
        return []
    found = []

    def visit(hwnd, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True
    user32.EnumWindows(EnumProc(visit), 0)
    if not found and _desktop:   # a process on the hidden test desktop
        user32.EnumDesktopWindows.argtypes = [ctypes.c_void_p, EnumProc, wintypes.LPARAM]
        user32.EnumDesktopWindows(ctypes.c_void_p(_desktop), EnumProc(visit), 0)
    return found


def to_bottom(hwnd):
    if WIN:
        user32.SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE)


def _watch(process, seconds):
    seen = set()
    end = time.monotonic() + seconds
    while process.poll() is None and time.monotonic() < end:
        for hwnd in windows(process.pid):
            if hwnd not in seen:
                seen.add(hwnd)
                to_bottom(hwnd)
        time.sleep(0.02)


# --- hidden desktop (2026-11-15, user request): test windows open on a separate Windows desktop (CreateDesktopW +
# STARTUPINFOW.lpDesktop), so nothing appears on the user's screen or takes focus. PSO_TEST_DESKTOP=0 turns it off.
# Python's subprocess ignores lpDesktop, so CreateProcessW is called through ctypes; HiddenProcess offers the part of
# subprocess.Popen the test scripts use (pid, poll, wait, kill, returncode). Screenshots: the game's own
# PSO_SNAPSHOT_TEST, or capture(), which looks for the window on that desktop.
# PSO_TEST_DESKTOP_NAME (2026-11-21): a private hidden desktop for one tool (the card sweeps use their own, so other
# sessions' tests creating or closing CaelumTest at the same moment cannot break their launches).
TEST_DESKTOP = os.environ.get('PSO_TEST_DESKTOP_NAME') or 'CaelumTest'
_desktop = None
_desktop_lock = threading.Lock()


def _hidden_wanted():
    return WIN and os.environ.get('PSO_TEST_DESKTOP', '1') != '0'


class _STARTUPINFOW(ctypes.Structure):
    _fields_ = [('cb', ctypes.c_ulong), ('lpReserved', ctypes.c_wchar_p), ('lpDesktop', ctypes.c_wchar_p),
                ('lpTitle', ctypes.c_wchar_p), ('dwX', ctypes.c_ulong), ('dwY', ctypes.c_ulong),
                ('dwXSize', ctypes.c_ulong), ('dwYSize', ctypes.c_ulong), ('dwXCountChars', ctypes.c_ulong),
                ('dwYCountChars', ctypes.c_ulong), ('dwFillAttribute', ctypes.c_ulong), ('dwFlags', ctypes.c_ulong),
                ('wShowWindow', ctypes.c_ushort), ('cbReserved2', ctypes.c_ushort), ('lpReserved2', ctypes.c_void_p),
                ('hStdInput', ctypes.c_void_p), ('hStdOutput', ctypes.c_void_p), ('hStdError', ctypes.c_void_p)]


class _PROCINFO(ctypes.Structure):
    _fields_ = [('hProcess', ctypes.c_void_p), ('hThread', ctypes.c_void_p), ('dwProcessId', ctypes.c_ulong),
                ('dwThreadId', ctypes.c_ulong)]


def _desktop_handle():
    global _desktop
    with _desktop_lock:
        return _desktop_handle_locked()


def _desktop_handle_locked():
    global _desktop
    if _desktop is None:
        user32.CreateDesktopW.argtypes = [ctypes.c_wchar_p, ctypes.c_wchar_p, ctypes.c_void_p, ctypes.c_ulong,
                                          ctypes.c_ulong, ctypes.c_void_p]
        user32.CreateDesktopW.restype = ctypes.c_void_p
        _desktop = user32.CreateDesktopW(TEST_DESKTOP, None, None, 0, 0x10000000, None)   # GENERIC_ALL; opens it if it exists
        if not _desktop:
            raise ctypes.WinError(ctypes.get_last_error())
    return _desktop


class HiddenProcess:
    def __init__(self, handle, pid):
        self._h, self.pid, self.returncode = handle, pid, None

    def poll(self):
        if self.returncode is None:
            k32 = ctypes.WinDLL('kernel32')
            if k32.WaitForSingleObject(ctypes.c_void_p(self._h), 0) == 0:
                code = ctypes.c_ulong()
                k32.GetExitCodeProcess(ctypes.c_void_p(self._h), ctypes.byref(code))
                self.returncode = code.value if code.value < 0x80000000 else code.value - 0x100000000
        return self.returncode

    def wait(self, timeout=None):
        end = None if timeout is None else time.monotonic() + timeout
        while self.poll() is None:
            if end is not None and time.monotonic() > end:
                raise subprocess.TimeoutExpired('hidden-desktop process', timeout)
            time.sleep(0.05)
        return self.returncode

    def kill(self):
        if self.poll() is None:
            ctypes.WinDLL('kernel32').TerminateProcess(ctypes.c_void_p(self._h), 1)


def _popen_hidden(cmd, env, cwd=None, stdout=None, stderr=None, **_):
    import msvcrt
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    k32.CreateProcessW.argtypes = [ctypes.c_wchar_p, ctypes.c_wchar_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int,
                                   ctypes.c_ulong, ctypes.c_wchar_p, ctypes.c_wchar_p, ctypes.POINTER(_STARTUPINFOW),
                                   ctypes.POINTER(_PROCINFO)]
    _desktop_handle()
    info = _STARTUPINFOW()
    info.cb = ctypes.sizeof(_STARTUPINFOW)
    info.lpDesktop = 'WinSta0\\' + TEST_DESKTOP
    inherit = False
    if stdout is not None:
        out = msvcrt.get_osfhandle(stdout.fileno())
        err = out if stderr in (None, subprocess.STDOUT) else msvcrt.get_osfhandle(stderr.fileno())
        for h in {out, err}:
            k32.SetHandleInformation(ctypes.c_void_p(h), 1, 1)   # HANDLE_FLAG_INHERIT
        info.dwFlags |= 0x100                                   # STARTF_USESTDHANDLES
        info.hStdOutput, info.hStdError = out, err
        inherit = True
    block = ''.join(f'{k}={v}\0' for k, v in env.items()) + '\0'
    proc = _PROCINFO()
    line = subprocess.list2cmdline([str(c) for c in cmd])
    flags = 0x08000000 | 0x00000400                              # CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT
    if not k32.CreateProcessW(None, line, None, None, inherit, flags, block, None if cwd is None else str(cwd),
                              ctypes.byref(info), ctypes.byref(proc)):
        raise ctypes.WinError(ctypes.get_last_error())
    k32.CloseHandle(ctypes.c_void_p(proc.hThread))
    return HiddenProcess(proc.hProcess, proc.dwProcessId)


def popen(cmd, env=None, watch_seconds=60, **kw):
    env = dict(os.environ if env is None else env)
    env.update(SDL_HINTS)
    if _hidden_wanted() and not kw.get('startupinfo'):
        return _popen_hidden(cmd, env, **kw)
    if WIN:
        info = subprocess.STARTUPINFO()
        info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        info.wShowWindow = 4   # SW_SHOWNOACTIVATE
        kw.setdefault('startupinfo', info)
        kw['creationflags'] = kw.get('creationflags', 0) | subprocess.CREATE_NO_WINDOW
    process = subprocess.Popen(cmd, env=env, **kw)
    if WIN:
        threading.Thread(target=_watch, args=(process, watch_seconds), daemon=True).start()
    return process


def capture(pid, path, hwnd=None):
    """PrintWindow (PW_RENDERFULLCONTENT) of the largest visible window of pid (or of window `hwnd`) into a PNG;
    returns (w, h)."""
    from PIL import Image
    best, size = None, (0, 0)
    for hwnd in ([hwnd] if hwnd else windows(pid)):
        r = wintypes.RECT()
        user32.GetClientRect(hwnd, ctypes.byref(r))
        if r.right * r.bottom > size[0] * size[1]:
            best, size = hwnd, (r.right, r.bottom)
    if not best:
        raise RuntimeError(f'no window for process {pid}')
    w, h = size
    hdc = user32.GetDC(best)
    mem = gdi32.CreateCompatibleDC(hdc)
    bmp = gdi32.CreateCompatibleBitmap(hdc, w, h)
    gdi32.SelectObject(mem, bmp)
    user32.PrintWindow(best, mem, 3)   # client area + full content (D3D / flip model)

    class BMI(ctypes.Structure):
        _fields_ = [('biSize', wintypes.DWORD), ('biWidth', wintypes.LONG), ('biHeight', wintypes.LONG),
                    ('biPlanes', wintypes.WORD), ('biBitCount', wintypes.WORD), ('biCompression', wintypes.DWORD),
                    ('biSizeImage', wintypes.DWORD), ('biXPelsPerMeter', wintypes.LONG),
                    ('biYPelsPerMeter', wintypes.LONG), ('biClrUsed', wintypes.DWORD), ('biClrImportant', wintypes.DWORD)]
    info = BMI(ctypes.sizeof(BMI), w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(w * h * 4)
    gdi32.GetDIBits(mem, bmp, 0, h, buf, ctypes.byref(info), 0)
    gdi32.DeleteObject(bmp); gdi32.DeleteDC(mem); user32.ReleaseDC(best, hdc)
    Image.frombuffer('RGBA', (w, h), buf.raw, 'raw', 'BGRA', 0, 1).convert('RGB').save(path)
    return w, h
