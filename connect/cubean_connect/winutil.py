"""Windows-only credential, shortcut and tray helpers. Secrets never go to disk."""
from __future__ import annotations
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import subprocess
import threading

TARGET = 'CubeanConnect/OpenAI/runtime-key'


def credential_api():
    if os.name != 'nt':
        raise OSError('Secure key storage is available on Windows.')
    class Credential(c.Structure):
        _fields_ = [('Flags', w.DWORD), ('Type', w.DWORD), ('TargetName', w.LPWSTR),
                    ('Comment', w.LPWSTR), ('LastWritten', w.FILETIME), ('CredentialBlobSize', w.DWORD),
                    ('CredentialBlob', c.POINTER(c.c_ubyte)), ('Persist', w.DWORD),
                    ('AttributeCount', w.DWORD), ('Attributes', c.c_void_p),
                    ('TargetAlias', w.LPWSTR), ('UserName', w.LPWSTR)]
    api = c.WinDLL('advapi32', use_last_error=True)
    api.CredWriteW.argtypes, api.CredWriteW.restype = [c.POINTER(Credential), w.DWORD], w.BOOL
    api.CredReadW.argtypes, api.CredReadW.restype = [w.LPCWSTR, w.DWORD, w.DWORD, c.POINTER(c.POINTER(Credential))], w.BOOL
    api.CredDeleteW.argtypes, api.CredDeleteW.restype = [w.LPCWSTR, w.DWORD, w.DWORD], w.BOOL
    api.CredFree.argtypes = [c.c_void_p]
    api.CredFree.restype = None
    return api, Credential


def save_key(secret):
    from .core import check_key
    raw = check_key(secret).encode('utf-8')
    api, Credential = credential_api()
    blob = (c.c_ubyte * len(raw)).from_buffer_copy(raw)
    item = Credential(Type=1, TargetName=TARGET, Comment='Cubean Connect OpenAI tunnel runtime key',
                      CredentialBlobSize=len(raw), CredentialBlob=blob, Persist=2, UserName='Cubean Connect')
    try:
        if not api.CredWriteW(c.byref(item), 0):
            raise OSError('Windows could not save the secret in Credential Manager.')
    finally:
        c.memset(blob, 0, len(raw))


def load_key():
    api, Credential = credential_api()
    pointer = c.POINTER(Credential)()
    if not api.CredReadW(TARGET, 1, 0, c.byref(pointer)):
        if c.get_last_error() == 1168:
            return ''
        raise OSError('Windows could not read the saved key. Enter it in Connection settings.')
    try:
        item = pointer.contents
        if item.CredentialBlobSize > 2560:
            raise OSError('The saved key is too large. Replace it in Connection settings.')
        try:
            return c.string_at(item.CredentialBlob, item.CredentialBlobSize).decode('utf-8')
        except UnicodeError:
            raise OSError('The saved key could not be read. Replace it in Connection settings.') from None
    finally:
        api.CredFree(pointer)


def forget_key():
    api, _ = credential_api()
    if not api.CredDeleteW(TARGET, 1, 0) and c.get_last_error() != 1168:
        raise OSError('Windows could not remove the saved key.')


def set_startup(enabled, root):
    if os.name != 'nt':
        raise OSError('Start with Windows is only available on Windows.')
    import winreg
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, r'Software\Microsoft\Windows\CurrentVersion\Run') as key:
        if enabled:
            launcher = Path(root) / 'CubeanConnect.exe'
            if not launcher.is_file():
                raise OSError('Keep CubeanConnect.exe in the extracted app folder.')
            winreg.SetValueEx(key, 'CubeanConnect', 0, winreg.REG_SZ, subprocess.list2cmdline([str(launcher), '--startup']))
        else:
            try:
                winreg.DeleteValue(key, 'CubeanConnect')
            except FileNotFoundError:
                pass


def desktop_shortcut(root):
    # Paths are literal PowerShell strings, never shell-interpolated user commands.
    def literal(text):
        return "'" + str(text).replace("'", "''") + "'"
    script = ("$ErrorActionPreference='Stop'; $w=New-Object -ComObject WScript.Shell; "
              "$s=$w.CreateShortcut([IO.Path]::Combine([Environment]::GetFolderPath('Desktop'),'Cubean Connect.lnk')); "
              f"$s.TargetPath={literal(Path(root)/'CubeanConnect.exe')}; "
              f"$s.WorkingDirectory={literal(root)}; $s.IconLocation={literal(Path(root)/'cubean.ico')}; $s.Save()")
    result = subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-Command', script],
                            capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW, timeout=20)
    if result.returncode:
        raise OSError('Windows could not create the shortcut. You can right-click CubeanConnect.exe and choose Send to > Desktop.')


def instance_mutex():
    kernel = c.WinDLL('kernel32', use_last_error=True)
    kernel.CreateMutexW.argtypes, kernel.CreateMutexW.restype = [c.c_void_p, w.BOOL, w.LPCWSTR], w.HANDLE
    handle = kernel.CreateMutexW(None, False, 'Local\\CubeanConnectDesktop')
    if not handle:
        raise OSError('Could not create the desktop session.')
    return handle, c.get_last_error() == 183


class ChildJob:
    """Close all owned background processes if the desktop process exits."""
    def __init__(self):
        self.handle = None
        if os.name != 'nt':
            return
        size = c.c_size_t
        class Basic(c.Structure):
            _fields_ = [('ProcessTime', c.c_longlong), ('JobTime', c.c_longlong), ('LimitFlags', w.DWORD),
                        ('MinWorkingSet', size), ('MaxWorkingSet', size), ('ActiveProcessLimit', w.DWORD),
                        ('Affinity', size), ('PriorityClass', w.DWORD), ('SchedulingClass', w.DWORD)]
        class IO(c.Structure):
            _fields_ = [(n, c.c_ulonglong) for n in ('ReadOperations', 'WriteOperations', 'OtherOperations', 'ReadBytes', 'WriteBytes', 'OtherBytes')]
        class Extended(c.Structure):
            _fields_ = [('Basic', Basic), ('Io', IO), ('ProcessMemoryLimit', size), ('JobMemoryLimit', size),
                        ('PeakProcessMemoryUsed', size), ('PeakJobMemoryUsed', size)]
        self.api = c.WinDLL('kernel32', use_last_error=True)
        self.api.CreateJobObjectW.argtypes, self.api.CreateJobObjectW.restype = [c.c_void_p, w.LPCWSTR], w.HANDLE
        self.api.SetInformationJobObject.argtypes = [w.HANDLE, c.c_int, c.c_void_p, w.DWORD]
        self.api.SetInformationJobObject.restype = w.BOOL
        self.api.AssignProcessToJobObject.argtypes, self.api.AssignProcessToJobObject.restype = [w.HANDLE, w.HANDLE], w.BOOL
        self.api.CloseHandle.argtypes = [w.HANDLE]
        handle = self.api.CreateJobObjectW(None, None)
        limits = Extended()
        limits.Basic.LimitFlags = 0x2000
        if handle and self.api.SetInformationJobObject(handle, 9, c.byref(limits), c.sizeof(limits)):
            self.handle = handle
        elif handle:
            self.api.CloseHandle(handle)

    def add(self, process):
        if self.handle:
            self.api.AssignProcessToJobObject(self.handle, w.HANDLE(int(process._handle)))

    def close(self):
        if self.handle:
            self.api.CloseHandle(self.handle)
            self.handle = None


class Tray:
    def __init__(self, icon, dispatch):
        self.icon, self.dispatch = str(icon), dispatch
        self.hwnd = None
        self.ready = threading.Event()
        if os.name == 'nt':
            threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        try:
            self._run()
        except Exception:
            self.hwnd = None
            self.dispatch('tray_unavailable')

    def _run(self):
        user, shell, kernel = c.WinDLL('user32', use_last_error=True), c.WinDLL('shell32'), c.WinDLL('kernel32')
        ptr = c.c_ssize_t
        WNDPROC = c.WINFUNCTYPE(ptr, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
        class WndClass(c.Structure):
            _fields_ = [('style', w.UINT), ('proc', WNDPROC), ('classExtra', c.c_int), ('windowExtra', c.c_int),
                        ('instance', w.HINSTANCE), ('icon', w.HICON), ('cursor', w.HANDLE), ('brush', w.HBRUSH),
                        ('menu', w.LPCWSTR), ('name', w.LPCWSTR)]
        class Guid(c.Structure):
            _fields_ = [('a', w.DWORD), ('b', w.WORD), ('d', w.WORD), ('bytes', c.c_ubyte * 8)]
        class Notify(c.Structure):
            _fields_ = [('size', w.DWORD), ('hwnd', w.HWND), ('id', w.UINT), ('flags', w.UINT),
                        ('callback', w.UINT), ('icon', w.HICON), ('tip', w.WCHAR * 128), ('state', w.DWORD),
                        ('stateMask', w.DWORD), ('info', w.WCHAR * 256), ('version', w.UINT),
                        ('title', w.WCHAR * 64), ('infoFlags', w.DWORD), ('guid', Guid), ('balloon', w.HICON)]
        kernel.GetModuleHandleW.argtypes, kernel.GetModuleHandleW.restype = [w.LPCWSTR], w.HMODULE
        user.DefWindowProcW.argtypes, user.DefWindowProcW.restype = [w.HWND, w.UINT, w.WPARAM, w.LPARAM], ptr
        user.CreateWindowExW.argtypes = [w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD, c.c_int, c.c_int, c.c_int, c.c_int,
                                       w.HWND, w.HMENU, w.HINSTANCE, c.c_void_p]
        user.CreateWindowExW.restype = w.HWND
        user.RegisterClassW.argtypes = [c.POINTER(WndClass)]
        user.LoadImageW.argtypes, user.LoadImageW.restype = [w.HINSTANCE, w.LPCWSTR, w.UINT, c.c_int, c.c_int, w.UINT], w.HANDLE
        user.CreatePopupMenu.restype = w.HMENU
        user.AppendMenuW.argtypes = [w.HMENU, w.UINT, c.c_size_t, w.LPCWSTR]
        user.TrackPopupMenu.argtypes = [w.HMENU, w.UINT, c.c_int, c.c_int, c.c_int, w.HWND, c.c_void_p]
        user.SetForegroundWindow.argtypes = [w.HWND]
        user.DestroyMenu.argtypes = [w.HMENU]
        user.DestroyWindow.argtypes = [w.HWND]
        user.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
        shell.Shell_NotifyIconW.argtypes = [w.DWORD, c.POINTER(Notify)]
        self.user = user
        self.notice = Notify()
        self.notice.size = c.sizeof(Notify)
        self.notice.id, self.notice.flags, self.notice.callback = 1, 7, 0x8001
        self.notice.icon = user.LoadImageW(None, self.icon, 1, 0, 0, 0x10 | 0x40)
        self.notice.tip = 'Cubean Connect - right-click to open or disconnect'
        taskbar_created = user.RegisterWindowMessageW('TaskbarCreated')
        @WNDPROC
        def proc(hwnd, message, wp, lp):
            if message == taskbar_created:
                shell.Shell_NotifyIconW(0, c.byref(self.notice))
            elif message == 0x8001:
                if lp == 0x203:
                    self.dispatch('show')
                elif lp == 0x205:
                    menu = user.CreatePopupMenu()
                    for ident, label in ((1, 'Open Cubean Connect'), (2, 'Disconnect'), (3, 'Exit')):
                        user.AppendMenuW(menu, 0, ident, label)
                    point = w.POINT()
                    user.GetCursorPos(c.byref(point))
                    user.SetForegroundWindow(hwnd)
                    chosen = user.TrackPopupMenu(menu, 0x100 | 0x2, point.x, point.y, 0, hwnd, None)
                    user.DestroyMenu(menu)
                    if chosen in (1, 2, 3):
                        self.dispatch({1: 'show', 2: 'disconnect', 3: 'exit'}[chosen])
                    user.PostMessageW(hwnd, 0, 0, 0)
                return 0
            elif message == 0x10:
                shell.Shell_NotifyIconW(2, c.byref(self.notice))
                user.DestroyWindow(hwnd)
                return 0
            elif message == 2:
                self.hwnd = None
                user.PostQuitMessage(0)
                return 0
            return user.DefWindowProcW(hwnd, message, wp, lp)
        self.proc = proc
        instance = kernel.GetModuleHandleW(None)
        name = 'CubeanConnectTray'
        wc = WndClass(proc=proc, instance=instance, name=name)
        if not user.RegisterClassW(c.byref(wc)):
            raise OSError('Tray class unavailable')
        self.hwnd = user.CreateWindowExW(0, name, name, 0, 0, 0, 0, 0, None, None, instance, None)
        self.notice.hwnd = self.hwnd
        if not self.hwnd or not shell.Shell_NotifyIconW(0, c.byref(self.notice)):
            raise OSError('Tray icon unavailable')
        self.ready.set()
        msg = w.MSG()
        while user.GetMessageW(c.byref(msg), None, 0, 0) > 0:
            user.TranslateMessage(c.byref(msg))
            user.DispatchMessageW(c.byref(msg))

    def close(self):
        if self.hwnd:
            self.user.PostMessageW(self.hwnd, 0x10, 0, 0)
