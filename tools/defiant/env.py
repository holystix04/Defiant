"""Where Defiant's local caches live, and the Wine environments the tools
run Windows programs in: MSVC (tools/setup_msvc) and the game.

Nothing in the cache is ever committed (AGENTS.md Hard Rules 1 and 5). Every path can be
moved with the DEFIANT_CACHE environment variable; the default is
~/.cache/defiant.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tomllib
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
CONFIG = REPO / "config"
# The source tree, in Epic's layout.
SRC = REPO / "src"

CACHE = Path(os.environ.get("DEFIANT_CACHE", Path.home() / ".cache" / "defiant"))
GAME_COPY = CACHE / "game"
GAME_WINEPREFIX = CACHE / "wine-game"


def game_config() -> dict:
    with open(CONFIG / "game.toml", "rb") as f:
        return tomllib.load(f)


def game_install() -> Path:
    """The original install. Read only: never modified (AGENTS.md rule 2)."""
    default = game_config()["install"]["default"]
    return Path(os.environ.get("DEFIANT_GAME_DIR", default)).expanduser()


def original(rel: str) -> Path:
    """The original binary at rel (e.g. "system/DS9.exe") as Defiant matches
    it. That is the install's file, except for DS9.exe: the install carries
    a no-CD patch, and the target is the retail exe (AGENTS.md rule 5), so a
    copy with the retail bytes restored is kept in the cache and returned."""
    import hashlib
    src = game_install() / rel
    r = game_config().get("retail_ds9", {})
    if r.get("file") != rel:
        return src
    out = CACHE / "retail" / Path(rel).name
    if out.is_file() and hashlib.sha1(out.read_bytes()).hexdigest() == r["sha1"]:
        return out
    data = bytearray(src.read_bytes())
    off, retail, patched = r["offset"], bytes.fromhex(r["retail"]), bytes.fromhex(r["patched"])
    if bytes(data[off:off + len(retail)]) == patched:
        data[off:off + len(retail)] = retail
    if hashlib.sha1(data).hexdigest() != r["sha1"]:
        sys.exit(f"error: cannot restore the retail {rel} from {src}")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(bytes(data))
    return out


def to_windows(path: Path | str) -> str:
    """Turn a Unix path into the path Wine sees through its Z: drive."""
    return "Z:" + str(Path(path).resolve()).replace("/", "\\")


def _wine_base(prefix: Path) -> dict[str, str]:
    env = dict(os.environ)
    env.update(
        WINEPREFIX=str(prefix),
        WINEDEBUG=env.get("WINEDEBUG", "-all"),
        WINEDLLOVERRIDES="mscoree,mshtml=",  # no Mono/Gecko install prompts
    )
    return env


def msvc_wine_env() -> dict[str, str]:
    """The environment for the modern MSVC under Wine (tools/setup_msvc): its
    own prefix, which cmake/msvc-wine/wrapper uses too."""
    return _wine_base(CACHE / "wine-msvc")


# Vulkan on the CPU, Mesa's lavapipe, so that the tests' frames don't depend
# on the machine's GPU (as the references, from wined3d on llvmpipe, don't).
# Its manifest's name differs between distributions: lvp_icd.json on Arch,
# lvp_icd.x86_64.json on Debian, Ubuntu and Fedora.
LAVAPIPE_DIRS = ("/usr/share/vulkan/icd.d", "/usr/local/share/vulkan/icd.d", "/etc/vulkan/icd.d")
LAVAPIPE_NAMES = ("lvp_icd.json", "lvp_icd.x86_64.json")


def lavapipe() -> Path | None:
    """Lavapipe's Vulkan driver manifest, if it is installed."""
    for folder in LAVAPIPE_DIRS:
        for name in LAVAPIPE_NAMES:
            path = Path(folder) / name
            if path.is_file():
                return path
    return None


def use_lavapipe(env: dict[str, str], *, required: bool) -> None:
    """Point the Vulkan loader at lavapipe, unless VK_DRIVER_FILES (or the
    older VK_ICD_FILENAMES) already names a driver, which is how a run picks
    another one on purpose. Without lavapipe the loader would take the GPU,
    and the tests would compare another driver's frames without saying so;
    where the run needs Vulkan (required), that stops it instead."""
    if "VK_DRIVER_FILES" in env or "VK_ICD_FILENAMES" in env:
        return
    found = lavapipe()
    if found:
        env["VK_DRIVER_FILES"] = str(found)
    elif required:
        names = ", ".join(f"{d}/{n}" for d in LAVAPIPE_DIRS for n in LAVAPIPE_NAMES)
        sys.exit("error: the tests run Vulkan on Mesa's lavapipe, which isn't installed "
                 f"(none of {names}).\n"
                 "Install it (Arch: vulkan-swrast; Debian, Ubuntu and Fedora: mesa-vulkan-drivers), "
                 "or set VK_DRIVER_FILES to the driver to run on instead.")


def game_wine_env() -> dict[str, str]:
    """The environment for running the game: its own prefix, so game runs
    never touch the compiler's, and Vulkan on lavapipe where it is installed
    (the retail executable, and the tools that only set up the prefix, need
    no Vulkan; harness.game_env insists on it where the run does)."""
    env = _wine_base(GAME_WINEPREFIX)
    use_lavapipe(env, required=False)
    return env


def make_prefix(env: dict[str, str]) -> None:
    prefix = Path(env["WINEPREFIX"])
    if (prefix / "system.reg").is_file():
        return
    prefix.mkdir(parents=True, exist_ok=True)
    subprocess.run([require("wineboot"), "--init"], env=env, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def require(cmd: str) -> str:
    found = shutil.which(cmd)
    if not found:
        sys.exit(f"error: '{cmd}' is not installed")
    return found


def git(*args: str, cwd: Path | None = None) -> str:
    return subprocess.run(
        ["git", *args], cwd=cwd, check=True, capture_output=True, text=True
    ).stdout.strip()


def git_checkout(repo: str, commit: str, dest: Path, sparse: str | None = None) -> None:
    """Make `dest` a detached checkout of `commit`, cloning or fetching as
    needed. With `sparse`, only that directory is checked out."""
    if not (dest / ".git").is_dir():
        dest.parent.mkdir(parents=True, exist_ok=True)
        extra = ["--sparse"] if sparse else []
        git("clone", "--quiet", "--filter=blob:none", "--no-checkout", *extra, repo, str(dest))
    elif git("rev-parse", "HEAD", cwd=dest) == commit:
        return
    else:
        git("fetch", "--quiet", "--filter=blob:none", "origin", commit, cwd=dest)
    if sparse:
        git("sparse-checkout", "set", "--cone", sparse, cwd=dest)
    git("checkout", "--quiet", "--detach", commit, cwd=dest)


def start_wineserver(env: dict[str, str]) -> None:
    """Keep one wineserver, and the prefix's background services, alive;
    starting them on every call is slow.

    Both outlive the call that starts them and inherit its stdio. If that is
    a pipe (a captured subprocess, `| tail`, a CI log), its reader never sees
    EOF and hangs. So they are started here with stdio on /dev/null before
    any tool runs; later Wine calls find them already running."""
    quiet = dict(stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    subprocess.run([require("wineserver"), "-p"], env=env, check=False, **quiet)
    subprocess.run([require("wine"), "wineboot"], env=env, check=False, **quiet)
