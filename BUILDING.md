# Building the Level Editor

## What you need

- Windows 10 or 11.
- Visual Studio 2022 with **Desktop development with C++**, plus the optional
  components **C++ MFC for latest build tools (x86 & x64)**, **C++ ATL for latest
  build tools (x86 & x64)** and **C++ CMake tools for Windows**. The editor is an
  MFC program, so the Build Tools edition without MFC/ATL will not work.
- Git and curl (both come with current Windows and Git for Windows).
- An installed copy of Command & Conquer Renegade. The build uses the game's own
  `mss32.dll` (Miles Sound System) to make an import library; nothing in the game
  folder is changed.

## Steps

Open PowerShell in this folder and run:

```powershell
./setup-dependencies.ps1
./prepare-runtime.ps1 -GameDirectory 'C:\Program Files (x86)\Origin Games\Renegade'
./build.ps1
```

Use your own game folder in the second line (for example a Steam or First Decade
install). The result is `build/vs2022/bin/Release/LevelEdit.exe`, with its PDB
and linker map beside it.

- `setup-dependencies.ps1` downloads the DirectX 8.1 D3DX build files and checks
  their SHA-256 before unpacking them into `build/dependencies`.
- `prepare-runtime.ps1` copies `mss32.dll` into `build/runtime` and makes
  `mss32.lib` from the DLL's own export ordinals.
- `build.ps1 -Configuration Debug` makes a Debug build instead.
- Your own build does not update itself, so an official update can't replace your
  changes. (`-OfficialRelease` is for the published build.)

If CMake picks a Visual Studio install without MFC, point it at the right one:

```powershell
cmake -S . -B build/vs2022 -G "Visual Studio 17 2022" -A Win32 -DCMAKE_GENERATOR_INSTANCE="C:/Program Files/Microsoft Visual Studio/2022/Community"
cmake --build build/vs2022 --config Release --target LevelEdit
```

## Notes on the code

- The build is 32-bit (Win32) only, like the original.
- Engine libraries take their file lists from Westwood's original VC6 `.dsp`
  project files. All of them are built with `PARAM_EDITING_ON`, which changes the
  layout of game definitions, so they cannot be mixed with libraries built for the
  game.
- The code keeps VC6 behaviour where it matters: `wchar_t` as `unsigned short`
  (`/Zc:wchar_t-`) and old `for` loop scoping (`/Zc:forScope-`).
- `third_party/` holds only interface headers (DirectX 8 from Wine, Miles and Bink
  stubs), with their licences. No proprietary binaries are included.
- `TGAToDXT.cpp` (needs a proprietary texture compressor) and the Visual SourceSafe
  client are left out of the build; the Git asset database takes SourceSafe's place.

## Running it

Copy `LevelEdit.exe` to a folder of its own. On first start the editor asks for a
mod package folder; it reads `always.dat` from the game's install path in the
registry, or from `-data <folder>` if you point it somewhere else. Do not put a
`Data` folder beside the exe: every sub-folder there is listed as a mod package.

Useful switches: `-data <folder>`, `-package <name>`, `-threads N`,
`-run <script.txt>`, `-serve <name>` (for the MCP server), `-no-recovery`,
`-dpi-unaware`.

## Mission scripts

The release zip also has `script-kit` (Westwood's mission script source, made by
`tools/leveledit-script-kit/make_kit.py`) and `scripts.dll` built from it by
`build-scripts.ps1`. The editor builds a mod's
own scripts as `Scripts\scripts2.dll`, the name TT's `scripts.dll` loads.
