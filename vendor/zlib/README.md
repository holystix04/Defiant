# zlib

The files of zlib's decompressing half, from <https://github.com/madler/zlib>,
release `1.4` (`zlib-1.4.tar.gz`, SHA-256
`02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584`; tag
commit `99623ef7097352da7993ba614161fd6a311e046e`), unchanged: `inflate.c`,
`inffast.c`, `inftrees.c`, `adler32.c`, `crc32.c`, `zutil.c` and the headers
they include. zlib license (`LICENSE`, the release's).

libunshield (`vendor/unshield`) inflates the InstallShield cabinets'
compressed files with it, for the installer (PLAN.md M28).
`cmake/unshield.cmake` builds it. Nothing else of zlib is needed: the game
never compresses, and never reads .gz files.
