# Defiant

Defiant is a port of *Star Trek: Deep Space Nine – The Fallen* (The Collective, 2002) to modern platforms, built from the game's decompiled C++ source.

The game runs on Unreal Engine 1, build 338. Every one of its native binaries has been decompiled to C++ that compiles back to the original machine code. That byte-accurate decompilation is kept in a [separate repository](https://github.com/holystix04/Star-Trek-DS9-The-Fallen-Decomp). **Here, the source is free to change.** The goal is a **faithful-plus** port:
- the game looks and plays as it did by default;
- it adds modern resolutions and widescreen, high frame rates, a Vulkan renderer, modern input and bug fixes;
- it runs natively on **Windows x86-64 and Linux x86-64**.

**This repository holds no game files.** You need your own retail disc of the game. The finished port installs its data from your disc image and checks every file against a list of known hashes. Nothing from the game is ever copied into the repository.

- [`docs/PLAN.md`](docs/PLAN.md) is the plan: architecture, install model, phases and decisions.
- [`AGENTS.md`](AGENTS.md) is the working guide, with the tools and the rules for contributing.

## Status

**1.0: all seven phases are done.** The game builds with CMake into one 64-bit executable, for Windows (MSVC, natively or under Wine on Linux) and for Linux (GCC or Clang). It runs on SDL3 and miniaudio, with no assembly left, and installs its data from your retail disc image. Phase 7 added the faithful-plus features. Each is an ini setting whose default keeps the original's look and play; the player's [`README.txt`](src/Install/README.txt) lists them. The phases were:

| Phase | What changed |
|---|---|
| 1. Test harness | Screenshot and input-replay tests, recorded while the code was still identical to retail |
| 2. Cleanup | The decompilation's matching tools and match-only code removed |
| 3. Modern toolchain | CMake and current MSVC (still 32-bit Windows), linked into one executable |
| 4. Portability | SDL3, the Vulkan renderer, miniaudio in place of Miles, all assembly in C++, the ISO installer |
| 5. Windows x64 | 64-bit |
| 6. Linux x64 | Native Linux |
| 7. Faithful-plus features | Any resolution and HiDPI, Hor+ widescreen, menus on wide frames, vsync and a frame limiter, MSAA and anisotropic filtering, gamepads and the raw mouse; the 32-bit build dropped |

**Since 1.0,** Windows has a Direct3D 12 renderer, its default; Linux uses Vulkan, which Windows keeps as the other choice. The options menu's video page switches between them. What is still open is in [PLAN.md §12](docs/PLAN.md#12-open-decisions-after-10).

## Playing

1. Download a build from the repository's releases, or from any CI run's artifacts (`defiant-<version>-windows-x64.zip`, `defiant-<version>-linux-x64.tar.gz`), or build it yourself and run `cmake --install build/<preset> --prefix <dir>`. You get a `DS9TheFallen/` folder with the executable in `System/`.
2. Put your retail disc image (`.iso`) into that folder. A mounted disc or a copy of the CD's files works too, with `-install=<path>`.
3. Start `System/DS9.exe` (`System/DS9` on Linux). On its first run it extracts the game data from the image and checks every file against the committed manifest.

The player's [`README.txt`](src/Install/README.txt), which comes in the folder, has the details and the settings.

## Building

### What you need

- **Linux builds:** GCC 13+ or Clang 17+, CMake 3.25+, `ninja`, `git`, Python 3.11+, and glslang (`glslangValidator`) 14+ for VulkanDrv's shaders. SDL3 and the Vulkan headers are fetched by CMake; SDL needs the X11 and Wayland development headers to build in their support (the CI job in [`.github/workflows/build.yml`](.github/workflows/build.yml) lists the Debian packages).
- **Windows builds:** Visual Studio with MSVC 14.52 and the Windows SDK, run from an x64 developer prompt. From Linux, `tools/setup_msvc` installs the same toolchain under Wine; that also needs `wine` and msitools (`msiextract`).
- **The tests** also need `wine` (with 32-bit support, for the retail executable they compare with), `xvfb-run`, `setarch` (util-linux), `7z`, Mesa's lavapipe (`vulkan-swrast` on Arch, `mesa-vulkan-drivers` on Debian, Ubuntu and Fedora; the tests stop without it, unless `VK_DRIVER_FILES` names another driver), and your own copy of the game (below).

Caches, downloads and test copies go into `~/.cache/defiant/` (set `DEFIANT_CACHE` for another place). Every download is checked against hashes committed in `config/`, or, for MSVC, in Microsoft's own manifest.

### Build

```sh
cmake --preset x64-gcc && cmake --build --preset x64-gcc         # Linux, GCC: build/x64-gcc/system/DS9
cmake --preset x64-clang && cmake --build --preset x64-clang     # Linux, Clang: build/x64-clang/system/DS9

tools/setup_msvc                                                 # once: MSVC and the Windows SDK under Wine (about 1 GB)
cmake --preset x64-msvc-wine && cmake --build --preset x64-msvc-wine   # Windows, from Linux: build/x64-msvc/system/DS9.exe
```

On Windows, the `x64-msvc` preset builds the same `DS9.exe` from an x64 developer prompt. `tools/setup_msvc` downloads the Visual Studio Build Tools from Microsoft, which means accepting their license.

The build needs nothing from the game.

### Test

The tests run the game, so they need your own copy of it:

- **The installed retail game,** at `~/Games/DS9TheFallen` unless `DEFIANT_GAME_DIR` says otherwise. Its binaries must be the versions listed in [`config/game.sha1`](config/game.sha1). `DS9.exe` may be the retail one or the common no-CD-patched one; the tools restore the retail bytes in their own copy.
- **The retail disc image,** at `~/Games/DS9TheFallen.iso` unless `DEFIANT_ISO` says otherwise. The tools only read it, to repair data files in the test copy.

Never put the binaries into your own installation of the game. The tools run the game from a test copy they keep in `~/.cache/defiant/game/`.

```sh
tools/make_test_copy --overlay build/x64-gcc/system    # the game with our executable
tools/smoke_test Title M01_KiraL1A                     # load maps and watch for errors
tools/screenshot_test TrainingRoom                     # fixed cameras, compared with references
tools/replay_test explore_TrainingRoom                 # replayed input, actor state compared
tools/check --smoke                                    # every gate, as for a pull request
```

- **The smoke test** compares the game's log with a baseline taken from the original binaries. Record that baseline once, on a fresh test copy: `tools/make_test_copy --clean && tools/smoke_test --record-baseline`.
- **The screenshot and replay tests** run the game under a test harness that makes each run repeatable (a fixed tick, a virtual clock, a fixed seed), with Vulkan on Mesa's lavapipe under Xvfb. Their references stay in `~/.cache/defiant/harness/`: the screenshots from the phase 1 build, with a 64-bit picture of two cameras in `shots-x64/`, and the 64-bit replays in `replays-x64/` (PLAN.md M60). On a new machine, take them with your own build:
  - `tools/screenshot_test --record` for every map's cameras;
  - `tools/replay_test make` for the scripted sessions listed in `config/replays/sessions.txt`: one run of the `explore.txt` input on every map, and a short walk in TrainingRoom;
  - `tools/replay_test record NAME MAP` records a session you play yourself.
- **The test copy's data** is checked against the install manifest's hashes of the disc's plain files (`config/disc-v1.0.sha1`); a file that differs is taken from your ISO with `7z`. With `--overlay`, the copy gets the mark of a finished install (`System/Installed.sha1`), so that our executable doesn't look for the disc.
- **To play the test copy,** run `system/DS9` from `~/.cache/defiant/game/` when it has the Linux executable, or `system/DS9.exe` with `WINEPREFIX=~/.cache/defiant/wine-game` when it has a Windows one.

## Rules for the repository

- **Nothing from the game is ever committed:**
  - no game files and no extracted assets;
  - no screenshots or test references made from the game;
  - no delinked objects and no disassembly.
- **No toolchain or SDK is ever committed.**
- **Third-party code must be permissively licensed,** and is vendored with its license in `vendor/`.
- **There is no open-source license.** The project is non-commercial, and you need your own copy of the game. Files derived from Epic's UT 432 public source keep Epic's notices and terms.

The full rules, including those on reference sources, are in [`AGENTS.md`](AGENTS.md).
