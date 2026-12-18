"""Running the game under the test harness (src/Engine/Inc/UnHarness.h).

Shared by tools/screenshot_test and tools/replay_test. The game runs from
the test copy (tools/make_test_copy) with its own pair of inis, so a test
never changes DS9.ini or User.ini:

  Harness.ini       DS9.ini with the Vulkan renderer, a 640x480 32-bit window
  HarnessUser.ini   User.ini as it is

Everything a test writes is derived from the game, so it all stays in
~/.cache/defiant/harness/ (Hard Rule 1):

  shots/<map>/          screenshot references: cameras.txt and one PNG a camera,
                        with brightened copies to look at in view/
  shots-rt/<map>/       the same cameras with ray-traced shadows (PLAN.md M78)
  shots-rt-full/<map>/  ... with ambient occlusion and soft shadows as well (M79)
  replays/<name>/       replay references: input.txt, map.txt, state.txt.gz
  runs/<timestamp>/     each test run's output
"""

from __future__ import annotations

import gzip
import os
import queue
import re
import shutil
import signal
import struct
import subprocess
import threading
import time
import zlib
from dataclasses import dataclass, field
from pathlib import Path

from . import env

ROOT = env.CACHE / "harness"
SHOTS = ROOT / "shots"
RUNS = ROOT / "runs"

# The game's executable in the test copy: ours for Linux (an ELF file named
# DS9, which runs natively), or DS9.exe (the retail one, or ours for
# Windows), which runs under Wine.
def game_exe() -> Path:
    native = env.GAME_COPY / "system" / "DS9"
    return native if native.is_file() else env.GAME_COPY / "system" / "DS9.exe"


ELF_X86_64 = 0x3E


def exe_machine(path: Path) -> int | None:
    """The machine type of an executable: its PE machine type (0x14C x86,
    0x8664 x64), or for an ELF file, its e_machine (0x3E x86-64). None if
    it is neither."""
    try:
        with open(path, "rb") as f:
            head = f.read(0x40)
            if head[:4] == b"\x7fELF":
                return struct.unpack_from("<H", head, 18)[0]
            if head[:2] != b"MZ":
                return None
            f.seek(struct.unpack_from("<I", head, 0x3C)[0])
            pe = f.read(6)
    except OSError:
        return None
    return struct.unpack_from("<H", pe, 4)[0] if pe[:4] == b"PE\0\0" else None


def native() -> bool:
    """Whether the test copy's executable runs natively, without Wine."""
    return exe_machine(game_exe()) == ELF_X86_64


# The replay references for each architecture of the executable (by its
# machine type): x87 and SSE2 round differently, and the drift tips discrete
# choices apart within a few hundred frames (PLAN.md M50, M60). Linux's
# build is SSE2 like the Windows x64 one, and shares its references
# (PLAN.md M63).
REPLAYS_BY_MACHINE = {0x14C: ROOT / "replays", 0x8664: ROOT / "replays-x64", ELF_X86_64: ROOT / "replays-x64"}


def replays_dir() -> Path:
    """The replay references for the test copy's executable."""
    return REPLAYS_BY_MACHINE.get(exe_machine(game_exe()), ROOT / "replays")


REPLAYS = replays_dir()

# The screenshots stay phase 1's on both architectures, but for the cameras
# where SSE2's rounding tips a discrete choice (a pose, a door's frame): the
# 64-bit builds have their own picture of each of those, taken after review
# (PLAN.md M60), in shots-x64/<map>/<camera>.png.
SHOTS_X64 = ROOT / "shots-x64"


def shots_override_dir() -> Path | None:
    """Where the test copy's executable has its own screenshots, if anywhere."""
    return SHOTS_X64 if exe_machine(game_exe()) in (0x8664, ELF_X86_64) else None


# The cameras with ray-traced shadows on (PLAN.md M78): pictures our own
# build took, on lavapipe, reviewed by eye, since the original has none.
SHOTS_RT = ROOT / "shots-rt"

# The same with ambient occlusion and soft shadows as well (PLAN.md M79).
SHOTS_RT_FULL = ROOT / "shots-rt-full"

# The cameras with light past the original's ceiling (PLAN.md M82).
SHOTS_UNCLAMPED = ROOT / "shots-unclamped"

# The settings overlay's pages over a map's first camera (PLAN.md M85).
SHOTS_SETTINGS = ROOT / "shots-settings"

# What the device logs when it traces shadows.
RAY_TRACING_ON = "Vulkan: ray-traced shadows on"
AO_ON = "Vulkan: ray-traced ambient occlusion on"
SOFT_SHADOWS_ON = "Vulkan: soft shadows on"
UNCLAMPED_ON = "Vulkan: light past the original's ceiling on"

INI = "Harness.ini"
USER_INI = "HarnessUser.ini"
LOG = "Harness.log"

# The render device the tests run. The references were taken with Direct3D 7
# (on Wine's wined3d); DEFIANT_RENDER_DEVICE=D3DDrv.D3DRenderDevice runs that
# again, as the retail executable needs, and on Windows (or Wine, whose
# Direct3D 12 is vkd3d on Vulkan) D3D12Drv.D3D12RenderDevice runs ours.
RENDER_DEVICE = os.environ.get("DEFIANT_RENDER_DEVICE", "VulkanDrv.VulkanRenderDevice")

# What Harness.ini changes in DS9.ini: section -> key -> value.
INI_CHANGES = {
    # Both devices, so that a device that fails doesn't give way to another
    # one (D3D12Drv is the Windows build's default).
    "Engine.Engine": {"GameRenderDevice": RENDER_DEVICE, "WindowedRenderDevice": RENDER_DEVICE},
    "WinDrv.WindowsClient": {
        "StartupFullscreen": "False",
        "WindowedViewportX": "640",
        "WindowedViewportY": "480",
        "WindowedColorBits": "32",
        # The primary display, whichever the player chose.
        "Monitor": "0",
        "UseDirectInput": "False",
        # Input is the recording's alone, whatever is plugged in.
        "UseJoystick": "False",
        "UseGamepad": "False",
    },
    # The window's own size, so ReadPixels never reaches outside the desktop.
    "D3DDrv.D3DRenderDevice": {"UseFullscreen": "False"},
    # Test runs keep their own pace (the harness's), not the display's.
    "VulkanDrv.VulkanRenderDevice": {"UseVSync": "False"},
    "D3D12Drv.D3D12RenderDevice": {"UseVSync": "False"},
}

DEBUGSTR = re.compile(r':debugstr:OutputDebugString[AW] (?:L)?"(.*)"$')
MSGBOX = re.compile(r':msgbox:MSGBOX_OnInit L?"(.*)"$')
UNHANDLED = re.compile(r"Unhandled exception|unhandled page fault|wine: .*exception", re.I)


def log(tool: str, msg: str) -> None:
    print(f"{tool}: {msg}", flush=True)


def system_dir() -> Path:
    return env.GAME_COPY / "system"


def require_copy() -> None:
    if not game_exe().is_file():
        raise SystemExit("error: no test copy; run tools/make_test_copy --overlay build/<preset>/system")


def all_maps() -> list[str]:
    return sorted(p.stem for p in (env.GAME_COPY / "maps").glob("*.dsm"))


# ---------------------------------------------------------------------------
# Inis.

def edit_ini(text: str, changes: dict[str, dict[str, str]]) -> str:
    """Set keys in an ini's sections, keeping everything else (and the CRLF
    line ends) as it is. Keys a section lacks are added at its end."""
    lines = text.splitlines()
    out: list[str] = []
    pending: dict[str, str] = {}
    section = None
    seen: set[str] = set()

    def flush() -> None:
        # Insert before the blank lines that end the section.
        tail = []
        while out and not out[-1].strip():
            tail.append(out.pop())
        out.extend(f"{k}={v}" for k, v in pending.items())
        out.extend(reversed(tail))
        pending.clear()

    for line in lines:
        m = re.match(r"\[(.+)\]\s*$", line)
        if m:
            flush()
            section = m.group(1)
            seen.add(section)
            pending.update(changes.get(section, {}))
            out.append(line)
            continue
        key = line.split("=", 1)[0]
        if "=" in line and key in pending:
            out.append(f"{key}={pending.pop(key)}")
        elif "=" in line and section in changes and key in changes[section]:
            continue  # a repeat of a key already set
        else:
            out.append(line)
    flush()
    for sec in changes:
        if sec not in seen:
            out += ["", f"[{sec}]", *(f"{k}={v}" for k, v in changes[sec].items())]
    return "\r\n".join(out) + "\r\n"


def write_inis(rt: bool = False, rt_full: bool = False, unclamped: bool = False) -> None:
    """Make Harness.ini and HarnessUser.ini afresh from the copy's own;
    with rt, with ray-traced shadows alone on (bounce light, which comes
    with them by default, off); with rt_full, with ambient occlusion, soft
    shadows and bounce light, at its default, as well; with unclamped, with
    light past the original's ceiling (PLAN.md M82), which is off
    otherwise."""
    sysdir = system_dir()
    ds9 = (sysdir / "DS9.ini").read_text(encoding="latin-1")
    changes = {section: dict(keys) for section, keys in INI_CHANGES.items()}
    changes["VulkanDrv.VulkanRenderDevice"]["UnclampedLightMaps"] = "True" if unclamped else "False"
    if rt:
        changes["VulkanDrv.VulkanRenderDevice"]["RayTracedShadows"] = "True"
        changes["VulkanDrv.VulkanRenderDevice"]["RayTracedBounce"] = "0"
    if rt and rt_full:
        changes["VulkanDrv.VulkanRenderDevice"]["RayTracedAO"] = "True"
        changes["VulkanDrv.VulkanRenderDevice"]["RayTracedSoftShadows"] = "True"
        changes["VulkanDrv.VulkanRenderDevice"]["RayTracedBounce"] = "2"
    (sysdir / INI).write_text(edit_ini(ds9, changes), encoding="latin-1", newline="")
    shutil.copyfile(sysdir / "User.ini", sysdir / USER_INI)


# ---------------------------------------------------------------------------
# Running the game.

@dataclass
class Result:
    ok: bool
    failures: list[str] = field(default_factory=list)
    log: list[str] = field(default_factory=list)
    seconds: float = 0.0


def display_wrapper(visible: bool) -> list[str]:
    if visible:
        return []
    xvfb = shutil.which("xvfb-run")
    if not xvfb:
        raise SystemExit("error: xvfb-run is not installed (package xorg-server-xvfb); "
                         "install it, or pass --visible to run on your display")
    # xvfb-run -a takes the first display number with no lock file, and two
    # runs that look at the same moment can both take it; when one of them
    # ends, the other loses its display and the game exits with status 1. A
    # starting number of each process's own keeps parallel runs apart.
    start = 100 + os.getpid() % 5000
    return [xvfb, "-a", "-n", str(start), "-s", "-screen 0 1280x1024x24"]


def start_game(cmd: list[str], **kwargs) -> subprocess.Popen:
    """Start a game command, display wrapper first, as the leader of a
    process group of its own, which stop_game ends as a whole."""
    return subprocess.Popen(cmd, start_new_session=True, **kwargs)


def stop_game(proc: subprocess.Popen) -> None:
    """End a run started by start_game, if it hasn't ended. xvfb-run stops
    its Xvfb only when the command it runs returns: killed itself, it leaves
    the server running for good, one for every run that was stopped. So the
    whole group goes, Xvfb with it."""
    if proc.poll() is None:
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    proc.wait()


# A line of the game's log, a message box (its text) or a crash, as
# launch() reports them.
LOG_LINE, MESSAGE_BOX, CRASH = "log", "msgbox", "crash"

# The game's own message boxes (appMessageBox) log their text first.
GAME_MSGBOX = re.compile(r"^Warning: Message box: (.*)$")
# What the Linux crash handler (src/Platform/Src/CrashUnix.cpp) writes to
# stderr, before the log has it as Critical lines.
NATIVE_CRASH = re.compile(r"^General protection fault: ")


def uses_vulkan() -> bool:
    """Whether a game run draws with Vulkan: ours always does, natively or
    under Wine (whose Direct3D 12 is vkd3d on Vulkan), but for the retail
    executable's Direct3D 7, which Wine draws with OpenGL."""
    return native() or not RENDER_DEVICE.startswith("D3DDrv.")


def game_env(visible: bool) -> dict[str, str]:
    """The environment for a game run: Wine's for DS9.exe (logging through
    its debug channels), or the native executable's, with no Wayland
    (xvfb-run gives an X display). Either way Vulkan runs on lavapipe, and a
    run that needs Vulkan stops if lavapipe isn't there."""
    if native():
        genv = dict(os.environ)
    else:
        genv = env.game_wine_env()
        genv["WINEDEBUG"] = "-all,+debugstr,+msgbox,err+seh"
    env.use_lavapipe(genv, required=uses_vulkan())
    if not visible:
        genv.pop("WAYLAND_DISPLAY", None)
    return genv


def launch(args: list[str], *, visible: bool = False) -> tuple[subprocess.Popen, queue.Queue]:
    """Start the test copy's executable with these arguments, and a thread
    that reads what it reports into a queue: (LOG_LINE, line), (MESSAGE_BOX,
    text) or (CRASH, text), then None when its output ends.

    Under Wine, the log comes from OutputDebugString (every UE1 log line goes
    there), message boxes from Wine's msgbox channel and crashes from its
    exception reports. The native executable prints its log on stdout and
    its crash report on stderr. Either way the log isn't read from the log
    file, which is buffered and not flushed when the game is stopped.

    The native executable runs without address space randomization, as
    Wine's processes have it: a few things depend on where the heap is (the
    flicker of lights, PLAN.md M59), and the tests compare runs."""
    exe = game_exe()
    genv = game_env(visible)
    if native():
        cmd = [*display_wrapper(visible), env.require("setarch"), "x86_64", "-R", str(exe), *args]
        out = dict(stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    else:
        cmd = [*display_wrapper(visible), env.require("wine"), str(exe), *args]
        out = dict(stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        env.start_wineserver(genv)
    proc = start_game(cmd, cwd=exe.parent, env=genv, stdin=subprocess.DEVNULL,
                      text=True, errors="replace", **out)
    lines: queue.Queue = queue.Queue()

    def put_log(line: str) -> None:
        lines.put((LOG_LINE, line))
        if m := GAME_MSGBOX.match(line):
            lines.put((MESSAGE_BOX, m.group(1)))

    def reader() -> None:
        stream = proc.stdout if native() else proc.stderr
        assert stream
        for raw in stream:
            raw = raw.rstrip("\n")
            if native():
                if NATIVE_CRASH.match(raw):
                    lines.put((CRASH, raw))
                else:
                    put_log(raw)
            elif m := DEBUGSTR.search(raw):
                for line in unescape(m.group(1)).split("\n"):
                    put_log(line)
            elif m := MSGBOX.search(raw):
                lines.put((MESSAGE_BOX, unescape(m.group(1))))
            elif UNHANDLED.search(raw):
                lines.put((CRASH, f"wine: {raw.strip()}"))
        lines.put(None)

    threading.Thread(target=reader, daemon=True).start()
    return proc, lines


def end_game(proc: subprocess.Popen) -> None:
    """Stop a run started by launch(), and under Wine anything it left in
    the prefix (the game has no child processes of its own, but a crash
    handler might)."""
    stop_game(proc)
    if not native():
        subprocess.run([env.require("wineserver"), "-k"], env=env.game_wine_env(),
                       stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def path_arg(path: Path) -> str:
    """A path as the game is given it on its command line: as Wine sees it
    through its Z: drive, or as it is for the native executable."""
    return str(Path(path).resolve()) if native() else env.to_windows(path)


def run_game(map_name: str, params: list[str], *, visible: bool = False,
             timeout: float = 900, echo: bool = False) -> Result:
    """Run the game on a map with harness parameters, until the harness ends
    the run (or the player quits). Fails on a crash, a message box, a
    Critical log line or the timeout."""
    sysdir = system_dir()
    (sysdir / "Running.ini").unlink(missing_ok=True)
    (sysdir / LOG).unlink(missing_ok=True)
    started = time.monotonic()
    proc, lines = launch([f"{map_name}.dsm", "-nosound", f"INI={INI}", f"USERINI={USER_INI}",
                          f"LOG={LOG}", *params], visible=visible)
    result = Result(ok=False)
    critical_at = None
    while True:
        if time.monotonic() - started > timeout:
            result.failures.append(f"still running after {timeout:.0f}s")
            break
        # After a critical error the game waits in its error dialog: take
        # the rest of the error's history, then stop it.
        if critical_at and time.monotonic() - critical_at > 2:
            break
        try:
            item = lines.get(timeout=0.5)
        except queue.Empty:
            continue
        if item is None:
            break
        kind, line = item
        if kind == LOG_LINE:
            result.log.append(line)
            if echo and line.startswith("Log: Harness:"):
                print(f"    {line}", flush=True)
            if line.startswith("Critical:"):
                result.failures.append(line)
                critical_at = critical_at or time.monotonic()
        elif kind == MESSAGE_BOX:
            result.failures.append(f"message box: {line}")
            critical_at = critical_at or time.monotonic()
        else:
            result.failures.append(line)
            critical_at = critical_at or time.monotonic()
    end_game(proc)
    crit = [f.removeprefix("Critical: ") for f in result.failures if f.startswith("Critical:")]
    if crit:
        result.failures = [f for f in result.failures if not f.startswith("Critical:")]
        result.failures.insert(0, "critical error: " + " <- ".join(dict.fromkeys(crit)))
    if not any("Harness: run complete" in l or "Harness: stopped" in l for l in result.log):
        result.failures.append("the harness did not finish the run")
    if proc.returncode not in (0, None) and not result.failures:
        result.failures.append(f"exit status {proc.returncode}")
    result.seconds = round(time.monotonic() - started, 1)
    result.ok = not result.failures
    return result


def unescape(s: str) -> str:
    s = s.replace(r"\r", "").replace(r"\n", "\n").replace(r"\t", "\t").replace(r"\"", '"')
    s = s.replace("\\\\", "\\")
    return s.rstrip(">").rstrip("\n")  # UE1 adds a '>' after each line it sends


def win(path: Path) -> str:
    return path_arg(path)


def run_dir(kind: str) -> Path:
    d = RUNS / time.strftime("%Y%m%d-%H%M%S") / kind
    d.mkdir(parents=True, exist_ok=True)
    return d


# ---------------------------------------------------------------------------
# Images.

def read_bmp(path: Path) -> tuple[int, int, bytes]:
    """A 24-bit BMP as (width, height, RGB rows from the top)."""
    data = path.read_bytes()
    if data[:2] != b"BM":
        raise ValueError(f"{path}: not a BMP")
    offset = struct.unpack_from("<I", data, 10)[0]
    width, height = struct.unpack_from("<ii", data, 18)
    bits = struct.unpack_from("<H", data, 28)[0]
    if bits != 24:
        raise ValueError(f"{path}: {bits} bits per pixel, expected 24")
    stride = (width * 3 + 3) & ~3
    rows = []
    for y in range(abs(height)):
        src = y if height < 0 else abs(height) - 1 - y
        row = bytearray(data[offset + src * stride: offset + src * stride + width * 3])
        row[0::3], row[2::3] = row[2::3], row[0::3]  # BGR to RGB
        rows.append(bytes(row))
    return width, abs(height), b"".join(rows)


def write_png(path: Path, width: int, height: int, rgb: bytes) -> None:
    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    stride = width * 3
    raw = b"".join(b"\0" + rgb[y * stride:(y + 1) * stride] for y in range(height))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def read_png(path: Path) -> tuple[int, int, bytes]:
    """Read back a PNG that write_png wrote (8-bit RGB, filter 0)."""
    data = path.read_bytes()
    pos, idat, width = 8, b"", 0
    while pos < len(data):
        length, kind = struct.unpack_from(">I4s", data, pos)
        body = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            width, height = struct.unpack_from(">II", body)
        elif kind == b"IDAT":
            idat += body
        pos += 12 + length
    raw = zlib.decompress(idat)
    stride = width * 3
    rows = []
    for y in range(height):
        line = raw[y * (stride + 1):(y + 1) * (stride + 1)]
        if line[0] != 0:
            raise ValueError(f"{path}: PNG filter {line[0]}; only files written by this tool can be read")
        rows.append(line[1:])
    return width, height, b"".join(rows)


# The game is dark, and its captures are the frame as rendered (the harness
# leaves out the render device's gamma). Images are brightened by this gamma
# both to be looked at and to be compared, so that detail in the dark counts:
# a difference of 2 at level 10 becomes one of 4. A rounding difference of 1
# at black stays under the default threshold.
LIFT_GAMMA = 1.6
LIFT = bytes(round(255 * (i / 255) ** (1 / LIFT_GAMMA)) for i in range(256))


def lift(image: tuple[int, int, bytes]) -> tuple[int, int, bytes]:
    return image[0], image[1], image[2].translate(LIFT)


@dataclass
class ImageDiff:
    differing: int      # pixels with a channel off by more than the threshold
    total: int
    max_delta: int

    @property
    def fraction(self) -> float:
        return self.differing / self.total if self.total else 0.0


def compare_images(a: tuple[int, int, bytes], b: tuple[int, int, bytes], threshold: int) -> ImageDiff | None:
    """Count the pixels that differ by more than threshold in any channel,
    once both are brightened (LIFT). None if the sizes differ."""
    if a[:2] != b[:2]:
        return None
    pa, pb = a[2].translate(LIFT), b[2].translate(LIFT)
    total = a[0] * a[1]
    if pa == pb:
        return ImageDiff(0, total, 0)
    differing = max_delta = 0
    for i in range(0, len(pa), 3):
        if pa[i:i + 3] != pb[i:i + 3]:
            d = max(abs(pa[i] - pb[i]), abs(pa[i + 1] - pb[i + 1]), abs(pa[i + 2] - pb[i + 2]))
            max_delta = max(max_delta, d)
            if d > threshold:
                differing += 1
    return ImageDiff(differing, total, max_delta)


def diff_image(a: tuple[int, int, bytes], b: tuple[int, int, bytes], threshold: int) -> bytes:
    """A picture of where two images differ: the reference, brightened and
    greyed, with the differing pixels in red."""
    pa, pb = a[2].translate(LIFT), b[2].translate(LIFT)
    out = bytearray(len(pa))
    for i in range(0, len(pa), 3):
        d = max(abs(pa[i] - pb[i]), abs(pa[i + 1] - pb[i + 1]), abs(pa[i + 2] - pb[i + 2]))
        if d > threshold:
            out[i:i + 3] = b"\xff\x00\x00"
        else:
            g = (pa[i] + pa[i + 1] + pa[i + 2]) // 9
            out[i:i + 3] = bytes((g, g, g))
    return bytes(out)


# ---------------------------------------------------------------------------
# Video.

VIDEO_SIZE = re.compile(r"Harness: video (\d+)x(\d+) at (\d+) frames a second")


def encode_video(raw: Path, out: Path, result: Result) -> Path | None:
    """Turn the harness's raw frames into an H.264 MP4 with ffmpeg,
    brightened as the screenshots are (LIFT)."""
    size = next((m for l in result.log if (m := VIDEO_SIZE.search(l))), None)
    if not size or not raw.is_file():
        return None
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        print(f"    no ffmpeg: the raw frames stay in {raw}")
        return None
    w, h, rate = size.groups()
    curve = f"255*pow(val/255\\,{1 / LIFT_GAMMA:.6f})"
    subprocess.run([ffmpeg, "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "bgr0",
                    "-s", f"{w}x{h}", "-r", rate, "-i", str(raw),
                    "-vf", f"lutrgb=r={curve}:g={curve}:b={curve}",
                    "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18", str(out)], check=True)
    raw.unlink()
    return out


# ---------------------------------------------------------------------------
# State logs.

def open_text(path: Path):
    return gzip.open(path, "rt", newline="") if path.suffix == ".gz" else open(path, newline="")


STATE_FIELDS = ["index", "name", "class", "state", "physics", "hidden", "x", "y", "z",
                "pitch", "yaw", "roll", "vx", "vy", "vz", "anim", "health"]


def read_frames(path: Path):
    """Yield (frame header, {actor name: fields}) for each frame of a state
    log. The log holds only what changed each frame (UnHarness.cpp,
    WriteState): an actor's line when it changed, "D <index>" when it went."""
    current: dict[str, list[str]] = {}  # by actor index

    def by_name() -> dict[str, list[str]]:
        return {parts[1]: parts for parts in current.values()}

    with open_text(path) as f:
        header = None
        for line in f:
            line = line.rstrip("\r\n")
            if line.startswith("F "):
                if header:
                    yield header, by_name()
                header = line
            elif line.startswith("D "):
                current.pop(line[2:], None)
            elif line:
                parts = line.split(" ")
                current[parts[0]] = parts
        if header:
            yield header, by_name()


@dataclass
class Tolerance:
    """How far a replay may drift from its reference (PLAN.md M38). From
    phase 3 the code is built by another compiler with SSE2 in place of x87,
    so floating-point results move in the last bits, and physics carries the
    difference forward. Positions, velocities, rotations and the level's
    clock are compared within these bounds; everything discrete (the actor
    set, class, state, physics mode, visibility, animation, health) must
    match exactly."""
    position: float = 0.5       # units (a player is about 80 tall)
    # Far out, a float's last bit is worth more than that (0.06 at a
    # million units): positions and velocities may also be off by this
    # share of the reference's value, about 64 of a float's last bits.
    relative: float = 4e-6
    velocity: float = 5.0       # units a second
    rotation: int = 64          # Unreal angle units (65536 a turn): about 0.35 degrees
    time: float = 0.001         # seconds of the level's clock


EXACT = None  # compare_states with no tolerance: every byte must match

CONTINUOUS = {"x": "position", "y": "position", "z": "position",
              "vx": "velocity", "vy": "velocity", "vz": "velocity",
              "pitch": "rotation", "yaw": "rotation", "roll": "rotation"}


def float_bits(value: str) -> float:
    return struct.unpack("<f", bytes.fromhex(value)[::-1])[0]


def deviation(name: str, a: str, b: str) -> float:
    """How far apart two values of a continuous field are."""
    if CONTINUOUS[name] == "rotation":
        d = (int(a) - int(b)) % 65536
        return min(d, 65536 - d)
    return abs(float_bits(a) - float_bits(b))


@dataclass
class StateDiff:
    frames: int                 # frames compared
    first: str | None = None    # the first difference beyond tolerance, described
    # The largest drift within tolerance of each kind: (amount, where).
    worst: dict[str, tuple[float, str]] = field(default_factory=dict)

    def drift(self) -> str:
        return ", ".join(f"{kind} {amount:.4g} ({where})" for kind, (amount, where) in sorted(self.worst.items()))


def compare_states(ref: Path, new: Path, tol: Tolerance | None = EXACT) -> StateDiff:
    """Compare two state logs and report the first frame and actor that
    differ: exactly with no tolerance, as through phase 2 (and to check a
    recording against its own replay), or within `tol`."""
    diff = StateDiff(0)
    ra, na = read_frames(ref), read_frames(new)

    def note(kind: str, amount: float, where: str) -> None:
        if amount > diff.worst.get(kind, (0.0, ""))[0]:
            diff.worst[kind] = (amount, where)

    while True:
        r, n = next(ra, None), next(na, None)
        if r is None or n is None:
            if r is not None or n is not None:
                diff.first = f"the {'new' if r is not None else 'reference'} log ends after frame {diff.frames}"
            return diff
        diff.frames += 1
        (rh, rs), (nh, ns) = r, n
        frame = rh.split(" ")[1]
        if rh != nh:
            # "F <frame> <map> <time bits> <actor count>"
            rf, nf = rh.split(" "), nh.split(" ")
            if tol is None or rf[:3] != nf[:3] or rf[4:] != nf[4:]:
                diff.first = f"frame header differs: reference {rh!r}, new {nh!r}"
                return diff
            dt = abs(float_bits(rf[3]) - float_bits(nf[3]))
            if dt > tol.time:
                diff.first = f"frame {frame}: the level's time is {float_bits(rf[3]):.4f} in the reference, {float_bits(nf[3]):.4f} here"
                return diff
            note("time", dt, f"frame {frame}")
        if rs == ns:
            continue
        for name in sorted(set(rs) | set(ns), key=lambda k: int((rs.get(k) or ns.get(k))[0])):
            a, b = rs.get(name), ns.get(name)
            if a == b:
                continue
            if a is None or b is None:
                diff.first = f"frame {frame}: actor {name} only in the {'new' if a is None else 'reference'} log"
                return diff
            beyond = []
            for i in range(max(len(a), len(b))):
                field_name = STATE_FIELDS[i] if i < len(STATE_FIELDS) else f"field {i}"
                va, vb = (a[i] if i < len(a) else None), (b[i] if i < len(b) else None)
                if va == vb:
                    continue
                kind = CONTINUOUS.get(field_name)
                if tol is not None and kind and va is not None and vb is not None:
                    d = deviation(field_name, va, vb)
                    allowed = getattr(tol, kind)
                    if kind != "rotation":
                        allowed += tol.relative * abs(float_bits(va))
                    if d <= allowed:
                        note(kind, d, f"frame {frame}, {name}")
                        continue
                beyond.append(f"{field_name} {describe(field_name, va)} -> {describe(field_name, vb)}")
            if beyond:
                diff.first = f"frame {frame}: actor {name} ({a[2]}): " + "; ".join(beyond)
                return diff


def describe(name: str, value: str | None) -> str:
    if value is None:
        return "(none)"
    if name in ("x", "y", "z", "vx", "vy", "vz"):
        return f"{float_bits(value):.4f}"
    return value


# ---------------------------------------------------------------------------
# Input recordings.

def input_keys() -> dict[str, int]:
    """EInputKey's names (without IK_) and values, from the generated header."""
    text = (env.SRC / "Engine" / "Inc" / "EngineClasses.h").read_text(encoding="latin-1")
    block = text[text.index("enum EInputKey"):]
    block = block[:block.index("};")]
    return {m.group(1).lower(): int(m.group(2)) for m in re.finditer(r"IK_(\w+)\s*=\s*(\d+)", block)}


ACTIONS = {"press": 1, "hold": 2, "release": 3, "axis": 4}

# How many leading arguments of each command are frame numbers.
OFFSET_ARGS = {"hold": 2, "tap": 1, "axis": 2}


def compile_script(text: str, frames: int | None = None) -> str:
    """Turn a hand-written input script into a recording the harness replays.

        rate 30                       ticks a second (default 30)
        seed 1                        the random seed (default 1)
        frames 300                    the run's length
        hold <from> <to> <key>        key down at frame <from>, up at <to>
        tap <frame> <key>             down and up within the frame
        axis <from> <to> <axis> <d>   an axis event of size d every frame
        loop <from> <to> <period>     repeat the lines up to "end" every period
        ...                           frames from <from> until <to> (* for the
        end                           end of the run); their frame numbers
                                      count from each repeat's start

    frames, when given, replaces the script's own length.
        # comment

    Key names are EInputKey's without IK_ (W, Space, LeftMouse, MouseX...).
    Events go in phase P, as from the message pump."""
    keys = input_keys()
    rate, seed = 30, 1
    events: list[tuple[int, int, str]] = []  # (frame, order, line)

    def key(name: str) -> int:
        if name.lower() not in keys:
            raise ValueError(f"unknown key {name!r}")
        return keys[name.lower()]

    def ev(frame: int, k: int, action: int, delta: float = 0.0) -> None:
        bits = struct.unpack("<I", struct.pack("<f", delta))[0]
        events.append((frame, len(events), f"e {frame} P I {k} {action} {bits:08x}"))

    if frames is None:
        frames = next((int(w[1]) for w in (l.split("#", 1)[0].split() for l in text.splitlines())
                       if len(w) == 2 and w[0] == "frames"), 0)
    if not frames:
        raise SystemExit("error: the input script needs a 'frames' line")

    # Unroll the loops first: (line number, words, frame offset).
    lines: list[tuple[int, list[str], int]] = []
    body: list[tuple[int, list[str]]] | None = None
    for n, raw in enumerate(text.splitlines(), 1):
        words = raw.split("#", 1)[0].split()
        if not words:
            continue
        if words[0] == "loop":
            start, period = int(words[1]), int(words[3])
            stop = frames if words[2] == "*" else int(words[2])
            body = []
        elif words[0] == "end" and body is not None:
            for base in range(start, stop, period):
                lines += [(m, w, base) for m, w in body]
            body = None
        elif body is not None:
            body.append((n, words))
        else:
            lines.append((n, words, 0))
    if body is not None:
        raise SystemExit("error: input script: a loop has no end")

    for n, line, base in lines:
        try:
            op, args = line[0], [str(int(a) + base) if i < OFFSET_ARGS.get(line[0], 0) else a
                                  for i, a in enumerate(line[1:])]
            if op == "rate":
                rate = int(args[0])
            elif op == "seed":
                seed = int(args[0])
            elif op == "frames":
                pass  # read above
            elif op == "hold":
                ev(int(args[0]), key(args[2]), ACTIONS["press"])
                ev(int(args[1]), key(args[2]), ACTIONS["release"])
            elif op == "tap":
                ev(int(args[0]), key(args[1]), ACTIONS["press"])
                ev(int(args[0]), key(args[1]), ACTIONS["release"])
            elif op == "axis":
                for f in range(int(args[0]), int(args[1])):
                    ev(f, key(args[2]), ACTIONS["axis"], float(args[3]))
            else:
                raise ValueError(f"unknown command {op!r}")
        except (IndexError, ValueError) as e:
            raise SystemExit(f"error: input script line {n}: {e}")
    events.sort()
    return "\r\n".join(["DS9HARNESS 1", f"rate {rate}", f"seed {seed}",
                        *(e[2] for e in events), f"end {frames}"]) + "\r\n"
