# FFXV Native Environment Editor v1.1.1

An in-process weather and atmosphere editor for **FINAL FANTASY XV
(Windows Edition)**.

**361 environment parameters** · Native WeatherKey submission · In-game
time controls · Configurable hotkeys · Optional Lua / plugin ABI

## Installation

1.  Open the downloaded archive. It contains two files.
2.  Extract both files into the **FINAL FANTASY XV** root directory,
    alongside `ffxv_s.exe`.
3.  Launch the game normally.

If the current weather name, in-game time, and author information appear
in the upper-left corner of the screen, FFXVNEE has loaded successfully.

## User Guide

### Opening the menu

-   Press `~` or `` ` `` to open the FFXVNEE menu. This is the key above
    `TAB` on most keyboards.
-   Press `F1` to unlock the mouse cursor. You can then interact with
    the interface and edit environment parameters.

### Controlling weather and time

-   Select a weather preset to switch the current weather.
-   Click the displayed in-game time to lock it.
-   Use the time controls to move the in-game time forward or backward
    by one hour.

### Interface and preferences

-   Configure your preferred hotkeys in the menu.
-   Use the language selector in the upper-left corner to switch between
    Chinese, English, and Japanese.
-   Move and resize the window freely.
-   Adjust the text scale to suit your display and personal preferences.

### Editing parameters

-   Modified parameters are highlighted in green, making changed values
    easy to identify.
-   To revert a modified parameter, right-click its value and select
    **Cancel**.

## Building from Source (Windows x64)

### Requirements

-   Visual Studio 2022 with C++ support
-   CMake 3.24 or later
-   Git
-   An internet connection for the first CMake configuration

### Build

Run the full build script:

``` bat
tools\build.cmd
```

The output will be generated in:

``` text
build\dist\dinput8.dll
build\dist\FFXVNative\
```

### Core-only build

To build the core editor without the sample plugin (the default build
configuration), run:

``` bat
tools\build_core.cmd
```

### Manual build

Alternatively, configure and build the project manually:

``` bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

## Notice

This tool is intended for the personal use of **FINAL FANTASY XV**
players.

Please do not distribute, sell, resell, or use this tool for commercial
purposes without the author's permission.

Thank you for using and supporting FFXVNEE. Feel free to explore the
editor and discover its other features.

## Acknowledgements

My sincere thanks go to the contributors across the FFXV community. This
weather system builds upon a great deal of research and experimentation
carried out by many players. I am only one of the people continuing that
work, and I am deeply grateful to everyone whose contributions made this
progress possible.

I would especially like to thank the **Flagrum team** for their
research, as well as all the mod creators in the **FINAL FANTASY XV**
community.

During the process of repeatedly capturing in-game weather states and
manipulating variables to obtain their parameters, **Rinual's menu mod**
was an enormous help to me. I have great respect for him. Without his
menu mod, this work would almost certainly have taken me a very, very
long time.

**Ash_essenthy** has often shared weather configurations in posts on
Twitter, and those posts gave me a great deal of inspiration.

I would also like to thank **Larxian** for frequently offering me
encouragement when I was going through difficult times.

I am deeply grateful to the 2 members of the team who accompanied me along
the way. I am also sorry that this release took so long. I originally
planned to make the project public in August, but afterward I developed
serious health problems. As a result, I was unable to release the source
code for a long time. I am truly sorry to everyone who has been waiting
so patiently.

## License

Non-commercial. See
[`NON_COMMERCIAL_NOTICE.md`](NON_COMMERCIAL_NOTICE.md) and
[`THIRD_PARTY.md`](THIRD_PARTY.md).


**Author:** YaoGuangyue@X · [X / Twitter](https://x.com/Yaoguangyue)
This project was developed with assistance from OpenAI ChatGPT.
