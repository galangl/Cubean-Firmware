import sys
import pytest
from cubean_roast_mcp.firmware import full_version

def test_version():
    assert full_version('0.11.21-stune9-obs-viewe-full') == (0,11,21)
    assert full_version('0.11.21-other-viewe-full') is None

@pytest.mark.skipif(sys.platform != 'win32', reason='Windows UI')
def test_cast_dialog(monkeypatch):
    from cubean_connect import desktop
    import tkinter as tk
    root = tk.Tk()
    try:
        app = desktop.Desktop(root, demo=True)
        app.host.set("192.168.8.194")
        urls = []
        monkeypatch.setattr(desktop.webbrowser, "open", urls.append)
        win = app.open_obs()
        root.update_idletasks()
        assert not urls
        for row in win.body.winfo_children():
            for button in row.winfo_children():
                if button.cget("text") == "Preview":
                    button.invoke()
        assert urls == ["http://192.168.8.194/cast"]
    finally:
        root.destroy()
