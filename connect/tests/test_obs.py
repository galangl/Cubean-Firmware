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
        assert urls == ["http://127.0.0.1:8891/cast/"]
    finally:
        if getattr(app,'obs_relay',None):
            app.obs_relay.close()
        root.destroy()


def test_shared_feed_and_stale_frame():
    import time
    from http.client import HTTPConnection
    from cubean_connect.obs_relay import Relay, SIZE
    calls = []
    def reader(host):
        calls.append(host)
        if len(calls)==2:
            return None, 'Display busy'
        return bytes([len(calls)])*SIZE,'Live'
    relay = Relay('192.168.8.194',0,reader)
    def get(path='/cast/frame',headers=None):
        conn = HTTPConnection('127.0.0.1',relay.http.server_port,timeout=3)
        try:
            conn.request('GET',path,headers=headers or {})
            r = conn.getresponse()
            return r.status,r.read(),r.getheader('X-Frame'),r.getheader('X-State')
        finally:
            conn.close()
    try:
        assert get('/cast/')[0] == 200 and not calls
        assert get('/cast/frame',{'Origin':'https://example.org'})[0]==403
        assert get('/cast/frame',{'Host':'example.org'})[0]==403
        assert get('/ws')[0]==404 and not calls
        def wait_for(state, byte):
            for _ in range(80):
                code,data,stamp,status = get()
                if code==200 and state==status and data[0]==byte:
                    assert len(data)==SIZE
                    return stamp
                time.sleep(.05)
            raise AssertionError(state)
        stamp = wait_for('Live',1)
        for _ in range(4):
            assert get()[2]==stamp
        assert len(calls)==1
        assert wait_for('Display busy',1)==stamp
        assert wait_for('Live',3)!=stamp
        time.sleep(2)
        n=len(calls)
        time.sleep(1)
        assert len(calls)==n
    finally:
        relay.close()

def test_native_lossless():
    from cubean_connect.obs_relay import decode,NATIVE,PAGE
    assert b'width=800 height=480' in PAGE
    data = bytes([255,3,2,1])*2999 + bytes([127])+bytes(range(128))*3
    pixels=bytes([3,2,1])*(128*2999)+bytes(range(128))*3
    assert decode(data,'rle1','0')==pixels
    assert decode(data,'rle1','1')==decode(pixels,'bgr','1')
    assert decode(data,'rle1','1')[:3]==pixels[-3:]
    for bad in [data[:-1],data+b'x',data*2,b'']:
        with pytest.raises(ValueError):
            decode(bad,'rle1','0')
