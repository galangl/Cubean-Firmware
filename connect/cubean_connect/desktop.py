"""Native desktop UI. All network and process work stays off the Tk thread."""
from __future__ import annotations
from collections import deque
from dataclasses import replace
import json
import os
from pathlib import Path
import queue
import subprocess
import sys
import threading
import tkinter as tk
from tkinter import ttk, messagebox
import webbrowser

from .core import ROOT, DATA, Settings, ConnectError, ConnectionManager, private_host, check_key, discover, redact
from . import __version__, winutil

FONT = 'Segoe UI' if os.name == 'nt' else 'Helvetica'
BG = '#111519'
PANEL = '#1c2228'
TEXT = '#f2eee6'
MUTED = '#a6afb8'
ACCENT = '#eaa35f'
GREEN = '#84d3ae'
AMBER = '#f0c578'
RED = '#f29393'


def first_crack_label(data):
    """Show the latest poll only. A microphone prompt never changes the timer."""
    if not data.get('ok') or not data.get('running'):
        return '', MUTED
    mark = (data.get('events_seconds') or {}).get('FC_START', -1)
    if type(mark) is int and mark >= 0:
        return f'First crack marked at {mark//60:02}:{mark%60:02}', GREEN
    if not data.get('fresh') or data.get('fault') or data.get('updating'):
        return '', MUTED
    info = data.get('first_crack') or {}
    status = info.get('status')
    if status in (None, 'not_reported'):
        return '', MUTED
    context = info.get('context') or {}
    notes = {'near_typical': 'Near typical BT', 'early_for_history': 'Below typical BT',
             'above_typical': 'Above typical BT', 'unstable_ror': 'Check RoR',
             'drive_change': 'Drive changed', 'check_mic': 'Check mic',
             'audio_only': 'Audio only'}
    prompt = status == 'candidate'
    label = {'candidate': 'Possible first crack', 'quiet': 'Mic quiet',
             'clipping': 'Mic clipping', 'unavailable': 'Mic unavailable',
             'armed': 'Armed', 'listening': 'Listening', 'settling': 'Settling',
             'off': 'Off', 'paused': 'Paused'}.get(status, 'Unavailable')
    parts = [label if prompt else 'First crack  ·  ' + label]
    count = info.get('pop_count') if prompt else context.get('pops')
    if type(count) is int and count > 0:
        parts.append(f'{count} pop' if count == 1 else f'{count} pops')
    note = notes.get(context.get('support'))
    if note:
        parts.append(note)
    if prompt:
        alert_ms = info.get('alert_ms')
        if type(alert_ms) is int:
            seconds = alert_ms // 1000
            parts.append(f'Alert {seconds//60:02}:{seconds%60:02}')
        parts.append('Check S31')
    elif status == 'listening' and info.get('sensitivity'):
        parts.append(info['sensitivity'])
    return '  ·  '.join(parts), AMBER if prompt or status in ('quiet', 'clipping', 'unavailable') else MUTED


def roast_state(data):
    if data.get('running'):
        return 'Roasting', int(data.get('elapsed_seconds', 0))
    if (data.get('automatic_control') or {}).get('preheating'):
        return 'Preheating', 0
    check = data.get('calibration_check') or {}
    if check and check.get('phase') not in ('failed', 'complete', 'cancelled'):
        return 'Calibrating', int(check.get('elapsed_s', 0))
    return ('Cooling' if data.get('outputs', {}).get('cooling_on') else 'Idle'), 0


def calibration_label(data):
    if (not data.get('ok') or not data.get('fresh') or data.get('fault') or
            data.get('updating') or data.get('running') or (data.get('automatic_control') or {}).get('active')):
        return '', MUTED
    check = data.get('calibration_check') or {}
    state = check.get('phase')
    if not state:
        return '', MUTED
    name = 'sTune PI' if check.get('stune') else 'Calibration'
    if state == 'review_verification':
        left = check.get('phase_remaining_s')
        if (check.get('review_required') is True and check.get('candidate_ready') is True
                and type(left) is int and left > 0):
            hint = 'Verify starts heat' if check.get('can_verify') is True else 'Verify unavailable'
            return f'REVIEW REQUIRED  ·  {left} s left at read  ·  S31 Review / results  ·  {hint}', AMBER
        return f'{name} review  ·  Check current status on the S31', MUTED
    if state == 'failed':
        if check.get('baseline_trend_exceeded'):
            trend = check['baseline_c_per_min']
            return f'{name} baseline {trend:+.2f} °C/min  ·  Export test data and let BT stabilize before retry', AMBER
        if check.get('held_off_exceeded'):
            error, limit = check['held_off_rmse_c'], check['rmse_limit_c']
            return f'{name} failed  ·  Heater-off RMSE {error:.4f} °C  ·  Limit {limit:.4f} °C  ·  Export test data', AMBER
        if check.get('review_expired'):
            return f'{name} review expired  ·  No verification or save  ·  Export test data', AMBER
        return f'{name} failed  ·  Check S31 and export test data', AMBER
    if state in ('complete', 'cancelled'):
        return f'Last {name} test  ·  {state}', MUTED
    fields = [name, state.replace('_', ' ').capitalize()]
    if 'planned_heat_pct' in check:
        fields.append(f"Planned step {check['planned_heat_pct']:g}%")
    if 'commanded_pulse_pct' in check:
        fields.append(f"Pulse setting {check['commanded_pulse_pct']:g}%")
    return '  ·  '.join(fields), MUTED


def arc_label(data):
    if not data.get('ok'):
        return 'Waiting for a fresh screen connection.'
    x = data.get('arc_status') or {}
    if not x.get('available'):
        return 'ARC needs VIEWE Full 0.10.0 with forecast support.'
    if not data.get('fresh') or data.get('fault') or data.get('updating'):
        return 'ARC unavailable. Check BT and controller status on the S31.'
    if x.get('profile_state') == 'paused':
        return 'Profile paused. Check the heat setting on the S31.'
    if x.get('predictive_profile_running'):
        mode = 'Hybrid' if x.get('mode') == 'hybrid' else 'Predictive heat'
        fields = [mode, 'Evaluating corrections' if x.get('evaluating_corrections') else 'Standard profile active']
    else:
        fields = ['ARC observer', 'Model loaded' if x.get('model_loaded') else 'No model loaded']
    if data.get('running') and isinstance(x.get('bt_30s_c'), (int,float)):
        label = 'Model' if x.get('forecast_source') == 'model_held_outputs' else 'Trend'
        fields.append(f"{label} in 30 s  {x['bt_30s_c']:.1f} °C")
        if isinstance(x.get('forecast_gap_c'), (int,float)):
            fields.append(f"Gap  {x['forecast_gap_c']:+.1f} °C")
    return '   ·   '.join(fields)


class Desktop:
    def __init__(self, root, demo=False, startup=False):
        self.root, self.demo = root, demo
        self.settings = Settings(host='192.168.8.194') if demo else Settings.load()
        self.events = queue.Queue()
        self.logs = deque(maxlen=240)
        self.memory_key = ''
        self.scan_cancel = threading.Event()
        self.manager = ConnectionManager(lambda kind, data: self.events.put((kind, data)))
        self.tray = winutil.Tray(ROOT / 'cubean.ico', lambda action: self.events.put(('tray', action)))
        self.error_visible = False
        self.last_status = {}
        self.announced_review = None
        self.review_timer = None
        self.closing = False
        self.details_window = None
        root.title(f'Cubean Connect {__version__}')
        root.configure(bg=BG)
        root.geometry('920x690')
        root.minsize(820, 660)
        if os.name == 'nt':
            try:
                root.iconbitmap(str(ROOT / 'cubean.ico'))
            except tk.TclError:
                pass
        self.styles()
        root.protocol('WM_DELETE_WINDOW', self.hide)
        self.build()
        def resize(event):
            if event.widget is root:
                self.phase.configure(wraplength=max(400, event.width - 56))
                for _title, detail in self.cards.values():
                    detail.configure(wraplength=max(160, (event.width - 56) // 3 - 50))
        root.bind('<Configure>', resize)
        root.after(100, self.tick)
        if self.settings.connect_on_start and not demo:
            root.after(600, self.connect)
        if startup:
            root.after(1200, self.hide)

    def styles(self):
        s = ttk.Style(self.root)
        s.theme_use('clam')
        s.configure('.', background=BG, foreground=TEXT, font=(FONT, 10))
        s.configure('TFrame', background=BG)
        s.configure('Panel.TFrame', background=PANEL)
        s.configure('TLabel', background=BG, foreground=TEXT)
        s.configure('Panel.TLabel', background=PANEL)
        s.configure('Muted.TLabel', foreground=MUTED)
        s.configure('TButton', background='#29323b', foreground=TEXT, borderwidth=0, padding=(14, 10))
        s.map('TButton', background=[('active', '#35414d'), ('disabled', '#232a30')], foreground=[('disabled', '#727d87')])
        s.configure('Accent.TButton', background=ACCENT, foreground='#21170f', font=(FONT, 11, 'bold'))
        s.map('Accent.TButton', background=[('active', '#f7b879'), ('disabled', '#5f5143')])
        s.configure('TEntry', fieldbackground='#101519', foreground=TEXT, insertcolor=TEXT, padding=9, bordercolor='#46515b')
        s.map('TEntry', fieldbackground=[('disabled', '#242a30')])
        s.configure('TCheckbutton', background=BG, foreground=TEXT, padding=5)
        s.map('TCheckbutton', background=[('active', BG)])
        s.configure('TSeparator', background='#333e47')

    def build(self):
        body = ttk.Frame(self.root, padding=28)
        body.pack(fill='both', expand=True)
        top = ttk.Frame(body)
        top.pack(fill='x')
        ttk.Label(top, text=f'CUBEAN   /   {__version__}', font=(FONT, 11, 'bold'), foreground=ACCENT).pack(anchor='w')
        ttk.Label(top, text='Your screen, connected.', font=(FONT, 24, 'bold')).pack(anchor='w', pady=(6, 3))
        self.arc_line = ttk.Label(top, text='Connect your roaster screen and ChatGPT.', style='Muted.TLabel')
        self.arc_line.pack(anchor='w')
        self.forecast_text = tk.StringVar(value="Waiting for an active roast")
        self.forecast_timer = None
        self.obs_relay = None
        self.forecast_window = None
        self.supervisor = None
        ttk.Button(top, text="Supervise", command=self.open_supervisor).place(relx=1, x=-112, y=2, anchor="ne")
        ttk.Button(top, text="Forecast", command=self.open_forecast).place(relx=1, x=-2, y=2, anchor="ne")
        cards = ttk.Frame(body)
        cards.pack(fill='x', pady=(19, 16))
        self.cards = {}
        for col, (name, heading) in enumerate((('screen', 'SCREEN'), ('temperature', 'TEMPERATURE'), ('tunnel', 'CHATGPT TUNNEL'))):
            cards.columnconfigure(col, weight=1, uniform='cards')
            box = ttk.Frame(cards, style='Panel.TFrame', padding=18)
            box.grid(row=0, column=col, sticky='nsew', padx=(0 if col == 0 else 7, 0 if col == 2 else 7))
            ttk.Label(box, text=heading, style='Panel.TLabel', foreground=MUTED, font=(FONT, 9, 'bold')).pack(anchor='w')
            title = ttk.Label(box, text='Not connected', style='Panel.TLabel', font=(FONT, 17, 'bold'))
            title.pack(anchor='w', pady=(12, 5))
            detail = ttk.Label(box, text='Connect to check', style='Panel.TLabel', foreground=MUTED, wraplength=220)
            detail.pack(anchor='w')
            self.cards[name] = title, detail
        controls = ttk.Frame(body, style='Panel.TFrame', padding=20)
        controls.pack(fill='x')
        ttk.Label(controls, text='Your screen', style='Panel.TLabel', font=(FONT, 11, 'bold')).grid(row=0, column=0, sticky='w')
        self.device_label = ttk.Label(controls, text=self.settings.controller_id or 'Find your screen or enter its IP', style='Panel.TLabel', foreground=MUTED)
        self.device_label.grid(row=0, column=1, columnspan=2, sticky='e')
        controls.columnconfigure(0, weight=1)
        self.host = tk.StringVar(value=self.settings.host)
        self.host_entry = ttk.Entry(controls, textvariable=self.host)
        self.host_entry.grid(row=1, column=0, sticky='ew', pady=(10, 0), padx=(0, 10))
        self.find_button = ttk.Button(controls, text='Find screen', command=self.find_screen)
        self.find_button.grid(row=1, column=1, pady=(10, 0))
        self.settings_button = ttk.Button(controls, text='Connection settings', command=self.configure)
        self.settings_button.grid(row=1, column=2, pady=(10, 0), padx=(10, 0))
        self.phase = ttk.Label(body, text='Ready when you are. Click Connect to begin.', foreground=MUTED, wraplength=820)
        self.phase.pack(fill='x', pady=(18, 14))
        actions = ttk.Frame(body)
        actions.pack(fill='x')
        self.connect_button = ttk.Button(actions, text='Connect', style='Accent.TButton', command=self.connect)
        self.connect_button.pack(side='left')
        ttk.Button(actions, text='Open roast dashboard', command=self.open_dashboard).pack(side='left', padx=10)
        ttk.Button(actions, text='Open ChatGPT', command=lambda: webbrowser.open('https://chatgpt.com/')).pack(side='left')
        ttk.Separator(body).pack(fill='x', pady=(16, 11))
        self.roast = ttk.Label(body, text='Live readings appear here after connecting.', style='Muted.TLabel')
        self.roast.pack(anchor='w')
        self.crack_line = ttk.Label(body, text='', style='Muted.TLabel')
        self.crack_line.pack(anchor='w', pady=(3, 0))
        ttk.Label(body, text='Disconnect closes this connection. Roast controls continue on the screen.', style='Muted.TLabel').pack(anchor='w', pady=(8, 0))
        footer = ttk.Frame(body)
        footer.pack(side='bottom', fill='x', pady=(15, 0))
        ttk.Button(footer, text='Learning review', command=lambda: webbrowser.open('http://127.0.0.1:8880/review')).pack(side='left', padx=10)
        ttk.Button(footer, text='Details', command=self.show_details).pack(side='left')
        ttk.Button(footer, text='Add desktop shortcut', command=self.shortcut).pack(side='left', padx=10)
        ttk.Button(footer, text='OBS', command=self.open_obs).pack(side='left')
        ttk.Button(footer, text='Exit', command=self.exit).pack(side='right')
        if self.demo:
            self.phase.configure(text='Preview - no screen or tunnel is contacted.')
            self.card('screen', 'Connected', 'Cubean-4f42 | Full 0.9.0', 'good')
            self.card('temperature', 'Waiting for BT', 'No fresh temperature reading', 'waiting')
            self.card('tunnel', 'Connected', 'Recent OpenAI poll accepted', 'good')
            self.roast.configure(text='Idle  |  Heat setting 0%  |  Fan setting 0%  |  Drum off  |  Cooling off')

    def card(self, name, title, detail, state='waiting'):
        label, description = self.cards[name]
        label.configure(text=title, foreground={'good': GREEN, 'waiting': AMBER, 'error': RED}.get(state, MUTED))
        description.configure(text=detail)

    def busy(self, active):
        for widget in (self.host_entry, self.find_button, self.settings_button):
            widget.configure(state='disabled' if active else 'normal')
        self.connect_button.configure(text='Disconnect' if active else 'Connect', state='normal')

    def connect(self):
        if self.demo:
            return
        if self.manager.active:
            self.manager.disconnect()
            self.phase.configure(text='Disconnecting...', foreground=MUTED)
            self.connect_button.configure(state='disabled')
            return
        try:
            host = private_host(self.host.get())
        except ConnectError as exc:
            self.phase.configure(text=str(exc), foreground=AMBER)
            self.host_entry.focus_set()
            return
        try:
            if host != self.settings.host:
                # Keep the saved identity on an address edit to prevent silently switching roasters.
                self.settings.host = host
            self.settings.validate()
            key = self.memory_key or winutil.load_key()
            check_key(key)
            self.settings.save()
        except (ConnectError, OSError) as exc:
            self.phase.configure(text=str(exc), foreground=AMBER)
            self.configure()
            return
        self.error_visible = False
        for name in self.cards:
            self.card(name, 'Connecting', 'Checking connection...')
        self.busy(True)
        self.manager.start(replace(self.settings), key)

    def open_obs(self):
        try:
            host = private_host(self.host.get())
        except ConnectError as exc:
            messagebox.showinfo('OBS browser source', str(exc), parent=self.root)
            return
        from .obs_relay import Relay
        try:
            if self.obs_relay and self.obs_relay.host != host:
                self.obs_relay.close()
                self.obs_relay = None
            if not self.obs_relay:
                self.obs_relay = Relay(host)
        except OSError:
            messagebox.showerror('OBS', 'Local port 8891 unavailable. Close the other relay and try again.', parent=self.root)
            return
        url = self.obs_relay.url
        active = self.last_status.get('firmware') in ('0.11.22-stune9-hd-viewe-full','0.11.23-drop1-hd-viewe-full')
        popup = self.popup('OBS browser source',
            ('Casting firmware detected.' if active else 'Native mode requires S31 HD 0.11.22 or Drop 0.11.23.') +
            ' Use OBS on this PC at 800 × 480. Click OBS once after each Connect restart. '
            'Replace the old direct URL everywhere. Close any direct /cast previews.')
        relay = self.obs_relay
        meter = ttk.Label(popup.body, text='Waiting for OBS', style='Muted.TLabel')
        meter.pack(anchor='w', pady=6)
        def refresh_meter():
            if relay is not self.obs_relay:
                meter.configure(text='Relay stopped')
                return
            import time
            idle = time.monotonic() >= relay.until
            text = 'Waiting for viewer' if idle else (getattr(relay.reader,'details','') if relay.state=='Live' else relay.state)
            meter.configure(text=text)
            popup.after(1000, refresh_meter)
        refresh_meter()
        field = ttk.Entry(popup.body, width=52)
        field.insert(0, url)
        field.configure(state='readonly')
        field.pack(fill='x')
        row = ttk.Frame(popup.body)
        row.pack(fill='x', pady=(16,0))
        def copy():
            self.root.clipboard_clear()
            self.root.clipboard_append(url)
            copy_btn.configure(text='Copied')
        copy_btn = ttk.Button(row, text='Copy URL', command=copy)
        copy_btn.pack(side='left')
        ttk.Button(row, text='Preview', command=lambda:webbrowser.open(url)).pack(side='left', padx=8)
        ttk.Button(row, text='Close', command=popup.destroy).pack(side='right')
        ttk.Label(popup.body, text='Read-only • Delayed means you are seeing a previous frame. Hide sensitive settings.',
                  style='Muted.TLabel').pack(anchor='w', pady=(12,0))
        return popup

    def open_dashboard(self):
        try:
            host = private_host(self.host.get())
            webbrowser.open(f'http://{host}/')
        except ConnectError as exc:
            messagebox.showinfo('Screen address', str(exc), parent=self.root)

    def find_screen(self):
        if self.demo:
            return
        self.scan_cancel.clear()
        self.find_button.configure(state='disabled', text='Searching...')
        self.connect_button.configure(state='disabled')
        self.phase.configure(text='Looking for Cubean screens on your local network...', foreground=MUTED)
        host = self.host.get()
        def run():
            try:
                self.events.put(('discovered', discover(host, self.scan_cancel)))
            except Exception as exc:
                self.events.put(('log', redact(str(exc))))
                self.events.put(('discovered', []))
        threading.Thread(target=run, daemon=True).start()

    def choose_screen(self, devices):
        self.find_button.configure(state='normal', text='Find screen')
        self.connect_button.configure(state='normal')
        if not devices:
            self.phase.configure(text='No screen found. Check that the screen and PC are on the same Wi-Fi, or enter the IP from the screen’s Network page.', foreground=AMBER)
            return
        popup = self.popup('Choose your screen', 'Select the Cubean screen you want to connect.')
        for device in devices:
            def select(item=device):
                self.settings.host, self.settings.controller_id = item['host'], item['controller_id']
                self.host.set(item['host'])
                self.device_label.configure(text=item['controller_id'])
                self.settings.save()
                self.phase.configure(text='Screen selected. Click Connect when ready.', foreground=MUTED)
                popup.destroy()
            ttk.Button(popup.body, text=f"{device['controller_id']}    {device['host']}    {device['version']}", command=select).pack(fill='x', pady=6)

    def popup(self, title, subtitle):
        popup = tk.Toplevel(self.root)
        popup.title(title)
        popup.configure(bg=BG)
        popup.transient(self.root)
        popup.resizable(False, False)
        popup.body = ttk.Frame(popup, padding=24)
        popup.body.pack(fill='both', expand=True)
        ttk.Label(popup.body, text=title, font=(FONT, 17, 'bold')).pack(anchor='w')
        ttk.Label(popup.body, text=subtitle, style='Muted.TLabel', wraplength=580).pack(anchor='w', pady=(6, 18))
        return popup

    def configure(self):
        if self.manager.active:
            return
        popup = self.popup('Connection settings', 'Your existing tunnel and ChatGPT plugin can stay as they are.')
        frame = popup.body
        ttk.Label(frame, text='Tunnel ID').pack(anchor='w')
        tunnel = tk.StringVar(value=self.settings.tunnel_id)
        ttk.Entry(frame, textvariable=tunnel, width=66).pack(fill='x', pady=(5, 10))
        ttk.Button(frame, text='Open OpenAI tunnel settings', command=lambda: webbrowser.open('https://platform.openai.com/settings/organization/tunnels')).pack(anchor='w', pady=(0, 14))
        try:
            saved = bool(winutil.load_key()) if os.name == 'nt' else False
        except OSError:
            saved = False
        ttk.Label(frame, text='Secret key' + (' - saved securely; leave blank to keep it' if saved else ' - enter once')).pack(anchor='w')
        key = tk.StringVar()
        entry = ttk.Entry(frame, textvariable=key, show='*', width=66)
        entry.pack(fill='x', pady=(5, 6))
        note = tk.StringVar(value='Use the Copy button in OpenAI’s new-secret-key popup.')
        ttk.Label(frame, textvariable=note, style='Muted.TLabel', wraplength=580).pack(anchor='w')
        def paste(_event=None):
            try:
                key.set(popup.clipboard_get().strip())
                note.set(f'{len(key.get())} characters entered')
                entry.icursor('end')
            except tk.TclError:
                note.set('Copy the full secret key first, then click Paste key.')
            return 'break'
        entry.bind('<<Paste>>', paste)
        row = ttk.Frame(frame)
        row.pack(fill='x', pady=8)
        ttk.Button(row, text='Paste key', command=paste).pack(side='left')
        ttk.Button(row, text='Open API keys', command=lambda: webbrowser.open('https://platform.openai.com/settings/organization/api-keys')).pack(side='left', padx=10)
        remember = tk.BooleanVar(value=True)
        ttk.Checkbutton(frame, text='Remember key securely on this Windows account', variable=remember).pack(anchor='w', pady=(5, 4))
        autoconnect = tk.BooleanVar(value=self.settings.connect_on_start)
        startup = tk.BooleanVar(value=self.settings.start_with_windows)
        ttk.Checkbutton(frame, text='Connect automatically when I open Cubean Connect', variable=autoconnect).pack(anchor='w')
        ttk.Checkbutton(frame, text='Start Cubean Connect when I sign in to Windows', variable=startup).pack(anchor='w')
        error = ttk.Label(frame, text='', foreground=RED, wraplength=580)
        error.pack(anchor='w', pady=8)
        def save():
            try:
                updated = replace(self.settings, host=private_host(self.host.get()), tunnel_id=tunnel.get().strip(),
                                  start_with_windows=startup.get(), connect_on_start=autoconnect.get())
                updated.validate()
                secret = check_key(key.get()) if key.get().strip() else ''
                if secret and remember.get():
                    winutil.save_key(secret)
                elif secret and os.name == 'nt':
                    winutil.forget_key()
                if updated.start_with_windows != self.settings.start_with_windows:
                    winutil.set_startup(updated.start_with_windows, ROOT)
                updated.save()
                if secret:
                    self.memory_key = secret
                self.settings = updated
                key.set('')
                popup.destroy()
                self.phase.configure(text='Settings saved. Click Connect when ready.', foreground=MUTED)
            except (OSError, ConnectError) as exc:
                error.configure(text=str(exc))
        def forget():
            try:
                winutil.forget_key()
                self.memory_key = ''
                key.set('')
                note.set('Saved key removed from Windows Credential Manager.')
            except OSError as exc:
                error.configure(text=str(exc))
        buttons = ttk.Frame(frame)
        buttons.pack(fill='x', pady=(5, 0))
        ttk.Button(buttons, text='Save settings', style='Accent.TButton', command=save).pack(side='left')
        ttk.Button(buttons, text='Forget saved key', command=forget).pack(side='left', padx=10)
        ttk.Button(buttons, text='Cancel', command=popup.destroy).pack(side='right')

    def shortcut(self):
        if self.demo:
            return
        try:
            winutil.desktop_shortcut(ROOT)
            self.phase.configure(text='Cubean Connect was added to your desktop. Keep this app folder in its current location.', foreground=GREEN)
        except (OSError, subprocess.SubprocessError) as exc:
            self.phase.configure(text=str(exc), foreground=RED)

    def show_details(self):
        if self.details_window is not None and self.details_window.winfo_exists():
            self.details_window.lift()
            return
        popup = self.popup('Connection details', 'Recent diagnostic messages. Secret keys are removed from this view.')
        popup.resizable(True, True)
        self.details_window = popup
        self.detail_text = tk.Text(popup.body, width=100, height=22, bg='#0d1115', fg=TEXT, wrap='word', font=('Consolas', 9))
        self.detail_text.pack(fill='both', expand=True)
        self.detail_text.insert('end', '\n'.join(self.logs))
        self.detail_text.configure(state='disabled')
        ttk.Button(popup.body, text='Open tunnel diagnostics', command=lambda: webbrowser.open('http://127.0.0.1:8080/ui')).pack(anchor='w', pady=(12, 0))

    def show_advisory(self, data):
        if self.review_timer is not None:
            self.root.after_cancel(self.review_timer)
            self.review_timer = None
        label, color = first_crack_label(data) if data.get("running") else calibration_label(data)
        review = label.startswith('REVIEW REQUIRED')
        self.crack_line.configure(text=label, foreground=color, font=(FONT, 10, 'bold' if review else 'normal'))
        if review:
            check = data['calibration_check']
            key = (data.get('controller_id'), data.get('boot_id'), check.get('run_id'))
            if key != self.announced_review:
                self.announced_review = key
                self.root.bell()
            # Clear the sample if polling stalls or the sampled window closes.
            def clear():
                self.review_timer = None
                self.crack_line.configure(text='Check live review status on the S31.', foreground=MUTED)
            self.review_timer = self.root.after(min(12, check['phase_remaining_s']) * 1000, clear)

    def open_supervisor(self):
        from .supervised import Console
        if self.supervisor and self.supervisor.win.winfo_exists():
            self.supervisor.win.lift()
            return
        self.supervisor = Console(self)

    def open_forecast(self):
        if self.forecast_window and self.forecast_window.winfo_exists():
            self.forecast_window.lift()
            return
        win = self.forecast_window = tk.Toplevel(self.root)
        win.title("Cubean | Live forecast")
        box = ttk.Frame(win, padding=20)
        box.pack(fill="both", expand=True)
        ttk.Label(box, text="Bean temperature and RoR", font=(FONT, 15, "bold")).pack(anchor="w")
        ttk.Label(box, textvariable=self.forecast_text, font=("Consolas", 12),
                  width=46, wraplength=435, justify="left").pack(anchor="w", pady=14)
        ttk.Label(box, text="Updates with Connect polls. Trend assumes no new adjustments.").pack(anchor="w")

    def show_forecast(self, data):
        if self.supervisor and self.supervisor.win.winfo_exists():
            self.supervisor.poll(data)
        if self.forecast_timer is not None:
            self.root.after_cancel(self.forecast_timer)
            self.forecast_timer = None
        fc = data.get("forecast") or {}
        if not data.get("ok") or not fc.get("available"):
            self.forecast_text.set(fc.get("reason", "Waiting for fresh telemetry"))
            return
        lines = [f"Graph time {fc['as_of_s']} s", "", " Ahead        BT         RoR"]
        for p in fc["points"]:
            lines.append(f" +{p['ahead_s']:2} s   {p['bt_c']:7.2f} °C   {p['ror_c_per_min']:6.2f} °C/min")
        self.forecast_text.set("\n".join(lines))
        self.forecast_timer = self.root.after(12000, self.expire_forecast)

    def expire_forecast(self):
        self.forecast_timer = None
        self.forecast_text.set("Forecast expired. Waiting for a fresh poll.")

    def tick(self):
        try:
            for _ in range(300):
                kind, data = self.events.get_nowait()
                if kind == 'supervised':
                    console, action, result = data
                    if console.win.winfo_exists():
                        console.finish(action, result)
                elif kind == 'log':
                    self.logs.append(data)
                    if self.details_window is not None and self.details_window.winfo_exists():
                        self.detail_text.configure(state='normal')
                        self.detail_text.delete('1.0', 'end')
                        self.detail_text.insert('end', '\n'.join(self.logs))
                        self.detail_text.see('end')
                        self.detail_text.configure(state='disabled')
                elif kind == 'phase' and not self.error_visible:
                    self.phase.configure(text=data, foreground=MUTED)
                elif kind == 'error':
                    self.error_visible = True
                    self.phase.configure(text=data, foreground=RED)
                elif kind == 'settings':
                    self.settings = data
                    self.host.set(data.host)
                    self.device_label.configure(text=data.controller_id)
                elif kind == 'discovered':
                    self.choose_screen(data)
                elif kind == 'stopped':
                    self.busy(False)
                    self.show_forecast({})
                    self.last_status = {}
                    self.arc_line.configure(text='Connect your roaster screen and ChatGPT.')
                    self.show_advisory({})
                    for name in self.cards:
                        self.card(name, 'Disconnected', 'Click Connect to check', 'idle')
                    self.roast.configure(text='No current readings. Roast controls continue on the screen.')
                    if not self.error_visible:
                        self.phase.configure(text='Disconnected. Your screen controls are unchanged.', foreground=MUTED)
                elif kind == 'status':
                    self.show_forecast(data)
                    self.last_status = data
                    self.arc_line.configure(text=arc_label(data))
                    self.show_advisory(data)
                    if data.get('ok'):
                        version = data.get('firmware','').removesuffix('-viewe-full')
                        self.card('screen', 'Connected', '  ·  '.join(filter(None, [self.settings.controller_id,version])), 'good')
                        fresh, bt = data.get('fresh'), data.get('bt_c')
                        self.card('temperature', f'{bt:.1f} C' if fresh and isinstance(bt, (int, float)) else 'Waiting for BT',
                                  'Fresh bean-temperature reading' if fresh else 'No fresh temperature reading', 'good' if fresh else 'waiting')
                        outputs = data.get('outputs', {})
                        state, timer = roast_state(data)
                        self.roast.configure(text=f"{state}  {timer//60:02}:{timer%60:02}  |  Heat {outputs.get('heat_percent', 0):g}%  |  Fan {outputs.get('fan_percent', 0):g}%  |  Drum {'on' if outputs.get('drum_on') else 'off'}  |  Cooling {'on' if outputs.get('cooling_on') else 'off'}  (settings)")
                        if data.get('fault'):
                            self.phase.configure(text='The screen reports a fault. Check the screen for details.', foreground=RED)
                    else:
                        self.card('screen', 'Waiting for screen', data.get('message', 'Check power and Wi-Fi.'), 'waiting')
                        self.card('temperature', 'Unavailable', 'Waiting for fresh readings', 'waiting')
                        self.roast.configure(text='No current readings. Previously shown settings may have changed.')
                elif kind == 'tunnel':
                    state, title, detail = data
                    self.card('tunnel', title, detail, state)
                    if not self.error_visible:
                        if self.last_status.get('fault'):
                            self.phase.configure(text='The screen reports a fault. Check the screen for details.', foreground=RED)
                        elif state == 'good' and not self.last_status.get('ok'):
                            self.phase.configure(text='ChatGPT tunnel is connected. Waiting for your screen; check its power and Wi-Fi.', foreground=AMBER)
                        elif state == 'good' and self.last_status.get('ok') and not self.last_status.get('fresh'):
                            self.phase.configure(text='ChatGPT is connected. The screen is waiting for a fresh bean-temperature reading before normal adjustments.', foreground=AMBER)
                        else:
                            self.phase.configure(text='Connected. In ChatGPT, select @Cubean Roast Control to request a reading or adjustment.' if state == 'good' else detail, foreground=GREEN if state == 'good' else MUTED)
                elif kind == 'tray':
                    if data == 'show':
                        self.root.deiconify()
                        self.root.lift()
                    elif data == 'disconnect':
                        self.manager.disconnect()
                    elif data == 'exit':
                        self.exit()
        except queue.Empty:
            pass
        if self.closing and not self.manager.active:
            self.manager.job.close()
            self.root.destroy()
            return
        self.root.after(100, self.tick)

    def hide(self):
        if self.tray.ready.is_set() and self.tray.hwnd:
            self.root.withdraw()
        else:
            self.root.iconify()

    def exit(self):
        if self.obs_relay:
            self.obs_relay.close()
            self.obs_relay = None
        self.closing = True
        self.scan_cancel.set()
        self.manager.disconnect()
        self.tray.close()
        self.root.deiconify()
        self.phase.configure(text='Closing the connection...', foreground=MUTED)


def main():
    if sys.version_info < (3, 11):
        root = tk.Tk()
        root.withdraw()
        messagebox.showerror('Python update needed', 'Cubean Connect needs Python 3.11 or newer.')
        return
    demo = '--demo' in sys.argv
    root = tk.Tk()
    if os.name == 'nt' and not demo:
        handle, existing = winutil.instance_mutex()
        root._instance_handle = handle
        if existing:
            root.withdraw()
            messagebox.showinfo('Cubean Connect', 'Cubean Connect is already open. Use its icon near the Windows clock to show the window.')
            root.destroy()
            return
    Desktop(root, demo=demo, startup='--startup' in sys.argv)
    root.mainloop()


if __name__ == '__main__':
    main()
