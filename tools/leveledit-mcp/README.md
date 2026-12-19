# Renegade Level Editor MCP server

An [MCP](https://modelcontextprotocol.io) server that lets an agent drive the
Command & Conquer Renegade Level Editor (LevelEdit): open levels, query and edit
objects and presets with undo, generate pathfind and VIS, run the VIS checker,
export, and get renders of the editor's own 3D view.

Renegade maps only. Licence: GPL-3.0-or-later, like the editor source.

## How it works

```
agent  --stdio JSON-RPC-->  leveledit_mcp.py  --named pipe-->  LevelEdit.exe -serve <name>
```

- `leveledit_mcp.py` is a stdio MCP server (Python 3.8+, standard library only).
- The editor side is `Code/Tools/LevelEdit/EditorServe.cpp`. With `-serve <name>`
  the editor opens `\\.\pipe\renegade-leveledit-<name>` (this user, this PC only)
  and runs one request at a time at idle time on its own thread, using the same
  command layer as `-run` scripts (`EditorBatch.cpp`, `EditorCommands.cpp`).
- Requests are `<id> <command line>`; answers are one JSON line each
  (`{"id":N,"ok":true,"ms":T,"result":...}`); progress lines
  (`{"event":"progress",...}`) arrive in between and become MCP progress
  notifications. An MCP cancel creates the editor's `cancel` file, which stops
  pathfind, VIS and the VIS checker.
- The editor is started on the first tool call that needs it: minimised, without
  taking the focus, muted, below-normal priority. It is **not started while the
  game runs** (`game.exe`, `game2.exe`, any `gameN.exe`). It closes without
  saving when the server exits.
- Nothing is written to disk until `level_save`, `level_save_copy`,
  `presets_save` or an export.

## Running it

Build the editor (see `BUILDING.md`), then register the
server with your MCP client, for example:

```json
{
  "mcpServers": {
    "renegade-leveledit": {
      "command": "python",
      "args": ["C:/path/to/projects/leveledit-mcp/leveledit_mcp.py",
               "--exe", "C:/path/to/LevelEdit.exe",
               "--data", "C:/path/to/folder-with-always.dat",
               "--package", "MyMod"]
    }
  }
}
```

| Option | Environment | Meaning |
|---|---|---|
| `--exe` | `LEVELEDIT_EXE` | the editor executable |
| `--data` | `LEVELEDIT_DATA` | folder with `always.dat`, `always.dbs`, `always2.dat` and the map mixes (copy them all from the game's Data folder: some presets, such as GDI_Guard_Tower, use models from `always2.dat` or the mission mixes) |
| `--package` | `LEVELEDIT_PACKAGE` | mod package folder beside the exe |
| `--threads` | `LEVELEDIT_THREADS` | threads for pathfind and VIS (default: cores - 1) |
| `--workdir` | `LEVELEDIT_WORKDIR` | scratch folder for renders, events and cancel files |

## Tools

| Group | Tools |
|---|---|
| Editor | `editor_start`, `editor_stop`, `editor_status`, `editor_command` |
| Levels | `level_open`, `level_new`, `level_save`, `level_save_copy`, `level_info`, `level_check`, `level_export` |
| Objects (undoable) | `objects_list`, `object_get`, `object_place`, `objects_move`, `object_set_position`, `object_rename`, `object_comment`, `objects_delete`, `objects_drop`, `objects_select`, `undo`, `redo` |
| Presets (undoable) | `presets_list`, `preset_get`, `preset_set`, `preset_undo`, `preset_redo`, `presets_save`, `presets_missing_models` |
| Baking | `pathfind_generate`, `vis_generate`, `vis_check` |
| Views, strings | `render_view` (JPEG, or PNG), `strings_export`, `strings_import` |

Objects are addressed by node ID (stable across save and load) or name.
Preset values are text: numbers, `true`/`false`, `x y z` for vectors and
colours, degrees for angles, enum names or values, preset names or IDs for
definition references. Script lists, zones, transitions and lists are read-only
for now.

## Editor commands added for it

These work in `-run` scripts too: `status`, `presets [text] [limit]`,
`preset <name|id>`, `set-preset <preset> <parameter> <value...>`,
`preset-undo`, `preset-redo`, `save-presets`, `vis-check [spacing] [fix] [rows]`,
`quit` (pipe only).

## Tests

`tests/test_stock_maps.py` drives the server end to end on EA's stock levels
(open, edits then undo back to an identical JSON export, preset set/undo/redo,
check, renders, exports, pathfind with progress, VIS checker, cancelling VIS,
save a copy and reload, every stock level, stop and restart). It saves only into
`--out`; run it on a copy of the package.

```powershell
python tests/test_stock_maps.py --exe <exe> --data <stock data> --package StockTest --levels <package>\Levels --out <scratch>
python tests/test_missing_models.py --exe <exe> --data <data without always2.dat> --data2 <data with it> --package StockTest --out <scratch>
```

## Limits

- One editor per server, one request at a time (the editor's scene code is single threaded).
- Preset undo is its own stack (`preset_undo`), separate from object undo.
- `render_view` renders at the editor window's size. Pictures over 2 MiB are not returned inline, only saved.
  For distant cameras it lengthens the far clip and turns fog and VIS off for that shot;
  `level_info` gives the level's bounds and a camera that shows the whole map.
- Relative paths go against the open level's folder, else the work folder (`level_open` also looks in the
  package's Levels folder). `--exe` and `--data` may be relative to where the server starts.
- A preset whose model is in none of the archives is refused with an error naming the model;
  `presets_missing_models` lists them all.
- MCP tasks (2025-11-25) are not used yet; long jobs block their tool call and report progress.
