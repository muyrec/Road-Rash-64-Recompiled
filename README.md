# Road Rash 64: Recompiled

A native PC and Android version of **Road Rash 64 (USA, N64)**, made by statically recompiling
the game's code to C with [N64Recomp](https://github.com/N64Recomp/N64Recomp) and running it on
[N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime) with the
[RT64](https://github.com/rt64/rt64) renderer. It is not an emulator: the game's MIPS code is
turned into C once, at build time, and compiled for your device.

**No game data is in this repository or the apps.** You need your own Road Rash 64 (USA) ROM
(MD5 `28c2373f6d831eec81f6146a809e701b`, any byte order: .z64, .n64 or .v64).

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
tools/generate.sh /path/to/rr64.z64     # your ROM -> RecompiledFuncs/ and rsp/aspMain.cpp
```

**Linux:** `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ && ninja -C build`
(needs SDL2, GTK 3 and X11 development packages).

**Android:** `ANDROID_SDK_ROOT=/path/to/sdk ./build_android.sh` (needs build-tools, platform 34, NDK r27 and a JDK).
Your signing key `release.keystore` is made on the first build; keep it, updates only install over an app signed with the same key.

**Windows (built on Linux):** `./build_windows.sh` (needs `g++-mingw-w64-x86-64-posix`).

## How it was made

`tools/analysis/` has the scripts that mapped the game's code: finding all 1,600 functions
(including ones only reached through function pointers), naming the libultra functions, and
choosing which N64 OS internals to leave out because the runtime replaces them. Their output is
`tools/recomp/` (addresses and sizes only), which `tools/generate.sh` feeds to N64Recomp.
The game-specific code is in `src/`: the controller pak (`pak.cpp`), menu, cheats and touch
controls (`menu.cpp`), input (`input.cpp`) and the RT64 hookup (`render.cpp`).

## Licence

GPL-3.0-or-later (see COPYING), because N64ModernRuntime is GPL-3.0. Other parts: THIRD-PARTY.md.
Road Rash 64 is © 1999 THQ / Pacific Coast Power & Light; this project is not affiliated with them.
