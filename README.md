# Fix - crash on weather sound

An SKSE plugin that prevents a divide-by-zero crash in the weather sound update in Skyrim Special Edition. It skips the current thunder playback attempt when the divisor is zero. For a nonzero divisor, the game runs its original calculation.

The plugin resolves the weather sound function using Address Library and checks the expected instructions and branch before patching. It requires SKSE and the Address Library files for the installed game version.

[Nexus Mods project](https://www.nexusmods.com/skyrimspecialedition/mods/202801)

[Support EvilCreator on Patreon](https://www.patreon.com/cw/EvilCreator)

## Build

1. Open an **x64 Native Tools Command Prompt for Visual Studio** with MSVC, the Windows SDK, and C++20 support. The release was built with MSVC 14.51.
2. Obtain `PluginAPI.h` from the official [SKSE v2.2.8 source](https://github.com/ianpatt/skse64/blob/v2.2.8/skse64/PluginAPI.h). This is the header used to build version 1.1.0. The build takes the directory containing the header.
3. Run the build command from the repository root.

```bat
build.cmd "C:\path\to\skse64\skse64"
```

The build produces `build\ThunderDivideByZero.dll` and the offline test executable `build\Test.exe`. The DLL goes in `Data\SKSE\Plugins`.

## Offline tests

```bat
build\Test.exe "C:\path\to\SkyrimSE.exe" "C:\path\to\Skyrim Special Edition\Data\SKSE\Plugins"
```

The executable fixture is Skyrim Steam 1.7.104. The tests read the Address Library tables for 1.5.97, 1.6.1170 Steam and GOG, 1.7.99, and 1.7.104. They verify the patch location in the 1.7.104 executable and exercise the zero and nonzero paths in a native test fixture.

## Credits

- **EvilCreator** — mod author.
- **The SKSE Team** — Skyrim Script Extender. [SKSE](https://skse.silverlock.org/)
- **meh321** — Address Library for SKSE Plugins. [Address Library](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- **CommonLibSSE-NG contributors** — Address Library file format reference. [Reference](https://github.com/alandtse/CommonLibSSE-NG/blob/9b17b42fc9db23aea2b60f92690e778784e612b1/src/REL/IDDB.cpp)
