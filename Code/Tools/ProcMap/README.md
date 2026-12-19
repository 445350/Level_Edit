# Procedural map generator

This directory contains the deterministic, engine-free layout stage from
`docs/procedural-map-generation-test-plan.md`. The `procmap_level_edit` target
materializes that layout with stock presets, generated physical terrain, biome
props, bases, spawn points, Tiberium fields, harvester spawners, and native
pathfinding, then packages it through the original LevelEdit exporter.

Build and test from the workspace root:

```powershell
cmake -S Code/Tools/ProcMap -B build/vs2022-procmap -A Win32
cmake --build build/vs2022-procmap --config RelWithDebInfo
ctest --test-dir build/vs2022-procmap -C RelWithDebInfo --output-on-failure
```

Generate the recorded local layout:

```powershell
build/vs2022-procmap/RelWithDebInfo/procmap_test_client.exe `
  --manifest tests/fixtures/procmap/modules-v1.ini `
  --seed 1337 `
  --output Run/procmap-probe
```

The layout client writes canonical logical-layout evidence. To produce and
atomically publish a playable candidate into the isolated FDS fixture, use
`tools/procmap/generate-map.ps1`. Generated MIX files remain private test
artifacts; the helper does not update a server rotation or publish to TTFS.
