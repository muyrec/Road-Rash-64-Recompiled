# Road Rash 64: Recompiled

A native PC and Android version of **Road Rash 64 (USA, N64)**, made with
[N64Recomp](https://github.com/N64Recomp/N64Recomp)'s recompiler, running on
[N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime) with the
[RT64](https://github.com/rt64/rt64) renderer. It is not an emulator: when the game starts, the
app reads the game's code from your ROM and recompiles all of it into native code for your
device (about a tenth of a second), then runs that.

**No game code or data is in this repository or the apps.** The apps contain only a table of
where each function sits in the ROM (`src/funcmap.inc`, addresses and sizes). The game's audio
is played by a built-in implementation of the N64 audio microcode (`src/hle/`, from
mupen64plus-rsp-hle) instead of code from the ROM. You need your own Road Rash 64 (USA) ROM; see [The ROM](#the-rom).

## The ROM

Only the US release of Road Rash 64 is supported. Other regions, revisions, hacks and
"fixed"/patched dumps are refused when you pick the file.

| | |
|---|---|
| Game | Road Rash 64 (USA) |
| Internal name | `ROAD RASH 64` |
| Game code | `NROE` (revision 0) |
| Size | 32 MB (33,554,432 bytes, 256 Mbit) |
| Header CRCs | `F050746C` / `247B820B` |
| MD5 | `28c2373f6d831eec81f6146a809e701b` |
| SHA-1 | `87727a298f583ec8325f5655088ff21e37b335b2` |
| SHA-256 | `74e49e863484b5d17dcbe3891b99f2cafe3cf7511aa1dc5427022f699301db73` |
| CRC32 | `600b3988` |

The checksums are for the big-endian (.z64) byte order. Byte-swapped (.v64) and little-endian
(.n64) dumps are also accepted: the app converts them to .z64 before checking, so the same dump
in another byte order shows different checksums in other tools but works. Your ROM is copied once
into the app's data folder; after that the original file isn't needed.

## Features

- Runs natively on Windows 10/11 (x64), Linux (x64) and Android (arm64, Vulkan)
- Widescreen (fills 16:9 and wider screens) and 60 fps frame interpolation, both optional
- Higher resolutions and MSAA anti-aliasing
- Pause menu (Esc, F1, the controller's View/Back button, Android Back, or the on-screen button)
- Xbox and other controllers, keyboard, and full key/button setup in the menu
- Touch controls on Android (steering stick, GAS, BRAKE, A, C buttons, L, R, START), landscape only
- Cheat menu with the RAM codes from the GameShark lists (money, always 1st, health, weapons, tracks, scooter/cop modes...)
- Big Game saves: a built-in Controller Pak, stored in the app's folder
- Rumble on controllers that have it

### Why the game's "Game Resolution" option is stuck on Normal

The game's own Options menu has a **Game Resolution** setting (Normal, Wide, Letterbox, High Res).
The app keeps it on **Normal** on purpose, so the other choices can't be selected:

- **Wide** was made for widescreen TVs of the 1990s. With the renderer it crashes or goes black, and
  the sky only covers the middle of the screen.
- **Letterbox** only adds black bars at the top and bottom, making the picture smaller.
- **High Res** makes the N64 draw at 640x480. The app already draws the game sharper than that, so it
  only adds work.

For a wide picture, turn on **Widescreen** in the app's own pause menu (Graphics). It gives a true
16:9 view that fills the screen, sky included.

## Using it

- **Windows:** unzip and run `RR64Recompiled.exe`. The first time, pick your ROM.
- **Android:** install the APK. The first time, tap CHOOSE ROM and pick your ROM file. Needs Vulkan (most phones from 2018 on).
- **Linux:** run `RR64Recompiled` (or pass the ROM path the first time).

The ROM is checked and copied once into the app's data folder (Windows: `%APPDATA%\Muyrec\RR64Recomp`,
Linux: `~/.local/share/Muyrec/RR64Recomp`, Android: the app's private storage), along with
settings, controls and the Controller Pak file.

Default keyboard: arrows = stick, Z = gas, C = brake, X = A, I/J/K/L = C buttons, Q/E = L/R,
Enter = Start, T/F/G/H = D-pad. Default Xbox pad: left stick, RT = gas, B = brake, A = A,
right stick = C buttons, LB/RB = L/R, Menu = Start, View = this app's menu.

Thrash and Multiplayer are locked at the start, as on the N64. Unlock them at the main menu
with C-Up, C-Up, L, C-Down, Z, L, Z, C-Up (or use the All tracks cheat).

## Building

You need CMake 3.20+, Ninja, Python 3, Git and Clang (Linux/Android) or MinGW-w64 (Windows).

```sh
tools/setup-deps.sh                     # fetch the libraries into lib/ and apply patches/
```

No ROM is needed to build.

**Linux:** `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ && ninja -C build`
(needs SDL2, GTK 3 and X11 development packages).

**Android:** `ANDROID_SDK_ROOT=/path/to/sdk ./build_android.sh` (needs build-tools, platform 34, NDK r27 and a JDK).
Your signing key `release.keystore` is made on the first build; keep it, updates only install over an app signed with the same key.

**Windows (built on Linux):** `./build_windows.sh` (needs `g++-mingw-w64-x86-64-posix`).

## How it was made

`tools/analysis/` has the scripts that mapped the game's code: finding all 1,600 functions
(including ones only reached through function pointers), naming the libultra functions, and
choosing which N64 OS internals to leave out because the runtime replaces them. Their output is
`tools/recomp/` (addresses and sizes only); `tools/recomp/make_funcmap.py` turns it into
`src/funcmap.inc`. The game-specific code is in `src/`: recompiling the game at start-up
(`live.cpp`), audio (`audio_hle.cpp`), the controller pak (`pak.cpp`), menu, cheats and touch
controls (`menu.cpp`), input (`input.cpp`) and the RT64 hookup (`render.cpp`).

For development, `tools/generate.sh your-rom.z64` still produces the build-time C version of the
game code and audio microcode (kept out of the repository). They are only used by two checks:
`tools/livetest/` runs every game function through both the on-device recompiler and the C
version, on x86-64 and arm64, and compares the results; and building with
`-DRR64_AUDIO_COMPARE=ON` and running with `RR64_AUDIO_COMPARE=1` plays every audio task through
both the built-in audio player and the recompiled microcode and reports differences.

## Licence

GPL-3.0-or-later (see COPYING), because N64ModernRuntime is GPL-3.0. Other parts: THIRD-PARTY.md.
Road Rash 64 is © 1999 THQ / Pacific Coast Power & Light; this project is not affiliated with them.
