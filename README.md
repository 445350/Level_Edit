# Renegade Level Editor (rebuilt)

[![Download v0.9.0](https://img.shields.io/badge/Download-v0.9.0-blue?logo=windows)](https://renegadeneverdies.com/downloads-library/level-editor/)

A modernised build of Westwood's Level Editor (LevelEdit) for Command & Conquer
Renegade, made from the source code EA released under the GPL. It builds with
Visual Studio 2022 and runs on current Windows without administrator rights.

This is the editor only. It edits Renegade maps and needs your own copy of the
game for its data (`always.dat` and friends). It does not include or replace the
game.

## What is new compared with the original editor

**Speed**

1. Levels open much faster (C&C_City from about 28 s to under 1 s on a 6-core PC),
   with the same result byte for byte.
2. Pathfind and VIS generation run on several threads (`-threads N`; 1 gives the
   original behaviour). C&C_City pathfind about 4x faster, VIS about 5x faster.
3. A local VIS farm (`tools/leveledit-vis-farm.ps1`) splits VIS into slices that run
   in parallel and merges them back with Vis > Import Vis.

**Tools**

4. Vis > Check VIS (bots): walks bots over the level to find places where VIS hides
   things it should not, can follow a bot with the camera, and can fix the gaps.
5. Tools > Check Level finds missing presets, duplicate IDs, broken positions and
   missing pathfind or VIS data.
6. Edit > Find, Select Same Preset, snapping to grid and rotation, Drop and Align to
   Surface, copy and paste between levels.
7. Assistant tab: an optional AI chat that can edit the open level through the
   editor's own undoable commands (Claude, OpenAI, OpenRouter, Qwen, Ollama or any
   OpenAI-compatible server; keys are kept in the Windows Credential Manager).
8. MCP server (`tools/leveledit-mcp`) so AI agents can drive the editor.
9. Command scripts (`-run script.txt`) to run editor commands without the window.

**Safety and quality of life**

10. Saves go to a temporary file first and keep a `.bak`, so a crash can't leave a
    half-written level.
11. Autosave with recovery after a crash, plus crash reports with a minidump.
12. Undo and redo for 100 steps, covering adds, pastes, clones and property edits.
13. Git can be used as the asset database instead of Visual SourceSafe
    (Tools > Git, works over SSH).
14. Zooming out no longer cuts the level off (Camera > Auto View Distance).
15. Translations import and export as UTF-8 CSV, so Excel is no longer needed.
16. Features Westwood had switched off are back: groups, fly-through and orbit
    cameras, Render with VIS Camera, raw sector display, Export Level and the
    translation exports.
17. High-DPI screens are supported, and presets the game can't find a model for are
    refused instead of crashing the editor.

## Releases

### Windows

Download the latest build from
https://renegadeneverdies.com/downloads-library/level-editor/

It's portable: unzip it anywhere and start `LevelEdit.exe`. It uses the game data
from your Renegade install. See `RELEASE-README.txt` in the zip for first-run steps.

## Building

See [BUILDING.md](BUILDING.md).

## Licence

GPL v3 with EA's additional terms, the same as EA's Renegade source release. See
[LICENSE.md](LICENSE.md). Third-party header licences are listed in
[third_party/README.md](third_party/README.md).

This project is not made, supported or endorsed by Electronic Arts.
Command & Conquer and Renegade are trademarks of Electronic Arts Inc.
