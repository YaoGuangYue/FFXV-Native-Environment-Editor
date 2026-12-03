# FFXV Native Environment Editor v1.1.1

In-process weather / atmosphere editor for FINAL FANTASY XV (Windows Edition).

361 parameters · native WeatherKey submit · game-time controls · hotkeys · optional Lua / plugin ABI.

## Build (Windows x64)

Requires Visual Studio 2022 (C++), CMake ≥ 3.24, Git, network on first configure.

```bat
tools\build.cmd
```

Output: `build\dist\dinput8.dll` and `build\dist\FFXVNative\`.

Core-only (same as default, no sample plugin):

```bat
tools\build_core.cmd
```

Manual:

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

## Install

Copy `dinput8.dll` and the `FFXVNative` folder next to `ffxv_s.exe`.

## License

Non-commercial. See `NON_COMMERCIAL_NOTICE.md` and `THIRD_PARTY.md`.

Author: YaoGuangyue@X · https://x.com/Yaoguangyue
