"""Offline Windows test utility. No network or database writes."""
import csv
import json
import tkinter as tk
from tkinter import filedialog, messagebox, scrolledtext
from cubean_roast_mcp.forecast import evaluate
from cubean_roast_mcp.thermal_replay import replay


def run():
    try:
        trace = filedialog.askopenfilename(title="Empty-drum calibration JSON", filetypes=[("Calibration", "*.json")])
        if not trace:
            return
        with open(trace, encoding="utf-8-sig") as stream:
            cal = json.load(stream)
        paths = filedialog.askopenfilenames(title="Select ONE complete target roast CSV", filetypes=[("Roast", "*.csv")])
        if len(paths) != 1:
            return
        older = filedialog.askopenfilenames(title="Optional older matching roasts (Cancel for single-run test)", filetypes=[("Roast", "*.csv")])
        batches = []
        for i, path in enumerate(dict.fromkeys((*paths, *older))):
            with open(path, encoding="utf-8-sig", newline="") as stream:
                samples = list(csv.DictReader(stream))
            if not any(r.get("event") == "DROP" for r in samples):
                raise ValueError("Choose a complete Cubean roast CSV with DROP, not a controls log.")
            rows = [[float(r["elapsed_seconds"]), float(r["bt_c"]), float(r["ror_c_per_min"]) if r.get("ror_c_per_min") else None,
                     float(r["heat_percent"]), float(r["fan_percent"])]
                    for r in samples if r.get("bt_c") and r.get("heat_percent") and r.get("fan_percent")]
            if any(rows == prev for _, prev in batches):
                raise ValueError("Duplicate roast data")
            batches.append(("target" if not i else "older "+str(i), rows))
        report = {"forecast_errors": evaluate(batches[0][1]), "thermal_replay": replay(batches, [cal])}
        output.delete("1.0", "end")
        output.insert("end", json.dumps(report, indent=2))
    except Exception as exc:
        messagebox.showerror("Cannot replay files", str(exc))


root = tk.Tk()
root.title("Cubean Connect 0.4.16 | Thermal replay")
tk.Label(root, text="Offline test • Select calibration, target roast, then optional older roasts.\nUse the same machine, beans, batch weight and firmware. Lower MAE is better.", pady=12).pack()
tk.Button(root, text="Choose files and replay", command=run).pack()
output = scrolledtext.ScrolledText(root, width=84, height=30)
output.pack(fill="both", expand=True, padx=14, pady=14)
root.mainloop()
