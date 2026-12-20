# Defiant: Modernization Plan

Agreed 2026-11-28. It replaces the decompilation plan of 2026-11-20, which is complete: every function of every in-scope binary matched the original, and that byte-accurate decompilation is kept in a separate repository.

This plan covers what comes next: moving the source to modern toolchains, 64-bit Windows and Linux, and a Vulkan renderer. Each decision has a number (M1–M78), listed in [§13](#13-decision-log). To change a decision, edit this file in a PR.

Comments in `tools/` and `config/` that cite `PLAN.md §n` or `Qn` refer to the decompilation plan. That plan is in the git history before this file replaced it, and in the matching repository. Phase 2 removes or updates those comments, along with most of the tools they appear in.

---

## 1. Goal

**A faithful-plus port of *Star Trek: Deep Space Nine – The Fallen*** (M2), built natively for modern platforms from the decompiled source.

- **Faithful by default.** With default settings the game looks and plays as the original did. Assets and gameplay stay as they are.
- **Plus the modern conveniences players expect:**
  - any resolution, and widescreen;
  - high and uncapped frame rates;
  - a Vulkan renderer;
  - modern input and gamepads;
  - bug fixes.
- **Visual upgrades are opt-in only** (texture packs, new effects, renderer pipeline work). They never change the default look, and none are planned before 1.0.
- **Replacing the engine is out of scope.**

**This repository now goes its own way (M1).** Nothing here has to stay byte-accurate. The matching decompilation lives in its own repository and is the reference for questions like "what did the original do at `0x…`?".

## 2. Scope

### Platforms (M3)

| Target | Status |
|---|---|
| Windows x86-64 | First-class: built in CI, gated by the tests in [§9](#9-testing) |
| Linux x86-64 | First-class: built in CI, gated by the tests in [§9](#9-testing) |
| Windows x86 (32-bit) | Transitional only: the vehicle for phases 3–4, dropped in phase 7 (M71) |
| macOS, aarch64 | Not targeted; nothing is designed to rule them out |

### What ships

One statically linked executable (M10) per platform:
- `System/DS9.exe` on Windows;
- `System/DS9` on Linux.

The player supplies the game data from their own retail disc ([§7](#7-install-model)).

### Out of scope

- UnrealEd, UCC and any UnrealScript recompilation. **The retail `.u` packages and maps load unchanged** (M12).
- Networking. The Fallen is single-player, so **IpDrv is dropped** (M27).
- The Glide, MeTaL, D3D7, OpenGL and software render devices. **Vulkan is the only renderer** once it passes the screenshot tests (M13); after 1.0, Windows gains a Direct3D 12 device that draws the same (M77).
- Binary distribution, at first. **The project stayed source-only** through 1.0 (M5); since then CI packages builds and publishes tagged releases (M72).

## 3. Where we start

### The codebase

- **Every in-scope module is fully decompiled and matched:**
  - Core, Engine (with The Collective's `CTVE_*` game code and `C3DEngine.cpp`) and Render;
  - the C3D library;
  - Window and WinDrv;
  - D3DDrv, OpenGLDrv and SoftDrv;
  - Miles, IpDrv and Fire;
  - the `DS9.exe` launcher.
- **The release build (`ninja release`) links all of it from our source** with VC6 SP3 under Wine.
- **The source is Unreal Engine 1 build 338**, an **8-bit (ANSI) build** (`TCHAR` is `char`). It is compiled with `/Zp4 /vd0 /GX`.

### What stands in the way

Surveyed 2026-11-28:

| Obstacle | Extent |
|---|---|
| **x86 assembly with no C fallback** | <ul><li>SoftDrv: about 109 inline blocks.</li><li>Render: 8 blocks (both transform paths, plus the 3DNow!/MMX lighting).</li><li>Fire: 6 blocks, plus three `.asm` files of **self-modifying code in `.data`** that cannot work on x64 or with no-execute protection.</li><li>`C3DEngine.cpp`: 46 x87 one-liners.</li><li>Core and Engine already have C fallbacks (`UnFile.h`, `UnGnuG.h`, `#else` branches).</li></ul> |
| **Match-only scaffolding** | 472 `#line` directives, 49 `EMPTY_STATEMENTS`, about 42 calibration declarations and unused locals, `URenderDevice` vtable pads, 3,277 `// FUNCTION:` annotations |
| **32-bit assumptions** | <ul><li>There is no pointer-sized integer type.</li><li>`DWORD`, `SIZE_T` and `BITFIELD` are `unsigned long`, which is 8 bytes on LP64.</li><li>Script bytecode holds raw 4-byte pointers (`UnClass.cpp` `XFER`, `UnScript.h`).</li><li>Native class layouts are checked against script-computed offsets.</li><li>`FMallocWindows` finds memory pools from address bits.</li><li>Some `INT` fields hold pointers (`EngineClasses.h` tags, `IpDrvClasses.h` `Socket`).</li></ul> |
| **Windows-only modules** | <ul><li>Window.dll: the Win32 UI framework.</li><li>WinDrv: DirectDraw modes, DIB blits, Win32 input.</li><li>The launcher: registry, `MCIWnd` intro movie.</li><li>D3DDrv; OpenGLDrv's `wgl` code; IpDrv's Winsock code.</li><li>Core's `UnVcWin32.cpp` has no Unix counterpart, though Epic's `UnGnuG.h`/`UnUnix.h` headers are in the tree.</li></ul> |
| **Binary-only dependencies** | <ul><li>`mss32.dll`: 62 `AIL_*` imports, and Miles.dll reads a field inside a Miles handle.</li><li>The S3TC compressor object in Engine.</li><li>The DirectX 7 SDK.</li></ul> |
| **VC6 behavior the code relies on** | <ul><li>`guard`/`unguard`'s `catch(...)` also catches hardware faults.</li><li>Timing comes from `rdtsc`, calibrated once at startup.</li><li>x87 at 24-bit precision (`_controlfp(_PC_24)`).</li><li>CPU dispatch through `GIsMMX`, `GIs3DNow` and `GIsPentiumPro`.</li></ul> |
| **Build** | VC6 under Wine is the only build path. There is no CMake, GCC or Clang build. |

### The retail disc

Surveyed 2026-11-28. The disc is an ISO 9660 image with Joliet names, 658 MB.

- **`Maps/`, `Textures/` and `Sounds/` are plain files** on the disc: 74 maps, 41 texture packages and 41 sound packages.
- **Everything else is in InstallShield 6 cabinets** (`data1.hdr`, `data1.cab`, `data2.cab`):
  - `system/` (the `.u` packages, `.int` files and the default inis), `mp3/`, `help/`, `int/` and `movies/`;
  - the Windows binaries;
  - the installer's own files.
- **Disc v1.0 is the version the decompilation was built against.** Its native binaries are byte-identical to the installed ones we matched; the only exception is the no-CD-patched `DS9.exe`.
- **Disc v1.0 comes in two pressings** of one build (M90). Ours is the European one. The US one, which the installed game we matched came from, differs in `int/Classes.int` (`bShowInternational=FALSE`) and `help/Help.htm` (its build line ends `-US`, not `-EU-sr`). It has no `movies/intro.avi`, and its `DS9.exe` and `license.txt`, which aren't installed, differ too.
- **The intro, `movies/intro.avi`, exists only on the disc.** It is Cinepak 640×480 video with 16-bit 44.1 kHz stereo PCM audio.

## 4. Architecture

### Build and toolchain

- **CMake with presets and the Ninja generator** (M8) replaces `configure.py`.
- **Compilers** (M9):
  - **Windows:** MSVC 2022 or newer.
  - **Linux:** GCC 13+ and Clang 17+, with the flags that keep what the code assumes of MSVC (M61).
  - CI builds every one of them, with the newest releases (M73).
- **Local Windows builds on a Linux host use msvc-wine** (M21), which installs the real MSVC under Wine. It goes into `~/.cache/defiant/` and is never committed.
  - `config/toolchain/msvc.toml` pins MSVC 14.52 (Visual Studio 2026 18.12) and Windows SDK 10.0.26100, the versions GitHub's `windows-2025` runners have (M73).
  - The Windows SDK has the DirectDraw and Direct3D 7 headers and libraries, and MSVC has its own MASM, so neither the DirectX 7 SDK nor JWasm is needed once VC6 goes (M45).
- **The language floor is C++20** (M9).

### Code style (M9)

- **Keep Epic's UE1 idioms:** tabs, `TArray`, `FString`, `UObject`, `appXxx`.
- **Modernize locally where it fixes a bug or a portability problem.** There is no wholesale move to the STL.
- **Remove the match-only scaffolding** in phase 2 (M7): `#line`, `EMPTY_STATEMENTS`, calibration declarations, vtable pads, address annotations.
- **`/Zp4` and `/vd0` are Epic's own flags, not match-only (M44).** Epic's UT 432 projects use both.
  - `/vd0` changes nothing here: no class has a virtual base. It goes with VC6 in phase 3.
  - `/Zp4` was load-bearing. It put 8-byte members (`QWORD`, `DOUBLE`, `FTime`) on 4-byte boundaries, as script laid out objects (`UStruct::Link` rounded sizes to 4, and no script type needed more). Phase 5 replaced it on both architectures: script now lays out each property at its C++ alignment, and the engine checks the two layouts against each other at start-up (M57).

### One executable (M10)

- **Every module is a static library linked into one executable.** That includes Core, Engine, Render, C3D, Fire, the audio subsystem, the platform client and the render devices.
- **A registration table** replaces the lookups by export name (`GetProcAddress` for native functions and classes). `IMPLEMENT_CLASS` and `IMPLEMENT_FUNCTION` add each native class and function to it at start-up, under the name its DLL exported it by (M48).
- **Native classes still register package by package,** as the DLLs did: Core's and Engine's at start-up (the original executable imported them, and Window.dll, which went with M11), each other package's when it is first bound.
- **Render devices are picked at run time** from those compiled in, by the ini's `GameRenderDevice`.

### Platform layer (M11)

- **SDL3** (zlib license) handles the window, input (including gamepads), display modes and timing.
- **A new SDL client and viewport driver replaces WinDrv.** It keeps WinDrv's package and class names (`WinDrv.WindowsClient`, `WinDrv.WindowsViewport`): the retail inis name it and keep its settings under them, and UMenu.u sets its options by name (M53).
- **A small portable `main` replaces the launcher.**
- **Window.dll is dropped entirely**, together with the log window and the Win32 preferences dialogs:
  - logs go to a file and stdout;
  - settings live in the ini and on the command line.
- **Core's platform code is portable** (`UnPlatform.cpp`, on SDL and the standard library), apart from a small file per platform for what neither offers (`UnWindows.cpp`, and `UnUnix.cpp` since phase 6: the program's path, the computer's and user's names, the OS version). `UnGnuG.h` is the GCC and Clang counterpart of `UnVcWin32.h`. Timing moves off `rdtsc` to a monotonic clock.

### Rendering (M4, M13, M23)

- **VulkanDrv** is a new `URenderDevice`, written in the pattern of the D3D7 and OpenGL drivers.
  - **Requires Vulkan 1.3**, using dynamic rendering and synchronization2.
  - Uses **volk** and **VMA** (both MIT).
  - Shaders are **GLSL, compiled to SPIR-V at build time** with glslang.
  - **It draws what the D3D7 device drew** (M54): the same vertices, texture conversions and sizes, blending state machine and fog. The frame is rendered into an image of its own at the game's resolution, then scaled onto the window with the player's brightness; full screen is the desktop's mode.
- **`Render.dll`'s scene traversal stays as it is** for 1.0, apart from targeted changes (FOV and widescreen, per-device hacks). Modernizing that pipeline is a separate decision after 1.0.
- **NullDrv** covers headless runs.
- **D3DDrv, OpenGLDrv and SoftDrv are deleted** once VulkanDrv passes the screenshot tests.
- **D3D12Drv** (M77, after 1.0) is a second device on Windows: Direct3D 12 at feature level 11.0, HLSL compiled to DXBC at build time by the Windows SDK's fxc. What both devices draw, the D3D7 state machine, batching and texture conversion, is **HardwareDrv**'s `UHardwareRenderDevice`; each device adds only its API. It is the default on Windows; the options menu's video page switches between them.

### Audio (M15, M40)

- **The 62 `AIL_*` calls become a shim over miniaudio** (public domain / MIT-0). The Collective's Miles.dll logic is kept as it is at first and simplified later.
- **miniaudio covers the whole audio path:**
  - decoding (MP3 music, ADPCM, WAV);
  - mixing and 3D;
  - output through its own backends: WASAPI on Windows; PipeWire, PulseAudio or ALSA on Linux.
- **SDL3 is not used for audio.**

### Other binary-only code (M15)

- **The S3TC object goes.** Vulkan samples BC/DXT formats natively. Where the game compresses at run time, use `stb_dxt` (public domain) or upload uncompressed.

### Assembly (M14)

- **Every remaining asm site is rewritten as plain portable C++**, without intrinsics at first. That covers:
  - Render's transforms and lighting;
  - Fire's procedural textures;
  - the x87 code in `C3DEngine`;
  - CPUID and `rdtsc`.
- **The `GIs3DNow`, `GIsMMX` and `GIsPentiumPro` branches are removed.**
- **SIMD comes back only where profiling shows a need.**

### 64-bit and script compatibility (M12, M22)

- **The retail `.u` packages must load unchanged.** That makes 64-bit a loader and runtime problem, not a content problem.
- **Script bytecode keeps its 32-bit layout.**
  - Where the original stored a raw `UObject*`, `UProperty*` or `UStruct*` inline, it now stores a **32-bit object index**, looked up in `GObjObjects` when the interpreter reads it.
  - Code offsets and jump targets stay as they are.
- **Native class layouts are computed for 8-byte pointers** (M57).
  - Script lays out each property at its C++ size and alignment. The `int` placeholders through which script reserves room for C++ data (a vtable, a pointer, an `FTime`, a socket) are *script slots*: the C++ code registers each one's size and alignment, and script takes them from there.
  - `tools/gen_classes` writes the `*Classes.h` headers to match, with pointer-sized types for the slots `config/<Module>/module.toml` names.
  - `UClass::Link` checks every native class's size against script's at load, and every property's offset for the classes `gen_classes` writes; a mismatch is a fatal error.
- **Core gains pointer-sized integer types** (`PTRINT`, `UPTRINT`, `SIZE_T`). `DWORD` and `BITFIELD` stay 32-bit everywhere.
- **Original save games:** loading them is nice to have, not a requirement.

### Error handling (M16)

- **`guard`/`unguard` stay as macros**, so their call sites don't change, but compile to nothing in release builds.
- **A platform crash handler does the reporting instead:**
  - a minidump on Windows;
  - a signal handler with a symbolized backtrace on Linux.
- **`appErrorf` and `check()` remain fatal errors.**

### Text (M17)

- **`TCHAR` stays 8-bit.**
- **Game text** (packages, `.int` files) is treated as Windows-1252.
- **Strings are converted to UTF-8 only at OS boundaries:** file paths, the window title, the clipboard.

### Third-party code (M5, M39)

- **Only permissive licenses:** MIT, BSD, zlib, Apache-2.0, Boost, public domain.
  - No GPL or LGPL; that rules out OpenAL Soft and FFmpeg.
  - No code from projects without a clear license that allows it.
- **Single-file and small libraries are vendored in `vendor/<name>/`**, each with its license file: miniaudio, volk, VMA, `stb_dxt` and libunshield.
- **SDL3 and Vulkan-Headers come in through CMake `FetchContent`**, pinned to a tag and an archive hash.
- **glslang is a build-time tool** from the system or the Vulkan SDK, with a pinned minimum version.
- **No package managers** (vcpkg, Conan).

## 5. Faithful-plus features for 1.0 (M24, M34)

Every feature here sits on top of an unchanged default look.

| Feature | Notes |
|---|---|
| **Any resolution, HiDPI, borderless fullscreen** | The fixed mode lists (`WinViewport.cpp`, the Voodoo caps in `Direct3D7.cpp`) go |
| **Widescreen as Hor+** | The vertical FOV is held at what 4:3 gives, and the horizontal FOV widens. Today the FOV is horizontal (`UnCamera.cpp`), so widescreen crops |
| **HUD and menu scaling** | Done natively through `UCanvas`; the HUD layout itself lives in script |
| **Uncapped frame rate, vsync, frame limiter** | Only after checking gameplay and script for frame-rate-dependent logic |
| **MSAA and anisotropic filtering** | With an option for the original texture filtering |
| **Raw mouse input and SDL gamepads** | |
| **Gamma and brightness** | Without touching the desktop's gamma ramp |

**Where the options live for 1.0.**
- The retail script menus can't gain new widgets, because the packages ship unchanged.
- Options that existing native hooks already expose show up there. For example, the resolution list the menus read from the device.
- Everything else lives in the ini and on the command line.

## 6. Repository layout

```
CMakeLists.txt, CMakePresets.json
src/<Module>/{Inc,Src}/    the engine and game source, still in Epic's layout
src/Platform/              SDL client, Unix platform file, crash handler (new)
src/HardwareDrv/           what the hardware render devices share (new, M77)
src/VulkanDrv/             the Vulkan render device (new)
src/D3D12Drv/              the Direct3D 12 render device, Windows only (new, M77)
src/Install/               the ISO/cabinet installer and the manifest check (new)
vendor/<name>/             vendored third-party code, with its license
config/                    hash manifests, toolchain pins
tools/                     Python tools: test harness, setup, generators
docs/PLAN.md               this plan
```

Phase 2 removes:
- the matching build's config: the address maps in `config/<Module>/` (`module.toml`'s ranges, section groups and header fields, and `symbols.txt`);
- `progress/`.

Phase 3 removes the VC6 build: `module.toml`'s compiler and linker settings and the `.def` export tables give way to the CMake files in `src/<Module>/`. What stays is `module.toml`'s names of the original binaries, which `tools/gen_classes` reads. Phase 4 removes S3TC's addresses from Engine's `module.toml`, and the Ghidra settings.

## 7. Install model (M28–M33, M41, M42)

### What the player gets

`cmake --install` produces a folder:

```
DS9TheFallen/
  System/DS9[.exe]
  README          (drop your retail ISO here)
```

Nothing else ships. There are no DLLs, because the build is static.

### Installing the data

- **At startup, if the data is missing, the executable installs it.**
  - It looks for a `*.iso` in the folder's root.
  - `-install=<path>` names an image or directory stored elsewhere.
- **Accepted sources:** a `.iso`, **or a directory**, which can be a mounted disc or a copy of the CD's files. Both go through the same code path. `.bin/.cue`, `.mdf` and `.nrg` are not accepted.
- **Extraction uses built-in readers only, with no external tools** (`src/Install/`).
  - The plain directories are read out of the image with our own ISO 9660/Joliet reader.
  - Everything else comes out of the cabinets through vendored **libunshield** (MIT), with zlib's inflate (zlib license) and our own MD5 in place of the RSA code unshield ships. It reads the cabinets straight from the image through its I/O callbacks. A file's install directory is its InstallShield file group (`system`, `mp3`).
- **An SDL progress window** shows the install. Closing it stops the install. `System/Install.log` keeps what the install did.
- **The engine's allocator starts before the installer,** in the launcher, rather than in `appInit`, because the installer runs before `appInit` and uses the standard library, whose `new` is the engine's. That allocator takes one thread at a time, so the window's thread never allocates while the installer's thread runs.
- **Only data is extracted:**
  - `Maps/`, `Textures/`, `Sounds/`, `mp3/`, `help/`, `int/`, `movies/`;
  - `System/*.u`, `*.int`, `Default.ini`, `DefUser.ini`.
- **Every Windows binary and installer file is skipped:**
  - `*.dll` and `*.exe`, including UCC, Editor, GlideDrv and MeTaLDrv;
  - `Mss32`, `MSVCRT`, `redist/`, the DirectX 7 setup;
  - InstallShield's `_Engine_*` and `_Support_*` groups.
- **The ISO is never deleted.** It belongs to the player.

### Verification instead of a CD check (M30)

- **A committed per-file SHA-1 manifest** for each pressing lists every file we extract from it: `config/disc-v1.0.sha1` for the European disc v1.0 and `config/disc-v1.0-us.sha1` for the US one (M90). The build puts both into the executable. Hash lists are allowed under Hard Rule 1.
  - It is also the list of what is extracted: a file it doesn't name stays on the disc.
  - `tools/make_test_copy` checks the test copy's `Maps/`, `Textures/` and `Sounds/` against it.
- **Every extracted file is checked against it** as it is written, beside its place, and goes into its place only if it matches. Any mismatch stops the install, except for an optional file (M89).
- **The install finds the pressing as it goes** (M90). It starts with every pressing whose files are all on the disc, and each file written keeps only those whose manifest has its hash; optional files come last, so they never decide. A file that none of them has stops the install, so the installed files are all of one pressing, even on a disc that mixes them.
- **The intro movie, `movies/intro.avi`, is optional** (M89). A disc without it, or with another file by its name, installs everything else, and the launcher skips the intro. Not finding the movie stopped installs from players' own discs (issue #26).
- **A file not found at its path in the cabinets** is taken from another group or directory if it is the only cabinet file by its name; its hash still decides. When files are missing, the error names them all (the first five in the message box, every one in `System/Install.log`), and the log lists what the cabinets hold.
- **The data counts as installed** when `System/Installed.sha1` names one of the manifests. The installer writes it last: the name of the disc's manifest, then each file as written with its hash, which `sha1sum -c` can check again. Test copies made with `--overlay` get it from `tools/make_test_copy`. Without it, the game installs before it starts, or tells the player how.
- **Known whole-ISO hashes would only be a fast path** that skips per-file hashing, never a requirement, because two rips of one disc can differ. There is none yet: hashing each file costs no more than hashing the image.
- **The runtime CD check goes**, along with the `GCdPath` fallback search (`UnEngineWin.h`, `UnMisc.cpp`, `UnPawn.cpp`).
- **Only disc v1.0 is supported for now,** in its European and US pressings. Other pressings or locales get added as further manifests if they turn up, from a dump whose provenance can be checked (M90).

### Files at run time

- **Portable layout (M32):** the ini, user ini, saves and logs stay inside the install folder, as in the original. `-userdir=<path>` moves them elsewhere.
- **File-name case (M41):**
  - The installer writes files in the disc's own case.
  - Lookups on Linux are case-insensitive, through a cached directory scan, because scripts and inis name files in any case.
  - Files the game writes use the case the game asks for.

### The intro movie (M33)

- **Our own Cinepak decoder** replaces `MCIWnd`. It is small and written from the public format description (`src/Platform/Src/Cinepak.cpp`). It needs nothing from the engine, and it decodes every frame of the disc's intro exactly as FFmpeg does; FFmpeg was used only to check it, never as a source.
- **Playback** goes through SDL's 2D renderer on Vulkan (its software renderer if Vulkan fails), letterboxed and skippable, with the PCM audio through miniaudio, whose position is the movie's clock (`Movie.cpp`).
  - It fills the screen when the game starts full screen; otherwise it has a window of the movie's size.
  - It plays to its end, where the original showed it for a fixed 12 seconds, and a key or a mouse button ends it.
  - Test runs (`UnHarness.h`) skip it.

## 8. Phases (M20)

**Each phase ends with a playable game** that passes the gates in [§9](#9-testing) and changes one major thing at a time.

### Phase 1: test harness

The goal is the safety net, built while the code is still identical to retail.

- **Test instrumentation in the VC6 build:**
  - camera placement for screenshots;
  - input recording and replay;
  - an actor-state dump each frame;
  - a fixed random seed.
- **Screenshot tests:** fixed camera positions on every map, captured with D3D7 under Wine in the test copy.
- **Replay tests:** recorded input sessions, replayed with the actor-state log compared against the reference.
- **References come from this phase's build.** Its code is retail's, so it stands in for retail.
  - They are kept in `~/.cache/defiant/` and **never committed** (M37).
- **`tools/check` stops gating on match scores, annotations and the progress log** (M1).

**Exit:** every map has screenshot references, and a set of replays covers the main gameplay systems (movement, combat, dialog, cinematics, physics modes).

### Phase 2: cleanup (M7)

**Removed:**
- the matching tooling: `delink`, `place`, `fixheader`, `survey`, `score`, `fdiff`, `equiv`, `check_annotations`, `check_image`, `check_data`, `compare_image`, `progress`, `fix_lines`, `suggest_names`, and objdiff;
- the matching config;
- `progress/`;
- every `// FUNCTION:`, `// GLOBAL:`, `// VTABLE:` and `// DISCARDED:` annotation;
- `#line`, `EMPTY_STATEMENTS`, calibration declarations, and the vtable pads.

**Kept until later phases:**
- **The Ghidra delink path, narrowed to Engine's S3TC object.** The VC6 release build still links that object until phase 4 removes S3TC.
- **JWasm,** which Fire's assembly still needs.
- **The DirectX 7 SDK** setup.
- **Three calibration sites that change floating-point results:** the `EMPTY_STATEMENTS` in `ACTVE_PlayerPawn::physWalking` and `physFalling`, and the `BRef` reference in `C3DTRMATRIX::operator*`. Without them the player's and attached actors' positions move in the last bit, which the exact replay comparison fails. Phase 3 removes them, once the replays compare within tolerances.

**Exit:** the VC6 release build is the only build, and the phase 1 gates pass.

### Phase 3: modern toolchain, 32-bit Windows

- **CMake and current MSVC replace VC6.** Built locally with msvc-wine and run under Wine.
- **The modules become static libraries linked into one executable,** with the registration table (M48), and the one native class of Editor.dll that maps need (M49).
- **Everything else stays:** D3D7, WinDrv, Window.dll, the assembly (32-bit MSVC still accepts inline asm), Miles and S3TC. The compiler is the only change.
- **Replay tests switch from exact to tolerance-based comparison** at this point, because the new compiler rounds differently (M38).
- **The 32-bit builds keep x87 floating point** (`/arch:IA32`) until phase 5's x64, which brings SSE2 (M50).
- **The DirectX 7 SDK setup and JWasm go with VC6** (M45).
- **The warning gate starts:** a committed baseline of the build's warnings, which may only shrink (M46).
- **CI builds without game files** (M47).
- **The last three calibration sites go** (see phase 2), under the tolerance-based comparison.
- **The replay references are re-recorded with the phase 3 build** once its divergences from the phase 1 references have been reviewed (M51).
- **`/vd0` is dropped** with VC6. `/Zp4` stays (M44).

**Exit:** the phase 1 gates pass, and the CI builds this target.

### Phase 4: portability, still 32-bit Windows

**Each item lands as its own series of PRs:**
- all assembly rewritten in C++, with the CPU dispatch removed;
- the SDL3 client replacing WinDrv, Window.dll and the launcher;
- the Core platform layer on SDL and the standard library;
- the miniaudio `AIL_*` shim replacing `mss32.dll`;
- the S3TC object removed, which retires the last Ghidra dependency;
- the ISO installer, the manifest check and the Cinepak player;
- the CD check removed;
- `guard`/`unguard` made into no-ops, with the crash handler in their place;
- VulkanDrv and NullDrv.

**Then D3DDrv, OpenGLDrv and SoftDrv are deleted,** once VulkanDrv passes the screenshot tests. (The DirectX 7 SDK and VC6 setup already went in phase 3.)

**Resources:** build-time extraction from the game files ends. The application icon and anything similar becomes our own asset or is dropped.

**Exit:** the phase 1 gates pass on Vulkan, the game installs from the ISO, and no binary-only code or Windows-only module remains except the Windows platform files.

### Phase 5: Windows x64

- pointer-sized types;
- script bytecode with 32-bit object indices (M58);
- native class layouts for 8-byte pointers, replacing `/Zp4`: the layouts script depends on are made explicit and checked, not left to a packing flag (M44, M57);
- `FMallocWindows` rewritten without address-bit tricks (M59);
- `INT` fields that hold pointers fixed;
- the x64 build's own replay references, and its own picture of the two screenshot cameras where SSE2 changes what is drawn (M60).

The 32-bit build followed every change, and kept passing its gates against phase 3's references until phase 7 dropped it (M71). `tools/check` built both, and ran the game's gates on x64 unless `--arch x86` said otherwise.

**Exit:** the gates pass on Windows x64.

### Phase 6: Linux x86-64

- the Unix platform file;
- the crash handler;
- case-insensitive file lookup;
- GCC and Clang warnings cleared.

Also: standard C++ scoping and layouts that agree with MSVC's (M61), random numbers and sorting of our own (M62), the gates on the native executable (M63) and the warning baselines of both compilers (M64). `tools/check` on Linux builds with GCC, Clang and MSVC (x64 and x86, under Wine), and runs the game's gates on GCC's build unless `--build` names another.

**Exit:** the gates pass on Linux x86-64 with GCC and Clang, and on Windows x64.

### Phase 7: faithful-plus features

- the [§5](#5-faithful-plus-features-for-10-m24-m34) feature list:
  - the desktop's size full screen, HiDPI windows and any size in the menus (M65);
  - Hor+ widescreen (M66);
  - the menus in a 4:3 part of a wide frame; the HUD already scales (M67);
  - the frame-rate audit, vsync on and a frame limiter (M68);
  - multisampling and anisotropic filtering, off by default (M69);
  - SDL gamepads, plugged in at any time, and the raw mouse (M70);
  - gamma and brightness were already VulkanDrv's (phase 4, M54): the desktop's ramp is never touched;
- then **the 32-bit build is dropped** (M71).

The new settings live in the ini (§5); the player's `README.txt` lists them.

**Exit:** 1.0.

## 9. Testing

### The gates (M18)

| Gate | What it checks | Reference |
|---|---|---|
| **Smoke test** | Every map loads and runs for a fixed time, with no crash, dialog, `Critical` line or error the original doesn't log | Baseline log from the retail binaries |
| **Screenshot comparison** | Fixed camera positions on every map, compared within a tolerance | Phase 1 build, D3D7 under Wine |
| **Replay** | Recorded input sessions, comparing the actor-state log | Phase 3 build (M51); the phase 1 references are kept beside them |

**Replay tolerances (M38):**
- **Through phase 2,** the comparison is exact.
- **From phase 3:**
  - positions and rotations are compared to an epsilon;
  - discrete state (health, inventory, script state, events) is compared exactly;
  - the report names the first frame and actor that diverge.

### Where tests run

- **The retail reference copy** stays at `~/.cache/defiant/game/` (`tools/make_test_copy`), with its own Wine prefix.
- **The modern build's test install** lives at `~/.cache/defiant/game-modern/` (M35). **Our own ISO installer builds it** from your local ISO, so the installer gets exercised on every run.
- **Every test reference stays local.** Screenshots and state logs are derived from game data (Hard Rule 1).

### CI (M19)

- **GitHub Actions build every first-class target** without any game files, with the newest compiler releases (M73): MSVC 14.52 on `windows-2025`, GCC 16.2 and Clang 23 on `ubuntu-26.04`.
- **Runs start only for pushed `v` tags and by hand** (M76), not for pull requests or branch pushes; `tools/check` builds every target before a PR. A newer run by hand on the same branch cancels the one before it.
- **Every run packages what a player gets** (M72): the Windows (MSVC) and Linux (GCC) folders `cmake --install` lays out, with the third-party licenses, and their debug symbols apart, as the run's artifacts. **A pushed `v` tag publishes them** as that tag's GitHub release.
- **The gates run locally** through `tools/check`, because they need the game data.

## 10. Workflow (M19)

- **Agents work in batches,** one coherent change per branch and per PR.
- **Every PR is reviewed by the owner.** Nothing auto-merges, since there's no longer a match score to merge on.
- **Every PR runs `tools/check`** first.
- **[`AGENTS.md`](../AGENTS.md) holds the working rules,** including the Hard Rules (M36).

## 11. Risks

| Risk | Mitigation |
|---|---|
| Ray-traced shadows' light model differs from `UnLight.cpp`'s, leaving light inside a shadow or dark fringes around it (M78) | The shader ports `UnLight.cpp`'s functions rather than approximating them; `RTDEBUG` and the reviewed `shots-rt` references; the animated effects too, at the level's time (M81) |
| Moving bytecode to object indices misses a pointer site, and script crashes or silently misbehaves | Replay tests over the main systems. `XFER` and every `Stack.ReadObject`-style read go through one index reader (M58) |
| Native and script layouts disagree on 64-bit | `UClass::Link` checks every native class's size, and the offsets of the classes `gen_classes` writes, at every start (M57) |
| The switch from x87 to SSE changes gameplay (C3D notes say the order of terms decides rounding) | Replay tolerances, plus the first-divergence report. Where gameplay depends on the result, fix it deliberately and record the choice |
| Frame-rate-dependent logic breaks at high frame rates | Audited in phase 7 (M68): the world never ticks more than 200 times a second, above which the game's own clamp runs it fast. Vsync is on by default, as the original's was |
| Fire's self-modifying asm has subtle effects a C rewrite misses | Screenshot comparisons on maps with fire and water textures, plus a dedicated texture-dump test of the procedural textures |
| The screenshot reference (D3D7 under Wine) isn't stable from run to run | Fixed seeds and times, the virtual desktop, and a tolerance per comparison. Any flaky camera gets re-recorded |
| The miniaudio shim differs audibly (reverb, filters, 3D providers) | Shim the calls the game actually makes; check by ear at each phase exit |
| Another pressing of the disc differs from v1.0 | Add a manifest per version once one is confirmed, as the US pressing's was (M90); until then such discs are refused with a clear message |
| msvc-wine or the Vulkan stack is fragile under the Linux developer setup | CI builds with real MSVC on Windows runners; lavapipe is used only for headless runs |

## 12. Open decisions after 1.0

- **The settings UI:** expand the launcher, or write our own native settings overlay (M34). M85 (below) chose the overlay, and M95 (below) puts the same settings on a tab of the retail options dialog as well.
- **Render.dll's pipeline:** GPU-side visibility, batching, dynamic lighting (M4).
- **SIMD** where profiling shows a need (M14).
- **Opt-in visual upgrades** (M2). The first is ray-traced shadows (M78, below), then ambient occlusion and soft shadows on top of them (M79, below), then bounce light into their shadows (M80, below), and the animated light effects shadowed too (M81, below). Unclamped light maps (M82, below) are one too, though they need no ray tracing; each later one is a decision of its own.
- **Packaging beyond the archives** (M5, M72): installers, Flatpak or AppImage, signing.
- **More platforms** (macOS, aarch64) (M3).

### Ray-traced shadows (M78)

The first opt-in visual upgrade. **It adds shadows to the original lighting and replaces none of it:** the light maps `UnLight.cpp` builds and the meshes' per-vertex light stay as they are.

**What it adds.** The original has three gaps:
- actors and movers cast no shadows;
- dynamic and moving lights shine through walls;
- a mesh's lights are visible to it or not as a whole (one `LineCheck` from its centre, every 16 frames).

With `RayTracedShadows` on, the first two cast shadows, and meshes are shadowed pixel by pixel.

**How.**
- **Shadows by subtraction.**
  - Each pixel already has every light's full contribution, in its light map or its vertex colour.
  - The shader computes the contribution of the surface's or actor's **4 strongest lights** without occlusion. It uses `UnLight.cpp`'s falloff and spatial functions, with each light's colour for the frame from the CPU, so `LightType`'s flicker and pulse come along.
  - It traces **one hard shadow ray per light** (UE1's lights are points), and subtracts what is blocked, clamped at 0.
  - A light map's lights are the ones `UnLight.cpp` made it with; the device keeps the 16 strongest on the surface's plane, and each pixel picks its 4 from those.
  - **Where the light map has less than the lights add up to**, only what is blocked beyond that shortfall comes off. That covers the light map's channels stopping at 127 where bright lights overlap, and light the map lacks for reasons the shader doesn't know.
  - A mesh's lights are the ones `UnLight.cpp` lights it with, and its 4 are the strongest where it stands. Its colour is lit at its corners, so the device lights each corner again as `FLightManager::Light` does, and the vertex carries each of the 4 lights' share and how far the colour falls short of what all its lights add up to (where a channel stops at full). They are interpolated as the colour is, and each pixel takes off the shares of the lights it can't see, beyond that shortfall.
  - Render still counts a mesh's lights as the original does (the 3 strongest seen from its centre by `LineCheck`), and gives the device as well the lights `LineCheck` hides, in full: the device traces them, and takes them off whole if they aren't among its 4, as the original never lit the mesh with them.
  - **Shape effects** (None, Spotlight, StaticSpot, Cylinder, NonIncidence, Unidirectional, Shell and the like) are ported. **Animated ones** (Disco, Searchlight, Rotor, Interference, Shock, WateryShimmer and the like) stayed unshadowed until M81 ported them.
- **What blocks light.**
  - Rays from **static lights to BSP** test only actors and movers, since the baked shadow bits already cover the world. Where the BSP does stand between such a light and the pixel, the light map has none of that light, so nothing comes off, and the light doesn't count towards what the light map should have. All other rays test everything, but the BSP's masked surfaces, which shadow only lights that move: the light maps were made as if they weren't there, and lamps that stay put stand inside masked fittings, which would throw bars of shadow over the rooms and the people around them (seen in M04_WorfL1a and M10_SiskoL2).
  - A light's own actor doesn't shadow it, nor does a mover shadow its own surfaces, nor a mesh itself: its corners are lit as a whole, and rays from its own faces near where they turn from the light would darken it in steps along its triangles.
  - A mesh has no baked shadows, so every ray from it tests everything, the BSP as well.
  - Solid BSP, movers and meshes block light. **Masked surfaces are alpha-tested.** Translucent, modulated and invisible surfaces don't block light.
  - A masked surface stops light where its texture is drawn: not at a palette's first color, nor where the alpha is under a half. Each masked texture is kept as a mask, a bit a texel, at the finest level of detail no bigger than 1024 a side, and each masked triangle keeps where its corners are on its texture. They are a geometry of their own in each bottom level, not marked opaque, so the shader sees every hit on one and keeps it only on an opaque texel. The masks aren't filtered, so the shadows' edges follow the texels.
  - A masked surface is a sheet that `UnLight.cpp` lights from both sides, so its own rays start a little way towards each light rather than towards the eye, and it doesn't stand in the way of a light behind it.
  - A mesh's masked triangles use the texture drawn on them in that frame, animated or not; one mapped from its surroundings (`PF_Environment`) lets light through. The BSP's and movers' use their texture as the level has it, without its animation or panning.
- **Where the scene comes from.** The device sees only clipped polygons in camera space, so `URenderDevice` gains optional hooks beside `SetSceneNode`:
  - the level's BSP and movers when a level loads;
  - each frame, the meshes Render has already animated (turned back into world space with `Frame->Uncoords`) and the lights.
  - Render calls them only when the device has ray tracing on: `TraceScene` before each master frame, with the lights; `TraceMesh` with each mesh it draws in the level (not those `DrawActor` draws on their own, such as the weapon in the view); `TraceSurface` before each surface with a light map, with the lights the map was made with, which of them have baked shadow bits, and the mover it belongs to; and `TraceActor` before each such mesh's triangles, with the lights its corners are lit with and how they are added up. `ULevel::Destroy` tells every device the level is gone (`TraceLevelGone`), since the next level may load at the same address. They add no data, so no layout script sees changes.
  - Only what stops light is kept: translucent, modulated and invisible surfaces, and the portals between zones, are left out.
  - HardwareDrv gathers the scene, independent of the API, and VulkanDrv builds the acceleration structures (the world's at load, the meshes' refitted, the top level rebuilt each frame) and traces with inline ray queries.
  - The light maps' draws bind the top level before the frame builds it, so it is made, with room for the last frame's instances, before the frame's first traced draw. A frame with more instances than that leaves its last meshes out, and the next frame has room for them.
  - Mirrors, warp zones and the sky zone need nothing of their own: every frame traces in world space against one level.
- **What Render changes, only with the setting on.** A light the meshes' `LineCheck` hides from a mesh's centre lights it in full, since subtraction can't restore light that was never added; it still doesn't count towards the mesh's 3, so the lights the original chose stay. The projected blob shadows (`bActorShadows`, `FindBrightest`) aren't drawn. A mesh `DrawActor` draws on its own, which isn't traced, is lit as before.

**Where it runs.**
- **VulkanDrv only**, on hardware ray queries: `VK_KHR_acceleration_structure`, `VK_KHR_ray_query`, `bufferDeviceAddress` and descriptor indexing. There is no software fallback.
- Without them, and on D3D12Drv (which would need DXR, Shader Model 6.5 and DXC in place of fxc), the device logs one line and draws as before.
- The aim is 60 frames a second at 1080p on an RTX 2060 or RX 6600.

**The setting.**
- `RayTracedShadows` (False by default) is registered by `UHardwareRenderDevice` beside `MultiSamples`, so both devices' sections have it, and the launcher adds it to the ini (M75).
- It lives in the ini only: the retail menus can't gain widgets (M34).
- `RTDEBUG [OFF|SHADOW|LIGHTS|BVH|RAYS]` shows the shadow mask, the lights per pixel, the acceleration structure's hits, or the rays per pixel (a step of grey each).

**Tests.**
- The gates run with the setting off and must pass unchanged.
- `tools/screenshot_test --rt` runs every camera with it on, on lavapipe (whose Mesa 26.3 has ray queries), against `harness/shots-rt/`. Those references are recorded by our own build and reviewed by eye, since the original has none.
- `tools/check --smoke --rt` adds that pass, and every PR that touches the ray tracing runs it.
- Replays don't change: Render's `LineCheck` change only applies with the setting on, and only changes what is drawn.

**Where it is built and tested.** Two machines share the work:
- **The development machine** builds and runs `tools/check`, with `--smoke --rt`.
  - Its gates run on lavapipe, so it needs no ray-tracing GPU.
  - It holds the test copy and the `shots-rt` references, which stay local like every reference (§9).
- **The owner's test machine** has a ray-tracing GPU (an RTX 3080 Ti).
  - It runs builds of a PR's branch by hand: CI's packages from a run started by hand (M72, M76), or its own build. It needs no test copy or harness.
  - Every PR from step 5 on is played there before it merges, with the setting on and off.
  - The frame rate is measured there, and the 60 fps target for the RTX 2060 class is scaled from it.

**Known limit.** Light maps reach the device as 7-bit values clamped at 127. Where bright lights overlap, the baked sum is already clamped, and only what is blocked beyond the clamped part comes off (above). With the clamped picture that is what an unclamped sum would give as well, but for the zone's ambient light, which the shader doesn't count; with light past the ceiling (M82), the sum goes on to 255 and the shadow comes off it.

**PRs, in order:**
1. The harness runs Vulkan on lavapipe, or stops.
2. This plan.
3. VulkanDrv probes for and enables the extensions and features above, with VMA's device addresses, and registers `RayTracedShadows`. Nothing visible changes.
4. The `URenderDevice` hooks, and HardwareDrv gathering the BSP, movers, meshes and lights. The device doesn't use them yet.
5. VulkanDrv's acceleration structures, and `RTDEBUG BVH`.
6. Shadows on BSP: the light model in GLSL, subtraction, ray masks; `screenshot_test --rt` and the first `shots-rt` references.
7. Shadows on meshes, per pixel, with Render's `LineCheck` and blob-shadow changes.
8. Masked surfaces alpha-tested.

**Later, each its own decision:** DXR in D3D12Drv, and light maps replaced by ray-traced direct light. Ambient occlusion and soft shadows came next (M79, below).

### Ambient occlusion and soft shadows (M79)

Two more settings, each an upgrade of M78's ray tracing, which they need: with `RayTracedShadows` off they do nothing, and the device logs that they need it. Both default to False, and the launcher adds them to the ini (M75).

**Soft shadows (`RayTracedSoftShadows`).**
- A light is a sphere of 24 units' radius rather than a point. Each pixel traces 4 rays to each of its 4 lights, to points spread over the disc the sphere shows it, and takes off the share of the light that the blocked rays stand for. The rest of M78 stays: the lights, their shares, the shortfall rule and what each ray tests.
- Whether a baked light reaches a light map at all still goes by one ray to its centre against the Bsp, as the shadow bits were made from its centre.
- No part of a light's sphere may sit in the Bsp: HardwareDrv measures, with the Bsp's `LineCheck`, how far each light has to the Bsp along each axis, and cuts the sphere off there, less 2 units (`FTraceLightRoom`), so a lamp under a ceiling doesn't shadow the room with the ceiling. The room is measured once a light, again when it moves.

**Ambient occlusion (`RayTracedAO`).**
- Each pixel of a light map or a traced mesh traces 8 rays over the hemisphere it faces, spread by the cosine of their angle from its normal, up to 96 units. Each that hits takes `1 - distance/96` of a share; the light map or the mesh's diffuse color is scaled by `1 - occlusion`. It darkens all the light, not only an ambient part, since the original's light has none apart.
- Everything stops these rays, masked surfaces where they are opaque, and a mover's own surfaces as well, but not a mesh's own: its triangles are too few and too flat to hide the hemisphere as a finer surface would, and only marked out their seams (an arm against a body went black in a wedge). Meshes still darken what is near them, and the world darkens them. A mesh's normal is its triangle's, from how the pixel's position changes across the 2×2 block.
- Light maps and meshes that M78 doesn't trace, having no light to trace, are traced for ambient occlusion alone.

**Noise.** Neither has a denoiser or uses past frames. The rays are spread differently from pixel to pixel (interleaved gradient noise) but the same from frame to frame, so a picture doesn't shimmer and the screenshot references are repeatable, and each 2×2 block of pixels shares what its four pixels found (through fine derivatives), so every pixel stands for 16 rays a light and 32 for the occlusion. What is left varies a pixel's brightness by about one level in 255, which shows only in the harness's brightened copies. With either on, every pixel of a traced draw traces, as the block needs all four, even those the alpha test throws away. Hard shadows alone trace and look as M78 has them.

**Cost.** Hard shadows trace up to 8 rays a pixel; soft shadows up to 20, and ambient occlusion adds 8. Most pixels trace far fewer since M92 (below). The owner measures the frame rate on the RTX 3080 Ti, as for M78.

**Debugging.** `RTDEBUG AO` shows the occlusion alone, white for none.

**Tests.** `tools/screenshot_test --rt-full` runs every camera with all three on, against `harness/shots-rt-full/`, recorded by our build on lavapipe and reviewed by eye. `tools/check --smoke --rt` runs it after `--rt`, whose references don't change.

### Bounce light (M80)

M78's shadows take light off down to nothing, and the original's light has no part that stands for light bouncing around a room: its designers lit rooms with fill lights and the zones' ambient light instead. So a shadow where something new stands in the light, such as the floor in front of TrainingRoom's door, which the lamps behind it lit through the closed door in the original, goes black. Bounce light gives some of it back.

**The setting.** `RayTracedBounce` is a strength, not a switch: 0 is off, and more than 0 turns bounce light on that strong (below). It is `UHardwareRenderDevice`'s, added to the ini by the launcher as M79's are, and needs `RayTracedShadows`; without it, it does nothing (and, being on by default, isn't logged). Its default is 2, so it comes with the ray-traced shadows, whose black shadows it is there to soften; the game's look without them, which M2 keeps unless the player asks, doesn't change.

**What a zone reflects.**
- On a level's first frame with the setting on, HardwareDrv lights a point in the middle of each triangle of the Bsp's surfaces (but the sky, and those that let light through or are unlit), as its light map would have it: the lights that don't move, with `UnLight.cpp`'s light model as SceneTrace.frag has it, where the Bsp's `FastLineCheck` finds nothing between, and the zone's ambient light, up to what a light map holds.
- That light, times the average color of the surface's texture (from its smallest level of detail), averaged over the zone's area, is what the zone's surfaces reflect: in a room closed all round, about what one bounce of light gives everywhere in it.
- UE1's zones are mostly rooms, so a zone's one value lets no light through walls, and costs nothing a frame. The lights are as bright as on that first frame.

**What the shader gives back.**
- A light map's record or a mesh's has its zone's value (a mesh's in its diffuse color) times the setting, the zone a surface is drawn in coming from Render with `TraceSurface`, and a mesh's from where it stands. 1 is one bounce; light goes on bouncing, so more is fair. On TrainingRoom's door 1 left a dark patch, 1.5 a faint one, and 2, the default, none.
- Each pixel gives back the least of that and what the shadows took off it, before ambient occlusion darkens it. So bounce light gives back no more than the shadows took of the light the original had, and changes nothing where the shadows take nothing; occlusion keeps creases and corners dark in it.
- A mesh gives back only what was taken of the lights the original lit it with. The lights the original's check from its centre hid (M78), which come off where rays don't reach them, never come back: each of its 4 lights' colors in the record says whether it was hidden, and the vertex carries, in the fourth part of its shortfall, the most that the hidden lights not among the 4 take off in any channel, so that the shortfall isn't counted too small. The first try missed this, and Kira's back in DS9_Ops came out brighter than the original. Where a mesh's pixel already has more than the original gave it, from a hidden light its own ray reaches (M78), what bounce gives back for its other lights adds to that: across the cameras, at most 0.04% of a frame, by up to 15 levels in 255, comes out brighter than master that wasn't already.

**What it isn't.** No light bounces from surface to surface within a zone, so there is no color bleeding, and a large zone holding rooms lit very differently has one average for all of them. Probes in each zone (a grid lit by rays, with what each can see), or rays bounced from each pixel, would do better; the first is much more work, and the second is too noisy without a denoiser or past frames (M79).

**Tests.** `tools/screenshot_test --rt-full` runs it at its default with the other two, against `harness/shots-rt-full/`, whose cameras that change are recorded again and reviewed by eye. `--rt` sets it to 0, so that its references stay M78's shadows alone and don't change; nor do the gates with the settings off.

### Animated light effects (M81)

M78 shadowed the lights whose shape stays, and left the animated effects unshadowed: their share of a light map was neither worked out nor taken off. So a searchlight's beam or a disco light's spots went through an actor standing in them. M81 ports them, so every effect a light map has is shadowed.

**What the shader works out.**
- Each of `UnLight.cpp`'s animated spatial functions, as it lights a light map's point: Searchlight (a beam that yaws round, dark under the light), Rotor, SlowWave and FastWave (rings moving out from the light), Shock, Disco and Interference. CloudCast is spatial_None's, as before.
- They go by the level's time. Render gives each light its effect's **phase** with the lights (`FTraceLight::Phase`, from `LevelInfo->TimeSeconds`, and for a searchlight its `LightPeriod` and `LightPhase`): what the function adds for the time to an angle, or to an index into the sine table, brought back, in double precision, into a range a float holds well: the products of the time grow large (64000 a second for Shock), and the shader's floats would lose their fractions. The searchlight's is kept at least 4π, so that the remainder over 8π the function takes has the sign it would have had.
- The sine table's index is taken as an angle (65536 to a turn), without the table's steps.
- **The flickers that are random texel by texel** (TorchWaver, FireWaver, and now WateryShimmer, whose random numbers average 0.8 of its light) are taken at their average, as a ray from a pixel can't follow them. Where a shadow falls, what comes off follows the average, and the flicker stays in what is left.
- Meshes are lit without shapes, by `FLightManager::Light`, so their shadows (M78) already counted every effect. Bounce light (M80) uses only the lights that don't change, so animated ones never were in it.

**Tests.** On lavapipe's 413 cameras nothing changes, so `shots-rt` and `shots-rt-full` stay as they were and their gates pass. A baked light is traced only against meshes and movers. The levels' animated lights are small, and as the levels start no character or mover stands in one. A character parked in one of Ops' FastWave lights (a local test, not in the harness) shows the shadow, pulsing with the wave. The harness's level time is fixed, so a camera that does see one stays repeatable. The gates with the settings off don't change.

### Light past the original's ceiling (M82)

`UnLight.cpp` stops light at a ceiling: each light's palette entries, and the sum `Merge` adds them up to, stop at 127 a channel, which the device draws as full (the texture's own color), and a mesh's color stops at 1. Where lights are bright or overlap, a pool of light flattens out into one tone, and a colored light whose strongest channel stops first drifts towards white (TrainingRoom's blue ceiling strips go cyan). `UnclampedLightMaps` lifts the ceiling to twice the original's.

**The setting.** `UnclampedLightMaps` (False by default) is `UHardwareRenderDevice`'s, so both devices' sections have it, and the launcher adds it to the ini (M75). It needs no ray tracing. Render asks the device with an optional `URenderDevice::UnclampedLighting()` hook, as it asks `TracesShadows()`, and when the answer changes, flushes the cache so that every light map is built again.

**What Render builds.**
- A light's palette entries stop at 255 rather than 127; a distance fog's, which scales the light map, stays as it was.
- `Merge` adds the channels unsigned, held to 255 rather than to 127 signed (MMX's `paddsb`); the pairs of palette entries it takes stay. `MergeDistanceFog` scales the bytes past 127 as the bytes they are, where the signed words would have taken them as negative.
- `FLightManager::Light` lets a mesh's color go to 2.

**What the device draws.**
- Light and fog maps go up as they are, with half their light, rather than doubled, and the shader doubles them: up to 127 that is what the original drew.
- A mesh's color stops at full in the vertex's diffuse color, as before, and what is past it, up to full again, goes in a new 8-bit color of the vertex (`Over`), so the light up to full is drawn exactly as it was. The styles that blend (`PF_Blended`, `PF_Modulated`) stop at full.
- Where light is past full, the color goes on towards white, more slowly the nearer it gets, rather than stopping: from what the original would have drawn, `Base`, and what is lit past it, `Full`, the pixel is `Base + (1 - Base)(1 - e^(-(Full - Base)/(1 - Base)))`, which is `Base` where nothing is past full and has the slope of `Full` there, so no edge shows where the ceiling was. The frame is still 8 bits, and nothing else is tone-mapped: the rest of the picture is the original's.
- A light map drawn in a pass of its own, blended into the frame (without `UseMultitexture`, or under a macrotexture), stops at full, as the frame does.
- With ray tracing (M78), a light's share in the shader stops at 255 too, and bounce light (M80) reaches up to 2; the shadows come off the sum the light map has, not the clamped one.

**What it changes.** Measured against our own build with it off, on lavapipe's 413 cameras: 124 cameras change in more than 0.1% of their pixels, 51 in more than 1% and 10 in more than 5%; on average 0.5% of a frame. The most changed is M07_WorfL3's teleporter, about 23% of the frame, where colored lights overlap. Nothing gets darker by more than rounding (2 levels). The levels were lit for the ceiling, and most of their lights stay under it.

**Tests.** `tools/screenshot_test --unclamped` runs every camera with it on, against `harness/shots-unclamped/`, recorded by our build on lavapipe and reviewed by eye; `tools/check --smoke --unclamped` adds it. The gates with it off must pass unchanged, and do: the light up to the ceiling is built and drawn as before.

### Rays that can't change a pixel (M92)

M78 to M81 traced every ray a pixel could ask for. Most found nothing, and many could have found nothing that mattered. M92 leaves those out, in VulkanDrv's shader and in what HardwareDrv tells it. **The picture doesn't change:** it is no setting, and has no look of its own to review.

**What isn't traced.**
- **The Bsp's ray, until it counts.** A light with shadow bits traced two rays: one against the Bsp, to know whether the light map has the light at all, and one against the movers and meshes (M78). The first only says how much light the map should have, which is used where the map falls short of it, and that only where something is taken off (the shortfall rule). So the second ray is traced first, and the Bsp's only for a light it finds something in the way of, or, for the pixel's other lights, once something is taken from one of them. A pixel no mover or mesh shadows, which is most of them, traces half the rays.
- **Rays to lights nothing can stand in the way of.** At the end of a frame, once its meshes are known, HardwareDrv goes through the light maps drawn in it (`FindClearLights`): for each of a map's lights with shadow bits, whether any mover or mesh could stand between it and the surface. It goes by boxes: one round the surface as it was drawn, one round each mover and mesh, grown by how far a ray strays from the straight line between its pixel and its light (where it starts off the surface, and with soft shadows where on the light's sphere it ends), and that box's shadow from the light, as far as the light reaches. A light nothing can hide is marked clear in the map's record, which is in the frame's memory and is read only when the frame is drawn, and the shader traces nothing to it; a map whose lights are all clear skips its lights altogether. The light's own actor and the surface's own mover don't count, as their rays pass them (M78). What the boxes can't rule out is traced as before.
- **Rays from black.** Where a light map or a mesh has no light, nothing comes off it, and occlusion darkens nothing: no ray is traced. Soft shadows and ambient occlusion share their rays across each 2×2 block (M79), so with them a black pixel still traces for its neighbours, unless the whole block is black.
- The angles the animated effects need (M81) are worked out only for lights that have one.

**Where a pixel is.** The box round a surface must hold every pixel that traces, and some lie outside its polygons: a pixel one of whose samples is covered (`MultiSamples`), and the other pixels of a 2×2 block that a polygon covers part of. The shader puts those on the polygon's plane, so the box takes each corner of each polygon two pixels each way across the view, onto the plane. Where the plane is so nearly edge-on that those points run off towards the horizon, the surface has no box and all its rays are traced.

**What it saves.** On lavapipe at 640×480, over 48 of the screenshot cameras (six on each of eight maps), a frame with hard shadows (`RayTracedShadows` alone) took 245 ms and takes 39, where a frame without ray tracing takes 6; with soft shadows, ambient occlusion and bounce light as well, 1064 ms and 771, between 22% and 34% less on each map. Counted with `RTDEBUG RAYS` on the 30 cameras of five of those maps (the other three draw a flash over the frame, which tints the view), hard shadows traced 3.8 rays a pixel and trace 0.5; with everything on, 16.3 and 9.1. Most of what is left is the occlusion's eight rays a pixel, which are traced wherever there is light, and the rays of meshes, whose lights have no shadow bits to go by. Hard shadows gain more than their rays say: a light map none of whose lights can lose anything doesn't work out what each light gives it either.

**`RTDEBUG RAYS`** shows how many rays each pixel traced, four levels of grey for each, and the device's `STAT` line has the frame's light maps drawn with shadows (`lightmaps`) and how many of them had only clear lights (`clear`). The owner measures the frame rate on the RTX 3080 Ti, as for M78; lavapipe's times say how much less work there is, not how fast a GPU does it.

**Tests.** The gates pass, with no reference retaken. Past their tolerances, every camera's picture was compared pixel for pixel with the build before, on lavapipe. With hard shadows all 413 are the same. With soft shadows, ambient occlusion and bounce light, 365 are; 48 differ, in 497 pixels between them (2 in the median picture, 89 in the worst, by up to 12 levels in 255), every one in a 2×2 block at a polygon's edge that has a pixel outside the polygon. That is lavapipe's doing, not the rays': Mesa ends a shader's loop once the pixels inside the polygon are done with it (`lp_exec_endloop`), so the ray of a pixel outside can be cut short, and what the block shares (M79) then depends on which of its pixels are still tracing, which M92 changes. With those blocks blanked in both builds, all 211 pictures of the 37 maps that had a difference are the same. A GPU runs those pixels to the end, so there the pictures should be the same throughout; the benchmark (M93) compares them on the owner's.

### The benchmark (M93)

Lavapipe says how much work a frame is, not how fast a GPU does it, and this machine's GPU traces no rays: the frame rate of M78 to M92 was the owner's to measure, by eye. M93 has the game measure itself, so that a run on the owner's GPU comes back as a log.

**`DS9 -benchmark`** is a test-harness run (`FBenchmark`, `UnBenchmark.cpp`): the game's clock is the harness's, input is ignored, the intro is skipped, and it stops by itself.
- It goes through its maps: eight by default (`DS9_Ops`, `TrainingRoom`, `M01_SiskoL1A`, `M03_SiskoL2`, `M04_WorfL1b`, `M05_SiskoL1a`, `M07_SiskoL1B`, `M10_SiskoL1B`), or `BENCHMAPS=a,b`.
- On each it lets the level run 60 ticks, chooses cameras as the screenshot test does (`BENCHCAMERAS=`, 4 by default), and pauses the game, so that every mode draws the same scene.
- At each camera it runs each mode (`BENCHMODES=a,b` picks some): `BENCHWARM=` frames (20) that don't count, for the pipelines the mode makes, then `BENCHFRAMES=` frames (120) that are timed, each from the end of the frame before to its own end.
- The device is VulkanDrv, whatever the ini names, since it is the one that traces rays, and Windows' default is D3D12Drv; `BENCHDEVICE=D3D12Drv.D3D12RenderDevice` measures that one, and a machine where Vulkan doesn't start gets the ini's.
- The device doesn't wait for the display (`UseVSync` is off for the run, and the harness has no frame rate cap), and starts with ray tracing whatever `RayTracedShadows` says. None of this is saved.

**The modes** are the device's `RTMODE` command, which is also there to type: `OFF` (nothing traced), `SHADOWS` (hard shadows, as `RayTracedShadows` alone), `SOFT`, `AO`, and `FULL` (soft shadows, ambient occlusion and bounce light), each with or without `EVERYRAY`. They switch between frames, without a restart, and nothing is saved. M94 adds more ways to run each, for telling where a frame's time goes. A device that can't trace rays (D3D12Drv, or a card without ray queries) has the one mode, `plain`.

**`EVERYRAY`** traces the rays M92 leaves out: the device marks no light clear, and the shader traces the Bsp's ray first for every light with shadow bits and skips nothing that is black, as before M92. It is how one build measures what M92 saves on a GPU, and how it is checked there: after a mode's timed frames, a mode without `EVERYRAY` is compared with the same mode with it (its *twin*), pixel for pixel, on four frames: the twin's, two of the mode's, and the twin's again, so that something that flickers from one frame to the next shows in both. A paused level doesn't keep still: its textures go on by the viewport's clock, the ones that make themselves up as they go (fire, water) with something new each frame. So the clock is held for the four frames (`UViewport::Lock` leaves `CurrentTime` as it was), and what still changes is left out: a pixel counts as differing only where the mode's two frames agree, the twin's two agree, and the two don't; the others are counted apart (`moving`). On a GPU the two must be the same picture. On lavapipe a few pixels at polygons' edges differ with soft shadows, where a 2×2 block has a pixel outside the polygon: Mesa ends a shader's loop once the pixels inside are done (`lp_exec_endloop`), so such a pixel's ray can be cut short, and what the block shares changes with which pixels trace. With those blocks blanked in both, lavapipe's pictures are the same too.

**The GPU's time.** VulkanDrv reads the queue's clock when a frame's commands begin (its uploads, which build the acceleration structures, or else its drawing) and when they end, and has the difference when the frame is done (`FrameGpuMs`; the `GetGpuTime` command gives it to the benchmark). A third reading, when the uploads end, says how much of that went before the drawing, which is the acceleration structures' builds (`FrameBuildMs`), and the device times its own wait for the frame before (`FrameWaitMs`). D3D12Drv doesn't yet, and has only the frame times.

**The log.** Each camera and mode has one line: the map, camera and mode; how many frames; the mean frame time in milliseconds, the quickest, the median, the 99th percentile and the slowest; the mean and median on the GPU, the median of the builds and of the CPU's wait; how many pixels differ from the twin's and by how many levels, and how many changed by themselves; and the device's `STAT` line, with the light maps drawn and those with only clear lights (M92). A run's log is `System/Benchmark.log`, unless `LOG=` names another, so that playing afterwards doesn't write over it; it starts as every log does, with the build, the GPU and its driver, the displays and the settings (M83). Where pixels differ, a second line (`Benchmark: differ`) has the box they lie in and eight of them, each with its place and both colours, and the two pictures of the first few cameras with such (`BENCHPICTURES=`, 16; one pair for a camera, of the first mode that differs there) are written to `Benchmark/`, beside `System/`. They are pictures of the game, and are never committed.

**Tests.** The gates don't run it: its numbers are a machine's own. It was run on lavapipe, where the hard-shadow and occlusion modes draw the same pictures with and without `EVERYRAY`, and the soft ones do but for the pixels above.

### What the GPU said, and the second pass (M94)

**The first log.** The owner ran the benchmark (M93) on the RTX 3080 Ti: Linux, 2560×1440 full screen, `MultiSamples=8`, `Anisotropy=16`, `UnclampedLightMaps` on; 32 cameras on eight maps. Medians in milliseconds, averaged over the cameras:

| Mode | Frame, every ray | Frame, M92 | GPU, every ray | GPU, M92 |
|---|---|---|---|---|
| off | | 0.98 | | 0.24 |
| shadows | 4.43 | 4.11 (−7%) | 3.24 | 2.93 (−10%) |
| soft | 5.64 | 4.64 (−18%) | 4.41 | 3.44 (−22%) |
| ao | 8.31 | 6.58 (−21%) | 7.04 | 5.31 (−25%) |
| full | 9.68 | 7.44 (−23%) | 8.40 | 6.18 (−26%) |

With everything on, M92 took a quarter off the GPU's time on every map (between 22% and 37%). Three things in the log weren't what lavapipe had said:
- **Hard shadows gained little,** and on `M10_SiskoL1B` got slower (+10% on the GPU), though they trace an eighth of the rays. A GPU's time isn't the count of its rays. One guess at why: a ray that is stopped is over at its first hit, one that reaches its light has crossed the whole scene, and M92 traces the ray against movers and meshes first, which is rarely stopped, where the Bsp's ray it stands in for often was.
- **A frame costs the GPU about 1.6 ms once ray tracing is on, even where no ray is traced:** two cameras in `DS9_Ops` take 1.77 ms in every mode against 0.18 without. That is half of a hard-shadow frame, and M92 couldn't touch it. It is the acceleration structures built every frame, or what the shader costs before its first ray, or where the data it reads lives; the log couldn't say which.
- **The frame is the CPU's time plus the GPU's,** one after the other (a frame is about 1.2 ms longer than its GPU time): the device waits for a frame to finish before it records the next.

The log's comparison of pictures was no use: it compared a mode with its twin 142 frames apart, and the level's animated textures had moved. (M93's comparison now has the twin's frames on either side of the mode's, with the clock held.) The one finding it left was that ambient occlusion, alone, differed from its twin in 1 to 18 pixels at four cameras with meshes in view.

**The second log.** A first M94 made three guesses at the first log, each with a switch, and the benchmark ran them as modes of their own (19 in all): the same machine and settings, 608 lines. Medians in milliseconds, averaged over the 32 cameras:

| Mode | Frame | GPU | Of that, builds |
|---|---|---|---|
| off | 0.98 | 0.24 | 0.01 |
| shadows, every ray | 4.46 | 3.36 | 0.02 |
| shadows | 4.21 | 3.07 | 0.02 |
| shadows, no ray traced | 4.15 | 3.02 | 0.02 |
| shadows, everything rebuilt each frame | 4.28 | 3.14 | 0.09 |
| soft, every ray | 5.61 | 4.46 | 0.02 |
| soft | 4.75 | 3.59 | 0.02 |
| ao, every ray | 8.16 | 7.03 | 0.02 |
| ao | 6.46 | 5.31 | 0.02 |
| full, every ray | 9.54 | 8.42 | 0.02 |
| full | 7.34 | 6.20 | 0.02 |
| full, no ray traced | 4.36 | 3.21 | 0.02 |
| full, top level built to trace fast | 7.22 | 6.06 | 0.10 |

Two of the three guesses were wrong, and the log said what the first one couldn't:
- **Hard shadows' rays cost almost nothing.** With every ray answered without being traced the GPU takes 3.02 ms where it took 3.07. What a hard-shadow frame costs over one without ray tracing, 2.8 ms, is the shader that traces, run at every pixel of a light map with shadows, whatever it then traces: about 1.6 ms where it has nothing to do (the two `DS9_Ops` cameras whose light maps are all clear take 1.84 ms against 0.18), and a millisecond or so more where it adds up its lights. That is why M92 gained so little there: it took out rays, which were never the cost. With soft shadows and ambient occlusion the rays are half the frame (6.20 ms against 3.21 without them), and there M92 took a quarter.
- **The builds cost nothing either:** 0.02 ms of a frame, 0.09 ms with every acceleration structure built again each frame. Leaving unchanged ones alone is right, and worth 0.07 ms.
- **Where the shader's data lives changed nothing, because nothing had changed:** VMA already puts memory that is written in order and read by the device in the card's own (the log's `Vulkan: the frame's memory is the graphics card's`). The switch compared a thing with itself, and is gone.
- **Which ray goes first** (`WALLFIRST`: the Bsp's ray first where the light map is dark) made no difference on the GPU, 0.2%, and is the slower order on lavapipe. It is gone, and M92's order stays.
- **A top level built to be traced fast** takes the GPU 3% less with everything on, and its build no longer. It is the only way now.
- **The frame is still the GPU's time and the CPU's, one after the other:** 1.14 ms more than the GPU's in every mode that traces.
- **Ambient occlusion's stray pixels are an older fault, in bright specks:** eight cameras of 32 differ from their twins, all with meshes in view, some pixels by most of the range. With `MultiSamples` on, a pixel whose centre lies outside a triangle that covers some of its samples is given the vertices' light carried on past the triangle's edge, which at the edge of a small dark triangle goes below nothing. With `UnclampedLightMaps` (M82), `RollOff` then turns that into light, by its square. M92 skips the occlusion of a pixel with no light, as it should, so the speck was a different brightness with and without, and showed. The fault is M82's, and is there without ray tracing.

**What M94 changes.**
- **A light map with nothing to trace is drawn with the shader that doesn't.** M92 finds, on the CPU, the light maps none of whose lights a ray could take light from, but only once the frame's meshes are known, and by then their draws had been recorded with the shader that traces, which costs a pixel the same whether it traces or not. VulkanDrv now keeps a frame's draws in a list (`FVulkanDraw`) and puts them in its commands at the frame's end (`IssueDraws`), after the scene is built. A draw whose light map has nothing to trace then takes the pipeline without ray tracing, and constants that say so: with nothing to trace, the shader that traces returns the light map as it got it, so the pixel is the same. Not with ambient occlusion, which traces wherever there is light; not meshes, whose shadows also take off what the vertex light has too much of. `RTOPT ALLTRACED 1` draws them all with the shader that traces, as before.
- **A frame is recorded while the GPU draws the one before.** The device waited for a frame to finish before it began the next, so the CPU's work and the GPU's never overlapped. Now a frame's commands and memory come in two sets, which change places when a frame is submitted, and the wait is just before that, when all that is left to do is show the frame: one frame is in flight while the next is recorded, never more, so one fence and one set of clock readings still do. What the frame in flight may be using isn't let go under it: an acceleration structure that is done with (in play one is every few frames, as meshes change their level of detail or leave the view), the masks' buffer and the builds' scratch go on a list, and are destroyed only when the frame that was being recorded then is done, as a texture taken out of the cache is; the top level's descriptor set, written again when the top level outgrows its room, waits for the frame first. It is not only for ray tracing: every frame of VulkanDrv is recorded this way. `RTOPT ONEFRAME 1` waits first, as before.
- **Only what changed is built,** as the first M94 had it: a mesh whose vertices are the same as when it was last built (by their CRC) is left alone, after one clean build if its last was a refit; the top level is left alone when nothing below it was built and its instances are the same, record for record. `RTOPT REBUILD 1` builds everything each frame.
- **The top level is built to be traced fast.**
- **Light below nothing is nothing** (`SceneMain.glsl`, in the shader without ray tracing too). This changes the picture, and is meant to: with `MultiSamples` and `UnclampedLightMaps` both on, the bright specks at the edges of some meshes' small dark triangles are gone. Without `UnclampedLightMaps` such a pixel was black, or a shade darker than the fog, the specular highlight or the texture blended over its light would alone make it; now it is what they make it. Without `MultiSamples` there are next to none: of the tests' 413 cameras, two have one pixel each that was black and is now lit (`M03_KiraL1A`'s fifth and `M10_KiraL1B`'s fourth, with ray tracing or without), which is well inside the screenshot test's tolerance, so no reference is retaken.

`RTMODE <mode> NORAYS` has every ray answer that nothing was in its way without being traced, and `NOLIGHTS` has the shader look at no light at all. Their pictures are wrong and they are only for measuring: what is left is what the shader costs without its rays, and before its first light.

**The benchmark** has 20 modes. For each kind of ray tracing: `-everyray`, which is ray tracing as it was before M92 and M94 (every ray, each frame waited for), and is what the others are compared with, in time and in pictures; `-oneframe` and, for some, `-alltraced`, which each put one thing back; and the mode itself. Then `off-oneframe`, `-norays`, `-nolights` and `full-rebuild`. Its lines have the builds' time and the CPU's wait, its comparison has the twin's frames on either side of the mode's, and it saves the pictures that differ, one pair for a camera (M93). `BENCHMAPS=` and `BENCHMODES=` take lists: M93's `BENCHMAPS=a,b` read only the first name, since `Parse` ends a value at a comma.

**What it can't say.** The benchmark pauses the game so that every mode draws one scene, and a paused scene builds nothing: its modes show the best case of leaving builds alone, and `full-rebuild` the worst, where everything moves every frame. Play is between the two. And lavapipe can't stand in for a GPU here: it draws a frame before `vkQueueSubmit` returns, so there nothing is ever in flight, and it runs a shader a pixel at a time on the CPU, where the shader that doesn't trace saves what it saves and nothing is waited for. What a GPU makes of the changes is the third log's, below. On lavapipe a camera whose light maps are all clear now takes what it takes without ray tracing (`TrainingRoom`'s second: 3.2 ms against 4.4 with `ALLTRACED`, and 3.1 with ray tracing off).

**The third log.** The same machine and settings, on the build with these changes and one more, 22 modes, 704 lines, every one of the 416 comparisons of pictures the same as its twin (no picture written). Medians in milliseconds, averaged over the 32 cameras; "as before" is `-everyray`:

| Mode | Frame | GPU |
|---|---|---|
| off | 0.75 | 0.24 |
| off, each frame waited for | 0.98 | 0.24 |
| shadows, as before | 3.58 | 2.55 |
| shadows, each frame waited for | 2.32 | 1.33 |
| shadows, every light map with the shader that traces | 2.24 | 2.10 |
| shadows, one ray query | 1.55 | 1.34 |
| **shadows** | **1.45 (−60%)** | **1.25 (−51%)** |
| shadows, no ray traced | 1.46 | 1.27 |
| shadows, every light map traced and no light looked at | 1.73 | 1.62 |
| soft, as before | 5.12 | 4.05 |
| soft, each frame waited for | 3.07 | 2.06 |
| soft, every light map with the shader that traces | 2.82 | 2.66 |
| **soft** (one ray query) | **2.30 (−55%)** | **2.09 (−48%)** |
| ao, as before | 7.85 | 6.78 |
| ao, each frame waited for | 6.08 | 5.00 |
| **ao** (one ray query) | **5.26 (−33%)** | **5.06 (−25%)** |
| full, as before | 9.17 | 8.12 |
| full, each frame waited for | 6.90 | 5.85 |
| full, one ray query | 6.11 | 5.92 |
| **full** | **6.08 (−34%)** | **5.89 (−27%)** |
| full, no ray traced | 2.33 | 2.17 |
| full, everything rebuilt each frame | 6.18 | 5.99 |

- **A frame takes a third to three fifths less than ray tracing as it was,** on every map in every mode by at least 27% (everything on, `M07_SiskoL1B`). The GPU's own time is down by a quarter to a half over the cameras, but not on every map: hard shadows on `M10_SiskoL1B`, where few light maps have nothing to trace, 13%; ambient occlusion on `TrainingRoom`, 21%; everything on, on `M07_SiskoL1B`, 21%.
- **Recording a frame while the GPU draws the one before** takes the CPU's millisecond out of the frame: a frame is now 0.2 ms longer than its GPU time where it was 1.0. That is 0.8 ms off every frame that traces, a third of a hard-shadow frame, a ninth of one with everything on, and a quarter of a frame without ray tracing (0.98 to 0.75 ms). Frame times are as steady as they were (the 99th percentile over the median is 1.07 with everything on, either way), and nothing went wrong in the 58,000 frames recorded that way.
- **The shader that doesn't trace, where nothing is traced,** takes 36% off hard shadows' GPU time (2.10 to 1.34 ms) and 21% off soft shadows'. The six cameras whose light maps are all clear take what they take without ray tracing, to the hundredth of a millisecond.
- **One ray query was the third wrong guess,** and is gone: the shader with a query for every place that traces is 7% faster at hard shadows (1.25 ms against 1.34, on every map) and no different with everything on. The shader is again the one of the second log, but for the switches, and it is the one the table's bold lines for shadows and full are of; soft's and ao's are of the one that went, which the other two say is no faster.
- **What the shader that traces costs a pixel before its first light is still most of a hard-shadow frame:** 1.62 ms with every light map traced and no light looked at, against 0.24 without ray tracing, and 2.10 with the lights. The rays are 0.07 ms of it. What is left to gain for hard and soft shadows is there, in a shader that does nothing for a millisecond and more; nothing in the three logs says why it does, and each guess at it needs a GPU to test.
- **Unchanged acceleration structures left alone** are worth 0.07 ms, as in the second log.
- **Something made the shader that traces a third cheaper between the second log and the third, and it isn't known what.** Hard shadows with every light map traced took 3.07 ms in the second log and take 2.10 in the third; everything on with no ray traced, 3.21 and 2.17; ray tracing as it was, with hard shadows, 3.36 and 2.55. The ratio is the same at every camera, the frame without ray tracing takes the same 0.24 ms in all three logs, and modes bound by their rays gained little (everything on, as before: 8.42 and 8.12). Between the two builds the shader that draws those modes differs by the measuring switches and the cut-off of light below nothing, and the commands a frame is drawn with are the same ones, recorded later; the top level built to be traced fast is the one change in what the GPU is given, and the second log measured it at 3% with everything on. It is on both sides of every comparison above, so none of the gains there is this. Against the first log's own numbers for ray tracing as it was, a frame takes 67% less with hard shadows (4.43 to 1.45 ms), 59% with soft, 37% with ambient occlusion and 37% with everything on, and the GPU 61%, 53%, 28% and 30% less.

**Tests.** The gates pass, with no reference retaken: `tools/check --smoke --rt --unclamped`. Past their tolerances, the pictures with hard shadows are the references pixel for pixel but for the two pixels above, and with the cut-off taken out again, those two are as well; with everything on, all 413 are the pictures of the build before M94, pixel for pixel, but for the same two pixels. (The pictures with light past the ceiling differ from their references at eight cameras, by a level in a few hundred pixels, as that build's do.) With `MultiSamples=8` and `UnclampedLightMaps`, ambient occlusion draws what it drew with every ray traced at all twelve cameras of three maps, two of them cameras where the GPU's didn't. On lavapipe the benchmark's hard-shadow, occlusion and everything-on modes draw what ray tracing as it was draws, pixel for pixel, at every camera tried, each change switched off in turn; the soft-shadow modes differ from it at three cameras, in the pixels M92's did and no others, whichever change is switched off. The validation layer has nothing to say about a run of all the modes on three maps, nor about two replays with ray-traced shadows (`explore_DS9_Promenade`, `explore_M04_WorfL1b`). All of that was with the one ray query; with it taken out after the third log, the shader that traces is, bit for bit, the one those runs and the owner's drew `-everyray` and `-eachquery` with (the same SPIR-V), and the gates were run again.

That last is worth less than it looks. A build with every wait for the frame in flight taken out destroyed an acceleration structure under a frame 645 times in the Promenade's replay, and the layer said nothing: it follows the handles a frame's commands name, and a bottom level is named only by its address in the top level's instances. That is why they are retired, not waited for and destroyed: it doesn't depend on every place that destroys one remembering to wait. Nor can lavapipe show a frame in flight going wrong, since there it never is. What a frame recorded over another does on a real GPU is the third run's to say, with `RTOPT ONEFRAME 1` to fall back on.

### Sound, settings and polish (M84–M88)

Five changes, none of them to the packages, each kept to native code. Each keeps the original's look and play by default, except the screenshots' file format (M86), which is a deliberate change.

#### Room reverb (M84)

**What the original had.** The level designers gave zones a room type, EAX 2.0's 26 environments (`AZoneInfo::ZoneRoomType`, how much of it `ZoneRoomFactor`), in 27 of the 74 retail maps; water zones get Underwater. Miles played it only through a 3D provider with room effects, such as Creative's EAX provider on a Sound Blaster Live! or Audigy. The retail ini names "Miles Fast 2D Positional Audio", which has none, so players without such a card never heard it. The audio options page (UMenu's) has a provider list and a Use Reverb box for it. Our shim (`MilesShim.cpp`) is one provider without room effects: `AIL_3D_room_type` returns -1, so Use Reverb can't be turned on (`PostEditChange` turns it back off).

**What changes.**
- The shim lists a second provider, **"Defiant Positional Audio with Reverb"**, after the one it has now. It has room types, and the provider list and Use Reverb box on the audio options page work as they did with an EAX card. The first provider stays the one the game opens when the ini names none it has (a retail ini, or a new one), so **the default sounds as now**. The player turns reverb on by picking the provider in the menus.
- **The reverb** is our own, a miniaudio node in the shim that every 3D sample feeds:
  - early reflections from a tapped delay;
  - a late tail from a feedback delay network of 8 lines, with two first-order high-shelves in each loop for the high-frequency decay and all-pass filters before it for diffusion. As in EAX 2.0, the decay time is the low frequencies', and the high-frequency ratio is for 5 kHz.
- **Its settings come from the room type**, through a table of the 26 environments. They are numbers, not code, and the owner accepted them under Hard Rule 3 (2026-12-08) on two conditions: they are typed from Creative's own documentation, which the PR cites, and never taken from a copy in another project (OpenAL Soft's `efx-presets.h` is LGPL).
  - None of Creative's EAX 2.0 documents lists the environments' values, so they come from two of its other documents:
    - each environment's decay time, damping (its high-frequency decay ratio, at least 0.1) and volume (its room level, Generic's 0.5 being −1000 mB) from the table in Creative's EAX 1.0 guide (1998, page 18);
    - the reflections and reverb level and delay, the diffusion and the room HF level from the Generic defaults in Creative's EAX 4.0 `eax.h` (revision 1.6.3), the same for every environment;
    - the delays scaled by an environment size we picked ourselves from each one's name.
  - Switching room types crossfades over about 50 ms, so it doesn't click.
- **Each 3D sample** feeds the mix directly, as now, and the reverb at its effects level (`AIL_set_3D_sample_effects_level`, the zone's `ZoneRoomFactor`), through a splitter node.
- **Obstruction** (`AIL_set_3D_sample_obstruction`), a room effect that the shim ignores now, does what EAX's did on the reverb provider: the direct sound gets quieter and loses its high frequencies, and what it sends to the reverb doesn't. How much a factor of 1 takes off is set by ear in the PR.
  - On the first provider, as with Miles' own providers without room effects, an obstructed 3D sound still plays at full volume, since `UnMiles.cpp` leaves 3D samples' obstruction to the provider.
- **What it doesn't touch.** As with EAX, quick (2D) sounds and music get no room effect.
- **The game's own changes with room types.** `UnMiles.cpp` already does them: with Use Reverb on, ambient sounds no longer fade out across the surface of water, since Underwater covers that.

**Tests.** Sound is in none of the gates. Replays don't change, since sound changes no actor's state.
- The smoke test runs as before, on the first provider.
- The PR runs it once more with the reverb provider set in the test copy's ini, and with sound (the harness's `-nosound` left out, on miniaudio's null device).
- It lists each environment's decay time and high-frequency ratio, measured from an impulse through the node, beside the table's.
- The owner listens on maps with room types (M03_KiraL2, M04_SiskoL1, M11_WorfL1) and in water.

#### A settings overlay (M85)

M34 left the settings UI for after 1.0. Every setting since phase 7 lives only in `DS9.ini`, which the player edits while the game is closed, so most players never find them. The retail menus can't gain widgets from script (M95 later added them from native code). So the game gets **an overlay of its own**, drawn natively over everything as METRICS is (M83).

**Opening it.**
- The `SETTINGS` command opens and closes it.
- The launcher binds F7 to it, and the gamepad's Back button (`Joy7`), where the player's `User.ini` leaves them free, as it binds F12 for METRICS. The retail `User.ini` leaves both free.
- While it's open, it **pauses the game** as `PAUSE` does, if the game wasn't already paused, and unpauses it on closing.
- It pauses each level once, and leaves running a level the game unpauses itself. The main menu's intro levels are never paused: their HUD unpauses them every tick, so the retail menus over them don't pause the game either. Pausing again every frame would make the audio stop and start each sound every other frame.
- The harness never opens it.

**What it shows.** Pages of settings, one setting a line, with its value and a line saying what it does, in words taken from the player's README:
- **Display:** `Monitor` (M91), `HorPlusFOV`, `MenusAt4By3`, `OptionsScale`, `MaxFrameRate`, `UseVSync`, `Metrics`.
- **Graphics:**
  - the render device, on Windows;
  - `MultiSamples`, `Anisotropy`, `SmoothMaskedEdges` (M87) and `UnclampedLightMaps`;
  - the ray-tracing settings, which are greyed out, with the reason, where the device can't trace rays or `RayTracedShadows` is off.
- **Controls:** `RawMouse`, `UseGamepad`.
- **Sound:** reverb (M84), which sets the provider and Use Reverb together, as the audio options page does.

**How it's used.**
- Keys: up and down pick a line, left and right change its value, Enter toggles it, and Escape closes the overlay.
- The gamepad's pad and its A and B buttons do the same.
- The mouse can point, click and scroll.
- In `UEngine::InputEvent` it takes every input before the console does. As with the console, a key's release still reaches the input system, so no key stays held.
- It is drawn at the METRICS overlay's scale, in the middle 4:3 part of the frame, with the canvas's fonts.
- Its text is our own, in English.

**Applying a change.**
- A change is saved to the ini straight away, as the menus save theirs.
- Settings the game reads each frame take effect at once.
- Settings a device takes when it starts (such as `MultiSamples` and `UseVSync`) take effect when the overlay closes, by starting the same device again in place (`TryRenderDevice`).
- A new render device restarts the game, as Change on the video options page does.
- Each line says which of the three it is. As settled in the PR:
  - at once: `Monitor`, `HorPlusFOV`, `MenusAt4By3`, `OptionsScale`, `MaxFrameRate`, `Metrics`, `RawMouse`, `UseGamepad` and reverb;
  - when the device starts again: `UseVSync`, `MultiSamples`, `Anisotropy`, `SmoothMaskedEdges`, `UnclampedLightMaps` and the ray-tracing settings. Until then the ini has the new value and the device keeps the one it started with;
  - when the game starts again: the render device.

**Where it lives.** Engine draws and drives it: a C++ object, `GSettingsOverlay` (`UnSettings.h`), beside `GFrameMetrics`, with no script class and no data a layout sees. Render draws it after `DrawMetrics`. A key bound to `Settings` opens it before the console sees the key, so it opens in the menus too. The hardware devices answer `GetRayTracing` with why they can't trace rays, for the greyed lines.

**Tests.** The gates don't open it, and they run as before. The PR adds an `-opensettings=PAGE` switch for a harness screenshot of each page: `tools/screenshot_test --settings` takes M01_SiskoL1A's first camera with each page over it, against `harness/shots-settings/`, which our build records and the owner reviews by eye, as `shots-rt` is.

#### PNG screenshots (M86)

**What it does now.** `SHOT`, which the retail `SShot` binding (F9) runs, writes `Shot0000.bmp` to `Shot0255.bmp` in `System/`, and stops taking them after 256.

**What changes.**
- It writes **PNG files to `Screenshots/`**, in the install folder (or the `-userdir=` folder), numbered on from the highest there, with no limit.
- They're written with `stb_image_write`, vendored beside `stb_dxt` in `vendor/stb/` under the same license (MIT, or public domain).
- Each shot is the full frame, with the player's brightness, as now.
- Our overlays (METRICS, settings) aren't in it.
- The game shows "Screenshot: Screenshots/Shot0003.png" as a client message, and logs it.
- The launcher binds PrintScrn to `SShot` where the player's `User.ini` leaves it free; the retail one does.

**What stays.** `UViewport::DumpScreen` picks the format from the file name's extension, so the harness's BMPs and `bRecordMovie`'s frames don't change.

**Tests.** The harness doesn't use `SHOT`, so the gates don't change. The PR checks a PNG against the BMP `DumpScreen` writes of the same frame, pixel for pixel.

#### Smooth edges on masked surfaces (M87)

**What it does now.** `MultiSamples` (M69) smooths the edges of triangles, but not the edges a masked texture draws inside them: grates, railings, foliage. They're alpha-tested in the shader, which discards a pixel whole.

**What changes.** **`SmoothMaskedEdges`** (True by default, `UHardwareRenderDevice`, so both devices have it, added to the ini by the launcher as in M75) acts only with `MultiSamples` above 1, so the default picture doesn't change.

**How.**
- An alpha-tested draw that doesn't blend gets a pipeline key bit, which turns on alpha-to-coverage: Vulkan's `alphaToCoverageEnable`, D3D12's `AlphaToCoverageEnable`.
- The shader then writes the alpha sharpened round the original's threshold, `(a - 127.5/255) / fwidth(a) + 0.5`, clamped. It doesn't discard.
- Coverage goes from none to full over about a pixel, and its middle is exactly where the alpha test cut, so the shapes stay the same and only their edges smooth.
- Masked surfaces drawn with point filtering (`PF_NoSmooth`) keep their hard texel edges, since their alpha has no slope.
- The ray tracing's alpha test on masked surfaces (M78) is its own, and doesn't change.

**Tests.** The gates run with `MultiSamples=1`, and don't change. The PR compares, by eye, cameras with grates and fittings (M04_WorfL1a, M10_SiskoL2) at `MultiSamples=4`, with the setting on and off.

#### Pipelines made ahead and cached (M88)

**What it does now.** Both devices make a pipeline for each combination of states the first time a draw needs it (`ScenePipelines`, by `PipelineKey`), without a pipeline cache. So a map's first sight of a new combination stalls the frame, every time the game starts.

**What changes.**
- **VulkanDrv** keeps a `VkPipelineCache` in `System/VulkanDrv.cache`. **D3D12Drv** keeps an `ID3D12PipelineLibrary` in `System/D3D12Drv.cache`.
- Each file also lists the pipeline keys the game has used. When the device starts, it **makes every listed pipeline before the first frame**.
- **The file is checked** before it's used: a header of our own (a magic number, the key layout's version) and the driver's identity (Vulkan's vendor, device and `pipelineCacheUUID`; D3D12 reports a mismatch itself). A file that doesn't match, or is damaged, is set aside, and the device starts with none.
- **The file is written** when the device shuts down, and when a map is left if new pipelines were made, so a crash keeps them. Each write goes to a temporary file that is then renamed.
- **Where D3D12 has no pipeline library** (some Wine versions), the device still makes the listed pipelines ahead.
- The drivers keep caches of their own, so most of the gain comes from making the pipelines before play rather than from the cache.
- It has no setting; deleting the file resets it. The log says how many pipelines were made ahead and how long that took.

**Tests.** Caching can't change what is drawn, so the gates pass as they do; the harness uses it too, which speeds up lavapipe's runs. The PR counts the first-visit hitches M83 logs on a few maps, before and after, on lavapipe and on the owner's machine.

#### PRs, in order

1. This plan.
2. PNG screenshots (M86).
3. Pipelines made ahead and cached (M88).
4. Smooth masked edges (M87).
5. Room reverb (M84).
6. The settings overlay (M85), last, since it lists the settings the others add.

Each PR:
- runs `tools/check --smoke`;
- puts its settings in the player's README;
- has the launcher add new settings to the ini (M75).

### The overlay's settings in the options menu (M95)

The settings overlay (M85) is where the newer settings are, but players look for settings in the options dialog, which shows none of them. The dialog is UWindow's (UMenu's `DS9_OptionsWindow`), and UWindow builds every dialog while the game runs, by calling script functions: a page control's `AddPage`, and a page's `CreateControl`. Native code can call them too, through `ProcessEvent`. So the dialog gains **a tab of its own, added and run from native code,** with no script class and no change to a package (M12).

**What the tab has.**
- It is the last tab, **Advanced**, after the retail five.
- It shows the overlay's settings, under the overlay's page names as headings: Display, Graphics and Controls. A setting with two values is a checkbox; any other is a list (a `UWindowComboControl` that can't be typed into). Labels are set out as the retail pages' are. The text is our own English, as the overlay's is.
- Each line's help shows in the status bar at the bottom, as the retail pages' help does. The bar holds one short line, so the help is a shorter one than the overlay's. It ends with when the change applies, for a setting that doesn't apply at once.
- It leaves out the two the dialog already has: the render device (the Video page's Change button) and room reverb (the Audio page's provider and Use Reverb).
- A ray-tracing line that can't be changed is greyed out, and its help says why, as the overlay's line does. A change to it is put back. The DS9 look draws all of UWindow's text in white, whatever color a control asks for, so a greyed line can't be given grey text. The canvas draws it dimmed instead: when the window that draws text or a tile (`DrawTextClipped`, `DrawTileClipped`) is part of a greyed control.
- The page scrolls, as the retail pages do when they are taller than the dialog.

**How it's built.**
- Each tick, Engine walks the console's UWindow windows from its root, and when it finds `DS9_OptionsClientWindow` without the tab, it adds it: a `UWindowScrollingDialogClient` page whose client area is a `UMenuPageWindow`, with the controls made in it. The dialog is made while the console draws and first drawn the frame after, so the tab is there when the dialog is first seen. The dialog is made once and shown again on each opening, so the tab is too.
- `UWindowScrollingDialogClient` takes its client area's class from its `ClientClass` default; the tab sets that default while it adds the page, and puts it back after.
- The tab doesn't hear the controls' notifications, which go to script that doesn't know them. Each tick that the dialog is open, it compares each control with the value it last saw: a control that changed is saved (as a change on the overlay is), and a setting that changed elsewhere (the overlay, METRICS's F12, the console) is shown.
- **Applying a change** is the overlay's: at once, when the device starts again in place, or when the game starts again. Settings a device takes when it starts take effect when the dialog closes, as they do when the overlay closes.
- It is a C++ object beside `GSettingsOverlay`, sharing its table of settings, with no script class and no data a layout sees.

**Found on the way.** The tab showed Wide view (Hor+) off when it was on. This was a fault in Core's `UStruct::Link`, which goes back to the original. A class with native bools relinks them when it registers. That relink gave each bool after the first the next bit of a shared word, and kept the mask after it put each offset back. So a C++ `BITFIELD` with a word of its own got mask 2, 4 and so on, and read a bit its C++ code never wrote. `HorPlusFOV` and `UseGamepad`, which C++ sets on, read as off: the ini, the overlay and the tab couldn't change them. A bool keeps the first bit now, unless it shares the previous bool's word. `UseGamepad=False` in an ini now turns the gamepad off; it was ignored before.

**Tests.** The gates don't open the dialog, and run as before. The PR adds an `-openoptions=TAB` switch, which opens the options dialog on a tab once the level has run a second, and `tools/screenshot_test --settings` takes the Advanced tab over M01_SiskoL1A's first camera as well as the overlay's pages, against `harness/shots-settings/`, which our build records and the owner reviews by eye.

## 13. Decision log

Decided in the planning session on 2026-11-28. The numbers follow that session's questions.

| # | Decision |
|---|---|
| M1 | This repo diverges from the matching build. The byte-accurate decompilation is kept in its own repository |
| M2 | Faithful-plus. Visual upgrades are opt-in only; engine replacement is out of scope |
| M3 | Windows x86-64 and Linux x86-64 are first-class. 32-bit Windows is transitional |
| M4 | VulkanDrv first, behind the existing `URenderDevice` interface. Changes to Render.dll's pipeline are a later, separate decision |
| M5 | Source-only distribution. Permissive dependency licenses only; no GPL/LGPL and no code without a clear license |
| M6 | This plan replaces the decompilation plan |
| M7 | All matching scaffolding is removed, in a cleanup phase of its own |
| M8 | CMake (presets, Ninja generator) |
| M9 | MSVC 2022+, GCC 13+ and Clang 17+. C++20. Epic's UE1 idioms are kept, and there is no wholesale move to the STL |
| M10 | One statically linked executable, with a generated registration table in place of lookups by export name |
| M11 | SDL3 platform layer. An SDL client replaces WinDrv, a portable `main` replaces the launcher, and Window.dll is dropped |
| M12 | Retail `.u` packages and maps load unchanged. No UnrealEd or UCC. Old saves are nice to have |
| M13 | VulkanDrv only, plus NullDrv. D3D7, OpenGL and Soft are deleted after VulkanDrv passes. Headless runs use lavapipe |
| M14 | All assembly becomes portable C++. CPU dispatch is removed. SIMD comes later, where profiling shows a need |
| M15 | Miles: an `AIL_*` shim over miniaudio. S3TC: removed (`stb_dxt` or upload uncompressed) |
| M16 | `guard`/`unguard` become no-ops. A platform crash handler (minidump or backtrace) does the reporting |
| M17 | 8-bit `TCHAR`. Game text is Windows-1252, converted to UTF-8 at OS boundaries |
| M18 | The gates: smoke test, screenshot comparison and replay tests |
| M19 | Batches with one PR each, and owner review on every PR. CI builds without game files; the gates run locally |
| M20 | Seven phases: harness, cleanup, modern toolchain (x86), portability (x86), Windows x64, Linux x64, features |
| M21 | msvc-wine for local Windows builds |
| M22 | 64-bit script bytecode stores 32-bit object indices |
| M23 | Vulkan 1.3, volk and VMA, and GLSL compiled to SPIR-V at build time |
| M24 | The 1.0 feature set in §5 |
| M25 | Superseded by M28–M32: the install model is the ISO drop-in |
| M26 | Superseded by M30: there is no CD check |
| M27 | IpDrv is dropped. DemoRecDriver is kept |
| M28 | The executable installs the data from an ISO in its folder (or from `-install=`), with built-in ISO and libunshield readers |
| M29 | A `.iso` or a directory is accepted. No other image formats |
| M30 | A per-file SHA-1 manifest for disc v1.0 is committed and enforced. ISO hashes are a fast path only. The CD check and `GCdPath` are removed |
| M31 | Only data is extracted. The ISO is never deleted |
| M32 | The portable layout: ini, saves and logs stay in the install folder. `-userdir=` overrides it |
| M33 | Our own Cinepak decoder for the intro, through SDL, Vulkan and miniaudio |
| M34 | New options live in the ini and on the command line, plus existing native hooks, for 1.0. A settings UI comes after 1.0 |
| M35 | The modern test install is made by our own ISO installer. The Wine retail copy stays as the reference |
| M36 | Hard Rules revised, in the old numbering: 1, 2 and 3 are kept (3 now covers vendored licenses), 5 is rewritten (no CD check, verified retail media), 6 is generalized to every toolchain and SDK, and 4 (progress publishing) is dropped. AGENTS.md renumbers them 1–5 |
| M37 | Test references come from the phase 1 build and are cached locally, never committed |
| M38 | Replays compare within tolerances from phase 3, with a first-divergence report |
| M39 | Small libraries are vendored in `vendor/`. SDL3 and Vulkan-Headers come through pinned `FetchContent`; glslang from the system or SDK. No package managers |
| M40 | miniaudio does all audio, through its own output backends |
| M41 | Files are written in the disc's case, and Linux lookups are case-insensitive |
| M42 | `cmake --install` produces `DS9TheFallen/System/DS9[.exe]` and a README |
| M43 | This PR replaces PLAN.md, rewrites AGENTS.md and updates README.md |
| M44 | (2026-11-29) `/Zp4` and `/vd0` are not match-only. `/vd0` goes with VC6 in phase 3; `/Zp4` stays for 32-bit builds, and phase 5's 64-bit layouts replace it |
| M45 | (2026-11-29) Phase 3's MSVC builds D3DDrv and the launcher against the Windows SDK's own DirectDraw and Direct3D 7 headers, and assembles Fire's routines with its own `ml.exe`. The DirectX 7 SDK setup and JWasm go with VC6 in phase 3, not phase 4 |
| M46 | (2026-11-29) "No new compiler warnings" is a committed baseline per build (`config/warnings/`), checked by `tools/check` on a build from scratch. Warnings come off it as they are fixed; nothing new goes on |
| M47 | (2026-11-29) CI builds with `DEFIANT_GAME_FILES=OFF`: no resources from the game files, and a stand-in for S3TC that stops the game if called. Miles's import library for `mss32.dll` comes from our own objects, so it needs no game files |
| M48 | (2026-11-29) The registration table of M10 is filled by `IMPLEMENT_CLASS` and `IMPLEMENT_FUNCTION` at start-up, not written by a generator. Those macros already name every native, including the ones the generated headers list, so none can be left out |
| M49 | (2026-11-29) Maps keep the brush builders their brushes were made with, and their base class `BrushBuilder` is native to Editor.dll. A small Editor module (`src/Editor/`) declares it from the package, through `tools/gen_classes`, and keeps what its natives are given. It also declares the native class `TransBuffer`, which Editor.u refers to and so must exist for the package to load. The rest of UnrealEd stays out of scope (M12) |
| M50 | (2026-11-29) The 32-bit builds use x87 floating point (`/arch:IA32`) through phase 4; SSE2 comes with x64 in phase 5. Measured on the phase 3 build against the phase 1 references: SSE2 passed 15 of 75 replays and 72 of 74 screenshot maps, x87 30 of 75 and all 74, and x87 replays stayed matched more than twice as long. This replaces M38's "x87 gives way to SSE2" for phases 3 and 4 |
| M51 | (2026-11-30) The replay references are re-recorded with phase 3's final build, and later phases compare against those within tolerances. Against the phase 1 references even the x87 build diverges in 44 of 75 sessions: a drift within tolerance tips a discrete choice (an animation, an AI state, an effect spawned or not), the earliest at frame 85. Every session ran to its end, and every first divergence was reviewed before re-recording. The phase 1 references are kept in `~/.cache/defiant/harness/replays-phase1/`. The screenshot references stay phase 1's: all 74 maps pass against them |
| M52 | (2026-12-02) The matching repository now has all of Editor.dll decompiled. M49's BrushBuilder natives follow it, except `EndBrush`, which needs the editor engine and so still makes nothing. The rest of the editor stays out of scope (M12) |
| M53 | (2026-12-03) The SDL3 client keeps WinDrv's package and class names, since the retail inis and UMenu.u refer to them and stay unchanged (M12). SDL3 (zlib license) comes as M39 says, its tarball checked by its SHA-256. Without the first-run wizard, a first run that finds the ini's software device picks Direct3D, as the wizard would have offered; the software device's full screen is SDL's desktop full screen with the frame scaled to it, not a display mode change |
| M54 | (2026-12-03) VulkanDrv copies the D3D7 device's output, not its intent, so that the phase 1 screenshot references (D3D7 on wined3d) still judge it: the D3D7 projection and half-pixel offset, D3D7's texture sizes (256 at most, 4 at least, aspect 2 at most) and mipmap counts, its blending and its quirks (the `PF_Invisible` override, black fog for blended polygons). Its distance fog is wined3d's for pre-transformed vertices, by the vertex's depth rather than its distance, which leaves it nearly invisible as it was on the references; proper fog is a phase 7 candidate. The tests run it on lavapipe. Screenshots taken outside the harness keep D3D7's gamma |
| M55 | (2026-12-03) With D3DDrv, OpenGLDrv and SoftDrv deleted, the launcher puts VulkanDrv in the ini wherever it names a device the build doesn't have, at every start, in place of M53's first-run choice of Direct3D. Without Vulkan 1.3 the game stops with an error that says so; there is no software fallback. Temporary viewports, which only the editor opens, get NullDrv |
| M56 | (2026-12-03) The installer (M28–M31, M41, M42) runs in the launcher before `appInit`, which needs `Default.ini`. The launcher starts the engine's allocator first. The manifest, `config/disc-v1.0.sha1`, replaces `config/disc_data.sha1` and is built into the executable. `System/Installed.sha1`, written last, marks a finished install. libunshield comes with zlib's inflate and without its RSA MD5, for which ours stands in. Disc v1.0's cabinets have the US text of `int/Classes.int` and `help/Help.htm` in their EU form; the manifest has the disc's |
| M57 | (2026-12-03) Native classes and script share natural layouts on both architectures: `/Zp4` and the generated headers' `#pragma pack(4)` go (replacing M44's plan for the 32-bit builds). `UProperty::Link` places each property at its C++ alignment, and `UStruct::Link` rounds a struct up to its largest member's. Script's `int` placeholders for C++ data are script slots, which the C++ code registers with their size and alignment (`IMPLEMENT_SCRIPT_SLOT`) and `tools/gen_classes` declares with the type `module.toml`'s `[slots]` gives. `UClass::Link` stops the game when a native class's size, or an offset `gen_classes` wrote, differs from script's. That check found build 338's byte-aligned `FColor`, which put `ZoneInfo.FogColor` a byte before script's (only replication reads it from C++); `FColor` is 4-byte aligned now. The layouts are in memory only, so packages and saves are untouched |
| M58 | (2026-12-03) Bytecode keeps its 32-bit layout (M22): where it held an object pointer it holds the object's index in `GObjObjects` (`INDEX_NONE` for none), on both architectures, so code offsets and jump targets don't move. `SerializeExpr` writes the index on load, and every reader goes through `PeekScriptObject`. The native registration list no longer hides its strings and links in `Name` and `_LinkerIndex`, which are 4 bytes; it uses the pointer-sized `Outer`, `_Linker` and `HashNext` |
| M59 | (2026-12-03) `FMallocWindows` finds a block's pool through a hash table of 16MB regions, each with a table of its 256 chunks of 64KB, in place of the two-level table indexed by address bits that assumed a 32-bit address space. Blocks are aligned to twice a pointer's size, which the free list's links need on x64; the smallest pools grow to match, so the 32-bit build's heap addresses change too (only `UnLight`'s flicker seed read one, and the 32-bit replays still pass) |
| M60 | (2026-12-03) The x64 build, which has SSE2 and no x87, has its own replay references, recorded with phase 5's final build from the same input as phase 3's (`harness/replays-x64/`), and keeps the phase 1 screenshot references but for two cameras. Against phase 3's x87 references it passes 21 of 75 replays and 72 of 74 screenshot maps, as M50 measured for SSE2; the earliest divergences come at frame 1 (where O'Brien settles on the floor, 2 units apart). A 32-bit build with `/arch:SSE2` gives byte-identical state logs in all 75 sessions and the same two screenshot differences, so x64 adds no divergence of its own. The two cameras, GCM11end_WraithObk's 03 (what shows through an opening at the foot of the pedestal) and M07_KiraL2's 04 (a character's pose), have an x64 picture each in `harness/shots-x64/`. The 32-bit build keeps phase 3's replay references until phase 7 drops it |
| M61 | (2026-12-03) The Linux builds keep what the code assumes of MSVC. GCC and Clang compile with `-fno-strict-aliasing`, `-fwrapv`, `-fno-delete-null-pointer-checks` (the code tests `this`), `-ffp-contract=off` (no fused multiply-adds, which round differently), `-fsigned-char` and, where the compiler has it, `-fno-lifetime-dse` (`UArrayProperty::DestroyValue` calls a destructor whose stores the C++ destructor that follows relies on); the C++ runtime is linked in statically. Layouts agree with MSVC's, as `UClass::Link` checks (M57): a derived class's first member starts after all of its base (`GCC_BASE`, where the Itanium ABI would reuse the base's tail padding), and a run of bitfields after another kind of member starts a new word (`GCC_PACK`); `tools/gen_classes` writes both. Variables declared in a `for` statement are scoped to it on every compiler (MSVC's `forScope` pragma goes). Objects passed to `printf`-style functions are passed as their text (`*S`): GCC and Clang pass objects through `...` by reference |
| M62 | (2026-12-03) Where the game depends on what the C runtime does beyond what C promises, Core does it itself, the way Microsoft's runtime does, on every platform. Random numbers come from Core's own generator (`appSRand`, `appRand`, `appFrand`), the linear congruence of Microsoft's C runtime with its 15-bit range: glibc's `rand` has 31 bits, and the harness's replays depend on the seed. `appQsort` is Core's own sort, which leaves elements that compare equal in the order the Windows runtimes leave them (checked against Wine's on 20,000 arrays): `qsort` may order them as it likes, and glibc's keeps them as they came. The game sees the difference: `ULevel::MultiLineCheck` sorts its hits by time and a trace takes the first, so a trace that starts inside a mover returns the mover on Windows, and returned the level on Linux. The Windows builds draw the same numbers and sort the same way as before |
| M63 | (2026-12-03) The gates run the Linux executable (`DS9`, an ELF file, which `tools/make_test_copy --overlay` puts in the test copy and the harness prefers to `DS9.exe`) natively, under Xvfb, with address-space randomization off (`setarch -R`), as Wine's processes have it (M59), and its log read from standard output. It shares the 64-bit references with the Windows x64 build: `harness/replays-x64/` and the two cameras of `harness/shots-x64/`, both SSE2 builds. Both Linux builds pass all 75 replays against those references as they are, so none was re-recorded: math from glibc's libm has not changed a replay, while the C runtime's `rand` and `qsort` did, until Core took them over (M62) |
| M64 | (2026-12-03) GCC and Clang build with `-Wall`, but for four kinds of warning that Epic's code gives by design: `-Wsign-compare`, `-Wreorder`, `-Woverloaded-virtual` and (Clang) `-Wunused-private-field`. Vendored headers are system headers. The rest were fixed, but for the unused locals MSVC's baseline also lists and the original's uninitialized read in `C3DSnuggle` (`Neg`), which stay in `config/warnings/x64-gcc.txt` and `x64-clang.txt`. On Linux, `tools/check` builds `x64-gcc`, `x64-clang`, and MSVC's x64 and x86 under Wine, and `--build` (replacing `--arch`) picks the build the gates run on, `x64-gcc` by default. File names on Linux are matched case-insensitively through a cache of each directory's names, read again when its modification time changes (M41); `appFindPackageFile` no longer takes a name without an extension as a file, which found the executable `DS9` for the package `DS9` |
| M65 | (2026-12-04) Full screen is SDL's desktop full screen, a borderless window over the display, with the frame scaled to it and kept in shape (phase 4). `FullscreenViewportX/Y` at 0 take the desktop's size, and keep following it. The window asks for the display's full pixel density, so on a scaled display the frame has every pixel of the window, and the mouse is given in the frame's pixels. The menus' resolution list (`GetRes`) offers the common 4:3 and wide sizes that fit the desktop, and the desktop's own |
| M66 | (2026-12-04) Widescreen is Hor+ (`HorPlusFOV`, on by default, `[WinDrv.WindowsClient]`): `FovAngle` stays the horizontal field of view of a 4:3 frame, and a wider frame widens it so that the vertical field of view stays what 4:3 gives (`FSceneNode::ProjectionTan`). It applies to the scene nodes of the viewport's shape (the world, mirrors, warp zones), not to the boxes script draws actors and portals in. At 4:3 and narrower the projection is bit for bit what it was |
| M67 | (2026-12-04) The HUD and the LCARS menus are laid out by the canvas's size, so they already scale with the resolution; no scale of our own is needed. The menus assume a 4:3 canvas, though, and run off a wide one. With `MenusAt4By3` (on by default), while the menu shows, the HUD's canvas is the 4:3 part in the middle of the frame (`CanvasMenuArea`); M74 gives the console the whole frame back. The rest of what the HUD draws (the letterbox, the communications panel) keeps the whole frame. `UCanvas` gains no members, since its layout is script's |
| M68 | (2026-12-04) The frame-rate audit played the explore session on TrainingRoom, M03_WorfL1, M04_SiskoL1, CM_Defiant and DS9_Ops, and timed the end cinematic (DS9_Promenade), at 30 ticks a second and at 60 to 240. One thing breaks: `ULevel::Tick` ticks the actors by no less than 1/200 of a second while the level's clock counts real time, so above 200 ticks a second the world runs fast, 1.2 times at 240 (the end cinematic took 55.5 s instead of 66.6 s; it takes 66.6 s at 30, 60 and 120). Below that, jumps peak alike, openings and cinematics take the same time, and paths agree until a collision settles differently with the smaller step, as runs with different steps do. The main loop never ticks the world more than `MAX_WORLD_TICK_RATE` (200) times a second. `MaxFrameRate` (`[WinDrv.WindowsClient]`, 0 by default: no limit but that one) caps a single-player game lower; `appSleep` waits to the microsecond. VulkanDrv's `UseVSync` was on by default, as the D3D device's flips waited for the refresh (M75 turns it off); test runs turn it off |
| M69 | (2026-12-04) VulkanDrv's `MultiSamples` draws each pixel's samples into an image of its own, kept from frame to frame as the color is, and resolved into the frame at its end; `Anisotropy` filters the filtered textures, not `PF_NoSmooth`'s. Both default to 1, the original's look, and go as far as the device does. The device also enables `shaderDemoteToHelperInvocation`, which the shaders' `discard` needs |
| M70 | (2026-12-04) Gamepads go through SDL's gamepad API (`UseGamepad`, on by default, since the retail ini has `UseJoystick=False`). A gamepad's buttons and triggers are `Joy1`–`Joy16` in an order that suits the retail bindings, its sticks `JoyX`/`JoyY` and `JoyU`/`JoyV`, its triggers `JoyZ`/`JoyR` and its pad the hat; its axes always have the dead zone. Joysticks are taken up and let go as they are plugged in and out. Other joysticks work as before, with `UseJoystick`. `RawMouse` (on by default) keeps SDL's unaccelerated relative motion; the harness turns gamepads off |
| M71 | (2026-12-04) The 32-bit Windows build is dropped: its presets, warning baseline, CI job and MSVC download, `/arch:IA32` and the x87 precision switch (`appEnableFastMath`). CMake and `UnVcWin32.h` refuse a 32-bit build. The harness still runs 32-bit executables, since the retail one is |
| M72 | (2026-12-04) Binary builds are published, which replaces M5's source-only distribution. CI packages the Windows x64 (MSVC) and Linux x64 (GCC) builds on every run: the `DS9TheFallen` folder `cmake --install` lays out (the executable, the player's README and the third-party licenses) as a zip and a tarball, and the debug symbols (the PDB and map; the Linux executable's debug information, which the stripped executable links to) apart. A pushed tag that starts with `v` publishes them as that tag's GitHub release. The Windows executable links the C runtime statically, so it needs no Visual C++ redistributable; the modules are one executable (M10), so nothing shared the runtime DLL. The Linux executable is built on Ubuntu 24.04, whose glibc is the oldest it runs on. The packages hold nothing from the game: the player still installs the data from their own disc (M28–M33) |
| M73 | (2026-12-05) CI builds with the newest compiler releases on the newest runner images; M9's floors stay as they are, and CI no longer builds with the oldest compilers they allow. Windows runs on `windows-2025`, which has Visual Studio 2026 18.12, with its default toolset, MSVC 14.52, pinned. `config/toolchain/msvc.toml` installs the same toolset for local builds under Wine, with Windows SDK 10.0.26100, the one SDK the image has (10.0.28000 is newer, but the runners lack it). Linux runs on `ubuntu-26.04`. Clang 23 comes from LLVM's own apt repository, whose key CI checks by its fingerprint, since Ubuntu's newest Clang is 22. GCC 16.2 builds in GCC's official image (`gcc:16.2.0-trixie`, Debian 13), since Ubuntu 26.04 has only a snapshot of GCC 16. The published Linux executable still needs no glibc newer than 2.38, so Ubuntu 24.04 stays the oldest Linux it runs on (M72); the GCC job's log names the newest version it needs |
| M74 | (2026-12-05) The options dialog is UWindow's (UMenu's `DS9_OptionsWindow`), laid out in pixels for 640x480, so unlike the HUD and the LCARS menus it kept its size at any resolution. UWindow scales by its root window's `GUIScale`, which places and sizes all it draws but text, for which UT loaded larger fonts the game doesn't have; the game never sets it. `OptionsScale` (`[WinDrv.WindowsClient]`, 0 by default: the largest whole scale at which 640x480 fits the frame, 1 the original's size) gives the console's root window that scale before the console draws, and the text UWindow's windows draw and measure (`DrawTextClipped`, `TextSize`) is scaled by their root's `GUIScale` (`CanvasWindowScale`). M67's canvas is given back at the frame's width from before the HUD drew, since the HUD narrows the frame (`SetRenderFrame`) until the console's `PostRender` restores it: UWindow drew in the left 4:3 part of a wide frame. The mouse's position, which only UWindow reads, is the frame's again, not moved by the menus' part |
| M75 | (2026-12-05) VulkanDrv's settings are in `DS9.ini` for the player to find: at startup the launcher adds `[VulkanDrv.VulkanRenderDevice]` with `UseVSync=False`, `MultiSamples=1` and `Anisotropy=1`, and M74's `OptionsScale=0` to `[WinDrv.WindowsClient]`, each only where the ini doesn't have it already, so a player's own value stays. VSync is off by default, unlike M68's default; `MaxFrameRate` and the game's limit of 200 ticks a second still cap the frame rate |
| M76 | (2026-12-05) CI runs start only for a pushed tag that starts with `v` (the release, M72) and by hand (`workflow_dispatch`, on any branch or tag); pull requests and branch pushes no longer start them. Every target is already built, with its warnings checked, by `tools/check` before a PR (M19), so a run per PR repeated it. Runs on one ref share a concurrency group: a newer run cancels the one in progress and replaces one still waiting, except on tags, whose release runs always finish |
| M77 | (2026-12-05) Windows gets a second render device, D3D12Drv: Direct3D 12 at feature level 11.0, through a flip-model swapchain on SDL's window, with d3d12.dll and dxgi.dll loaded when it starts, so the game still runs on Vulkan without them. It draws what VulkanDrv draws (M54): the API-independent part of VulkanDrv, the D3D7 render states, batching, texture conversion and the stats, moved into HardwareDrv's `UHardwareRenderDevice`, which both devices derive from; it is no class of script's, so VulkanDrv's class and ini section stay as they were. D3D12 has no dynamic depth states, so a pipeline state is kept for each blending, depth test, depth write and depth bias; alpha blends with the alpha's factors where D3D7's named the color's, which gives the same result. Its shaders are HLSL, compiled by the SDK's fxc (under Wine on a Linux host, with the SDK's `d3dcompiler_47.dll`, since Wine's garbles fxc's headers). The options menu's video page reads the device's `ClassCaption`, which no `.int` gives either device, so the devices give it in code (`FBuiltinLocalization`, used when the `.int` files lack the key); its Change button restarts the game with `-changevideo`, for which the retail launcher showed its device wizard and ours asks which device to use. D3D12Drv is the Windows build's default device, VulkanDrv Linux's: the launcher's ini fix-up (M55) puts the platform's default wherever the ini names a device the build doesn't have (so an ini from Windows that names D3D12Drv gets VulkanDrv on Linux), and adds `[D3D12Drv.D3D12RenderDevice]` with M75's settings. An ini that already names VulkanDrv keeps it. When the ini's devices don't start, the viewport tries the others the game has, so a Windows machine without Direct3D 12 plays on Vulkan, and one without Vulkan 1.3 on Direct3D 12. The gates still run Vulkan, which the harness names; D3D12Drv passes the screenshot test on Wine's vkd3d over lavapipe (`DEFIANT_RENDER_DEVICE=D3D12Drv.D3D12RenderDevice`) |
| M78 | (2026-12-05) The first opt-in visual upgrade (M2) is ray-traced shadows, added to the original lighting, which stays (§12). `RayTracedShadows` (False by default, `UHardwareRenderDevice`, added to the ini by the launcher as M75's settings are) gives actors and movers shadows, shadows dynamic and moving lights, and shadows meshes per pixel. Shadows are subtracted: the shader computes the 4 strongest lights' contributions with `UnLight.cpp`'s falloff and shape effects, traces one hard shadow ray each, and takes off what is blocked, clamped at 0. Rays from static lights to BSP test only actors and movers, since the baked shadow bits cover the world; masked surfaces are alpha-tested. Optional `URenderDevice` hooks give the device the level, the meshes in world space and the lights; with the setting on, Render skips the meshes' `LineCheck` light visibility and the blob shadows. VulkanDrv alone traces, with inline hardware ray queries and no fallback; D3D12Drv and devices without them log it and draw as before. `tools/screenshot_test --rt` compares against `harness/shots-rt/`, recorded by our build on lavapipe and reviewed by eye; the gates with the setting off are unchanged. Development and the gates run on a machine without a ray-tracing GPU; the owner plays each PR's build by hand on one that has it (an RTX 3080 Ti), where the frame rate is measured. Ambient occlusion, soft shadows, the animated effects and DXR are later decisions |
| M79 | (2026-12-06) The second opt-in visual upgrade: ambient occlusion (`RayTracedAO`) and soft shadows (`RayTracedSoftShadows`), both False by default and both needing `RayTracedShadows`, in VulkanDrv's ray tracing. Soft shadows make each light a sphere of 24 units, cut off where the Bsp is nearer, with 4 rays a light a pixel; ambient occlusion traces 8 cosine-spread rays up to 96 units, past everything but a mesh's own triangles, and scales the light by `1 - occlusion`. No denoiser and no past frames: a fixed per-pixel pattern, shared across each 2×2 block. `tools/screenshot_test --rt-full` checks them against `harness/shots-rt-full/`, reviewed by eye |
| M80 | (2026-12-06) The third opt-in visual upgrade: bounce light (`RayTracedBounce`, a strength, 0 for off, needing `RayTracedShadows`, and 2 by default, so that it comes with them). Once a level, each zone's average reflected light is worked out on the CPU from its Bsp surfaces, the lights that don't move (with the Bsp's shadows), its ambient light and its textures' average colors. The shader gives back the least of the strength times that and what the shadows took from a pixel of the original's light, before ambient occlusion. `tools/screenshot_test --rt-full` runs it at 2 with M79's settings, and `--rt` turns it off |
| M81 | (2026-12-07) The ray-traced shadows (M78) take off the animated light effects' share too: the shader has `UnLight.cpp`'s Searchlight, Rotor, SlowWave, FastWave, Shock, Disco and Interference, at a phase Render gives each light from the level's time, and WateryShimmer at its average, as TorchWaver and FireWaver were. No test camera changes, so no reference is recorded again |
| M82 | (2026-12-07) An opt-in visual upgrade without ray tracing: `UnclampedLightMaps` (False by default) lifts `UnLight.cpp`'s ceiling to twice the original's. Palettes and `Merge`'s sums stop at 255 rather than 127, meshes' colors at 2 rather than 1; the device uploads light maps at half and doubles them in the shader, carries a mesh's light past full in a new vertex color, and rolls what is past full smoothly towards white from what the original drew, so light under the ceiling looks as it did. A light map in a pass of its own still stops at full. `tools/screenshot_test --unclamped` checks it against `harness/shots-unclamped/`, reviewed by eye |
| M83 | (2026-12-07) A performance overlay and more diagnostic logging, for reports of how the game runs. `Metrics` (`[WinDrv.WindowsClient]`: `Off` by default, `Normal` or `High`) and the `METRICS` command, which every player has (unlike `STAT`, which needs cheats): `METRICS` alone steps through the levels, `METRICS OFF`, `NORMAL`, `HIGH` or `ON` sets one, and the choice is saved; the launcher binds F12 to it when the player's `User.ini` leaves F12 free. `Normal` shows the average frame rate in the top right corner; `High` adds the 1% low, frame times, the game's tick and the scene's draw time, what Render drew (nodes, polygons, zones, meshes, sprites, dynamic lights, actors), the device's stats, the frame's size and memory. The figures are each half second's, from the time between frames shown (Engine's `GFrameMetrics`). The harness never draws it. Whatever the setting, the log gets each map's load time and, when it is left, a summary of its frames (rate, median, 1% low, the slowest), with the first hitches (frames of 250 ms or more, four times the recent average) and the time into the map they came. Start-up logs the build (`git describe`, platform, compiler), the processor, the system's memory beside the 2 GB the game is told, the true Windows version (and Wine's), the displays, the client's settings, each Vulkan device or Direct3D 12 adapter tried and why one can't be used, the chosen one's driver and memory, the swapchain's present mode, the audio device and backend, each viewport size the game sets, SDL's own errors, and a run that didn't exit cleanly before |
| M84 | (2026-12-08) Room reverb comes back as it was with an EAX card: the Miles shim lists a second 3D provider, "Defiant Positional Audio with Reverb", with room types, so the audio options page's provider list and Use Reverb box work. The first provider stays the default, so the game sounds as before until the player picks the second. The reverb is our own (early reflections, and a feedback delay network of 8 lines), set from a table of the 26 environments typed from Creative's own documentation (never from another project's copy, such as OpenAL Soft's), which the owner accepted under Hard Rule 3: decay time, damping and volume from the EAX 1.0 guide's table, the rest from the EAX 4.0 header's Generic defaults, with our own room sizes, since no EAX 2.0 document lists them. 3D samples feed it at their zone's `ZoneRoomFactor`; quick sounds and music don't. Obstruction muffles and lowers the direct sound on the reverb provider, as EAX's did. |
| M85 | (2026-12-08) The settings UI (M34) is a native overlay, drawn over everything as METRICS is (M83). The `SETTINGS` command opens it, and the launcher binds F7 and the gamepad's Back (`Joy7`) to it where `User.ini` leaves them free. It pauses the game while open, and shows pages of the ini-only settings with a line on each, in our own English text. A change is saved at once and applies at once, when the device restarts in place as the overlay closes, or when the game restarts, as each line says. No script class or layout changes. |
| M86 | (2026-12-08) `SHOT` (and the retail `SShot` on F9) writes PNG files, with `stb_image_write`, to `Screenshots/` in the install or `-userdir=` folder, numbered without the old limit of 256, without our overlays, and says where on screen. The launcher binds PrintScrn to `SShot` where it is free. `DumpScreen` picks the format from the extension, so the harness and movie frames stay BMP. A deliberate change from the original's `System/Shot*.bmp`. |
| M87 | (2026-12-08) `SmoothMaskedEdges` (True by default, both devices) turns on alpha-to-coverage for alpha-tested draws that don't blend, when `MultiSamples` is above 1. The shader writes alpha sharpened round the original's threshold of 127 rather than discarding, so masked shapes stay the same and only their edges smooth. With one sample, nothing changes. |
| M88 | (2026-12-08) Both devices keep their pipelines on disk (`System/VulkanDrv.cache`, a `VkPipelineCache`; `System/D3D12Drv.cache`, an `ID3D12PipelineLibrary`) with the pipeline keys the game has used, and make those pipelines when the device starts, before the first frame. A file whose header or driver doesn't match is set aside. There is no setting; deleting the file resets it. |
| M89 | (2026-12-16) The installer treats the intro movie, `movies/intro.avi`, as optional, since the launcher already plays it only when it is there: a disc without it, or with another file by its name, installs everything else, and the log says so. A manifest file that isn't at its path in the cabinets is taken from the one cabinet file with its name, if there is exactly one; its hash still decides. A failed install names every missing file and logs the cabinets' contents, so a report shows how a pressing differs. Players' discs without the movie at `movies/intro.avi` couldn't install at all (issue #26) |
| M90 | (2026-12-16) The installer knows the US pressing of disc v1.0 as well as the European one, with a manifest of its own, `config/disc-v1.0-us.sha1`; both are built in. The two are one build and differ in `int/Classes.int` and `help/Help.htm` only, and the US disc has no intro movie (M89). The install keeps the pressings whose files are all on the disc and narrows them by each file's hash as it writes it, optional files last; the mark names the one left. The US manifest comes from the Redump dump "Star Trek - Deep Space Nine - The Fallen (USA)", which matches an independent ISO of the same disc, a player's own disc, and the installed game the decompilation matched. Players' US discs stopped at `int/Classes.int` (issue #26) |
| M91 | (2026-12-18) `Monitor` in `[WinDrv.WindowsClient]` picks the display the game opens on: 0 (the default) the desktop's primary, as the original's screen was; 1 on, the displays in SDL's order, which the log lists as Display 1 on and the settings overlay's Display page lists by name, size and place. The intro movie's window and the viewport's both open in the middle of that display, and full screen fills it, the first time the window goes full screen and when the setting changes; after that, Alt-Enter goes full screen where the window is. The overlay applies it at once. On Wayland, where a toplevel window can't place itself, SDL takes the position as the display to fill full screen, and a window goes where the compositor puts it. Before, on a desktop of several displays under Wayland, the movie played where the compositor chose (the focused display) and the game went full screen on the primary |
| M92 | (2026-12-17) Ray tracing leaves out the rays that can't change a pixel, and the picture stays as it was: the Bsp's ray for a light with shadow bits is traced only once a mover or a mesh is found in a light's way; HardwareDrv marks, each frame, the lights of each light map that no mover or mesh can stand in the way of (boxes round the surface, the movers and meshes, and their shadows from the light), and VulkanDrv traces nothing to them; nothing is traced from black, or with shared rays from a black 2×2 block. On lavapipe a frame with hard shadows takes 39 ms where it took 245, and with everything on 771 where it took 1064. `RTDEBUG RAYS` shows the rays a pixel traces. The owner's graphics engineer reckoned the ray tracing could be a quarter more efficient with the same picture; most rays found nothing, and a pixel no mover or mesh shadows, which is most of them, needs none of its shadow rays. |
| M93 | (2026-12-17) `DS9 -benchmark` measures the game on the machine it runs on: a test-harness run that goes through eight maps (or `BENCHMAPS=`), pauses the game at four cameras on each, and at each times 120 frames in every ray tracing mode, on VulkanDrv whatever the ini's device (`BENCHDEVICE=` names another) and without waiting for the display, with the frame's time on the GPU from VulkanDrv's timestamp queries. The device's `RTMODE` command switches the modes while the game runs, saving nothing; its `EVERYRAY` traces the rays M92 leaves out, so one build measures what M92 saves, and the benchmark compares the two pictures pixel for pixel. The results are `Benchmark:` lines in `System/Benchmark.log`. The owner asked for a way to capture performance on the machine with the GPU and send back logs: lavapipe's times aren't a GPU's, and the development machine's GPU traces no rays. |
| M94 | (2026-12-17, 2026-12-18) After the owner's benchmarks on the RTX 3080 Ti, three in all. The first: M92 takes 23% off a frame with everything on, 26% off its GPU time, but 7% off hard shadows. The second, with switches for three guesses at why: hard shadows' rays cost the GPU almost nothing (3.02 ms without them, 3.07 with) and the acceleration structures' builds 0.02 ms; what costs is the shader that traces, at every pixel of a light map with shadows whatever it traces, and the CPU's millisecond, which the GPU waited out. So, keeping the picture: VulkanDrv records a frame's draws in a list and issues them at its end, when it knows which light maps have nothing to trace, and draws those with the shader that doesn't; it records a frame while the GPU draws the one before, from a second set of commands and memory; unchanged acceleration structures aren't built again, and the top level is built to be traced fast (3% of the GPU's time with everything on). `RTOPT` (`ALLTRACED`, `ONEFRAME`, `REBUILD`) puts each back and `RTMODE`'s `NORAYS` and `NOLIGHTS` take the rays and the lights out, for the benchmark's modes, which compare each with ray tracing as it was. The third log, of that build: against ray tracing as it was, a frame takes 60% less with hard shadows, 55% with soft, 33% with ambient occlusion and 34% with everything on, at least 27% on every map, and the GPU 51%, 48%, 25% and 27% less over the cameras, though not a quarter on every map; every picture compared is the same. Three guesses were wrong and are gone: where the shader's data lives (VMA had it in the card's memory already), which ray goes first (no difference on the GPU, slower on lavapipe), and one ray query in the shader that traces in place of one for every place that does (7% slower at hard shadows). What the shader that traces costs a pixel before its first light is still most of a hard-shadow frame, and is what is left. One picture changes on purpose: light a multisampled pixel is given from past a triangle's edge is never less than none, which with `UnclampedLightMaps` came out as bright specks at meshes' edges (an M82 fault the benchmark's comparison of ambient occlusion found). Lavapipe and M92's ray counts had said hard shadows would gain most; a GPU's cost isn't the count of its rays. |
| M95 | (2026-12-19) The overlay's settings (M85) are on a tab of the retail options dialog as well, **Advanced**, after its five, added and run from native code: Engine finds `DS9_OptionsClientWindow` among the console's UWindow windows each tick, and adds the page and its controls by calling UWindow's own script functions (`AddPage`, `CreateControl`) through `ProcessEvent`. Settings with two values are checkboxes, others lists, under the overlay's Display, Graphics and Controls headings, with its English text; the render device and room reverb, which the dialog already has, are left out. The tab reads its controls each tick the dialog is open and saves what changed, and a setting a device takes when it starts takes effect when the dialog closes. Lines that can't be changed are greyed (drawn dimmed by the canvas, since the DS9 look draws all text white), with the reason in their help. No script class, package or layout changes (M12). `-openoptions=TAB` opens the dialog on a tab, for `tools/screenshot_test --settings`. Core's relink of native bools gave each bool after a class's first the wrong bit, so `HorPlusFOV` and `UseGamepad` read as off; it gives each its own first bit now. The owner asked for the overlay's settings in the options dialog. |
| M96 | (2026-12-19) The Video page's color depth is 32-bit by default, where the retail ini says 16. The renderers draw in 32-bit color whatever it says, so the setting only changes what the page shows. The launcher moves an ini still at 16 (`WindowedColorBits`, `FullscreenColorBits`) to 32 once, and notes that in `[FirstRun]` as `DefiantDefaults=1`, so a depth the player picks after that stays. The owner asked for it. |
