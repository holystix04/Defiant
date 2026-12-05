"""What the tools still need to know about a module's original binary:
config/<Module>/module.toml.

[module] names the binary in the game install and its base address:
tools/gen_classes reads its exports. [slots], where there is one, names the
script ints the module's C++ keeps something pointer-sized in, with the C++
type gen_classes declares each one as ("Class.Variable" = "type").

How the modules are compiled and linked is in the CMake build
(CMakeLists.txt, src/<Module>/CMakeLists.txt).
"""

from __future__ import annotations

import tomllib
from dataclasses import dataclass
from pathlib import Path

from . import env


@dataclass
class Module:
    name: str
    dir: Path
    binary: str
    base: int
    slots: dict[str, str]

    def binary_path(self) -> Path:
        """The original binary: for DS9.exe, the retail one."""
        return env.original(self.binary)


def load(name: str) -> Module:
    d = env.CONFIG / name
    with open(d / "module.toml", "rb") as f:
        cfg = tomllib.load(f)
    m = cfg["module"]
    return Module(name, d, m["binary"], m["base"], cfg.get("slots", {}))
