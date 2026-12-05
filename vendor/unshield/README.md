# unshield

The library half of unshield, from <https://github.com/twogood/unshield>,
tag `1.6.2` (commit `51de441ba6893f11026d4671ccef9e8e2a4634fa`), unchanged:
`lib/` (except `lib/md5/`) and the two headers of `win32_msvc/` that the
library includes on Windows, `dirent.h` and `unistd.h`. MIT license
(`LICENSE`, the repository's; `win32_msvc/dirent.h` is Toni Ronkko's, also
MIT, as its own notice says).

The installer (`src/Install/`) reads the retail disc's InstallShield 6
cabinets with it, straight from the disc image, through its I/O callbacks
(PLAN.md M28). `cmake/unshield.cmake` builds it.

Left out:
- `lib/md5/`, RSA's MD5 reference code, whose license is not one this
  project takes (AGENTS.md, Hard Rule 3). The library checks each file it
  extracts with MD5; `src/Install/Src/Hash.cpp` gives it our own, under the
  names it calls (`src/Install/Unshield/md5/`). Without OpenSSL, it needs
  one or the other.
- `lib/unshield_config.h.in`, which its build turns into the configuration
  header; ours is `src/Install/Unshield/lib/unshield_config.h`.
- the command-line program (`src/`), the build files and the rest.

It needs zlib's `inflate` (`vendor/zlib`).
