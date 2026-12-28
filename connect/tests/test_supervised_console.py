import sys
import pytest
from cubean_connect.supervised import Approval

plan = dict(controller="test", bootId="boot", session=1, controlEpoch=2, controlRevision=3,
            review_id="b"*24, mode="heat", model={"modelId":"a"*24},ready=True,blockers=[])
state = dict(controller_id="test",boot_id="boot",session=1,control_epoch=2,control_revision=3,
             fresh=True,running=True,can_control=True,fault=False,updating=False,
             outputs=dict(cooling_on=False,drum_on=True),state_key="test-key")


@pytest.mark.parametrize("mode",["heat","hybrid"])
def test_authorized_once(mode):
    calls = []
    def send(name, **kw):
        calls.append(name)
        if name == "get_roast_status":
            return state
        assert kw == dict(mode=mode,review_id=plan["review_id"],supervised=True,
                          reviewed=True,expected_state="test-key")
        return dict(action="arcStart",outcome="accepted",acknowledged_mode=mode,
                    acknowledged_model="a"*24)
    a = Approval(dict(plan,mode=mode),mode)
    assert "acknowledged" in a.start(True,send)
    with pytest.raises(ValueError):
        a.start(True,send)
    assert calls == ["get_roast_status","start_arc_profile"]


@pytest.mark.parametrize("change",[dict(fault=True),dict(fresh=False),dict(running=False),
    dict(session=2),dict(boot_id="other"),dict(controller_id="other"),dict(control_revision=4),
    dict(outputs={"drum_on":False,"cooling_on":False}),dict(outputs={"drum_on":True,"cooling_on":True})])
def test_interlock(change):
    def send(name):
        assert name == "get_roast_status"
        return {**state,**change}
    with pytest.raises(ValueError):
        Approval(plan,"heat").start(True,send)


def test_blocked_expired_or_lost():
    with pytest.raises(ValueError):
        Approval(dict(plan,ready=False),"heat")
    a = Approval(plan,"heat")
    with pytest.raises(ValueError):
        a.start(False,None)
    a.deadline = 0
    with pytest.raises(ValueError):
        a.start(True,None)
    a = Approval(plan,"heat")
    def fail(name,**kw):
        if name == "get_roast_status":
            return state
        raise TimeoutError()
    with pytest.raises(TimeoutError):
        a.start(True,fail)
    with pytest.raises(ValueError):
        a.start(True,fail)


@pytest.mark.skipif(sys.platform!="win32",reason="Windows UI")
def test_panel():
    import tkinter as tk
    from cubean_connect.desktop import Desktop
    root = tk.Tk()
    try:
        app = Desktop(root,demo=True)
        app.open_supervisor()
        panel = app.supervisor
        panel.request("heat")
        assert panel.start_button.instate(["disabled"])
        app.show_forecast(dict(ok=True,fresh=True,running=True,bt_c=150,elapsed_seconds=184))
        assert "150" in panel.status.get()
        app.show_forecast({})
        assert "No fresh" in panel.status.get()
        panel.close()
    finally:
        root.destroy()
