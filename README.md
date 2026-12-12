# Peanuts Native for Linux (aarch64)

A Linux port of [Peanuts Native](https://github.com/igawa6/peanuts-native) for arm64 handhelds — made for the **AYN Thor on ArmadaOS** —
packaged as one AppImage. It turns Switch games you own into native apps: the game's ARM64 code runs directly on the CPU, its graphics are
replayed on Vulkan (Mesa Turnip), and its shaders are translated ahead of time. No emulator.

Bring your own `prod.keys`, firmware (optional) and game dumps. Nothing from Nintendo is included or downloaded.

## Using it

1. Copy `PeanutsNative-1.2.5-aarch64.AppImage` to the Thor (e.g. `/var/home/armada/AppImages/`), make it executable
   (`chmod +x`, or Properties → Permissions in Dolphin) and start it. To start it from Game Mode, add it to Steam as a non-Steam game
   (or add the games themselves: see *Steam shortcuts* below).
2. The first start copies the build tools into `~/.local/share/peanuts-native/engine` (once per release, about 650 MB).
3. Setup: pick your `prod.keys` (keys from Eden, Ryujinx, yuzu and EmuDeck folders are found automatically), optionally your firmware
   (folder or `.zip`, for the console's fonts and Miis), and the folder with your `.nsp` / `.xci` / `.nsz` / `.xcz` / `.nup` files.
4. Pick a game → **Build** (5–40 minutes on the Thor) → **Play**.
5. In a game: press **Select + Start** together for the in-game menu (Resume, Bottom screen shown / hidden, Frame rate cap, Frame rate counter, Quit game; D-pad or left stick to move, A to choose, B to close; F1 on a keyboard). The game keeps running behind it and gets no button presses while it is open.
6. Hold **Select + Start** for 1.5 seconds to quit (Settings → *Quit a game* can make it L + R + Select + Start or L3 + R3; Shift+Esc on a keyboard). F11 toggles full screen.

**Direct loading** is optional. In Settings → Your files, enable **Load NSP / XCI directly** before building.
The game reads its data from the original files. Keep the base, update, DLC and keys in place, including for Steam launches.
Compressed inputs and embedded updates that differ from your selection use a full `.nup`. Changing this setting only
affects future builds. Rebuilding does not delete old `.nup` files. Mods that import assets from a `.nup` still need one.

**Experimental compressed loading** requires a separate build. Run the usual arm64 build with
`UPSTREAM_REF=0aa7a8dbda9d9314033239b3be1ef3b5f0c78775 PNL_NCZ_DIRECT=1` in the environment.
This applies [the upstream reader patch](scripts/direct-ncz.patch) to the build copy and enables the importer,
launcher and game runtime together. Enable **Load originals directly** in Settings. Block NSZ and XCZ
support random reads. Solid streams still require a normal import. Keep the original files in place.
The reader has been tested on arm64 Linux with synthetic fixtures and game data. Gameplay is unverified.

To test the patch separately, apply it at the root of that Peanuts Native revision, then run

```sh
cmake -S dm/peanuts/import -B build -DDM_NCZ_DIRECT=ON
cmake --build build --target direct_test ncz_test
ctest --test-dir build -R '^(direct_test|ncz_test)$' --output-on-failure
```

For a solid NSZ, the optional offline tool needs Python 3 and the `zstandard` module.
Run `python3 scripts/reblock_nsz.py source.nsz seekable.nsz` on a filesystem that supports hard links.
Use a separate output directory if the launcher scans the source folder. The tool writes a new NSZ
with independent 1 MiB blocks, without unpacking a full game to disk. Allow room for both files.
The output can be larger. Never discard the source on the strength of a conversion alone. This only
changes compression and does not verify game signatures. It accepts PFS0 NSZ with standard NCZ sections
and one Zstandard frame per solid entry. It does not convert solid XCZ. Run `python3 tests/reblock_nsz.py`
for the synthetic round-trip, damaged input and overwrite checks.

**Steam testing**. Build with `PNL_EXPERIMENTAL=1` for an isolated AppImage. The launcher uses
`peanuts-native-lab` under the XDG config, data and cache directories, including for Steam shortcuts.
Use a separate build folder and leave the game files available for direct reads. Lab saves start empty.
This flag is independent of `PNL_NCZ_DIRECT`. With **Settings → Record performance** enabled,
the bottom display shows the statistics page in place of the companion. While visible, it writes
one `[performance]` line per second to the game's log under the data directory. The frame rate
and average frame time are rolling samples over about one second. The 1% low is derived from
up to 512 frame intervals. GPU load is a percentage. The five values in `limits` are the selected
target (0 for game default), supported rate mask, game frame rate, active runtime limiter
and thermal cap flag. For comparisons, keep the Steam settings, game version and scene constant.
Finish shader builds before recording a run.

**Paired runs on Armada**. Pass `PNL_BENCHMARK_RUNNER` to the AppImage script with the path to
a second instrumented `peanuts-run` compiled from the same checkout with `DM_NCZ_DIRECT=OFF`.
This also enables the experimental data directory. Keep each upstream NUP and its completed
build under `<lab data>/upstream/<title ID>/` with the usual stamp and pack layout. The NUP
may be a symbolic link. The regular lab builds directory holds the direct packs. A matching pair
adds **Performance test** to game details. Both use the same lab saves, so reload the same save
before each run. The launcher checks the update, main build ID, packer, engine and shader path.

Each test writes a `[benchmark]` header and forces stats for that run. A systemd user service
records `[device]` samples with CPU policy and GPU governor, minimum, maximum and current frequency
(CPU in kHz, GPU in Hz), plus fan RPM when exposed. It requires Linux pidfds, systemd and host
Python 3. **Normal** leaves clocks alone. **Max clocks** requires writable sysfs policies, selects
performance governors and raises minimums to the current profile ceilings for this run. It never
installs sudo rules or changes fan control. The service restores its changes at game exit and
watches the launcher for an unexpected exit. Check for clock drift and gaps in the stats log
before comparing the same section of gameplay.

The `[frames]` lines contain new game frame intervals in microseconds. The host excludes gaps
longer than one second and generated frames. `lost` counts intervals overwritten in the ring
before collection. Use `python3 scripts/benchmark_summary.py --start 30 --end 90 <logs...>`
to export one CSV row per run. The time window starts at stats initialization. The first
partial batch is skipped. Only compare matched gameplay windows, and check warnings for
pauses, changed limits or incomplete data. Average FPS uses the recorded intervals and
p99 is the 99th percentile frame time across that window.

**Launcher regression tests**. In a separate build directory, use the normal launcher CMake arguments
with `-DPNL_TEST_LAUNCHER=ON` and run `ctest --test-dir <build> --output-on-failure` after compiling.
This configuration replaces the launcher entry point with headless ImGui and package discovery tests.

**Max clocks:** Settings → *Set up max clocks* installs a tiny root helper once (`/etc/peanuts-native/pn-clocks` and a sudoers rule
for your user only), so every game runs with the CPU on the performance governor at its top frequency and the GPU at its top frequency,
and both go back to normal when the game ends. On by default; per game in Game settings. If no password prompt appears (Game Mode has none),
run `sudo sh ~/.local/share/peanuts-native/install-max-clocks.sh` once in Konsole in Desktop Mode.

**Bottom screen (Eden Duo companions):** games with an Eden Duo companion show it on the Thor's bottom screen, with touch, while the game
plays on the top screen — the same pages as Eden Duo. 24 companions come with the AppImage (Persona 5 Royal, Mario Odyssey, Mario Wonder,
Mario Kart 8 Deluxe, Metroid Dread, Pokémon Legends Z-A, Sword/Shield, Brilliant Diamond/Shining Pearl, Animal Crossing, Fire Emblem Three Houses,
Echoes of Wisdom, Persona 3 Portable, Link's Awakening, Cult of the Lamb and more); the game's page says when one is there. In Game Mode the window goes through ArmadaOS's
`armada-run-bottom` onto the bottom screen and claims it above ArmadaLive (as the Thor builds of Eden Duo do); in Desktop Mode it opens
full screen on the other monitor. Turn it off per game in Game settings, or import another `.dsmod.zip` there — or just put the
`.dsmod.zip` in your games folder (or updates folder) and it imports itself on the next scan. A companion whose reader module is built only
for Android (`android-arm64-v8a`) is converted on import: the module gets a `linux-aarch64` copy that runs on `libpnl_bionic.so`, a small
stand-in for Android's C library (`runtime/src/pnl_bionic.c`). Its log: `…/logs/<title ID>-bottom.log`.

**Steam shortcuts:** a built game's page has **Add to Steam**: Steam gets a shortcut that starts that game directly
(`PeanutsNative….AppImage --launch <title ID>`, with max clocks and the bottom screen), with library, wide and hero artwork made from the
game's icon. Settings → *Add all built games to Steam* does every built game at once. Steam must be closed while shortcuts are added (it rewrites
its list when it exits): do it from Desktop Mode — Peanuts Native offers to close Steam for you — and the games show in Game Mode under
Library → Non-Steam. From a terminal: `PeanutsNative….AppImage --add-to-steam <title ID>`. If you move the AppImage, add the games again.

**Mods:** Game settings → *Mods* → *Add a mod* takes a mod folder or `.zip` in the usual Atmosphère / Eden layout (`romfs`, `exefs`,
`exefs_patches`, also inside `atmosphere/contents/<title ID>/`). Game-file mods (`romfs`) are layered over the game at every start, first one
wins, each with its own on/off switch. Code mods (`exefs` `.ips` or `.pchtxt` patches, replaced modules, `exefs_patches`) are applied when the game is built,
so adding, removing or switching one asks for a build. Cheats inside a mod are kept but not used yet.

**Updates & DLC folder:** Settings → *Updates & DLC folder* points at a separate folder of updates and DLC (any depth); they are matched to the
games in your games folder by title ID, and games found only there are not listed.

**Game version:** with more than one update of a game, Game settings → *Update to build with* picks the one the next
build uses (Automatic: the update the game was last built from, else the newest one Peanuts Native's profile supports). An untested update may not start.

**Graphics:** games start with `DM_VK_GPL=0` (whole pipelines instead of linked pipeline libraries): with Mesa 26.3's Turnip, linked pipelines drew
some games' scenery wrong. `DM_VK_GPL=1` in a game's extra environment turns them back on. Mystery Dungeon DX also starts with `DM_VK_POOL_FB=0` (its menu art and effects were scrambled
with the texture pool reads on), `DM_VK_CS_ASYNC=0` and `DM_VK_GUEST_UNCACHED=1` (its models burst into spikes and its labels garbled now and then: the GPU read the game's memory through the CPU cache); if another game shows scrambled menus or effects, try that line in its extra environment.

**FINAL FANTASY RESONANCE:** built with Unreal's own memory allocator (FMallocBinned3), as on the Switch, instead of the host heap upstream uses
(an iPhone has no room for the 38 GB of address space it reserves; Linux does). The game runs in a Switch-sized address space (`DM_ALIAS_SIZE`, address space only, no
extra RAM). A game built before asks for **Build again**. It also starts with `DM_VK_SB_GW=1` (models no longer burst into huge stretched shapes) and `DM_VK_OCCLUSION=0` (no HUD flicker).

**Pokémon Mystery Dungeon: Rescue Team DX:** starts with `DM_VK_SB_GW=1` (no exploding models) and `DM_VK_WORKER=0` (no static-box effects or replay crash).

**Miis:** Settings › Your Miis makes Miis (from a default or a random face, every part of the console's Mii editor as numbers, with a sketch of the
face). Games that ask for a Mii list them as the console's own (`DM_MII_DB`), as in the Android app.

**amiibo:** a game's settings › amiibo: on by default for a game AmiiboAPI lists. Add amiibo from the list of every amiibo, or import `.bin` dumps (only
the figure's ID and UID are read). While playing, Start + Select › amiibo puts one on Peanuts' stand; a note says when the game looks for one. The data a
game keeps on an amiibo stays with it, per game.

**Mod ports (CTGP Deluxe):** add the CTGP Deluxe download for Mario Kart 8 Deluxe 4.0.1 as it is (Add a mod): Peanuts Native's own port recipe
(`dm/games/<id>/mod_ports/`, its Java `ModPort`, run on a small bundled Java runtime) lays it out for this version with its 16 extra cups, without its
32-bit code. Build the game first, so the port can read the game's own text and pictures.

**Upscaler:** per game, SGSR 1 (the default, as in the Android app), FSR 1 (with its sharpness), bilinear, nearest or the game's own.

**Updates:** when Peanuts Native (igawa6/peanuts-native), the Eden Duo companions or this port change, GitHub Actions builds a new
AppImage on a native arm64 machine (`ci/build.sh`, `.github/workflows/release.yml`, checked every 6 hours) and publishes it as a release. The app
checks for it when it starts (Settings → *Updates*) and asks before it updates: it downloads the new AppImage, checks its SHA-256 and puts it in place of
the running one (the previous one stays as `<name>.old`), so Steam shortcuts keep working. If an upstream change does not fit the port's edits,
the build fails and nothing is published. A new Peanuts Native version (its `peanuts/VERSION`) gives the build engine a new identity, so games are
offered **Build again** then; other updates keep them ready. From a terminal: `PeanutsNative….AppImage --check-update`.

Where things are: builds `~/.local/share/peanuts-native/builds/<title ID>`, saves `…/saves/<title ID>`, logs `…/logs`,
settings `~/.config/peanuts-native/settings.ini`.

## What is in the AppImage

| | |
|---|---|
| `peanuts-native` | the launcher (SDL3 + Dear ImGui): setup, library, builds, game settings, controller-first |
| `peanuts-run` | the game player: Peanuts Native's host (the Android build's `libnxhost`, generic host) built for glibc, with an SDL3 front end |
| `nximport_cli` | Peanuts Native's importer (`.nsp/.xci/.nsz/.xcz` → `.nup`, icons, firmware fonts) |
| Python 3.14 + capstone, lz4, zbic | the packer (`peanuts/scripts/peanuts_build.py` → `scripts/pack_android.py`) |
| .NET 10 runtime | runs the repository's locked shader translator (`dm/gfx/tools/dmsh_xlate_bin`) |
| spirv-val | the shader build's validator |

Packs are made by upstream's own PC builder, unchanged, so a build here is the same pack the Android app makes.

## How the port works

* **Same packs as Android.** The packer rewrites game code to reach its per-thread slots through Bionic's `TLS_SLOT_APP`
  (`[tpidr_el0 + 0x10]`). On glibc arm64 that word is the first word of the main executable's static TLS block, so `peanuts-run`
  makes its first thread-local variable that word (`runtime/src/pnl_tls.c`, checked at link time by `runtime/check_tls.py` and at start
  by `pnl_tls_check`). Android packs then run unchanged.
* **Android NDK APIs on Linux** (`runtime/shim`): `ANativeWindow` → the SDL3 window (the Vulkan surface comes from SDL: Wayland or X11),
  AAudio → SDL3 audio, AMediaCodec (H.264, AAC) → FFmpeg's decoders, the Android log → stderr, system properties → device tree / DMI.
  The host compiles with `-D__ANDROID__` against these headers; four small upstream edits (`scripts/patch_upstream.py`, all behind `PEANUTS_LINUX`)
  make the replay take SDL's surface and the `libvulkan.so.1` loader.
* **Input**: SDL3 gamepads are fed to the host as Android key/axis events (`runtime/src/pnl_run.c`), gyro from the controller's sensors,
  touch from the window, rumble back to the pad.

* **Bottom screen**: the host renders the companion page (`nxhost_peanuts_frame`, as the Android app's second-display page polls it);
  `runtime/src/pnl_companion.c` copies each frame into a shared file and `peanuts-bottom` (`runtime/src/peanuts_bottom.c`) shows it on the
  bottom screen and writes touches back. It is a separate program because in Game Mode the bottom screen is its own Xwayland display.
  The companions' reader modules are the eden-duo-companions sources built for `linux-aarch64` (`scripts/build_companions.py`).

Not in this version: dump *folders* in the library
(the builder takes them, the launcher lists only files), games the PC builder refuses (those that need a boot on the device to capture shaders).

## Building

On an x86-64 Ubuntu 24.04 machine with `clang lld gcc-aarch64-linux-gnu g++-aarch64-linux-gnu libc6-dev-arm64-cross cmake ninja-build squashfs-tools`:

1. SDL 3.2 for aarch64 (dynamic X11/Wayland/PipeWire/PulseAudio/ALSA), FFmpeg 7.1 (`--enable-decoder=h264,aac,aac_latm`, static) and zlib into one prefix.
2. `scripts/patch_upstream.py <peanuts-native tree>`.
3. `cmake -S runtime -B rt -DPN_SRC=<tree> -DPNL_PREFIX=<prefix> -DCMAKE_TOOLCHAIN_FILE=<aarch64 clang toolchain>` and build: `peanuts-run`.
4. `cmake -S launcher -B la -DIMGUI_DIR=… -DSTB_DIR=… -DSDL_PREFIX=<prefix>` (same toolchain): `peanuts-native`.
5. `dm/peanuts/import` for aarch64 (`nximport_cli`); `dm/third_party/ooz/build.sh` with the aarch64 compiler (`unoodle`);
   `_nxaes` / `_nxyaz0` against python-build-standalone 3.14 aarch64's headers.
6. python-build-standalone 3.14 aarch64 with the capstone, lz4 and zbic aarch64 wheels in site-packages; conda-forge linux-aarch64
   `dotnet-runtime` 10 and `spirv-tools`; AppImage `type2-runtime` for aarch64.
7. Companions: the eden-duo-companions `native/modules` built for aarch64 (GCC; `-DEDEN_SOURCE_ROOT=<eden-duo tree>`), then
   `scripts/build_companions.py <eden-duo-companions> <modules build dir> $B/companions`.
8. `scripts/build_appimage.sh <version> <out.AppImage>` (the build identity comes from `ci/engine-compat.tsv`, else the Peanuts Native version).

Or all of it at once, natively on an arm64 Ubuntu 24.04 machine: `ci/build.sh <version> <out folder>` (what the release workflow runs).

## License

GPL-3.0-or-later, as Peanuts Native. See `THIRD-PARTY.md` for the bundled parts and their licenses.
