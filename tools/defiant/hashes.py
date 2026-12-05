"""SHA-256 lists in `sha256sum` format, and checking a directory against one."""

from __future__ import annotations

import hashlib
from pathlib import Path
from typing import Callable


def read_list(path: Path) -> dict[str, str]:
    """Map relative path -> hex digest. Blank lines and '#' comments are skipped."""
    entries = {}
    for line in path.read_text().splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        digest, name = line.split(maxsplit=1)
        entries[name.strip()] = digest.lower()
    return entries


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def verify_tree(tree: Path, expected: dict[str, str], log: Callable[[str], None]) -> bool:
    """Every listed file present with the right hash, and nothing else
    (a `.git` directory is ignored). Reports up to 20 problems of each kind."""
    missing, bad = [], []
    for rel, digest in expected.items():
        p = tree / rel
        if not p.is_file():
            missing.append(rel)
        elif sha256(p) != digest:
            bad.append(rel)
    on_disk = {
        p.relative_to(tree).as_posix()
        for p in tree.rglob("*")
        if p.is_file() and ".git" not in p.relative_to(tree).parts
    }
    extra = sorted(on_disk - expected.keys())

    for kind, items in (("missing", missing), ("hash mismatch", bad), ("unexpected file", extra)):
        for rel in items[:20]:
            log(f"{kind}: {rel}")
    if missing or bad or extra:
        log(f"{tree}: {len(missing)} missing, {len(bad)} mismatched, {len(extra)} unexpected")
        return False
    log(f"verified {len(expected)} files in {tree}")
    return True
