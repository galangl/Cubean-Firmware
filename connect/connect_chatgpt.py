#!/usr/bin/env python3
"""Run the official OpenAI tunnel client with local, masked key entry."""
import argparse
import getpass
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import warnings


class KeyEntryError(Exception):
    """A safe-to-display key-entry error; never includes the supplied value."""


def validate_key(raw):
    """Check input characters, not credentials or permissions on the account."""
    key = raw.strip()
    if not key:
        raise KeyEntryError('Paste the complete secret key to continue.')
    if key.startswith('tunnel_'):
        raise KeyEntryError('That is a tunnel ID. Copy the secret API key instead.')
    # Match the token character set in tunnel-client v0.0.22 runtimeconfig.
    # Do not guess a required length or silently remove characters inside a key.
    if not re.fullmatch(r'[0-9A-Za-z_-]+', key):
        raise KeyEntryError('The entry contains spaces, quotes, hidden characters or masked text. Copy the full secret key and paste it again.')
    return key


class KeyDialog:
    """A standard Windows paste field; each paste replaces the previous entry."""

    def __init__(self, root, tk, ttk):
        self.root = root
        self.tk = tk
        self.result = None
        root.title('Cubean - Connect to ChatGPT')
        root.resizable(False, False)
        frame = ttk.Frame(root, padding=20)
        frame.grid()
        ttk.Label(frame, text='OpenAI tunnel secret key', font=('Segoe UI', 12, 'bold')).grid(row=0, column=0, columnspan=3, sticky='w')
        ttk.Label(frame, text='Copy the complete secret key from OpenAI Platform, then click Paste key.\nUse the secret key, not its tracking ID. The key stays local to this run.', wraplength=530).grid(row=1, column=0, columnspan=3, sticky='w', pady=(8, 12))
        self.value = tk.StringVar(root)
        self.count = tk.StringVar(root, value='No key entered')
        self.error = tk.StringVar(root)
        self.entry = ttk.Entry(frame, textvariable=self.value, show='*', width=65)
        self.entry.grid(row=2, column=0, columnspan=3, sticky='ew')
        self.entry.bind('<<Paste>>', self.paste)
        self.value.trace_add('write', self.changed)
        ttk.Label(frame, textvariable=self.count).grid(row=3, column=0, columnspan=3, sticky='w', pady=(5, 0))
        ttk.Label(frame, textvariable=self.error, foreground='#ad1c1c', wraplength=530).grid(row=4, column=0, columnspan=3, sticky='w', pady=8)
        ttk.Button(frame, text='Paste key', command=self.paste).grid(row=5, column=0, sticky='w')
        ttk.Button(frame, text='Connect', command=self.submit).grid(row=5, column=1, padx=10)
        ttk.Button(frame, text='Cancel', command=self.cancel).grid(row=5, column=2, sticky='e')
        ttk.Label(frame, text='This checks the input format. OpenAI checks the key and its permissions.\nNothing is saved to the Cubean files.', wraplength=530).grid(row=6, column=0, columnspan=3, sticky='w', pady=(12, 0))
        root.protocol('WM_DELETE_WINDOW', self.cancel)
        root.bind('<Return>', self.submit)
        root.bind('<Escape>', self.cancel)
        root.after_idle(self.entry.focus_set)
        root.lift()

    def changed(self, *_):
        size = len(self.value.get())
        self.count.set(f'{size} characters entered' if size else 'No key entered')
        self.error.set('')

    def paste(self, _event=None):
        try:
            value = self.root.clipboard_get()
        except self.tk.TclError:
            self.error.set('Copy the secret key first, then click Paste key.')
            return 'break'
        # Repeated paste clicks must not concatenate two copies of the secret.
        self.value.set(value.strip())
        self.entry.icursor('end')
        self.entry.focus_set()
        return 'break'

    def submit(self, _event=None):
        try:
            self.result = validate_key(self.value.get())
        except KeyEntryError as exc:
            self.error.set(str(exc))
            return 'break'
        self.close()
        return 'break'

    def cancel(self, _event=None):
        self.result = None
        self.close()
        return 'break'

    def close(self):
        self.value.set('')
        self.root.destroy()


def prompt_windows_key():
    try:
        import tkinter as tk
        from tkinter import ttk
    except ImportError:
        raise KeyEntryError('The key window needs Python Tcl/Tk support. Add it using the Python installer, or run with --console for hidden terminal entry.') from None
    root = None
    try:
        root = tk.Tk()
        dialog = KeyDialog(root, tk, ttk)
        root.mainloop()
        return dialog.result
    except tk.TclError:
        if root is not None:
            try:
                root.destroy()
            except tk.TclError:
                pass
        raise KeyEntryError('The key window could not open. Run with --console for hidden terminal entry.') from None


def get_runtime_key(env, *, console=False, new_key=False):
    if not new_key and env.get('CONTROL_PLANE_API_KEY'):
        try:
            return validate_key(env['CONTROL_PLANE_API_KEY'])
        except KeyEntryError:
            raise KeyEntryError('CONTROL_PLANE_API_KEY has an invalid format. Run with --new-key to enter a replacement for this run.') from None
    if sys.platform == 'win32' and not console:
        print('Opening the masked key window. Paste the secret key there, then click Connect.', flush=True)
        return prompt_windows_key()
    if not sys.stdin.isatty():
        raise KeyEntryError('Run interactively for hidden key entry or supply CONTROL_PLANE_API_KEY through your service secret store.')
    try:
        # Never let getpass fall back to echoing the key if terminal hiding fails.
        with warnings.catch_warnings():
            warnings.simplefilter('error', getpass.GetPassWarning)
            raw = getpass.getpass('OpenAI tunnel secret key (hidden; never paste it into chat): ')
    except getpass.GetPassWarning:
        raise KeyEntryError('This terminal cannot hide key entry. Use a normal terminal or the Windows key window.') from None
    except EOFError:
        return None
    return validate_key(raw)


def main(argv=None):
    parser = argparse.ArgumentParser(description='Connect the running local Cubean MCP server to ChatGPT')
    parser.add_argument('--init', action='store_true', help='Create the tunnel-client profile on first run')
    parser.add_argument('--profile', default='cubean-roast')
    parser.add_argument('--port', type=int, default=8879)
    parser.add_argument('--console', action='store_true', help='Use hidden terminal key entry instead of the Windows key window')
    parser.add_argument('--new-key', action='store_true', help='Prompt for a key even when CONTROL_PLANE_API_KEY is already set')
    args = parser.parse_args(argv)
    if not re.fullmatch(r'[A-Za-z0-9_-]{1,64}', args.profile):
        parser.error('Use a profile name containing letters, numbers, _ or -.')
    if not 1024 <= args.port <= 65535:
        parser.error('Port must be 1024–65535.')
    name = 'tunnel-client.exe' if sys.platform == 'win32' else 'tunnel-client'
    binary = shutil.which(name)
    if not binary:
        local = Path(__file__).resolve().parent / name
        if local.is_file():
            binary = str(local)
    if not binary:
        parser.error('Download the official tunnel-client from https://platform.openai.com/settings/organization/tunnels and put it beside this script or on PATH. See docs/CHATGPT_SETUP.md.')
    env = dict(os.environ)
    if args.init:
        tunnel_id = input('Tunnel ID from OpenAI Platform (tunnel_...): ').strip()
        if not re.fullmatch(r'tunnel_[A-Za-z0-9_-]{8,128}', tunnel_id):
            parser.error('The tunnel ID format is invalid.')
        subprocess.run([binary, 'init', '--sample', 'sample_mcp_remote_no_auth', '--profile', args.profile,
                        '--tunnel-id', tunnel_id, '--mcp-server-url', f'http://127.0.0.1:{args.port}/mcp'], check=True)
    # The secret is not written to controller.json, a script, an argument, or our logs.
    # Use a runtime key with Tunnels Read + Use, not an admin key.
    key = get_runtime_key(env, console=args.console, new_key=args.new_key)
    if key is None:
        print('Cancelled. The tunnel was not started.')
        return 1
    env['CONTROL_PLANE_API_KEY'] = key
    result = subprocess.run([binary, 'doctor', '--profile', args.profile, '--explain'], env=env)
    if result.returncode:
        print(f'Tunnel preflight failed (exit {result.returncode}). Fix the checks marked FAIL above. The optional codex_plugin SKIP does not block ChatGPT. The tunnel was not started.', file=sys.stderr)
        return result.returncode
    print('Starting private tunnel. Keep this window and the Cubean MCP window open.', flush=True)
    print('In ChatGPT: Plugins > + > Add custom MCP server > Connection: Tunnel.', flush=True)
    result = subprocess.run([binary, 'run', '--profile', args.profile], env=env)
    if result.returncode:
        print(f'Tunnel runtime stopped (exit {result.returncode}). Setup is not confirmed. If the log says 401 invalid_api_key, copy a fresh secret key from the tunnel\'s organization and rerun with --new-key.', file=sys.stderr)
    return result.returncode


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        raise SystemExit(130)
    except KeyEntryError as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(2)
    except subprocess.CalledProcessError as exc:
        print(f'Tunnel profile setup failed (exit {exc.returncode}). Review its message; setup is not confirmed.', file=sys.stderr)
        raise SystemExit(1)
