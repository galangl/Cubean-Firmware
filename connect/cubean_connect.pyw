"""Double-click entry point; use CubeanConnect.exe for the normal Windows launch."""
import sys
from pathlib import Path

if sys.stdout is None:
    import os
    sys.stdout = open(os.devnull, 'w')
if sys.stderr is None:
    import os
    sys.stderr = open(os.devnull, 'w')

try:
    from cubean_connect.desktop import main
    main()
except Exception:
    import tkinter as tk
    from tkinter import messagebox
    root = tk.Tk()
    root.withdraw()
    messagebox.showerror('Cubean Connect could not open', 'Extract the complete ZIP before opening CubeanConnect.exe. Python 3.11 or newer with Tcl/Tk support is required. See START_HERE.html in the app folder.')
