#!/usr/bin/env python3
"""MCP server for the Command & Conquer Renegade Level Editor (LevelEdit).

Speaks the Model Context Protocol over stdio (newline-delimited JSON-RPC) and
drives one Level Editor process through its -serve named pipe.  Standard
library only; Windows only (the editor is a Win32 MFC program).

    python leveledit_mcp.py --exe <LevelEdit.exe> --data <folder with always.dat>
                            --package <mod package> [--threads N] [--workdir <folder>]

Every option can also come from an environment variable: LEVELEDIT_EXE,
LEVELEDIT_DATA, LEVELEDIT_PACKAGE, LEVELEDIT_THREADS, LEVELEDIT_WORKDIR.

The editor is started on the first tool call that needs it (or by
editor_start): minimised, without taking the focus, muted, at below-normal
priority, and never while the game is running.
"""

import argparse
import base64
import json
import os
import queue
import re
import subprocess
import sys
import threading
import time
import traceback

SERVER_NAME = "renegade-leveledit"
SERVER_VERSION = "0.1.0"
PROTOCOL_VERSIONS = ("2025-06-18", "2025-03-26", "2024-11-05")
GAME_PROCESS = re.compile(r"^game\d*\.exe$", re.IGNORECASE)


class ToolError(Exception):
    """An error reported to the client as a tool result with isError set."""


def log(text):
    sys.stderr.write("[leveledit-mcp] %s\n" % text)
    sys.stderr.flush()



def running_game_processes():
    """Names of running Renegade game processes (game.exe, game2.exe, ...)."""
    try:
        output = subprocess.run(["tasklist", "/FO", "CSV", "/NH"], capture_output=True, text=True,
                                timeout=30, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)).stdout
    except (OSError, subprocess.SubprocessError):
        return []
    names = set()
    for line in output.splitlines():
        name = line.split(",", 1)[0].strip('"')
        if GAME_PROCESS.match(name):
            names.add(name)
    return sorted(names)


def quote_token(value):
    text = str(value)
    if '"' in text or "\n" in text or "\r" in text:
        raise ToolError("values cannot contain double quotes or line breaks: %r" % text)
    if text == "" or any(ch in text for ch in " \t#"):
        return '"%s"' % text
    return text


def number(value, name):
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ToolError("%s must be a number" % name)
    return repr(float(value)) if isinstance(value, float) else str(value)


class EditorLink:
    def __init__(self, config):
        self.config = config
        self.process = None
        self.raw = None
        self.reader = None
        self.serve_out = None
        self.lock = threading.Lock()
        self.next_id = 1
        self.started_at = None


    def is_running(self):
        return self.process is not None and self.process.poll() is None and self.raw is not None

    def start(self, package=None, threads=None):
        if self.is_running():
            return self.status_text()
        self.stop()

        games = running_game_processes()
        if games:
            raise ToolError("The game is running (%s), so the Level Editor was not started. "
                            "Try again once the game has closed." % ", ".join(games))

        exe = self.config.exe
        if not exe or not os.path.isfile(exe):
            raise ToolError("Level Editor executable not found: %r (set --exe or LEVELEDIT_EXE)" % exe)
        package = package or self.config.package
        self.package = package
        threads = threads if threads is not None else self.config.threads
        name = "mcp%d-%d" % (os.getpid(), int(time.time()) % 100000)
        self.serve_out = os.path.join(self.config.workdir, "serve-" + name)
        os.makedirs(self.serve_out, exist_ok=True)

        args = [exe]
        if self.config.data:
            args += ["-data", self.config.data]
        if package:
            args += ["-package", package]
        if threads:
            args += ["-threads", str(int(threads))]
        args += ["-serve", name, "-serve-out", self.serve_out]

        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 7
        flags = getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0x4000)
        log("starting %s" % " ".join(args))
        self.process = subprocess.Popen(args, cwd=os.path.dirname(exe), startupinfo=startup,
                                        creationflags=flags, stdin=subprocess.DEVNULL,
                                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

        pipe = r"\\.\pipe\renegade-leveledit-" + name
        deadline = time.time() + self.config.start_timeout
        while True:
            if self.process.poll() is not None:
                code = self.process.returncode
                self.process = None
                raise ToolError("The Level Editor exited during start-up (exit code %s)" % code)
            try:
                self.raw = open(pipe, "r+b", buffering=0)
                break
            except OSError:
                if time.time() > deadline:
                    self.kill()
                    raise ToolError("The Level Editor did not open its pipe within %d s" % self.config.start_timeout)
                time.sleep(0.25)
        self.reader = self.raw
        self.buffer = b""
        self.started_at = time.time()
        log("connected to editor pid %d" % self.process.pid)
        return self.status_text()

    def status_text(self):
        return self.call("status")

    def stop(self):
        if self.is_running():
            try:
                self.call("quit", timeout=30)
            except ToolError:
                pass
            try:
                self.process.wait(timeout=30)
            except subprocess.TimeoutExpired:
                self.kill()
        self.close_pipe()
        self.process = None

    def kill(self):
        if self.process is not None and self.process.poll() is None:
            try:
                self.process.kill()
                self.process.wait(timeout=30)
            except (OSError, subprocess.TimeoutExpired):
                pass
        self.close_pipe()

    def close_pipe(self):
        if self.raw is not None:
            try:
                self.raw.close()
            except OSError:
                pass
        self.raw = None


    def read_line(self):
        while b"\n" not in self.buffer:
            chunk = self.raw.read(65536)
            if not chunk:
                raise EOFError("pipe closed")
            self.buffer += chunk
        line, _, self.buffer = self.buffer.partition(b"\n")
        return line.decode("latin-1")

    def call(self, command, timeout=None, progress=None, cancel=None):
        """Runs one editor command line; returns its JSON result."""
        with self.lock:
            if not self.is_running():
                raise ToolError("The Level Editor is not running")
            request_id = self.next_id
            self.next_id += 1

            watchdog_stop = threading.Event()

            def watchdog():
                start = time.time()
                cancel_sent = False
                while not watchdog_stop.wait(0.2):
                    if cancel is not None and cancel.is_set() and not cancel_sent:
                        cancel_sent = True
                        try:
                            open(os.path.join(self.serve_out, "cancel"), "w").close()
                        except OSError:
                            pass
                    if timeout is not None and time.time() - start > timeout:
                        log("request %d timed out after %d s; stopping the editor" % (request_id, timeout))
                        self.kill_process_only()
                        return

            thread = threading.Thread(target=watchdog, daemon=True)
            thread.start()
            try:
                self.raw.write(("%d %s\n" % (request_id, command)).encode("latin-1"))
                while True:
                    line = self.read_line()
                    try:
                        message = json.loads(line)
                    except ValueError:
                        log("bad line from editor: %r" % line[:200])
                        continue
                    if "event" in message and "id" not in message:
                        if progress is not None and message.get("event") == "progress":
                            progress(message)
                        continue
                    if message.get("id") != request_id:
                        continue
                    if message.get("ok"):
                        return message.get("result")
                    raise ToolError("%s: %s" % (command.split(" ", 1)[0], message.get("error", "failed")))
            except (EOFError, OSError, ValueError) as error:
                code = self.process.poll() if self.process else None
                self.close_pipe()
                raise ToolError("Lost the Level Editor (%s; exit code %s). It will be restarted on the next call."
                                % (error, code))
            finally:
                watchdog_stop.set()

    def kill_process_only(self):
        if self.process is not None and self.process.poll() is None:
            try:
                self.process.kill()
            except OSError:
                pass



def schema(properties=None, required=None):
    return {"type": "object", "properties": properties or {}, "required": required or [],
            "additionalProperties": False}


VEC = {"type": "array", "items": {"type": "number"}, "minItems": 3, "maxItems": 3}
IDS = {"type": "array", "items": {"type": ["integer", "string"]}, "minItems": 1,
       "description": "Object (node) IDs, or object names"}
NUM = {"type": "number"}
PATH = {"type": "string", "description": "File path. A relative path is relative to the open level's folder "
        "(or, with no level open, the server's work folder); level_open also looks in the mod package's "
        "Levels folder."}

TOOLS = []
MAX_INLINE_IMAGE = 2 * 1024 * 1024


def tool(name, description, input_schema, read_only=False, destructive=False, long_running=False):
    def register(function):
        TOOLS.append({"name": name, "description": description, "inputSchema": input_schema,
                      "annotations": {"readOnlyHint": read_only, "destructiveHint": destructive,
                                      "idempotentHint": read_only, "openWorldHint": False},
                      "function": function, "long": long_running})
        return function
    return register


class Tools:
    def __init__(self, link):
        self.link = link
        self.level_dir = None

    def package_levels_dir(self):
        package = getattr(self.link, "package", None) or self.link.config.package
        exe = self.link.config.exe
        if not package or not exe:
            return None
        return os.path.join(os.path.dirname(os.path.abspath(exe)), package, "Levels")

    def full_path(self, path, existing=False):
        """Absolute path for a tool argument.  The server's own working folder is not
        useful (a desktop app starts it in C:\\Windows\\system32), so relative paths
        go against the open level's folder, then the work folder."""
        path = os.path.expanduser(path)
        if os.path.isabs(path):
            return os.path.abspath(path)
        bases = [self.level_dir] if self.level_dir else []
        if existing:
            bases.append(self.package_levels_dir())
        bases.append(self.link.config.workdir)
        bases = [b for b in bases if b]
        if existing:
            for base in bases:
                candidate = os.path.abspath(os.path.join(base, path))
                if os.path.exists(candidate):
                    return candidate
        return os.path.abspath(os.path.join(bases[0], path))

    def run(self, command, ctx=None, timeout=None):
        if not self.link.is_running():
            self.link.start()
        progress = ctx.progress if ctx else None
        cancel = ctx.cancel if ctx else None
        return self.link.call(command, timeout=timeout, progress=progress, cancel=cancel)


    @tool("editor_start", "Start the Level Editor (minimised, muted, no focus). Refuses while the game runs. "
          "Optional: a mod package name and a thread count for pathfind and VIS.",
          schema({"package": {"type": "string"}, "threads": {"type": "integer", "minimum": 1}}))
    def editor_start(self, args, ctx):
        if self.link.is_running():
            return {"already_running": True, "status": self.link.call("status")}
        return self.link.start(args.get("package"), args.get("threads"))

    @tool("editor_stop", "Close the Level Editor without saving.", schema(), destructive=True)
    def editor_stop(self, args, ctx):
        self.link.stop()
        return {"stopped": True}

    @tool("editor_status", "Editor state: open level, modified flag, undo steps, preset changes.", schema(),
          read_only=True)
    def editor_status(self, args, ctx):
        if not self.link.is_running():
            return {"running": False}
        return self.link.call("status")

    @tool("editor_command", "Run one raw editor command line (the -run script language; 'help' lists the "
          "commands). Use the dedicated tools when one exists.",
          schema({"line": {"type": "string"}}, ["line"]), destructive=True, long_running=True)
    def editor_command(self, args, ctx):
        line = args["line"]
        if "\n" in line or "\r" in line:
            raise ToolError("one command line only")
        return self.run(line, ctx)


    @tool("level_open", "Open a level (.lvl) as File > Open does. Returns object counts and pathfind state.",
          schema({"path": PATH}, ["path"]))
    def level_open(self, args, ctx):
        path = self.full_path(args["path"], existing=True)
        result = self.run("open " + quote_token(path), ctx)
        self.level_dir = os.path.dirname(path)
        return result

    @tool("level_new", "Start a new empty level.", schema(), destructive=True)
    def level_new(self, args, ctx):
        result = self.run("new", ctx)
        self.level_dir = None
        return result

    @tool("level_save", "Save the level (to its own file, or to path, which becomes the level's file).",
          schema({"path": PATH}), destructive=True)
    def level_save(self, args, ctx):
        path = self.full_path(args["path"]) if args.get("path") else None
        result = self.run("save" + ((" " + quote_token(path)) if path else ""), ctx)
        if path:
            self.level_dir = os.path.dirname(path)
        return result

    @tool("level_save_copy", "Save a copy of the level to path; the open level keeps its file name.",
          schema({"path": PATH}, ["path"]))
    def level_save_copy(self, args, ctx):
        return self.run("save-copy " + quote_token(self.full_path(args["path"])), ctx)

    @tool("level_info", "Describe the open level: file, package, object counts by type, pathfind sectors, "
          "and its bounds (min, max, centre, and a camera and target for render_view that shows the whole map).",
          schema(), read_only=True)
    def level_info(self, args, ctx):
        info = self.run("describe", ctx)
        try:
            bounds = self.run("bounds", ctx)
        except ToolError:
            bounds = None
        if isinstance(info, dict) and bounds is not None:
            info["bounds"] = bounds
        return info

    @tool("level_check", "Run Check Level: missing presets, duplicate IDs and objects, bad positions, missing "
          "pathfind or VIS data. Returns the problems (errors make no tool error here).",
          schema({"report_path": PATH}), read_only=True)
    def level_check(self, args, ctx):
        command = "check"
        if args.get("report_path"):
            command += " " + quote_token(self.full_path(args["report_path"]))
        try:
            return {"problems": self.run(command, ctx), "errors": 0}
        except ToolError as error:
            text = str(error)
            if "errors" not in text:
                raise
            report = os.path.join(self.link.serve_out, "check.json")
            try:
                self.run("check " + quote_token(report), ctx)
            except ToolError:
                pass
            with open(report, "r", encoding="latin-1") as file:
                problems = json.load(file)
            return {"problems": problems,
                    "errors": sum(1 for p in problems if p.get("severity") == "error")}

    @tool("level_export", "Export: 'game' (the .ldd/.lsd files the game loads), 'json' (one object per "
          "line, diff-friendly), 'pathfind' or 'vis' data.",
          schema({"kind": {"type": "string", "enum": ["game", "json", "pathfind", "vis"]}, "path": PATH},
                 ["kind", "path"]))
    def level_export(self, args, ctx):
        command = {"game": "export-game", "json": "export-json", "pathfind": "export-pathfind",
                   "vis": "export-vis"}[args["kind"]]
        path = self.full_path(args["path"])
        self.run(command + " " + quote_token(path), ctx)
        return {"exported": args["kind"], "path": path}


    @tool("objects_list", "List objects in the level (id, name, type, preset, position). Filter by type "
          "(terrain, tile, object, zone, waypath, sound, spawner, vis_point, pathfind_start, building, ...), "
          "name or preset text; paged with offset and limit.",
          schema({"type": {"type": "string"}, "contains": {"type": "string"},
                  "offset": {"type": "integer", "minimum": 0}, "limit": {"type": "integer", "minimum": 1}}),
          read_only=True)
    def objects_list(self, args, ctx):
        command = "list" + ((" " + quote_token(args["type"])) if args.get("type") else "")
        objects = self.run(command, ctx) or []
        text = (args.get("contains") or "").lower()
        if text:
            objects = [o for o in objects if text in json.dumps(o).lower()]
        offset = args.get("offset", 0)
        limit = args.get("limit", 200)
        return {"total": len(objects), "offset": offset, "objects": objects[offset:offset + limit]}

    @tool("object_get", "Everything about one object (by node ID or name).",
          schema({"id": {"type": ["integer", "string"]}}, ["id"]), read_only=True)
    def object_get(self, args, ctx):
        return self.run("describe " + quote_token(args["id"]), ctx)

    @tool("object_place", "Place a preset (name or ID) at x y z with an optional heading in degrees. Undoable.",
          schema({"preset": {"type": ["string", "integer"]}, "x": NUM, "y": NUM, "z": NUM, "heading_deg": NUM},
                 ["preset", "x", "y", "z"]))
    def object_place(self, args, ctx):
        command = "place %s %s %s %s" % (quote_token(args["preset"]), number(args["x"], "x"),
                                         number(args["y"], "y"), number(args["z"], "z"))
        if "heading_deg" in args:
            command += " " + number(args["heading_deg"], "heading_deg")
        return self.run(command, ctx)

    @tool("objects_move", "Move objects by an offset. Undoable.",
          schema({"ids": IDS, "dx": NUM, "dy": NUM, "dz": NUM}, ["ids", "dx", "dy", "dz"]))
    def objects_move(self, args, ctx):
        command = "move %s %s %s %s" % (number(args["dx"], "dx"), number(args["dy"], "dy"),
                                        number(args["dz"], "dz"), " ".join(quote_token(i) for i in args["ids"]))
        self.run(command, ctx)
        return {"moved": len(args["ids"])}

    @tool("object_set_position", "Put one object at x y z (and optionally a heading in degrees). Undoable.",
          schema({"id": {"type": ["integer", "string"]}, "x": NUM, "y": NUM, "z": NUM, "heading_deg": NUM},
                 ["id", "x", "y", "z"]))
    def object_set_position(self, args, ctx):
        command = "set-position %s %s %s %s" % (quote_token(args["id"]), number(args["x"], "x"),
                                                number(args["y"], "y"), number(args["z"], "z"))
        if "heading_deg" in args:
            command += " " + number(args["heading_deg"], "heading_deg")
        return self.run(command, ctx)

    @tool("object_rename", "Rename an object. Undoable.",
          schema({"id": {"type": ["integer", "string"]}, "name": {"type": "string"}}, ["id", "name"]))
    def object_rename(self, args, ctx):
        self.run("rename %s %s" % (quote_token(args["id"]), quote_token(args["name"])), ctx)
        return {"renamed": args["id"], "name": args["name"]}

    @tool("object_comment", "Set an object's comments. Undoable.",
          schema({"id": {"type": ["integer", "string"]}, "text": {"type": "string"}}, ["id", "text"]))
    def object_comment(self, args, ctx):
        self.run("comment %s %s" % (quote_token(args["id"]), quote_token(args["text"])), ctx)
        return {"commented": args["id"]}

    @tool("objects_delete", "Delete objects. Undoable.", schema({"ids": IDS}, ["ids"]), destructive=True)
    def objects_delete(self, args, ctx):
        return {"deleted": self.run("delete " + " ".join(quote_token(i) for i in args["ids"]), ctx)}

    @tool("objects_drop", "Drop objects onto the surface below them, optionally aligned to it. Undoable.",
          schema({"ids": IDS, "align": {"type": "boolean"}}, ["ids"]))
    def objects_drop(self, args, ctx):
        command = "drop " + " ".join(quote_token(i) for i in args["ids"])
        if args.get("align"):
            command += " align"
        self.run(command, ctx)
        return {"dropped": len(args["ids"])}

    @tool("objects_select", "Select objects in the editor (useful before rendering).",
          schema({"ids": IDS}, ["ids"]))
    def objects_select(self, args, ctx):
        self.run("select " + " ".join(quote_token(i) for i in args["ids"]), ctx)
        return {"selected": len(args["ids"])}

    @tool("undo", "Undo object edits (place, move, delete, rename, ...).",
          schema({"steps": {"type": "integer", "minimum": 1}}))
    def undo(self, args, ctx):
        steps = args.get("steps", 1)
        for _ in range(steps):
            self.run("undo", ctx)
        return {"undone": steps}

    @tool("redo", "Redo object edits.", schema({"steps": {"type": "integer", "minimum": 1}}))
    def redo(self, args, ctx):
        steps = args.get("steps", 1)
        for _ in range(steps):
            self.run("redo", ctx)
        return {"redone": steps}


    @tool("presets_list", "Find presets whose name or class contains text (id, name, class, parent).",
          schema({"contains": {"type": "string"}, "limit": {"type": "integer", "minimum": 1}}), read_only=True)
    def presets_list(self, args, ctx):
        command = "presets %s %d" % (quote_token(args.get("contains", "")), args.get("limit", 200))
        return self.run(command, ctx)

    @tool("preset_get", "One preset with all its parameters (values, types, enum choices, scripts).",
          schema({"preset": {"type": ["string", "integer"]}}, ["preset"]), read_only=True)
    def preset_get(self, args, ctx):
        return self.run("preset " + quote_token(args["preset"]), ctx)

    @tool("preset_set", "Change one preset parameter (by name or index). Values: numbers, true/false, text, "
          "'x y z' for vectors and colours, degrees for angles, enum name or value, preset name or ID for "
          "definition references. Objects using the preset are rebuilt. Undo with preset_undo.",
          schema({"preset": {"type": ["string", "integer"]}, "parameter": {"type": ["string", "integer"]},
                  "value": {"type": ["string", "number", "boolean"]}}, ["preset", "parameter", "value"]))
    def preset_set(self, args, ctx):
        value = args["value"]
        if isinstance(value, bool):
            value = "true" if value else "false"
        return self.run("set-preset %s %s %s" % (quote_token(args["preset"]), quote_token(args["parameter"]),
                                                 quote_token(value)), ctx)

    @tool("preset_undo", "Undo the last preset_set.", schema())
    def preset_undo(self, args, ctx):
        return self.run("preset-undo", ctx)

    @tool("preset_redo", "Redo the last undone preset_set.", schema())
    def preset_redo(self, args, ctx):
        return self.run("preset-redo", ctx)

    @tool("presets_save", "Write changed presets to the mod package (objects.ddb and the level's temporary "
          "presets).", schema(), destructive=True)
    def presets_save(self, args, ctx):
        return {"saved": self.run("save-presets", ctx)}

    @tool("presets_missing_models", "List presets that cannot be placed because their model is in none of the "
          "game archives (always.dat, always2.dat, the mix files). Optional name filter. Loads many models, so "
          "it can take a minute; reports progress.",
          schema({"name_contains": {"type": "string"}}), read_only=True, long_running=True)
    def presets_missing_models(self, args, ctx):
        command = "missing-models"
        if args.get("name_contains"):
            command += " " + quote_token(args["name_contains"])
        return self.run(command, ctx)


    @tool("pathfind_generate", "Generate pathfind data (sectors and portals). Long; reports progress; can be "
          "cancelled.", schema(), long_running=True)
    def pathfind_generate(self, args, ctx):
        return self.run("pathfind", ctx)

    @tool("vis_generate", "Generate VIS: reset, uniform samples at the granularity (metres, default 1), "
          "manual and light VIS, as VIS > Generate does. Long; reports progress; can be cancelled.",
          schema({"granularity": {"type": "number", "exclusiveMinimum": 0}}), long_running=True)
    def vis_generate(self, args, ctx):
        return self.run("vis %s" % number(args.get("granularity", 1), "granularity"), ctx)

    @tool("vis_check", "VIS checker: bots on every walkable spot (spacing metres, default 4, needs pathfind) "
          "with the game's cameras; reports cameras that would miss objects and the worst spots. fix=true adds "
          "VIS samples until none fail (kept in <level>.visfix). Long; progress; can be cancelled.",
          schema({"spacing": {"type": "number", "minimum": 0.5}, "fix": {"type": "boolean"},
                  "rows": {"type": "integer", "minimum": 0}}), long_running=True)
    def vis_check(self, args, ctx):
        command = "vis-check %s" % number(args.get("spacing", 4), "spacing")
        if args.get("fix"):
            command += " fix"
        command += " %d" % args.get("rows", 20)
        return self.run(command, ctx)


    @tool("render_view", "Render the editor's 3D view and return the picture. Optionally from a camera "
          "position looking at a target (the editor's camera is put back afterwards); level_info's bounds "
          "give a camera and target that show the whole map. JPEG unless format is png or path ends in .png.",
          schema({"camera": VEC, "target": VEC, "path": PATH,
                  "format": {"type": "string", "enum": ["jpeg", "png"]}}), read_only=True)
    def render_view(self, args, ctx):
        if ("camera" in args) != ("target" in args):
            raise ToolError("give both camera and target, or neither")
        if not self.link.is_running():
            self.link.start()
        if args.get("path"):
            path = self.full_path(args["path"])
        else:
            extension = "png" if args.get("format") == "png" else "jpg"
            path = os.path.join(self.link.serve_out, "view-%d.%s" % (int(time.time() * 1000), extension))
        command = "render " + quote_token(path)
        if "camera" in args:
            command += " " + " ".join(number(v, "camera") for v in args["camera"])
            command += " " + " ".join(number(v, "target") for v in args["target"])
        self.run(command, ctx)
        with open(path, "rb") as file:
            data = file.read()
        info = {"path": path, "bytes": len(data)}
        mime = {".png": "image/png", ".jpg": "image/jpeg", ".jpeg": "image/jpeg",
                ".bmp": "image/bmp"}.get(os.path.splitext(path)[1].lower(), "image/png")
        if len(data) > MAX_INLINE_IMAGE:
            info["note"] = "the picture is too large to return inline; it was saved to path (use JPEG)"
            return {"_content": [{"type": "text", "text": json.dumps(info)}]}
        return {"_content": [
            {"type": "image", "data": base64.b64encode(data).decode("ascii"), "mimeType": mime},
            {"type": "text", "text": json.dumps(info)}]}


    @tool("strings_export", "Export the strings table for translation as UTF-8 CSV.",
          schema({"path": PATH, "language": {"type": "integer", "minimum": 0}}, ["path"]))
    def strings_export(self, args, ctx):
        path = self.full_path(args["path"])
        self.run("export-strings %s %d" % (quote_token(path), args.get("language", 1)), ctx)
        return {"path": path}

    @tool("strings_import", "Import translated strings from a CSV made by strings_export.",
          schema({"path": PATH, "language": {"type": "integer", "minimum": 0}}, ["path"]), destructive=True)
    def strings_import(self, args, ctx):
        path = self.full_path(args["path"], existing=True)
        self.run("import-strings %s %d" % (quote_token(path), args.get("language", 1)), ctx)
        return {"imported": path}



class CallContext:
    def __init__(self, server, request_id, progress_token):
        self.server = server
        self.request_id = request_id
        self.progress_token = progress_token
        self.cancel = threading.Event()
        self.last = 0.0

    def progress(self, event):
        if self.progress_token is None:
            return
        fraction = event.get("fraction")
        params = {"progressToken": self.progress_token,
                  "progress": round(fraction * 100.0, 1) if isinstance(fraction, (int, float)) else 0,
                  "message": event.get("stage", "")}
        if isinstance(fraction, (int, float)):
            params["total"] = 100
        self.server.send({"jsonrpc": "2.0", "method": "notifications/progress", "params": params})


class Server:
    def __init__(self, config):
        self.link = EditorLink(config)
        self.tools = Tools(self.link)
        self.by_name = {t["name"]: t for t in TOOLS}
        self.out_lock = threading.Lock()
        self.work = queue.Queue()
        self.active = {}
        self.active_lock = threading.Lock()
        self.worker = threading.Thread(target=self.work_loop, daemon=True)
        self.worker.start()

    def send(self, message):
        data = json.dumps(message, separators=(",", ":"))
        with self.out_lock:
            sys.stdout.write(data + "\n")
            sys.stdout.flush()

    def reply(self, request_id, result=None, error=None):
        message = {"jsonrpc": "2.0", "id": request_id}
        if error is not None:
            message["error"] = error
        else:
            message["result"] = result
        self.send(message)

    def work_loop(self):
        while True:
            request_id, name, args, ctx = self.work.get()
            try:
                self.reply(request_id, self.call_tool(name, args, ctx))
            except Exception:
                log(traceback.format_exc())
                self.reply(request_id, {"content": [{"type": "text", "text": "internal error"}], "isError": True})
            finally:
                with self.active_lock:
                    self.active.pop(request_id, None)

    def call_tool(self, name, args, ctx):
        entry = self.by_name.get(name)
        if entry is None:
            return {"content": [{"type": "text", "text": "unknown tool " + name}], "isError": True}
        try:
            if ctx.cancel.is_set():
                raise ToolError("cancelled")
            result = entry["function"](self.tools, args or {}, ctx)
        except ToolError as error:
            return {"content": [{"type": "text", "text": str(error)}], "isError": True}
        if isinstance(result, dict) and "_content" in result:
            return {"content": result["_content"]}
        text = result if isinstance(result, str) else json.dumps(result, indent=1)
        return {"content": [{"type": "text", "text": text}],
                **({"structuredContent": result} if isinstance(result, dict) else {})}

    def handle(self, message):
        method = message.get("method")
        request_id = message.get("id")
        params = message.get("params") or {}

        if method == "initialize":
            wanted = params.get("protocolVersion")
            version = wanted if wanted in PROTOCOL_VERSIONS else PROTOCOL_VERSIONS[0]
            self.reply(request_id, {
                "protocolVersion": version,
                "capabilities": {"tools": {"listChanged": False}},
                "serverInfo": {"name": SERVER_NAME, "version": SERVER_VERSION},
                "instructions": "Drives the Renegade Level Editor. Open a level with level_open first. Objects "
                                "are addressed by node ID. Object edits undo with undo, preset edits with "
                                "preset_undo. Nothing is written to disk until level_save, level_save_copy, "
                                "presets_save or an export."})
        elif method == "ping":
            self.reply(request_id, {})
        elif method == "tools/list":
            self.reply(request_id, {"tools": [{k: t[k] for k in ("name", "description", "inputSchema",
                                                                 "annotations")} for t in TOOLS]})
        elif method == "tools/call":
            meta = params.get("_meta") or {}
            ctx = CallContext(self, request_id, meta.get("progressToken"))
            with self.active_lock:
                self.active[request_id] = ctx
            self.work.put((request_id, params.get("name"), params.get("arguments") or {}, ctx))
        elif method == "notifications/cancelled":
            with self.active_lock:
                ctx = self.active.get(params.get("requestId"))
            if ctx is not None:
                ctx.cancel.set()
        elif method is not None and method.startswith("notifications/"):
            pass
        elif request_id is not None:
            self.reply(request_id, error={"code": -32601, "message": "method not found: %s" % method})

    def serve(self):
        for line in sys.stdin:
            line = line.strip()
            if not line:
                continue
            try:
                message = json.loads(line)
            except ValueError:
                self.reply(None, error={"code": -32700, "message": "parse error"})
                continue
            for item in (message if isinstance(message, list) else [message]):
                try:
                    self.handle(item)
                except Exception:
                    log(traceback.format_exc())
                    if isinstance(item, dict) and item.get("id") is not None:
                        self.reply(item["id"], error={"code": -32603, "message": "internal error"})
        self.link.stop()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--exe", default=os.environ.get("LEVELEDIT_EXE"))
    parser.add_argument("--data", default=os.environ.get("LEVELEDIT_DATA"))
    parser.add_argument("--package", default=os.environ.get("LEVELEDIT_PACKAGE"))
    parser.add_argument("--threads", type=int, default=int(os.environ.get("LEVELEDIT_THREADS", "0")))
    parser.add_argument("--workdir", default=os.environ.get("LEVELEDIT_WORKDIR",
                                                            os.path.join(os.getcwd(), ".leveledit-mcp")))
    parser.add_argument("--start-timeout", type=int, default=300)
    config = parser.parse_args(argv)
    config.workdir = os.path.abspath(config.workdir)
    if config.exe:
        config.exe = os.path.abspath(config.exe)
    if config.data:
        config.data = os.path.abspath(config.data)
    os.makedirs(config.workdir, exist_ok=True)
    if sys.platform != "win32":
        log("the Level Editor only runs on Windows")
    sys.stdin.reconfigure(encoding="utf-8")
    sys.stdout.reconfigure(encoding="utf-8", newline="\n")
    Server(config).serve()


if __name__ == "__main__":
    main()
