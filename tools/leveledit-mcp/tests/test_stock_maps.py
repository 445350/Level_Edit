"""End-to-end test of leveledit_mcp.py against EA's stock Renegade levels.

    python test_stock_maps.py --exe <editor exe> --data <stock data folder> --package <package>
                              --levels <package Levels folder> --out <scratch folder> [--quick]

Works on a copy of the levels: it saves only into --out.  Writes results.json.
"""

import argparse
import json
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mcp_client import Client

RESULTS = []


def check(name, ok, detail=""):
    RESULTS.append({"test": name, "ok": bool(ok), "detail": detail})
    print("%s %s %s" % ("PASS" if ok else "FAIL", name, detail), flush=True)
    return ok


def png_size(path):
    with open(path, "rb") as file:
        head = file.read(24)
    if head[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    return struct.unpack(">II", head[16:24])


def read_lines(path):
    with open(path, "r", encoding="latin-1") as file:
        return file.read().splitlines()


def field_tests(c, levels, out):
    field = os.path.join(levels, "C&C_FIELD.LVL")
    info, _, t = c.call("level_open", {"path": field})
    check("open C&C_Field", info["node_count"] == 310, "%d objects, %.1f s" % (info["node_count"], t))

    start_json = os.path.join(out, "field-start.json")
    c.call("level_export", {"kind": "json", "path": start_json})

    presets, _, _ = c.call("presets_list", {"contains": "tree", "limit": 50})
    placed = None
    for preset in [p for p in presets["presets"] if "sound" not in p["class"].lower()] + presets["presets"]:
        data, result, _ = c.call("object_place", {"preset": preset["name"], "x": 10, "y": 20, "z": 5,
                                                  "heading_deg": 30}, expect_error=True)
        if not result.get("isError"):
            placed = data
            break
    check("place a preset", placed is not None, placed and "%s id %s" % (placed.get("preset"), placed.get("id")))
    if placed is None:
        return
    node = placed["id"]
    c.call("objects_move", {"ids": [node], "dx": 1, "dy": 2, "dz": 0})
    moved, _, _ = c.call("object_get", {"id": node})
    check("move", abs(moved["position"][0] - 11) < 0.01 and abs(moved["position"][1] - 22) < 0.01,
          str(moved["position"]))
    moved, _, _ = c.call("object_set_position", {"id": node, "x": 0, "y": 0, "z": 30, "heading_deg": 90})
    check("set position", abs(moved["position"][2] - 30) < 0.01, str(moved["position"]))
    c.call("object_rename", {"id": node, "name": "MCP test tree"})
    c.call("object_comment", {"id": node, "text": "placed by the MCP test"})
    c.call("objects_drop", {"ids": [node]})
    dropped, _, _ = c.call("object_get", {"id": node})
    check("drop to the ground", dropped["position"][2] < 30, "z %.2f" % dropped["position"][2])
    status, _, _ = c.call("editor_status")
    steps = status["undo_steps"]
    c.call("objects_delete", {"ids": [node]})
    gone, result, _ = c.call("object_get", {"id": node}, expect_error=True)
    check("delete", bool(result.get("isError")))
    c.call("undo", {"steps": steps + 1})
    undone_json = os.path.join(out, "field-undone.json")
    c.call("level_export", {"kind": "json", "path": undone_json})
    check("undo every edit gives the starting level", read_lines(start_json)[1:] == read_lines(undone_json)[1:],
          "%d undo steps" % (steps + 1))
    c.call("redo", {"steps": 1})
    redone, result, _ = c.call("object_get", {"id": node}, expect_error=True)
    check("redo brings the object back", not result.get("isError"))
    c.call("undo", {"steps": 1})

    candidates, _, _ = c.call("presets_list", {"contains": "nod", "limit": 60})
    preset, floats = None, []
    for entry in [{"id": placed["preset"]}] + candidates["presets"]:
        preset, _, _ = c.call("preset_get", {"preset": entry["id"]})
        floats = [p for p in preset["parameters"] if p["editable"] and p["type"] == "float"]
        if floats:
            break
    check("preset parameters", len(preset["parameters"]) > 0,
          "%s: %d parameters, %d float" % (preset["name"], len(preset["parameters"]), len(floats)))
    if floats:
        param = floats[0]
        changed, _, _ = c.call("preset_set", {"preset": preset["id"], "parameter": param["index"],
                                              "value": param["value"] + 1.5})
        check("preset_set", abs(changed["value"] - (param["value"] + 1.5)) < 0.001,
              "%s %s -> %s" % (param["name"], param["value"], changed["value"]))
        c.call("preset_undo")
        again, _, _ = c.call("preset_get", {"preset": preset["id"]})
        value = [p for p in again["parameters"] if p["index"] == param["index"]][0]["value"]
        check("preset_undo", abs(value - param["value"]) < 0.0001, "back to %s" % value)
        c.call("preset_redo")
        again, _, _ = c.call("preset_get", {"preset": preset["id"]})
        value = [p for p in again["parameters"] if p["index"] == param["index"]][0]["value"]
        check("preset_redo", abs(value - (param["value"] + 1.5)) < 0.001, "%s" % value)
        c.call("preset_undo")
    bad, result, _ = c.call("preset_set", {"preset": preset["id"], "parameter": "no such parameter",
                                           "value": 1}, expect_error=True)
    check("preset_set rejects an unknown parameter", bool(result.get("isError")))

    report, _, _ = c.call("level_check")
    check("level_check", isinstance(report["problems"], list),
          "%d problems, %d errors" % (len(report["problems"]), report["errors"]))

    _, result, t = c.call("render_view", {"path": os.path.join(out, "field-view.png")})
    size = png_size(os.path.join(out, "field-view.png"))
    image = [x for x in result["content"] if x["type"] == "image"]
    check("render the current view", size is not None and size[0] > 64 and image, "%s, %.1f s" % (size, t))
    c.call("render_view", {"path": os.path.join(out, "field-above.png"), "camera": [0, -40, 120],
                           "target": [0, 40, 0]})
    check("render from a camera", png_size(os.path.join(out, "field-above.png")) is not None)

    for kind, name in (("game", "field-export.lvl"), ("pathfind", "field.pth"), ("vis", "field.vis")):
        path = os.path.join(out, name)
        c.call("level_export", {"kind": kind, "path": path})
        exists = os.path.exists(path) or kind == "game"
        check("export %s" % kind, exists, path)

    before = len(c.progress)
    data, _, t = c.call("pathfind_generate", progress_token="pf")
    events = [p for p in c.progress[before:] if p["progressToken"] == "pf"]
    check("pathfind", data["sectors"] == 2623, "%d sectors, %.1f s, %d progress messages"
          % (data["sectors"], t, len(events)))

    before = len(c.progress)
    data, _, t = c.call("vis_check", {"spacing": 8, "rows": 5}, progress_token="vc")
    events = [p for p in c.progress[before:] if p["progressToken"] == "vc"]
    check("vis_check", data["checked"] == data["cameras"] and data["cameras"] > 0,
          "%d cameras, %d bad, %d worst rows, %.1f s, %d progress messages"
          % (data["cameras"], data["bad_cameras"], len(data["worst"]), t, len(events)))
    if data["worst"]:
        spot = data["worst"][0]
        c.call("render_view", {"path": os.path.join(out, "field-vis-worst.png"), "camera": spot["camera"],
                               "target": spot["examples"][0]["center"] if spot["examples"] else spot["bot"]})
        check("render the worst VIS spot", png_size(os.path.join(out, "field-vis-worst.png")) is not None)

    request_id = c.request("tools/call", {"name": "vis_generate", "arguments": {"granularity": 1}},
                           progress_token="vis", wait=False)
    time.sleep(8)
    sent = time.time()
    c.cancel(request_id)
    response = c.wait(request_id, timeout=600)
    stopped = time.time() - sent
    text = "".join(x.get("text", "") for x in response["result"]["content"])
    check("cancel VIS generation", response["result"].get("isError") and "cancel" in text,
          "stopped %.1f s after the cancel: %s" % (stopped, text))
    status, _, _ = c.call("editor_status")
    check("editor still answers after a cancel", status.get("serving") is True)

    copy = os.path.join(out, "field-copy.lvl")
    c.call("level_open", {"path": field})
    c.call("level_save_copy", {"path": copy})
    c.call("level_open", {"path": copy})
    reloaded = os.path.join(out, "field-copy.json")
    c.call("level_export", {"kind": "json", "path": reloaded})
    a = json.load(open(start_json, encoding="latin-1"))["nodes"]
    b = json.load(open(reloaded, encoding="latin-1"))["nodes"]
    check("save a copy and reload it keeps every object", [o["id"] for o in a] == [o["id"] for o in b],
          "%d objects" % len(b))


def all_levels(c, levels, out):
    for name in sorted(os.listdir(levels)):
        if not name.lower().endswith(".lvl"):
            continue
        info, _, t = c.call("level_open", {"path": os.path.join(levels, name)})
        stem = os.path.splitext(name)[0]
        c.call("render_view", {"path": os.path.join(out, stem + ".png")})
        report, _, _ = c.call("level_check")
        presets, _, _ = c.call("presets_list", {"limit": 1})
        check("open %s" % name, info["node_count"] > 0,
              "%d objects, %d pathfind sectors, %d problems, %d presets, %.1f s"
              % (info["node_count"], info.get("pathfind_sectors", 0), len(report["problems"]),
                 presets["matched"], t))


def restart(c, levels):
    c.call("editor_stop")
    status, _, _ = c.call("editor_status")
    check("editor_stop closes the editor", status.get("running") is False)
    info, _, t = c.call("level_open", {"path": os.path.join(levels, "C&C_FIELD.LVL")})
    check("the editor starts again on the next call", info["node_count"] == 310, "%.1f s" % t)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", required=True)
    parser.add_argument("--data", required=True)
    parser.add_argument("--package", required=True)
    parser.add_argument("--levels", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--quick", action="store_true")
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)

    c = Client(["--exe", args.exe, "--data", args.data, "--package", args.package,
                "--workdir", os.path.join(args.out, "work")], log_path=os.path.join(args.out, "server.log"))
    start = time.time()
    try:
        c.initialize()
        tools = c.request("tools/list")["result"]["tools"]
        check("tools/list", len(tools) >= 30, "%d tools" % len(tools))
        field_tests(c, args.levels, args.out)
        if not args.quick:
            all_levels(c, args.levels, args.out)
            restart(c, args.levels)
    finally:
        c.close()
    failed = [r for r in RESULTS if not r["ok"]]
    with open(os.path.join(args.out, "results.json"), "w") as file:
        json.dump({"passed": len(RESULTS) - len(failed), "failed": len(failed), "seconds": time.time() - start,
                   "results": RESULTS}, file, indent=1)
    print("%d passed, %d failed, %.0f s" % (len(RESULTS) - len(failed), len(failed), time.time() - start))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
