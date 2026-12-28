"""Operator-initiated supervised profile console. Only the S31 runs the loop."""
import json
import threading
import time
import tkinter as tk
from tkinter import ttk, messagebox
from tkinter.scrolledtext import ScrolledText

from .core import request_json, MCP_PORT, ConnectError


def call(name, **args):
    packet = request_json(f"http://127.0.0.1:{MCP_PORT}/mcp",
                          {"jsonrpc":"2.0", "id":1, "method":"tools/call",
                           "params":{"name":name, "arguments":args}}, timeout=6)
    result = packet.get("result", {})
    value = result.get("structuredContent") or {}
    if result.get("isError") or value.get("ok") is not True:
        raise ConnectError(str(value.get("message", "No verified response. Check the S31."))[:300])
    return value


class Approval:
    """One attempt, including timeout or rejection. Firmware also rechecks review and revision."""
    def __init__(self, review, mode):
        if (mode not in ("heat", "hybrid") or review.get("mode") != mode
                or review.get("ready") is not True or review.get("blockers") != []
                or not review.get("review_id") or not review.get("controller")):
            raise ValueError("Review is blocked")
        self.plan = review
        self.deadline = time.monotonic()+30
        self.used = False

    def start(self, confirmed, send=call):
        if self.used or confirmed is not True:
            raise ValueError("A new confirmed review is required")
        self.used = True
        p = self.plan
        if time.monotonic() >= self.deadline:
            raise ValueError("Review expired")
        state = send("get_roast_status")
        if (time.monotonic() >= self.deadline or not state.get("state_key")
                or state.get("controller_id") != p["controller"]
                or state.get("boot_id") != p["bootId"]
                or state.get("session") != p["session"]
                or state.get("control_epoch") != p["controlEpoch"]
                or state.get("control_revision") != p["controlRevision"]
                or state.get("fresh") is not True or state.get("running") is not True
                or state.get("fault") is not False or state.get("updating") is not False
                or state.get("can_control") is not True
                or state["outputs"].get("cooling_on") is not False
                or state["outputs"].get("drum_on") is not True):
            raise ValueError("Review expired or controller not ready")
        ack = send("start_arc_profile", mode=p["mode"], review_id=p["review_id"],
                   reviewed=True, supervised=True, expected_state=state["state_key"])
        if (ack.get("outcome") != "accepted" or ack.get("action") != "arcStart"
                or ack.get("acknowledged_mode") != p["mode"]
                or ack.get("acknowledged_model") != p["model"]["modelId"]):
            raise ValueError("Unverified outcome")
        return "S31 acknowledged start. Verify the active mode on the S31 and supervise through DROP."


class Console:
    def __init__(self, app):
        self.app = app
        self.busy = False
        self.approval = None
        self.win = tk.Toplevel(app.root)
        self.win.title("Cubean | Supervised roast")
        box = ttk.Frame(self.win, padding=16)
        box.pack(fill="both", expand=True)
        self.status = tk.StringVar(value="Waiting for a Connect poll")
        ttk.Label(box, textvariable=self.status, wraplength=680).pack(anchor="w")
        bar = ttk.Frame(box)
        bar.pack(fill="x", pady=10)
        for label,action in [("Analysis","analyze_roast"), ("Replay","thermal_replay"),
                             ("Backtest","backtest_forecasts"), ("Review heat","heat"),
                             ("Review hybrid","hybrid")]:
            ttk.Button(bar,text=label,command=lambda a=action:self.request(a)).pack(side="left",padx=2)
        self.output = ScrolledText(box, width=86, height=19, state="disabled")
        self.output.pack(fill="both",expand=True)
        self.notice = tk.StringVar(value="Review after physical CHARGE. A staged profile and compatible ARC model are required.")
        ttk.Label(box,textvariable=self.notice,wraplength=660).pack(anchor="w",pady=6)
        self.start_button = ttk.Button(box,text="Start reviewed profile…",state="disabled",command=self.confirm)
        self.start_button.pack(anchor="w")
        ttk.Label(box,text="Stay beside the S31. Closing Connect does not stop heating. Use the S31 for STOP / COOL and DROP.").pack(anchor="w")
        self.timer = None
        self.win.protocol("WM_DELETE_WINDOW",self.close)

    def close(self):
        if self.busy:
            self.notice.set("Request pending. Check the S31 directly.")
            return
        self.invalidate()
        if self.timer:
            self.win.after_cancel(self.timer)
        self.win.destroy()

    def invalidate(self):
        self.approval = None
        self.start_button.configure(state="disabled")

    def poll(self, data):
        if self.timer:
            self.win.after_cancel(self.timer)
            self.timer = None
        if not data.get("fresh") or data.get("fault") or not data.get("running"):
            self.invalidate()
            self.status.set("No fresh active roast. Verify status on the S31.")
            return
        arc = data.get("arc_status") or {}
        points = (data.get("forecast") or {}).get("points", [])
        text = "    ".join(f"+{p['ahead_s']}s  {p['bt_c']:.1f}°C / {p['ror_c_per_min']:.1f}°C/min" for p in points)
        self.status.set(f"S31 • {data.get('elapsed_seconds')} s   BT {data.get('bt_c')} °C   "
                        f"Mode {arc.get('mode')}   Profile {arc.get('profile_state')}   "
                        f"Evaluating trims {arc.get('evaluating_corrections')}\n"+(text or "Waiting for trend"))
        self.timer = self.win.after(12000, lambda:self.poll({}))

    def write(self, text):
        self.output.configure(state="normal")
        self.output.delete("1.0","end")
        self.output.insert("end",text)
        self.output.configure(state="disabled")

    def run(self, action, task):
        self.invalidate()
        self.busy = True
        self.notice.set("Waiting for "+action+"…")
        def worker():
            try:
                result = task()
            except Exception as exc:
                result = exc
            self.app.events.put(("supervised",(self,action,result)))
        threading.Thread(target=worker, daemon=True).start()

    def request(self, action):
        if self.busy:
            return
        if self.app.demo or not self.app.manager.active:
            self.notice.set("Connect to your S31 first.")
            return
        def fetch():
            if action in ("heat","hybrid"):
                r = call("review_arc_profile",mode=action)
                return r, Approval(r,action) if r.get("ready") else None
            return call(action), None
        self.run(action,fetch)

    def finish(self, action, result):
        self.busy = False
        if isinstance(result, Exception):
            self.notice.set(("Start unconfirmed. Inspect S31 immediately. No automatic retry. " if action=="start" else "Request failed. ")+str(result)[:240])
            return
        if action == "start":
            self.notice.set(result)
            return
        data, approval = result
        self.write(json.dumps(data, indent=2, ensure_ascii=False))
        self.notice.set("Read only. No change sent.")
        if approval and self.app.manager.active and time.monotonic()<approval.deadline:
            self.approval = approval
            self.start_button.configure(state="normal")
            self.notice.set("Review mode, model, batch, limits and staged schedule. Approval expires in 30 seconds.")
            def expire():
                if self.approval is approval:
                    self.invalidate()
                    self.notice.set("Review expired. Review again before starting.")
            self.win.after(max(1,int(1000*(approval.deadline-time.monotonic()))),expire)
        elif data.get("blockers"):
            self.notice.set("Blocked. "+" ".join(data["blockers"]))

    def confirm(self):
        a = self.approval
        if not a or self.busy:
            return
        p = a.plan
        ok = messagebox.askyesno("Start physical roast control?",
            f"{p['controller']} • {p['mode']} • profile {p['profile']['id']} • model {p['model']['modelId']}\n"
            f"{p['effect']}\n\nI reviewed the profile and model, am beside the roaster and will supervise. Start now?",
            parent=self.win, default="no")
        if ok and self.approval is a and self.app.manager.active and not self.app.demo:
            self.run("start",lambda:a.start(True))
        else:
            self.invalidate()
