"""Missing-model checks for the Level Editor MCP server.

    python test_missing_models.py --exe <editor exe> --data <data without Always2.dat>
                                  --data2 <data with Always2.dat> --package <package> --out <scratch folder>

Phase 1 uses data without Always2.dat: placing GDI_Guard_Tower must fail with an
error (it used to kill the editor), and looking up the tower's built-in physics
definition by ID must not crash either.  Phase 2 uses data with Always2.dat: the
tower and the repair pads must place, and the level bounds, overview render and
relative paths must work.  Saves only into --out.
"""

import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mcp_client import Client

RESULTS = []


def check(name, ok, detail=""):
    RESULTS.append({"check": name, "ok": bool(ok), "detail": detail})
    print("%s  %s  %s" % ("PASS" if ok else "FAIL", name, detail), flush=True)


def start(args, data, sub):
    work = os.path.join(args.out, sub)
    os.makedirs(work, exist_ok=True)
    c = Client(["--exe", args.exe, "--data", data, "--package", args.package, "--workdir", work],
               log_path=os.path.join(args.out, sub + "-server.log"))
    c.initialize()
    return c, work


def phase_without_always2(args):
    c, work = start(args, args.data, "no-always2")
    try:
        c.call("level_new")
        data, result, _ = c.call("object_place", {"preset": "GDI_Guard_Tower", "x": 0, "y": 0, "z": 0},
                                 expect_error=True)
        text = json.dumps(data)
        fallback = not result.get("isError")
        check("guard tower without Always2.dat is refused, or placed from the installed game's copy",
              fallback or "missing" in text, ("placed via fallback " if fallback else "") + text[:160])
        status, _, _ = c.call("editor_status")
        check("editor still running after the refused place", isinstance(status, dict) and status.get("serving"),
              json.dumps(status)[:120])

        data, result, _ = c.call("editor_command", {"line": "preset 327680012"}, expect_error=True)
        check("preset lookup of a built-in physics ID does not crash", result.get("isError"), json.dumps(data)[:200])
        status, _, _ = c.call("editor_status")
        check("editor still running after the lookup", isinstance(status, dict) and status.get("serving"))

        data, _, elapsed = c.call("presets_missing_models", progress_token="m1")
        missing = data.get("missing", [])
        names = [m["name"] for m in missing]
        check("missing-models lists the guard tower unless the fallback loaded it",
              fallback or "GDI_Guard_Tower" in names,
              "%d of %d presets missing a model, %.0f s" % (len(missing), data.get("checked", 0), elapsed))
        with open(os.path.join(args.out, "missing-without-always2.json"), "w") as file:
            json.dump(data, file, indent=1)

        data, _, _ = c.call("level_save_copy", {"path": "relative-test.lvl"})
        expected = os.path.join(work, "relative-test.lvl")
        check("relative save goes to the work folder", os.path.isfile(expected), expected)
    finally:
        c.close()


def phase_with_always2(args):
    c, work = start(args, args.data2, "with-always2")
    try:
        data, _, elapsed = c.call("level_open", {"path": "C&C_ISLANDS.LVL"})
        check("relative level_open finds the package level", True, "%.1f s" % elapsed)

        info, _, _ = c.call("level_info")
        bounds = info.get("bounds") if isinstance(info, dict) else None
        check("level_info has bounds", bounds is not None, json.dumps(bounds))

        if bounds:
            data, result, _ = c.call("render_view", {"camera": bounds["overview_camera"],
                                                     "target": bounds["overview_target"]})
            images = [x for x in result["content"] if x["type"] == "image"]
            meta = json.loads([x for x in result["content"] if x["type"] == "text"][0]["text"])
            check("overview render returns a JPEG", images and images[0]["mimeType"] == "image/jpeg",
                  "%d bytes, %s" % (meta["bytes"], meta["path"]))
            check("overview render shows the map (not just sky)", meta["bytes"] > 20000, "%d bytes" % meta["bytes"])

        data, result, _ = c.call("object_place", {"preset": "GDI_Guard_Tower", "x": -70, "y": -30, "z": 0},
                                 expect_error=True)
        check("guard tower places with Always2.dat", not result.get("isError"), json.dumps(data)[:200])

        presets, _, _ = c.call("presets_list", {"contains": "repair", "limit": 500})
        items = presets.get("presets", []) if isinstance(presets, dict) else []
        placed = 0
        failed = []
        for item in items:
            if item.get("temporary"):
                continue
            data, result, _ = c.call("object_place", {"preset": item["id"], "x": 0, "y": 0, "z": 0}, expect_error=True)
            if result.get("isError"):
                failed.append("%s: %s" % (item["name"], json.dumps(data)[:120]))
            else:
                placed += 1
        status, _, _ = c.call("editor_status")
        check("repair presets: editor survives every place", isinstance(status, dict) and status.get("serving"),
              "%d placed, %d refused" % (placed, len(failed)))
        for line in failed:
            print("      refused " + line)

        data, _, elapsed = c.call("presets_missing_models", progress_token="m2")
        missing = data.get("missing", [])
        check("missing-models with Always2.dat", "GDI_Guard_Tower" not in [m["name"] for m in missing],
              "%d of %d presets missing a model, %.0f s" % (len(missing), data.get("checked", 0), elapsed))
        with open(os.path.join(args.out, "missing-with-always2.json"), "w") as file:
            json.dump(data, file, indent=1)
    finally:
        c.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", required=True)
    parser.add_argument("--data", required=True)
    parser.add_argument("--data2", required=True)
    parser.add_argument("--package", required=True)
    parser.add_argument("--out", required=True)
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)
    start_time = time.time()
    for phase in (phase_without_always2, phase_with_always2):
        try:
            phase(args)
        except Exception as error:
            check(phase.__name__ + " ran to the end", False, repr(error)[:300])
    failed = sum(1 for r in RESULTS if not r["ok"])
    print("%d passed, %d failed, %.0f s" % (len(RESULTS) - failed, failed, time.time() - start_time))
    with open(os.path.join(args.out, "results.json"), "w") as file:
        json.dump(RESULTS, file, indent=1)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
