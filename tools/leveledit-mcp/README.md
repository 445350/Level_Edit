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
  taking the focus, muted, below-normal priority. It runs fine while the game
  is open. When the server exits it saves changed presets and closes; changes to
  the level that were not saved are lost.
- Nothing is written to disk until `level_save`, `level_save_copy`,
  `presets_save`, `editor_stop` (changed presets) or an export. Two exceptions write at once: temporary presets,
  and files copied in by `preset_file_import` and `preset_package_import`.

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

## Online asset library

Optional, and off until a person turns it on in the editor under Tools > Asset
Library, where the address can also be changed to another library. While it is
off, nothing is sent and the `library_` tools say so. No tool can turn it on.

`library_find_packages` searches packages by words; `library_find_presets` and
`library_find_files` look up presets and files by name, and files by SHA-256.

`library_check_files` sends only SHA-256 values. `library_updates` asks about the
packages that were installed in the open mod from the current library, and
installs nothing.

`library_install` always needs a person's yes. With a client that supports MCP
elicitation the server asks them itself; otherwise the first call returns a
question and a code, and the second call needs that code.

An installed package is updated in place, so objects placed from its presets stay
linked. `library_update_plan` downloads the newer version beside the mod and says
for each preset, file and text what would happen; `library_update_apply` does it,
after a person's yes, with an answer for everything the person changed or that
only has the same name. `library_update_undo` puts back the last update. What came
from which package is in `library-packages.json` in the mod's folder; what an
update replaced is in `.backups`.

In a shared session all of this works too, and everybody in it gets the package's
presets (with the same numbers), files and texts through the session, also those
who join later or have the library turned off. The result has `shared_session`: whether
everything was sent, and what somebody else changed at the same moment
(`changed_by_others_first`: theirs stayed). One person at a time can work on a
package, and only while the session is connected. Only the editor that made an
update can undo it. Each person saves their own presets.

## Tools

| Group | Tools |
|---|---|
| Editor | `editor_start`, `editor_stop`, `editor_status`, `editor_command` |
| Levels | `level_open`, `level_import_mix`, `level_new`, `level_save`, `level_save_copy`, `level_info`, `level_check`, `level_export` |
| Objects (undoable) | `objects_list`, `object_get`, `object_place`, `objects_move`, `object_set_position`, `object_rename`, `object_comment`, `objects_delete`, `objects_drop`, `objects_select`, `undo`, `redo` |
| Presets (undoable) | `presets_list`, `preset_get`, `preset_set`, `preset_create`, `preset_classes`, `preset_rename`, `preset_uses`, `preset_delete`, `preset_undo`, `preset_redo`, `presets_save` |
| Baking | `pathfind_generate`, `vis_generate`, `vis_check` |
| Object extras | `object_scripts`, `object_add_script`, `object_set_script`, `object_remove_script`, `objects_duplicate`, `objects_lock`, `objects_replace`, `objects_select_same`, `zone_set_size`, `building_points`, `building_add_point`, `building_move_point`, `building_remove_point`, `waypath_create` |
| IDs and object files | `ids_check`, `ids_fix`, `ids_remap`, `ids_start`, `objects_export`, `objects_import`, `tiles_export` |
| Preset files | `preset_files`, `presets_check_files`, `presets_missing_models`, `preset_file_import`, `preset_package_export`, `preset_package_import`, `presets_export`, `presets_import` |
| Online asset library (optional) | `library_status`, `library_find_packages`, `library_find_presets`, `library_resolve`, `library_package`, `library_install`, `library_connect`, `library_disconnect`, `library_find_files`, `library_find_textures`, `library_check_files`, `library_updates`, `library_update_plan`, `library_update_apply`, `library_update_undo`, `library_my_uploads` |
| Level settings and light | `level_settings`, `level_background`, `level_lighting`, `light_solve`, `lights_export`, `lights_import` |
| VIS, culling, pathfind | `vis_discard`, `vis_optimize`, `vis_stats`, `vis_point`, `vis_import`, `culling_rebuild`, `pathfind_raw_sectors`, `pathfind_discard`, `pathfind_import`, `pathfind_show_sectors`, `flight_data_generate`, `path_test` |
| Views, strings | `render_view` (JPEG, or PNG), `strings_export`, `strings_import`, `strings_list`, `string_get`, `string_add`, `strings_add`, `string_set`, `string_delete`, `string_category_add`, `string_ids_export`, `string_ids_import`, `strings_missing_translations` |
| Package, Git, groups, camera | `report_file_usage`, `package_export`, `always_export`, `package_include`, `level_include`, `asset_checkin`, `level_autosave`, `git_remote`, `groups_list`, `group_create`, `group_select`, `group_delete`, `camera_settings` |
| Harvester | `harvester_check`, `harvester_setup` |
| Find, lights and sounds, routes | `objects_find`, `camera_goto`, `object_sphere`, `object_settings`, `path_test_objects` |
| VIS extras, asset paths | `vis_report`, `vis_run_job`, `vis_remap_export`, `vis_remap_import`, `asset_tree`, `asset_database` |
| Batch and language export | `levels_batch_export`, `strings_export_language` |
| Conversations | `conversations_list`, `conversation_get`, `conversation_create`, `conversation_update`, `conversation_delete` |
| Terrain and models | `mesh_open`, `mesh_edit`, `mesh_batch`, `mesh_query`, `mesh_history`, `mesh_save` |
| Missions | `scripts_list`, `mission_file`, `fixed_camera_create`, `cinematic_music`, `scripts_build`, `spawn_points`, `string_voice` |
| Test runs in the game | `game_test`, `game_test_report`, `game_test_stop`, `game_test_setup` |

### Presets and their files

- `preset_create` makes a child of a preset (a copy of all its settings, with its
  own physics settings) or an empty preset of a class. The model is the physics
  setting `phys.ModelName`. A permanent preset is on disk only after
  `presets_save`; `level_save` does not save it.
- `preset_delete` refuses while a preset has placed objects, child presets or
  other presets that use it, and lists them. `force` deletes the children and the
  placed objects too. Only the open level is checked, not the mod's other levels.
- `preset_undo` takes back values, making, renaming and deleting. After a forced
  delete it brings the presets back; then `undo` brings the objects back.
- `preset_files` follows models (and the models in them), textures, animations,
  skeletons, sounds and the presets it refers to, and says where each file is:
  in the mod, in a game archive, missing, or in a mod folder the editor does not
  search. It cannot list what the game picks in code (soldier animations,
  `dazzle.ini` and other shared tables).
- `preset_file_import` copies `.w3d`, `.tga`, `.dds`, `.wav` and `.mp3` files or
  folders into the mod, by default into `Imported`, which the editor always
  searches. It refuses paths outside the mod, damaged models, a second file of
  the same name, and the names of the game's own files. `overwrite` allows
  replacing; old files go to `.backups` in the mod.
- For a custom model: import it with its textures, make a child of a similar
  preset, set `phys.ModelName` to the `use_as_ModelName` in the answer, place it.
  The model inside a `.w3d` must have the same name as the file.
- `preset_package_export` writes a folder (`package.json`, `presets.bin`,
  `files`) that `preset_package_import` loads into another mod. The game's own
  files are listed, not copied, unless `include_game_files` is set.
- Importing files is not undoable, and neither is `presets_import`. A replaced
  skeleton or animation that was already loaded shows after a restart
  (`restart_needed`).

### Harvester lifecycle

The game runs a team's harvester from these pieces, and `harvester_check`
reports each one with a fix: the team's refinery building controller (its
preset names the harvester preset); the refinery's dock point (child point 0:
the harvester backs in along its X axis and lines up 10 m out); the
`REF_TIB_DUMP` unloading animation near the refinery; the closest team
tiberium field zone (or plain tiberium field zone), where it drives to random
spots; the team's war factory or airstrip with its creation point, the closest
vehicle construction zone and a waypath that starts inside that zone (how a new
harvester leaves the factory); pathfind data; and vehicle routes dock to field,
field to dock and factory to dock. `harvester_setup` builds everything that is
missing with nothing placed by hand: the refinery and factory building controllers
(the team's preset whose building meshes are in the level, placed on them), the
dock point (7 m out from the REF_TIB_DUMP animation, facing away from the
refinery), the tiberium field zone (over the tiberium nearest the dock: meshes
with TIB in the name or Ambient_Tiberium sounds, else 20 m beyond the dock), the
factory creation point (the construction zone, the war factory's WEP#CONSTRUCT
bay, or the middle of an airstrip), the construction zone and a ground-vehicle
waypath out of the factory. Any part can be given instead. With
`generate_pathfind` it regenerates pathfind and checks the routes.
`tests/test_harvester.py` deletes Westwood's whole set-up on each stock map and
rebuilds it: every check passes on all five; the dock lands within 0.6 to 1.7 m
of Westwood's and the war factory point within 3 m; airstrip points are about
37 m along the runway from Westwood's; fields match on Islands, Under and Field
(Nod) but not City, Mesa (14 to 18 m) or Field (GDI), where Westwood used a
different patch.

Objects are addressed by node ID (stable across save and load) or name.
Preset values are text: numbers, `true`/`false`, `x y z` for vectors and
colours, degrees for angles, enum names or values, preset names or IDs for
definition references. Script lists, zones, transitions and lists are read-only
for now.

## Editor commands added for it

These work in `-run` scripts too: `status`, `presets [text] [limit]`,
`preset <name|id>`, `set-preset <preset> <parameter> <value...>`,
`preset-undo`, `preset-redo`, `preset-classes`, `preset-add`, `preset-add-class`,
`preset-rename`, `preset-uses`, `preset-delete <preset> [force]`
(`EditorPresetCommands.cpp`), `preset-files`, `preset-files-check`,
`preset-file-import`, `preset-package-export`, `preset-package-import`
(`EditorPresetFiles.cpp`), `save-presets`, `vis-check [spacing] [fix] [rows]`,
`quit` (pipe only). `EditorServeTools.cpp` adds the rest: `scripts`,
`set-script`, `remove-script`, `duplicate`, `lock`, `unlock`, `replace`,
`select-same`, `zone-size`, `points`, `add-point`, `move-point`, `remove-point`,
`check-ids`, `fix-ids`, `remap-ids`, `remap-unimportant-ids`, `start-id`,
`export-objects`, `import-objects`, `export-tiles`, `presets-export`, `presets-import`, `level-settings`,
`background`, `sunlight`, `ambient`, `building-power`, `light-solve`,
`export-lights`, `import-lights`, `import-sunlight`, `vis-discard`,
`vis-optimize`, `vis-stats`, `vis-point`, `import-vis`, `repartition`,
`verify-culling`, `build-dynamic-culling`, `flight-data`, `pathfind-discard`,
`import-pathfind`, `path-test`, `strings`, `string-add`, `string-set`,
`string-delete`, `string-category`, `export-string-ids`, `import-string-ids`,
`missing-translations`, `file-usage`, `export-package`, `export-always`,
`harvester-check`, `harvester-setup`, `tiberium-signs`, `find`, `goto`,
`sphere`, `instance-settings`, `test-goto`, `vis-report`, `run-vis-job`,
`export-vis-remap`, `import-vis-remap`, `asset-tree`, `asset-database`,
`batch-export`, `export-options`, `export-language`, `conversations`, `conversation`,
`conversation-add`, `conversation-set`, `conversation-delete`, `script-list`, `script-build`, `script-load`, `mission-files`,
`mission-file-read`, `mission-file-search`, `mission-file-write`, `spawn-points`, `spawn-point-add`,
`spawn-point-move`, `spawn-point-remove`, `string-voice`. A command without
arguments for its usage.

## Tests

`tests/test_stock_maps.py` drives the server end to end on EA's stock levels
(open, edits then undo back to an identical JSON export, preset set/undo/redo,
check, renders, exports, pathfind with progress, VIS checker, cancelling VIS,
save a copy and reload, every stock level, stop and restart). It saves only into
`--out`; run it on a copy of the package.

```powershell
python tests/test_stock_maps.py --exe <exe> --data <stock data> --package StockTest --levels <package>\Levels --out <scratch>
python tests/test_harvester.py --exe <exe> --data <data with always2.dat> --package StockTest --out <scratch> --levels C&C_ISLANDS.LVL C&C_FIELD.LVL
python tests/test_tools.py --exe <exe> --data <data with always2.dat> --package StockTest --out <scratch>
python tests/test_more_tools.py --exe <exe> --data <data with always2.dat> --package StockTest --out <scratch>
python tests/test_tool_parity.py --exe <exe> --data <data> --package StockTest --out <scratch>
python tests/test_presets.py --exe <exe> --data <data with always2.dat> --package <StockTest folder> --out <scratch>
python tests/test_missing_models.py --exe <exe> --data <data without always2.dat> --data2 <data with it> --package StockTest --out <scratch>
```

`test_presets.py` copies the package to `PresetTestA` and `PresetTestB` beside the
editor and changes only those. It leaves pictures of the test model in `--out`.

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
- Conversation tools edit only the open level's own conversations. Global ones live in the shared
  conversation database, which the editor checks out first, so they stay in the editor window.
- `asset_tree` and `asset_database` settings are saved for later editor sessions and need a restart.
- Not exposed on purpose: window and display switches, sound playback (the Test menu's Play is a sound
  preview, not a game launch), debug menu items and the old EA Sourcesafe tools.
- MCP tasks (2025-11-25) are not used yet; long jobs block their tool call and report progress.
