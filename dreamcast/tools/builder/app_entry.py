"""The Windows and Linux builder's one program (PyInstaller's entry, builder/HaloDCBuilder.spec): no arguments opens the
window, arguments run the command line, and the builder's own worker and converter processes come back here
(build_disc.py --worker / --child: in a frozen program sys.executable is this program)."""

import multiprocessing
import os
import sys
from pathlib import Path

if __name__ == "__main__":
    for stream in ("stdout", "stderr"):     # (the windowed Windows program has none: the builder's own prints go nowhere, its processes' pipes still work)
        if getattr(sys, stream) is None:
            setattr(sys, stream, open(os.devnull, "w"))
    here = Path(__file__).resolve().parent
    sys.path.insert(0, str(here.parent))
    sys.path.insert(0, str(here))
    import no_console
    no_console.install()                    # (the windowed Windows program: its helper programs open no console window; first, so also the processes it starts)
    multiprocessing.freeze_support()        # (the converter's own process pools, re-entering the frozen program)
    if sys.argv[1:2] == ["--console-report"]:    # (the check of no_console, win/build_windows.ps1: whether this program has a console window)
        print("console window:", no_console.has_console_window() if sys.platform == "win32" else "n/a")
        sys.exit(0)
    if sys.argv[1:2] == ["--selftest-smooth"]:        # (the window's smooth drawing, win/build_windows.ps1)
        import gui_tk
        sys.exit(gui_tk.selftest_smooth(sys.argv[2:]))
    if sys.argv[1:2] == ["--selftest-no-console"]:
        sys.exit(no_console.selftest(sys.argv[2:]))
    if "--finish-update" in sys.argv:        # (the new builder installing itself over the old one: klang_update.py)
        import klang_update
        sys.exit(klang_update.finish_main(sys.argv[1:]))
    import build_disc
    if len(sys.argv) > 1 and sys.argv[1:] != ["--after-update"]:
        sys.exit(build_disc.main())
    import gui_tk
    sys.exit(gui_tk.main())
