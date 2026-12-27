"""Run with a local test display; never contacts a controller or real account."""
import os
import tkinter as tk
from tkinter import ttk
from unittest.mock import Mock

import pytest

from cubean_connect.desktop import Desktop

pytestmark = pytest.mark.skipif(not os.getenv('DISPLAY'), reason='A test display is required')


@pytest.fixture
def ui():
    root = tk.Tk()
    app = Desktop(root, demo=True)
    root.update()
    yield app
    for event in root.tk.call('after', 'info'):
        root.after_cancel(event)
    root.destroy()


def test_disconnected_readings_are_not_left_live(ui):
    ui.events.put(('status', {'ok': False, 'message': 'Disconnected'}))
    ui.events.put(('tunnel', ('good', 'Connected', 'Recent poll accepted')))
    ui.tick()
    assert ui.cards['temperature'][0].cget('text') == 'Unavailable'
    assert 'No current readings' in ui.roast.cget('text')
    assert 'Waiting for your screen' in ui.phase.cget('text')


def test_missing_temperature_remains_distinct_from_connected_tunnel(ui):
    ui.events.put(('status', {'ok': True, 'fresh': False, 'outputs': {}}))
    ui.events.put(('tunnel', ('good', 'Connected', 'Recent poll accepted')))
    ui.tick()
    assert ui.cards['screen'][0].cget('text') == 'Connected'
    assert ui.cards['temperature'][0].cget('text') == 'Waiting for BT'
    assert 'fresh bean-temperature' in ui.phase.cget('text')


def test_fault_is_not_hidden_by_good_tunnel(ui):
    ui.events.put(('status', {'ok': True, 'fresh': True, 'bt_c': 120, 'fault': True, 'outputs': {}}))
    ui.events.put(('tunnel', ('good', 'Connected', 'Recent poll accepted')))
    ui.tick()
    assert 'fault' in ui.phase.cget('text')


def test_setup_errors_are_kept_visible_after_process_cleanup(ui):
    ui.events.put(('error', 'Key rejected. Replace the secret key.'))
    ui.events.put(('stopped', None))
    ui.tick()
    assert 'Key rejected' in ui.phase.cget('text')
    assert ui.connect_button.cget('text') == 'Connect'


def test_preview_buttons_do_not_start_roaster_connections(ui, monkeypatch):
    runner = Mock()
    monkeypatch.setattr(ui.manager, 'start', runner)
    ui.connect()
    ui.find_screen()
    runner.assert_not_called()


def test_settings_paste_replaces_key_and_stays_masked(ui):
    ui.configure()
    popup = next(w for w in ui.root.winfo_children() if isinstance(w, tk.Toplevel))
    entries = [w for w in popup.body.winfo_children() if isinstance(w, ttk.Entry)]
    entry = next(w for w in entries if w.cget('show') == '*')
    ui.root.clipboard_clear()
    ui.root.clipboard_append('sk-test-OnlyFakeKey')
    entry.event_generate('<<Paste>>')
    entry.event_generate('<<Paste>>')
    ui.root.update()
    assert entry.get() == 'sk-test-OnlyFakeKey'
    assert entry.cget('show') == '*'


def test_arc_status_is_versioned_and_clears(ui):
    assert '0.4.11' in ui.root.title()
    ui.root.geometry('820x660')
    packet=dict(ok=True,fresh=True,running=True,bt_c=185.5,firmware='0.10.0-viewe-full',outputs={},
                arc_status=dict(available=True,mode='hybrid',profile_state='running',predictive_profile_running=True,
                                evaluating_corrections=True,forecast_source='model_held_outputs',
                                bt_30s_c=190.1,forecast_gap_c=1.5))
    ui.events.put(('status',packet))
    ui.tick()
    ui.root.update()
    assert 'Hybrid' in ui.arc_line.cget('text') and '190.1' in ui.arc_line.cget('text')
    assert ui.arc_line.winfo_reqwidth()<=ui.arc_line.winfo_width()
    assert '0.10.0' in ui.cards['screen'][1].cget('text')
    ui.events.put(('status',dict(packet,fresh=False)))
    ui.tick()
    assert '190.1' not in ui.arc_line.cget('text')
    ui.events.put(('stopped',None))
    ui.tick()
    assert 'Hybrid' not in ui.arc_line.cget('text')
