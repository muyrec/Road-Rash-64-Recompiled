# Third-party code and assets

| Part | Use | Licence |
|---|---|---|
| [N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime) (librecomp, ultramodern) | runs the recompiled game | GPL-3.0 (this is why the app is GPL-3.0) |
| [N64Recomp](https://github.com/N64Recomp/N64Recomp) | turns your ROM into C code (tools/generate.sh) | MIT |
| [RT64](https://github.com/rt64/rt64) | renderer (Vulkan, Direct3D 12) | MIT |
| [SDL2](https://github.com/libsdl-org/SDL) | window, audio, controllers, Android shell | zlib |
| [Dear ImGui](https://github.com/ocornut/imgui) (inside RT64) | pause menu and touch controls | MIT |
| [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler) (dxcompiler.dll, dxil.dll on Windows) | shader compiling | University of Illinois/NCSA |
| [DirectX-Headers](https://github.com/microsoft/DirectX-Headers) | Windows build headers | MIT |
| Anton font (assets/fonts) | menu text | SIL Open Font License 1.1 (assets/fonts/OFL.txt) |

Road Rash 64 is © 1999 THQ / Pacific Coast Power & Light. None of the game is in this
repository or in the built apps: you supply your own ROM.

The Adreno shader fix (FbCommon.hlsli), the RGBA Android swap chain and the lost-surface present check
come from ogdanimal/rt64 (goemon-android branch, MIT): https://github.com/ogdanimal/rt64
