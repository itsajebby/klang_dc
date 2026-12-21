"""KLANG!'s update check and install (phase UPD, an internal note), standard library only.

The check (once a launch, in the background): one unauthenticated GET of the public repository's latest release, with
nothing about the player sent (a User-Agent and an Accept header). When its tag is newer than this builder's version it
fetches the release's signed manifest (klang-release.json and its Ed25519 signature, about 1 KB) and checks the signature
against the public key built into the builder (release_key.txt) before anything is shown: the notes the player reads are
the signed ones. Offline, a rate limit, a bad signature, a replayed old release: nothing shown, a short status.

The update: download this system's archive from the release (resumable), check its SHA-256 against the signed manifest,
unpack it beside the installed builder, and let the new builder replace the old one (`--finish-update`), keeping the old
copy until the new one runs. Windows and Linux here; the macOS app does the same in Swift (mac/BuildDisc.swift).

KLANG_RELEASES_URL names the latest-release address for a test (a fake endpoint on 127.0.0.1); it is honoured for
127.0.0.1 and localhost only."""

import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ed25519  # noqa: E402

MANIFEST, SIGNATURE = "klang-release.json", "klang-release.json.sig"
USER_AGENT = "KLANG"
LOCAL = ("127.0.0.1", "localhost")
VERSION_RE = re.compile(r"^v?(\d{1,3})\.(\d{1,2})$")      # (MAJOR.MINOR: 0.1 is the first beta release, then 0.2 and so on; the user, 2026-12-19)


class UpdateError(Exception):
    """a failure with a plain message for the window"""


def parse_version(text) -> tuple:
    """'1.1' or 'v1.1' as (1, 1); None for anything else (MAJOR.MINOR only)"""
    match = VERSION_RE.match(str(text or "").strip())
    return None if not match else tuple(int(g or 0) for g in match.groups())


def version_number(text) -> int:
    """0.1 as 1, 1.0 as 100, 1.1 as 101, 2.10 as 210: MAJOR*100+MINOR (the Dreamcast program's HALO_DC_LIVE_BUILD, the relay's latest version)"""
    parts = parse_version(text)
    return parts[0] * 100 + parts[1]


def system_name() -> str:
    return {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")


def settings_file(base: Path = HERE) -> dict:
    """update.json (the repository), beside this module: the app bundle's tools folder, the payload, or a checkout"""
    try:
        return json.loads((base / "update.json").read_text())
    except (OSError, ValueError):
        return {}


def release_key(base: Path = HERE) -> bytes:
    try:
        return bytes.fromhex((base / "release_key.txt").read_text().split()[0])
    except (OSError, ValueError, IndexError):
        return b""


def latest_url(repo: str) -> str:
    override = os.environ.get("KLANG_RELEASES_URL")
    if override and urllib.parse.urlparse(override).hostname in LOCAL:
        return override
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repo or ""):
        raise UpdateError("not set up")
    return f"https://api.github.com/repos/{repo}/releases/latest"


def allowed(url: str) -> bool:
    """https, or http to this computer (a test): never anything else"""
    parts = urllib.parse.urlparse(url)
    return parts.scheme == "https" or (parts.scheme == "http" and parts.hostname in LOCAL)


def http_get(url: str, timeout: float = 5.0, limit: int = 2_000_000, accept: str = "application/vnd.github+json") -> bytes:
    if not allowed(url):
        raise UpdateError("an address that is not https")
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT, "Accept": accept})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            data = response.read(limit + 1)
    except urllib.error.HTTPError as error:
        raise UpdateError("rate limited" if error.code in (403, 429) else "no release found" if error.code == 404
                          else f"the server answered {error.code}")
    except (urllib.error.URLError, OSError, ValueError):
        raise UpdateError("no connection")
    if len(data) > limit:
        raise UpdateError("an answer that is too large")
    return data


def check(current: str, repo: str, public: bytes, system: str = None, fetch=http_get) -> tuple:
    """(release or None, status): release is {version, tag, notes, commit, asset: {name, size, sha256, maps_key, url},
    page}; status is one of 'newer', 'up to date', 'not for this system', 'not set up' or a short failure phrase"""
    system = system or system_name()
    mine = parse_version(current)
    if mine is None:
        return None, "from a checkout"
    try:
        listing = json.loads(fetch(latest_url(repo)))
        tag = parse_version(listing.get("tag_name"))
        if tag is None:
            return None, "no release found"
        if tag <= mine:
            return None, "up to date"
        assets = {a.get("name"): a.get("browser_download_url") for a in listing.get("assets", [])}
        if MANIFEST not in assets or SIGNATURE not in assets:
            return None, "no signed release found"
        manifest_bytes = fetch(assets[MANIFEST], accept="application/octet-stream")
        signature = fetch(assets[SIGNATURE], accept="application/octet-stream")
        if not public or not ed25519.verify(public, manifest_bytes, signature):
            return None, "the release is not signed by this builder's key"
        manifest = json.loads(manifest_bytes)
        if manifest.get("format") != 1 or parse_version(manifest.get("version")) != tag:
            return None, "the signed version does not match the release"
        entry = manifest.get("assets", {}).get(system)
        if not entry or entry.get("name") not in assets:
            return {"version": manifest["version"], "tag": listing["tag_name"], "asset": None}, "not for this system"
        return {"version": manifest["version"], "tag": listing["tag_name"], "commit": manifest.get("commit", ""),
                "notes": [str(n) for n in manifest.get("notes", [])][:6], "page": listing.get("html_url", ""),
                "asset": {**{k: entry[k] for k in ("name", "size", "sha256")}, "maps_key": entry.get("maps_key", ""),
                          "url": assets[entry["name"]]}}, "newer"
    except UpdateError as problem:
        return None, str(problem)
    except (ValueError, KeyError, TypeError, AttributeError):
        return None, "an answer that could not be read"


def download(url: str, dest: Path, size: int, sha256: str, progress=None, cancelled=None, timeout: float = 20.0) -> Path:
    """the archive into DEST, resuming a part file (HTTP Range); its size and SHA-256 must match the signed manifest"""
    if not allowed(url):
        raise UpdateError("an address that is not https")
    dest.parent.mkdir(parents=True, exist_ok=True)
    part = dest.with_name(dest.name + ".part")
    have = part.stat().st_size if part.is_file() else 0
    if have > size:
        part.unlink()
        have = 0
    if have < size:
        headers = {"User-Agent": USER_AGENT, "Accept": "application/octet-stream"}
        if have:
            headers["Range"] = f"bytes={have}-"
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers=headers), timeout=timeout) as response:
                if have and response.status != 206:      # (the server ignored the range: start again)
                    have = 0
                with open(part, "ab" if have else "wb") as out:
                    while True:
                        if cancelled and cancelled():
                            raise UpdateError("stopped")
                        block = response.read(65536)
                        if not block:
                            break
                        out.write(block)
                        have += len(block)
                        if progress:
                            progress(have, size)
        except (urllib.error.URLError, OSError, ValueError):
            raise UpdateError("the download stopped (run it again to carry on)")
    if part.stat().st_size != size:
        raise UpdateError("the download is the wrong size")
    digest = hashlib.sha256(part.read_bytes()).hexdigest()
    if digest != sha256.lower():
        part.unlink()
        raise UpdateError("the download does not match the signed release")
    os.replace(part, dest)
    return dest


def extract(archive: Path, into: Path) -> Path:
    """unpack a .zip or .tar.gz into INTO (emptied first), refusing paths that leave it; returns the folder that holds the
    program (INTO, or the one folder inside it)"""
    shutil.rmtree(into, ignore_errors=True)
    into.mkdir(parents=True)
    root = into.resolve()

    def safe(name: str) -> Path:
        target = (root / name).resolve()
        if root != target and root not in target.parents:
            raise UpdateError("the archive holds a path outside its folder")
        return target
    if zipfile.is_zipfile(archive):
        with zipfile.ZipFile(archive) as z:
            for info in z.infolist():
                target = safe(info.filename)
                if info.is_dir():
                    target.mkdir(parents=True, exist_ok=True)
                    continue
                target.parent.mkdir(parents=True, exist_ok=True)
                with z.open(info) as source, open(target, "wb") as out:
                    shutil.copyfileobj(source, out)
                mode = (info.external_attr >> 16) & 0o777
                if mode:
                    os.chmod(target, mode | 0o600)
    else:
        with tarfile.open(archive) as t:
            for member in t.getmembers():
                safe(member.name)
                if member.issym() or member.islnk():
                    safe(os.path.join(os.path.dirname(member.name), member.linkname))
            t.extractall(into, filter="data") if sys.version_info >= (3, 12) else t.extractall(into)
    entries = [p for p in into.iterdir()]
    return entries[0] if len(entries) == 1 and entries[0].is_dir() else into


def wait_exit(pid: int, timeout: float = 30.0) -> None:
    """return when process PID has ended (or after TIMEOUT)"""
    end = time.time() + timeout
    if sys.platform == "win32":
        import ctypes
        handle = ctypes.windll.kernel32.OpenProcess(0x00100000, False, pid)     # SYNCHRONIZE
        if handle:
            ctypes.windll.kernel32.WaitForSingleObject(handle, int(timeout * 1000))
            ctypes.windll.kernel32.CloseHandle(handle)
        return
    while time.time() < end:
        try:
            os.kill(pid, 0)
        except OSError:
            return
        time.sleep(0.1)


def swap(target: Path, source: Path, retries: int = 40) -> Path:
    """TARGET (the installed builder's folder) becomes a copy of SOURCE; the old one is kept as TARGET.old until the new one
    is in place, and put back if anything fails. Returns the old copy's path"""
    old = target.with_name(target.name + ".old")
    shutil.rmtree(old, ignore_errors=True)
    for attempt in range(retries):          # (a file still held by the old process or a virus scanner: a few seconds)
        try:
            os.replace(target, old)
            break
        except OSError:
            if attempt == retries - 1:
                raise UpdateError("the installed builder could not be moved aside")
            time.sleep(0.25)
    try:
        shutil.copytree(source, target, symlinks=True)
    except (OSError, shutil.Error) as problem:
        shutil.rmtree(target, ignore_errors=True)
        os.replace(old, target)
        raise UpdateError(f"the new builder could not be put in place: {problem}")
    return old


def program_in(folder: Path) -> Path:
    for name in ("HaloDCBuilder.exe", "HaloDCBuilder"):
        if (folder / name).is_file():
            return folder / name
    raise UpdateError("the new builder has no program in it")


def staging_for(target: Path) -> Path:
    return target.with_name(".KLANG-update")


def begin_install(archive: Path, target: Path) -> subprocess.Popen:
    """unpack ARCHIVE beside TARGET and start the new builder's installer (the caller then quits): `--finish-update TARGET
    --staged FOLDER --wait-pid PID`. The installer that runs is always the new release's"""
    staged = extract(archive, staging_for(target) / "new")
    program = program_in(staged)
    if sys.platform != "win32":
        os.chmod(program, 0o755)
    return subprocess.Popen([str(program), "--finish-update", str(target), "--staged", str(staged), "--wait-pid", str(os.getpid())],
                            close_fds=True, **({"creationflags": 0x00000008} if sys.platform == "win32" else {"start_new_session": True}))


def finish_main(argv: list) -> int:
    """the new builder's `--finish-update TARGET --staged FOLDER --wait-pid PID`: wait for the old one, replace it, start the
    new one in place with `--after-update`; on a failure, put the old one back and start it with the reason in a file"""
    values = {argv[k]: argv[k + 1] for k in range(0, len(argv) - 1, 2) if argv[k].startswith("--")}
    target, staged = Path(values["--finish-update"]), Path(values["--staged"])
    wait_exit(int(values.get("--wait-pid", "0")) or 0)
    note = staging_for(target) / "error.txt"
    try:
        swap(target, staged)
        subprocess.Popen([str(program_in(target)), "--after-update"], close_fds=True,
                         **({"creationflags": 0x00000008} if sys.platform == "win32" else {"start_new_session": True}))
        return 0
    except UpdateError as problem:
        note.write_text(str(problem))
        try:
            subprocess.Popen([str(program_in(target))], close_fds=True)
        except UpdateError:
            pass
        return 1


def after_update(target: Path) -> None:
    """the relaunched builder tidies: the old copy and the staging folder go"""
    shutil.rmtree(target.with_name(target.name + ".old"), ignore_errors=True)
    shutil.rmtree(staging_for(target), ignore_errors=True)


def pending_error(target: Path) -> str:
    """the reason an installer put the old builder back, once (None when there is none)"""
    note = staging_for(target) / "error.txt"
    try:
        text = note.read_text()
        note.unlink()
        return text
    except OSError:
        return None


def frozen_target() -> Path:
    """the installed builder's folder (a frozen program's), or None when running from a checkout"""
    return Path(sys.executable).resolve().parent if getattr(sys, "frozen", False) else None
