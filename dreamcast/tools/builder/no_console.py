"""No console window for the builder's helper programs (Windows, the windowed program; 2026-12-21).

KLANG.exe is a windowed program: it has no console. Windows gives every console-subsystem program such a program starts (vq_fit.exe,
mkdcdisc.exe, a compiler) a console window of its own, and the converter starts hundreds: on a PC fourteen windows opened at once.
So in the frozen windowed program every subprocess.Popen (run, check_output and the rest go through it) is started with
CREATE_NO_WINDOW unless the caller chose its own console flags. One place, not each call site; app_entry.py installs it first thing,
before multiprocessing.freeze_support(), in every process this program starts (the window, --worker, --child, the converter's pools), as
each is a fresh process.

Not with DETACHED_PROCESS or CREATE_NEW_CONSOLE (Windows ignores CREATE_NO_WINDOW beside them; klang_update.py's detached launches stay
as they are). klang-cli.exe has a console of its own, its children share it: not installed there."""

import subprocess
import sys

CREATE_NO_WINDOW = 0x08000000
DETACHED_PROCESS = 0x00000008
CREATE_NEW_CONSOLE = 0x00000010
CREATION_FLAGS_POSITION = 13        # (Popen's positional index on Windows: args, bufsize, executable, stdin, stdout, stderr, preexec_fn,
                                    # close_fds, shell, cwd, env, universal_newlines, startupinfo, creationflags)


def flags_for(flags: int) -> int:
    """the creation flags a Popen gets: the caller's, with no console window added unless the caller chose its own console"""
    if flags & (DETACHED_PROCESS | CREATE_NEW_CONSOLE):
        return flags
    return flags | CREATE_NO_WINDOW


def has_console_window() -> bool:
    import ctypes
    return bool(ctypes.windll.kernel32.GetConsoleWindow())


def install(platform: str = None, frozen: bool = None, console_window=None) -> bool:
    """patch subprocess.Popen; False (nothing done) off Windows, outside the frozen program and in a program that has a console
    window (the arguments are for the test)"""
    platform = sys.platform if platform is None else platform
    frozen = getattr(sys, "frozen", False) if frozen is None else frozen
    if platform != "win32" or not frozen:
        return False
    if (has_console_window() if console_window is None else console_window):
        return False
    original = subprocess.Popen.__init__
    if getattr(original, "no_console", False):
        return True

    def init(self, *args, **kwargs):
        if len(args) > CREATION_FLAGS_POSITION:
            args = list(args)
            args[CREATION_FLAGS_POSITION] = flags_for(args[CREATION_FLAGS_POSITION] or 0)
        else:
            kwargs["creationflags"] = flags_for(kwargs.get("creationflags", 0) or 0)
        original(self, *args, **kwargs)

    init.no_console = True
    subprocess.Popen.__init__ = init
    return True


def selftest(arguments: list) -> int:
    """KLANG.exe --selftest-no-console OUT.txt (the windowed program, in CI: win/build_windows.ps1): the program starts a fresh copy of itself
    (as --worker and --child do), that starts the console program klang-cli.exe beside it, which reports whether it has a console window
    (under CREATE_NO_WINDOW it has none). OUT.txt gets one line, 'ok' or what was seen"""
    import os
    out = arguments[0]
    here = os.path.dirname(sys.executable)
    if len(arguments) > 1 and arguments[1] == "child":
        result = subprocess.run([os.path.join(here, "klang-cli.exe"), "--console-report"], capture_output=True, text=True, timeout=120)
        sys.stdout.write(result.stdout)       # (a windowed program has no stdout: the parent reads it from a file)
        with open(out + ".child", "w") as handle:
            handle.write(result.stdout.strip())
        return 0
    started = subprocess.run([sys.executable, "--selftest-no-console", out, "child"], timeout=300)
    seen = open(out + ".child").read().strip() if os.path.exists(out + ".child") else "no answer"
    verdict = "ok" if seen == "console window: False" else f"a console window was opened: {seen!r}"
    open(out, "w").write(verdict + "\n")
    return 0 if verdict == "ok" else 1
