# Defiant

Defiant is a faithful-plus port of the 2002 game *Star Trek: Deep Space Nine – The Fallen* to modern platforms, built from the game's decompiled source.

The decompilation is complete: every function of every binary matched the original. That byte-accurate version lives in its own repository. **This repository no longer has to match anything.** It is moving to modern compilers, 64-bit Windows and Linux, SDL3 and Vulkan.

## The Plan

[`docs/PLAN.md`](docs/PLAN.md) is the agreed plan: goal, scope, architecture, install model, phases, tests, and the decision log (M1–M80). Read it before starting any task. Change it only in a PR.

Key facts:
- **The source is Unreal Engine 1 build 338**, an **8-bit (ANSI) build**, and `TCHAR` stays `char` (M17).
- **The Collective's game code** (`CTVE_*`) and `C3DEngine.cpp` live in Engine. The C3D library (`src/C3D/`) is shared by Engine, Render and Miles.
- **Targets:** Windows x86-64 and Linux x86-64. 32-bit Windows was only a stepping stone, dropped in phase 7 (M3, M71).
- **One statically linked executable** (M10): SDL3 platform layer, Vulkan renderer, miniaudio audio.
- **The retail `.u` packages and maps load unchanged** (M12). There is no script recompilation.
- **Players install the data from their own retail ISO** (M28–M33), verified against a committed per-file manifest.
- **CI publishes the executables** (M72): every run's artifacts hold the Windows and Linux packages, and a pushed `v` tag makes them a GitHub release.

**Current phase: none; phase 7 has exited, and this is 1.0.** PLAN.md §12 lists what is open after 1.0. The phases were:
1. harness;
2. cleanup;
3. modern toolchain, 32-bit;
4. portability, 32-bit;
5. Windows x64;
6. Linux x64;
7. faithful-plus features.

Update this line when a phase exits.

## Game Files

- **The installed game** is found through `DEFIANT_GAME_DIR`; without it, `config/game.toml` gives a default (`~/Games/DS9TheFallen`). Only the tests need it; the build doesn't.
- **The retail disc image** is found through `DEFIANT_ISO`, with `~/Games/DS9TheFallen.iso` as the default. Disc v1.0 is the version the code was built against; the installer knows its European pressing (ours) and its US one (M90). Its layout is in PLAN.md §3.

**NO FILES FROM EITHER, AND NOTHING EXTRACTED FROM THEM, SHOULD EVER BE COMMITTED TO THIS REPO.**

## Source Code Help

Epic's UT 432 public source (`tools/setup_references`) shows how Epic wrote the portable parts of UE1: `UnGnuG.h`, `UnUnix.h`, the Linux file manager. It may be adapted.

## Hard Rules

1. **Nothing derived from game bytes is ever committed.**
   - That covers game files, extracted assets, delinked objects, disassembly dumps, Ghidra projects or exports that contain bytes, screenshots, and test references such as replay logs and state dumps.
   - What may be committed:
     - our own source, config and tools;
     - hash lists, including the per-file install manifest (M30).
2. **Never modify the original game install, or the ISO.**
   - Run the retail game only from the test copy at `~/.cache/defiant/game/`.
   - Run our build only from installs we make ourselves, such as `~/.cache/defiant/game-modern/`.
3. **Provenance.**
   - **UT 432 public source** (Epic's `ut432pubsrc`) may be copied and adapted. Files derived from it keep Epic's notices.
   - **Third-party code** comes in only under a permissive license: MIT, BSD, zlib, Apache-2.0, Boost or public domain.
     - Never GPL or LGPL; that rules out OpenAL Soft and FFmpeg.
     - Never code from projects without a clear license that allows it.
     - Vendored code lives in `vendor/<name>/` together with its license file.
   - **Write every comment in your own words.**
4. **No CD check, and only verified retail data.**
   - The game has no CD check (M30).
   - It installs its data only from the player's retail media, and every extracted file must match the committed manifest.
   - No code path loads data that skipped that check.
5. **Never commit a toolchain or an SDK.** That covers VC6, MSVC, msvc-wine's downloads, the DirectX SDK and the Vulkan SDK. They live in `~/.cache/defiant/` and are set up by `tools/setup_*`.

## Setup

**Needed now:**
- GCC 13+ and Clang 17+, CMake 3.25+, `ninja`, `git`, Python 3.11+, `xvfb-run`, `setarch` (util-linux) and `7z`;
- `wine`, for the MSVC builds and the retail executable;
- msitools (`msiextract`), which `tools/setup_msvc` needs to unpack the Windows SDK;
- glslang (`glslangValidator`) 14+, which compiles VulkanDrv's shaders, and Mesa's lavapipe (Arch's `vulkan-swrast`, Debian's and Fedora's `mesa-vulkan-drivers`), on which the tests run Vulkan; a test run that needs Vulkan stops without it, unless `VK_DRIVER_FILES` names another driver.

Caches live under `~/.cache/defiant/` (override with `DEFIANT_CACHE`).

**The Linux build** (phase 6 on):

```sh
cmake --preset x64-gcc && cmake --build --preset x64-gcc
```

writes the executable `DS9`, with every module linked in (M10), to `build/x64-gcc/system/`; `x64-clang` builds it with Clang into `build/x64-clang/system/`.

**The Windows build** (phase 3 on): `tools/setup_msvc` once, then

```sh
cmake --preset x64-msvc-wine && cmake --build --preset x64-msvc-wine
```

writes the 64-bit `DS9.exe` to `build/x64-msvc/system/`. On Windows, the `x64-msvc` preset does the same from an x64 developer prompt. The build needs nothing from the game install. (The 32-bit build went in phase 7.)

### Tools that stay

| Tool | What it does | How long it stays |
|---|---|---|
| `tools/setup_msvc` | Installs MSVC 14.52 and the Windows SDK through the pinned msvc-wine (`config/toolchain/msvc.toml`) into `~/.cache/defiant/msvc/`, with their own Wine prefix (`wine-msvc/`). The CMake toolchain file and `cmake/msvc-wine/` run them | Long-term (the Windows builds from Linux) |
| `tools/setup_references` | Fetches the pinned UT 432 public source | Long-term |
| `tools/gen_classes <Module> [--check]` | Writes `src/<Module>/Inc/<Module>Classes.h` from the script packages. Phase 5 extends it to 8-byte pointer layouts | Long-term |
| `tools/make_test_copy [--overlay DIR]` | Builds the retail reference copy in `~/.cache/defiant/game/` (with `--overlay`, our executable in place of the retail binaries: `DS9.exe`, or the Linux `DS9`, which then runs natively, without Wine), with retail `DS9.exe` restored and its own Wine prefix (`~/.cache/defiant/wine-game/`). Data files in `Maps/`, `Textures/` and `Sounds/` that differ from the install manifest (`config/disc-v1.0.sha1`) are taken from the ISO with `7z`. With `--overlay` it writes the install mark (`System/Installed.sha1`), so that our executable doesn't look for the disc | Long-term |
| `tools/smoke_test [maps]` | Runs the game on each map and fails on crashes, message boxes, `Critical` lines, or errors the original doesn't log. Record the baseline once with `--record-baseline` on a fresh copy | Long-term |
| `tools/screenshot_test [maps] [--record] [--video] [--rt\|--rt-full\|--settings] [--rebase-x64 MAP/CAMERA...]` | Fixed cameras on each map under the test harness (`UnHarness.h`), Vulkan on lavapipe under Xvfb (`DEFIANT_RENDER_DEVICE=D3DDrv.D3DRenderDevice` for the retail executable), compared with the references in `~/.cache/defiant/harness/shots/` (for a 64-bit test copy, `shots-x64/` replaces the cameras it has, PLAN.md M60; `--rebase-x64` takes one after review). `--record` takes them; the first time, the harness picks each map's cameras. `--rt` runs the same cameras with `RayTracedShadows` on, against `shots-rt/` (PLAN.md M78), which our build records and the owner reviews by eye; `--rt` runs the shadows alone (`RayTracedBounce=0`); `--rt-full` adds `RayTracedAO`, `RayTracedSoftShadows` and `RayTracedBounce` at its default (2), against `shots-rt-full/` (M79, M80). `--settings` takes each page of the settings overlay (`-opensettings=PAGE`) and the options' Advanced tab (`-openoptions=Advanced`) over M01_SiskoL1A's first camera, against `shots-settings/` (M85, M95). Captures are the frame as rendered; images are brightened to be viewed and compared | Long-term |
| `tools/replay_test [names] [--video]` | Replays recorded input and compares the per-frame actor-state log with the reference in `~/.cache/defiant/harness/replays/` (`replays-x64/` when the test copy's `DS9.exe` is 64-bit, PLAN.md M60; `rebase` there takes the input from the 32-bit set). `record NAME MAP` records you playing; `script NAME MAP FILE` turns a hand-written input script (`config/replays/`) into a session; `make` creates the scripted sessions `config/replays/sessions.txt` lists (an `explore_<Map>` session for every map); `rebase` retakes a reference | Long-term |
| `tools/check [--smoke [--build B] [--rt]] [--only B] [--update-warnings]` | The PR checks in one go: the builds from scratch (on Linux `x64-gcc`, `x64-clang` and `x64-msvc`; `--only` picks some), each with its warnings checked against `config/warnings/<build>.txt`; with `--smoke`, the smoke, screenshot and replay tests on `x64-gcc`'s executable, or `--build`'s (`x64-clang`, `x64`) (about an hour), and with `--rt`, `screenshot_test --rt` and `--rt-full` as well | Long-term |

### What phases 2 to 7 changed

- **Phase 2:** the matching tools, `progress/`, objdiff, the address maps and the match-only scaffolding in `src/`, except three calibration sites that change floating-point results (PLAN.md §8, phase 2), which phase 3 removed once the replays compared within tolerances.
- **Phase 3:** the VC6 build (`configure.py`, `tools/compile`, `tools/msvc`, `tools/setup_toolchain`, the `.def` export tables, `tools/gen_def`, `tools/stub_implib`, `tools/check_release`, `tools/check_headers`), the DirectX 7 SDK setup and JWasm. The CMake files in `src/<Module>/` say how each module is built. What is left of `config/<Module>/module.toml` names the original binary that `tools/gen_classes` reads.
- **Phase 4:**
  - the S3TC object and with it Ghidra, `tools/setup_ghidra` and `tools/delink`; Engine compresses DXT1 with `stb_dxt` (`vendor/stb/`);
  - the CD check;
  - the assembly (Fire's `.asm` files and `ml`, Render's transforms and lighting, the 3DNow! paths, `C3DEngine`'s x87, CPUID and `rdtsc`) and the CPU dispatch. Timing uses `std::chrono::steady_clock`.
  - the guard macros' call history, which the crash handler replaces.
  - `mss32.dll` and `tools/import_stub`: Miles' `AIL_*` calls go to our shim over miniaudio (`src/Miles/Src/MilesShim.cpp`, `vendor/miniaudio/`). Miles no longer includes `windows.h`.
  - Window.dll, WinDrv's Win32 code and `UnEngineWin.h`, with the launcher's splash screen, wizards and log window. An SDL3 client (`src/Platform/`, fetched by `cmake/sdl3.cmake`) keeps WinDrv's package and class names, which the inis and menus use; the log goes to the file and stdout.
  - Core's Win32 code: `UnVcWin32.cpp` became the portable `UnPlatform.cpp` (SDL and the standard library) and the small Windows file `UnWindows.cpp`; the unused DLL loading functions went (M10). Core's Windows devices became portable: `FFileManagerStd` (`std::filesystem` and file streams), and `FOutputDeviceDialogError` and `FFeedbackContextDialog` over SDL's message boxes (`appMessageBox`, which logs a `Warning: Message box:` line that `tools/smoke_test` fails on).
  - IpDrv's WinSock 1.1: it uses WinSock 2 through `src/IpDrv/Src/UnSocket.h`, which gives Unix sockets WinSock's names; host lookups use `getaddrinfo` on a `std::thread`.
  - `tools/extract_res` and the `DEFIANT_GAME_FILES` switch: `DS9.exe` has its own icon and version (`src/Launch/Res/`), and the build reads nothing from the game install;
  - D3DDrv, OpenGLDrv and SoftDrv (with the last inline assembly and the `ASM` switch), and the viewport's software frame buffer. An ini that names a device that went gets VulkanDrv; a temporary viewport gets NullDrv.
  - Video for Windows' `MCIWnd` and its fixed 12 seconds: our own Cinepak decoder (`src/Platform/Src/Cinepak.cpp`, checked against the disc's intro frame for frame) and player (`Movie.cpp`: SDL's Vulkan renderer, miniaudio) play the intro to its end, or until a key or a click; test runs skip it.
- **Phase 4 added** VulkanDrv (`src/VulkanDrv/`), which draws what D3D7 drew (PLAN.md M54): volk and VMA in `vendor/`, Vulkan-Headers fetched by `cmake/vulkan.cmake`, shaders compiled by glslang at build time. It is the only renderer, and the tests run it on lavapipe.
- **Phase 4 added** the installer (`src/Install/`, PLAN.md §7, M56): on first start, or with `-install=<path>`, `DS9.exe` takes the data from the player's `.iso` (our ISO 9660/Joliet reader, libunshield and zlib's inflate in `vendor/`), checks every file against `config/disc-v1.0.sha1`, which the build puts into the executable, and writes `System/Installed.sha1` last. `cmake --install` lays out `DS9TheFallen/System/DS9.exe` with the player's `README.txt`.
- **Phase 5** made the build 64-bit (the `x64-msvc` presets), keeping the 32-bit one beside it:
  - `PTRINT`, `UPTRINT` and `SIZE_T` are pointer-sized; `DWORD` and `INT` stay 32-bit.
  - Bytecode holds `GObjObjects` indices where it held object pointers (M58): `SerializeExpr` writes them, `PeekScriptObject` and `FFrame::ReadObject` read them.
  - `/Zp4` and the headers' `#pragma pack(4)` went: native classes and script share natural layouts (M57). Script's `int` placeholders for C++ data are *script slots*, registered with `IMPLEMENT_SCRIPT_SLOT` next to the class's `IMPLEMENT_CLASS`, and given C++ types by `[slots]` in `config/<Module>/module.toml`. `UClass::Link` stops the game when a native class's size, or an offset in the `VERIFY_CLASS_LAYOUTS` tables `tools/gen_classes` writes, differs from script's.
  - `FMallocWindows` finds pools through a hash table of 16MB regions (M59).
  - The x64 build has its own replay references, `harness/replays-x64/`, and its own picture of the two screenshot cameras where SSE2 changes what is drawn, `harness/shots-x64/` (M60).
- **Phase 6** added Linux x86-64, with GCC and Clang (the `x64-gcc` and `x64-clang` presets):
  - `UnGnuG.h` and `UnUnix.cpp` (Core), `PlatformUnix.cpp` (the console log) and `CrashUnix.cpp` (a signal handler that logs a symbolized backtrace, then the usual critical error);
  - the flags and layout marks that keep MSVC's semantics (PLAN.md M61): `GCC_BASE` on a derived class's first member and `GCC_PACK` on bitfield runs, which `tools/gen_classes` writes; standard `for` scoping everywhere;
  - Core's own random numbers and sort, which do what Microsoft's runtime does on every platform (M62);
  - file names matched case-insensitively on Linux (M41, M64);
  - the gates run the Linux executable natively, against the x64 references (M63); warnings are gated per compiler (M64).
- **Phase 7** added the faithful-plus features, each an ini setting (the player's `src/Install/README.txt` lists them) whose default keeps the original's look and play:
  - the desktop's size full screen, HiDPI windows, any size in the menus (PLAN.md M65);
  - Hor+ widescreen, `HorPlusFOV` (M66), and the menus in a 4:3 part of a wide frame, `MenusAt4By3` (M67);
  - vsync on by default and `MaxFrameRate`, after an audit of the game at high frame rates (M68);
  - VulkanDrv's `MultiSamples` and `Anisotropy` (M69);
  - SDL gamepads and `RawMouse` (M70);
  - and dropped the 32-bit build (M71).
- **After 1.0,** D3D12Drv (`src/D3D12Drv/`, Windows only, PLAN.md M77) draws what VulkanDrv draws, with Direct3D 12, and is the Windows build's default device; Linux's is VulkanDrv. What the two share moved into `src/HardwareDrv/`. Its HLSL shaders are compiled by the Windows SDK's fxc, under Wine through `cmake/msvc-wine/x64/fxc` on Linux. The options menu's video page switches devices: Change restarts with `-changevideo`, which asks which one to use. The tests still run Vulkan; `DEFIANT_RENDER_DEVICE=D3D12Drv.D3D12RenderDevice` on a Windows test copy runs D3D12 on Wine's vkd3d.
- **After 1.0,** the `METRICS` command and `Metrics` setting (`Off`, `Normal`, `High`; F12 when free) show a performance overlay (Render's `URender::DrawMetrics`, from Engine's `GFrameMetrics`), and the log has more for diagnosing reports: the build's `git describe`, the CPU, displays, settings, each GPU tried and why one wasn't used, the audio device, each map's load time, its frame rate summed up when left, and its hitches (PLAN.md M83).
- **After 1.0,** `DS9 -benchmark` (PLAN.md M93; Engine's `FBenchmark`, a test-harness run) times frames at cameras on a list of maps in every ray tracing mode, on VulkanDrv whatever the ini's device (`BENCHDEVICE=` names another), and writes `System/Benchmark.log`, for measuring on a real GPU what lavapipe can't. The device's `RTMODE` command switches the mode while the game runs; its `EVERYRAY` traces the rays M92 leaves out, so that one build compares both. Its other modes (M94) switch off, one at a time, what the device does to draw a ray-traced frame faster (the `RTOPT` command), or take the rays or the lights out to see what is left (`RTMODE`'s `NORAYS`, `NOLIGHTS`), and it writes the pictures of modes that should match and don't to `Benchmark/`, beside `System/`: pictures of the game, never committed.
- **After 1.0,** the retail options dialog has a sixth tab, Advanced, with the settings overlay's settings (PLAN.md M95). Engine's `FSettingsMenu` (`UnSettings.cpp`) adds it each time the dialog is made, by calling UWindow's script functions through `ProcessEvent`, and reads its controls each tick; no package changes. Core's relink of native bools now gives each its own bit, so the bools that C++ sets on (`HorPlusFOV`, `UseGamepad`) can be turned off. The Video tab's color depth is 32-bit by default (M96).
- **After 1.0,** VulkanDrv keeps a frame's draws in a list and puts them in its commands at the frame's end (`IssueDraws`), and records a frame while the GPU draws the one before, from a second set of commands and memory (PLAN.md M94). Nothing the frame in flight may use is destroyed or written under it: it is retired until that frame is done (`DestroyAccel`, `RetireBuffer`, `RetiredTextures`), or waits for it (`WaitForFrame`).

## How to Work

- **One task is one coherent change:** one branch and one PR, in your own git worktree. Keep PRs reviewable. A phase is many PRs.
- **Follow the phase order** in PLAN.md §8.
  - Work for a later phase waits unless the plan says otherwise. For example, VulkanDrv is phase 4, not phase 3.
  - Each phase changes one major thing, so a regression has one suspect.
- **Behavior is checked by tests, not by matching** (PLAN.md §9):
  - **Smoke test:** every map loads and runs.
  - **Screenshot comparison:** fixed camera positions on every map, compared with the phase 1 references.
  - **Replay tests:** recorded input, comparing the actor-state log. The comparison is exact through phase 2; from phase 3 it uses tolerances and reports the first frame and actor that diverge. Its references were re-recorded with the phase 3 build (PLAN.md M51); phase 1's are kept in `~/.cache/defiant/harness/replays-phase1/`.
- **When behavior changes on purpose** (a bug fix, a faithful-plus feature), say so in the PR. Re-record only the affected references, and say which ones.
- **The matching decompilation is the reference for the original's behavior.** When something looks wrong, check what the original did there before "fixing" it.

## Writing Source

- **Source lives in `src/`**, in Epic's layout:
  - `src/Core/Src/UnObj.cpp`, `src/Engine/Src/UnActor.cpp`, `src/C3D/src/C3DFile.cpp`, and so on;
  - new code goes in `src/Platform/`, `src/HardwareDrv/`, `src/VulkanDrv/`, `src/D3D12Drv/` and `src/Install/` (PLAN.md §6).
- **Follow Epic's UE1 conventions:** tabs, `INT`/`FString`/`TArray`, `appXxx`, the `*_API` macros.
  - Use modern C++ (C++20) locally where it fixes a bug or a portability problem.
  - Don't convert code to the STL wholesale.
- **`guard`/`unguard` stay** in existing functions and are optional in new ones. They only open and close a block (M16); the crash handler in `src/Platform/` reports faults, with a minidump (`DS9.dmp`) beside the executable.
- **No match-only scaffolding.** Phases 2 and 3 removed it: `#line`, `EMPTY_STATEMENTS`, calibration declarations and unused locals, never-taken tests, vtable pads, `// FUNCTION:` and the other address annotations. Don't add any back. Write code for clarity, not for the codegen VC6 happens to produce.
- **Portable code** means:
  - no new inline asm;
  - no new Win32 calls outside the Windows platform files;
  - no `long` for 32-bit values;
  - no casts of pointers to `INT`/`DWORD`.
- **Header layouts that script depends on come from the packages.** `tools/gen_classes` writes them, and `VERIFY_CLASS_SIZE`/`VERIFY_CLASS_OFFSET` check them. Never hand-edit a generated `*Classes.h`.

## Before Opening a PR

Run `tools/check`, with `--smoke` when the PR touches run-time code. Every gate the current phase has must pass:
- **the build:** the CMake builds (phase 3 on);
- **the smoke test;**
- **screenshot and replay comparisons,** once phase 1 has built them;
- **no new compiler warnings** in the CMake builds, from phase 3: `tools/check` fails on a warning `config/warnings/<build>.txt` doesn't list. Fix it instead of adding it; `--update-warnings` rewrites the list, which is for taking warnings off.

## Review

- **The owner reviews every PR** (M19). Nothing merges automatically.
- **Call out in the PR description:**
  - deliberate behavior changes;
  - re-recorded test references;
  - new vendored code and its license;
  - anything that departs from PLAN.md, which needs a PLAN.md change in the same or an earlier PR.
