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
priority. It can run while the game is running.
"""

import argparse
import base64
import json
import os
import queue
import subprocess
import sys
import threading
import time
import traceback

SERVER_NAME = "renegade-leveledit"
SERVER_VERSION = "0.1.0"
PROTOCOL_VERSIONS = ("2025-06-18", "2025-03-26", "2024-11-05")


class ToolError(Exception):
    """An error reported to the client as a tool result with isError set."""


def log(text):
    sys.stderr.write("[leveledit-mcp] %s\n" % text)
    sys.stderr.flush()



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
        if os.environ.get("LEVELEDIT_HIDDEN"):
            args.append("-hidden")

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

    def stop(self, discard_presets=False, final=False):
        """Closes the editor. It saves changed presets first; when that fails it stays open and this raises
        (final: nobody is left to tell, so the editor is left with its own message)."""
        result = None
        if self.is_running():
            try:
                result = self.call("quit discard" if discard_presets else "quit", timeout=300)
            except ToolError as error:
                if self.is_running() and "could not save" in str(error):
                    if not final:
                        raise ToolError(str(error).replace('"quit discard" closes it', "editor_stop with discard_presets closes it"))
                    log(str(error))
                    self.close_pipe()
                    return None
            try:
                self.process.wait(timeout=30)
            except subprocess.TimeoutExpired:
                self.kill()
        self.close_pipe()
        self.process = None
        return result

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
                    notes = message.get("notes") or []
                    if message.get("ok"):
                        result = message.get("result")
                        if notes:
                            result = dict(result, notes=notes) if isinstance(result, dict) else {"result": result, "notes": notes}
                        return result
                    text = message.get("error", "failed")
                    raise ToolError("\n".join(["%s: %s" % (command.split(" ", 1)[0], text)] + [n for n in notes if n not in text]))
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
ID = {"type": ["integer", "string"], "description": "Node ID or name"}
LOOK_IN = {"type": "string", "enum": ["names", "scripts", "models", "comments", "all"]}
TIME = {"type": ["number", "string"]}
PAIR = {"type": "array", "items": {"type": "number"}, "minItems": 2, "maxItems": 2}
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


    @tool("editor_start", "Start the Level Editor (minimised, muted, no focus). Works while the game runs. "
          "Optional: a mod package name and a thread count for pathfind and VIS.",
          schema({"package": {"type": "string"}, "threads": {"type": "integer", "minimum": 1}}))
    def editor_start(self, args, ctx):
        if self.link.is_running():
            return {"already_running": True, "status": self.link.call("status")}
        return self.link.start(args.get("package"), args.get("threads"))

    @tool("editor_stop", "Close the Level Editor. Changed presets are saved first; changes to the level that were not "
          "saved are lost, so call level_save before. When the presets cannot be saved the editor stays open. "
          "discard_presets: close without saving them.",
          schema({"discard_presets": {"type": "boolean"}}), destructive=True)
    def editor_stop(self, args, ctx):
        result = self.link.stop(discard_presets=bool(args.get("discard_presets")))
        return dict(result if isinstance(result, dict) else {}, stopped=True)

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
        if line.lstrip(' \t"').lower().startswith("library-"):
            raise ToolError("use the library_ tools for the asset library")
        return self.run(line, ctx)


    @tool("level_open", "Open a level (.lvl) as File > Open does. Returns object counts and pathfind state.",
          schema({"path": PATH}, ["path"]))
    def level_open(self, args, ctx):
        path = self.full_path(args["path"], existing=True)
        result = self.run("open " + quote_token(path), ctx)
        self.level_dir = os.path.dirname(path)
        return result

    @tool("level_import_mix",
          "Make a level (.lvl) from an exported map (.mix) whose .lvl is missing, and open it. Copies the map's files "
          "to the mod's Imported folder and adds its presets as temporary presets. Returns what came back and what did not. "
          "A map can be in several files: the shared .mix with its models is found by itself (parts_found) beside the map or "
          "in the game's download folder (ttfs), and a map whose files are loose there is imported from its .lsd.",
          schema({"path": PATH,
                  "with": {"type": "array", "items": PATH,
                           "description": "Other .mix files that hold models and textures the map uses. Only when the search found the wrong file or nothing."},
                  "level": {"type": "string", "description": "Name of the new level (default: the map's name). Fails if it exists."}},
                 ["path"]), long_running=True)
    def level_import_mix(self, args, ctx):
        line = "import-mix " + quote_token(self.full_path(args["path"], existing=True))
        for other in args.get("with") or []:
            line += " " + quote_token("with=" + self.full_path(other, existing=True))
        if args.get("level"):
            line += " " + quote_token("level=" + args["level"])
        result = self.run(line, ctx)
        self.level_dir = os.path.dirname(result["level"])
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

    @tool("level_check", "Run Check Level: missing presets, models, textures, sounds, scripts and include files, "
          "script parameters with IDs of objects that are gone, duplicate IDs and objects, bad positions, start points, "
          "buildings, purchase terminals, map settings, missing pathfind or missing or old VIS data. Returns the problems (errors make no tool error here).",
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
        report = self.run(command + " " + quote_token(path), ctx)
        result = {"exported": args["kind"], "path": path}
        if isinstance(report, dict):
            result["report"] = report
        return result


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

    @tool("object_footprint",
          "A building's or model's outline on the ground, measured from its geometry (instant, no picture): center, "
          "size [long side, short side, height], long_axis, the 4 corners, base_z and top_z, each side's outward "
          "direction and middle point, and the doors with the side they are on. front is the entrance side (the "
          "vehicle door for factories, otherwise the side with the most doors; front.why says \"unsure\" when two "
          "sides have as many doors, and front is null for terrain). Use this, not render_view, to find "
          "which way a building faces, where its corners or entrance are, or how big it is.",
          schema({"id": {"type": ["integer", "string"]}}, ["id"]), read_only=True)
    def object_footprint(self, args, ctx):
        return self.run("footprint " + quote_token(args["id"]), ctx)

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


    @tool("presets_list", "Find presets whose name or class contains text (id, name, class, parent). With look_in "
          "the text is looked for in their scripts and script parameters, models, comments or all of these.",
          schema({"contains": {"type": "string"}, "limit": {"type": "integer", "minimum": 1}, "look_in": LOOK_IN}),
          read_only=True)
    def presets_list(self, args, ctx):
        command = "presets %s %d in=%s" % (quote_token(args.get("contains", "")), args.get("limit", 200),
                                           args.get("look_in", "names"))
        return self.run(command, ctx)

    @tool("preset_get", "One preset with all its parameters (values, types, enum choices, scripts) and "
          "its physics settings, which hold its model.",
          schema({"preset": {"type": ["string", "integer"]}}, ["preset"]), read_only=True)
    def preset_get(self, args, ctx):
        return self.run("preset " + quote_token(args["preset"]), ctx)

    @tool("preset_set", "Change one preset parameter (by name or index). Values: numbers, true/false, text, "
          "'x y z' for vectors and colours, degrees for angles, enum name or value, preset name or ID for "
          "definition references. Physics settings are phys.<name>: the model is phys.ModelName. Objects using "
          "the preset are rebuilt. Undo with preset_undo.",
          schema({"preset": {"type": ["string", "integer"]}, "parameter": {"type": ["string", "integer"]},
                  "value": {"type": ["string", "number", "boolean"]}}, ["preset", "parameter", "value"]))
    def preset_set(self, args, ctx):
        value = args["value"]
        if isinstance(value, bool):
            value = "true" if value else "false"
        return self.run("set-preset %s %s %s" % (quote_token(args["preset"]), quote_token(args["parameter"]),
                                                 quote_token(value)), ctx)

    @tool("preset_undo", "Undo the last preset change: a value, or making, deleting or renaming a preset. "
          "Files stay on disk.", schema())
    def preset_undo(self, args, ctx):
        return self.run("preset-undo", ctx)

    @tool("preset_redo", "Redo the last undone preset change.", schema())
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


    def id_list(self, ids):
        return " ".join(quote_token(i) for i in ids)

    def vec(self, value, name):
        return " ".join(number(v, name) for v in value)


    @tool("object_scripts", "List the scripts on an object, with their parameters.",
          schema({"id": ID}, ["id"]), read_only=True)
    def object_scripts(self, args, ctx):
        return self.run("scripts " + quote_token(args["id"]), ctx)

    @tool("object_add_script", "Add a script to an object. params: one comma-separated string in the "
          "script's own parameter order.",
          schema({"id": ID, "script": {"type": "string"}, "params": {"type": "string"}}, ["id", "script"]))
    def object_add_script(self, args, ctx):
        command = "add-script %s %s" % (quote_token(args["id"]), quote_token(args["script"]))
        if args.get("params"):
            command += " " + quote_token(args["params"])
        return self.run(command, ctx)

    @tool("object_set_script", "Change the parameters of one of an object's scripts (by index from "
          "object_scripts, or by name). params: one comma-separated string in the script's order.",
          schema({"id": ID, "script": {"type": ["integer", "string"]}, "params": {"type": "string"}},
                 ["id", "script", "params"]))
    def object_set_script(self, args, ctx):
        return self.run("set-script %s %s %s" % (quote_token(args["id"]), quote_token(args["script"]),
                                                  quote_token(args["params"])), ctx)

    @tool("object_remove_script", "Remove one script (by index or name) from an object.",
          schema({"id": ID, "script": {"type": ["integer", "string"]}}, ["id", "script"]), destructive=True)
    def object_remove_script(self, args, ctx):
        return self.run("remove-script %s %s" % (quote_token(args["id"]), quote_token(args["script"])), ctx)

    @staticmethod
    def settings(args, leave_out=()):
        """The arguments as name=value words, as the scatter and bulk- commands take them."""
        def flat(value, name):
            if isinstance(value, list):
                return ",".join(flat(item, name) for item in value)
            return number(value, name)

        words = []
        for name, value in args.items():
            if name in leave_out:
                continue
            key = {"presets": "preset", "types": "type"}.get(name, name)
            if name in ("presets", "types", "ids", "on", "avoid"):
                words += [quote_token("%s=%s" % (key, item)) for item in (value if isinstance(value, list) else [value])]
            elif isinstance(value, bool):
                words.append("%s=%s" % (key, "true" if value else "false"))
            elif isinstance(value, str):
                words.append(quote_token("%s=%s" % (key, value)))
            else:
                words.append("%s=%s" % (key, flat(value, name)))
        return "".join(" " + word for word in words)

    BOOL = {"type": "boolean"}
    COUNT = {"type": "integer", "minimum": 0}
    NAMES = {"type": "array", "items": {"type": ["string", "integer"]}, "minItems": 1}
    LIST = {"type": "array", "items": {"type": "string"}, "minItems": 1}
    ONTO = {"type": "string", "enum": ["ground", "anything"]}
    AREA = {"box": {"type": "array", "items": {"type": "number"}, "minItems": 4, "maxItems": 4, "description": "[x1,y1,x2,y2]"},
            "circle": {"type": "array", "items": {"type": "number"}, "minItems": 3, "maxItems": 3, "description": "[x,y,radius]"},
            "polygon": {"type": "array", "items": PAIR, "minItems": 3, "description": "[[x,y],...]"},
            "z": {"type": "array", "items": {"type": "number"}, "minItems": 2, "maxItems": 2, "description": "[lowest,highest]"}}
    WHICH = dict(AREA, presets=NAMES, types=LIST, ids=NAMES, selected=BOOL, all=BOOL)

    @tool("objects_scatter", "Place many objects on the ground at once: trees, rocks, props. presets are taken in turn at random "
          "(weights: one number for each), count of them inside box, circle or polygon, at random headings (or heading), at least "
          "spacing metres apart (default 2) and clear metres from the boxes of other objects (default 0.5). They go on the first "
          "ground from above; what stands on it is not ground, but buildings that are part of the terrain model are: leave those out "
          "with avoid, or name the ground with on. Both take names of terrain meshes, * for any text (on_parts in the answer shows "
          "the names). z keeps them between two heights, for example above the water; max_slope in degrees (default 45); offset "
          "lowers (below 0) or lifts them; align tilts them with the ground. The same seed gives the same places. One undo step for all.",
          schema(dict(AREA, presets=NAMES, count={"type": "integer", "minimum": 1}, weights={"type": "array", "items": NUM},
                      spacing=NUM, clear=NUM, max_slope=NUM, on=LIST, avoid=LIST, heading=NUM, offset=NUM, align=BOOL, seed=COUNT),
                 ["presets", "count"]))
    def objects_scatter(self, args, ctx):
        return self.run("scatter" + self.settings(args), ctx)

    @tool("objects_batch", "Do one thing to many objects without listing them. Which ones: presets (names, or masks such as palm*), "
          "types (tile, object, spawner, ...), box, circle, polygon or z (where they stand), ids (also ranges such as \"1200-1450\"), "
          "selected, or all=true; an object has to fit everything you give. action: list (how many, of which presets, IDs; limit adds "
          "that many positions), select, delete, move (dx, dy, dz; drop=true puts them on the ground after it), drop (onto the ground, "
          "up or down; other objects are not ground unless onto=anything), turn (heading, or a random one each). For drop: offset "
          "lowers or lifts, align tilts with the ground, and the ground is looked for from up metres above each object (default 50; "
          "use 1 under a roof or in a tunnel). One undo step for each call.",
          schema(dict(WHICH, action={"type": "string", "enum": ["list", "select", "delete", "move", "drop", "turn"]}, dx=NUM, dy=NUM,
                      dz=NUM, drop=BOOL, offset=NUM, align=BOOL, up=NUM, onto=ONTO, heading=NUM, seed=COUNT, limit=COUNT), ["action"]),
          destructive=True)
    def objects_batch(self, args, ctx):
        if args["action"] not in ("list", "select", "delete", "move", "drop", "turn"):
            raise ToolError("action must be list, select, delete, move, drop or turn")
        return self.run("bulk-%s%s" % (args["action"], self.settings(args, ("action",))), ctx)

    @tool("objects_check", "Check whether objects stand on the ground: how many float, are buried or have no ground below, and the "
          "worst ones. Which objects: as in objects_batch. tolerance in metres (default 0.5); spacing also lists pairs closer than "
          "that; fix=true puts the wrong ones on the ground (one undo step). Use it after terrain edits, instead of pictures.",
          schema(dict(WHICH, tolerance=NUM, spacing=NUM, offset=NUM, up=NUM, onto=ONTO, fix=BOOL, limit=COUNT)))
    def objects_check(self, args, ctx):
        return self.run("bulk-check" + self.settings(args), ctx)

    @tool("objects_duplicate", "Copy objects (with their scripts and settings), offset by dx dy dz. "
          "Returns the new IDs. Undoable.",
          schema({"ids": IDS, "dx": NUM, "dy": NUM, "dz": NUM}, ["ids", "dx", "dy", "dz"]))
    def objects_duplicate(self, args, ctx):
        return self.run("duplicate %s %s %s %s" % (number(args["dx"], "dx"), number(args["dy"], "dy"),
                                                   number(args["dz"], "dz"), self.id_list(args["ids"])), ctx)

    @tool("objects_lock", "Lock or unlock objects (locked objects cannot be moved in the 3D view).",
          schema({"ids": IDS, "locked": {"type": "boolean"}}, ["ids", "locked"]))
    def objects_lock(self, args, ctx):
        return self.run("%s %s" % ("lock" if args["locked"] else "unlock", self.id_list(args["ids"])), ctx)

    @tool("objects_replace", "Replace objects with another preset at the same positions, keeping their "
          "scripts. The new objects get new IDs (returned).",
          schema({"ids": IDS, "preset": ID}, ["ids", "preset"]), destructive=True)
    def objects_replace(self, args, ctx):
        return self.run("replace %s %s" % (quote_token(args["preset"]), self.id_list(args["ids"])), ctx)

    @tool("objects_select_same", "Select every object made from the same preset as an object (or from a "
          "preset given by name). Returns the IDs.",
          schema({"id_or_preset": ID}, ["id_or_preset"]))
    def objects_select_same(self, args, ctx):
        return self.run("select-same " + quote_token(args["id_or_preset"]), ctx)

    @tool("zone_set_size", "Set a zone's size in metres (full width, depth and height around its centre).",
          schema({"id": ID, "size": VEC}, ["id", "size"]))
    def zone_set_size(self, args, ctx):
        return self.run("zone-size %s %s" % (quote_token(args["id"]), self.vec(args["size"], "size")), ctx)

    @tool("building_points", "List a building controller's points: a refinery's dock point (where the "
          "harvester unloads, backing in along the point's X axis), or a war factory's or airstrip's "
          "vehicle creation point.",
          schema({"id": ID}, ["id"]), read_only=True)
    def building_points(self, args, ctx):
        return self.run("points " + quote_token(args["id"]), ctx)

    @tool("building_add_point", "Add a point to a refinery, war factory or airstrip controller at x y z "
          "with a heading in degrees.",
          schema({"id": ID, "position": VEC, "heading_deg": NUM}, ["id", "position"]))
    def building_add_point(self, args, ctx):
        return self.run("add-point %s %s %s" % (quote_token(args["id"]), self.vec(args["position"], "position"),
                                                number(args.get("heading_deg", 0), "heading_deg")), ctx)

    @tool("building_move_point", "Move a building controller's point (number from building_points, from 0).",
          schema({"id": ID, "point": {"type": "integer", "minimum": 0}, "position": VEC, "heading_deg": NUM},
                 ["id", "point", "position"]))
    def building_move_point(self, args, ctx):
        return self.run("move-point %s %d %s %s" % (quote_token(args["id"]), args["point"],
                                                    self.vec(args["position"], "position"),
                                                    number(args.get("heading_deg", 0), "heading_deg")), ctx)

    @tool("building_remove_point", "Remove a building controller's point (number from building_points).",
          schema({"id": ID, "point": {"type": "integer", "minimum": 0}}, ["id", "point"]), destructive=True)
    def building_remove_point(self, args, ctx):
        return self.run("remove-point %s %d" % (quote_token(args["id"]), args["point"]), ctx)

    @tool("waypath_create", "Create a waypath through world points (Z up). flags replace the preset's flags: "
          "two_way, looping, human, ground_vehicle, flying_vehicle, innate_pathfind. Undo removes it.",
          schema({"points": {"type": "array", "items": VEC, "minItems": 2},
                  "preset": ID,
                  "flags": {"type": "array", "items": {"type": "string", "enum": [
                      "two_way", "looping", "human", "ground_vehicle", "flying_vehicle", "innate_pathfind"]}}},
                 ["points"]))
    def waypath_create(self, args, ctx):
        preset = args.get("preset")
        if preset is None:
            found = self.run("presets waypath 50", ctx) or {}
            for entry in found.get("presets", []):
                if "waypath" in str(entry.get("class", "")).lower():
                    preset = entry.get("id", entry.get("name"))
                    break
            if preset is None:
                raise ToolError("no waypath preset was found; give one with preset")
        command = "waypath " + quote_token(preset)
        if args.get("flags") is not None:
            command += " flags=" + ",".join(args["flags"])
        for point in args["points"]:
            command += " " + self.vec(point, "point")
        return self.run(command, ctx)


    @tool("ids_check", "List objects whose IDs collide with another object's.", schema(), read_only=True)
    def ids_check(self, args, ctx):
        return self.run("check-ids", ctx)

    @tool("ids_fix", "Give new IDs to objects whose IDs collide (unimportant: Remap Unimportant IDs, only "
          "objects nothing refers to).",
          schema({"unimportant": {"type": "boolean"}}), destructive=True)
    def ids_fix(self, args, ctx):
        return self.run("remap-unimportant-ids" if args.get("unimportant") else "fix-ids", ctx)

    @tool("ids_remap", "Give new IDs to the given objects. Scripts that refer to the old IDs are not changed.",
          schema({"ids": IDS}, ["ids"]), destructive=True)
    def ids_remap(self, args, ctx):
        return self.run("remap-ids " + self.id_list(args["ids"]), ctx)

    @tool("ids_start", "Get, or set, the first ID the editor uses for new objects (a range per mapper keeps "
          "IDs apart when several people work on one map).",
          schema({"start_id": {"type": "integer", "minimum": 0}}))
    def ids_start(self, args, ctx):
        return self.run("start-id" + ((" %d" % args["start_id"]) if "start_id" in args else ""), ctx)

    @tool("objects_export", "Export the level's dynamic objects (spawners, zones, waypaths, ...) or static "
          "objects (terrain, tiles, lights) to a file, as the File menu does.",
          schema({"kind": {"type": "string", "enum": ["dynamic", "static"]}, "path": PATH}, ["kind", "path"]))
    def objects_export(self, args, ctx):
        path = self.full_path(args["path"])
        self.run("export-objects %s %s" % (args["kind"], quote_token(path)), ctx)
        return {"path": path}

    @tool("objects_import", "Import dynamic or static objects from a file made by objects_export. A static "
          "import replaces the level's static objects.",
          schema({"kind": {"type": "string", "enum": ["dynamic", "static"]}, "path": PATH}, ["kind", "path"]),
          destructive=True, long_running=True)
    def objects_import(self, args, ctx):
        path = self.full_path(args["path"], existing=True)
        self.run("import-objects %s %s" % (args["kind"], quote_token(path)), ctx)
        return {"imported": path}

    @tool("tiles_export", "Write a text list of the level's tiles (preset, ID, position).",
          schema({"path": PATH}, ["path"]))
    def tiles_export(self, args, ctx):
        path = self.full_path(args["path"])
        result = self.run("export-tiles " + quote_token(path), ctx)
        if isinstance(result, dict):
            result["path"] = path
        return result


    @tool("preset_create", "Make a new preset. With parent: a child of that preset with a copy of all its settings "
          "and its own physics settings (beside puts it next to the parent instead of under it). With class: an "
          "empty one of that class with default settings (preset_classes lists them; physics picks its physics "
          "class). temporary: keep it in the level's own temporary presets, written to disk at once. Permanent "
          "presets are on disk only after presets_save. Undo with preset_undo.",
          schema({"name": {"type": "string"}, "parent": ID, "class": {"type": "string"},
                  "physics": {"type": "string"}, "beside": {"type": "boolean"},
                  "temporary": {"type": "boolean"}}, ["name"]))
    def preset_create(self, args, ctx):
        if ("parent" in args) == ("class" in args):
            raise ToolError("give either parent (a preset to copy) or class")
        if "parent" in args:
            command = "preset-add %s %s" % (quote_token(args["parent"]), quote_token(args["name"]))
        else:
            command = "preset-add-class %s %s" % (quote_token(args["class"]), quote_token(args["name"]))
            if args.get("physics"):
                command += " " + quote_token("physics=" + args["physics"])
        if args.get("temporary"):
            command += " temp"
        if args.get("beside") and "parent" in args:
            command += " sibling"
        return self.run(command, ctx)

    @tool("preset_classes", "The kinds of preset that preset_create class=... can make, with the physics classes each "
          "can have.", schema({"contains": {"type": "string"}}), read_only=True)
    def preset_classes(self, args, ctx):
        return self.run("preset-classes" + (" " + quote_token(args["contains"]) if args.get("contains") else ""), ctx)

    @tool("preset_rename", "Rename a preset. Placed objects and other presets keep pointing at it. Undo with "
          "preset_undo.", schema({"preset": ID, "new_name": {"type": "string"}}, ["preset", "new_name"]))
    def preset_rename(self, args, ctx):
        return self.run("preset-rename %s %s" % (quote_token(args["preset"]), quote_token(args["new_name"])), ctx)

    @tool("preset_uses", "What uses a preset: objects placed in the open level, child presets and other presets.",
          schema({"preset": ID}, ["preset"]), read_only=True)
    def preset_uses(self, args, ctx):
        return self.run("preset-uses " + quote_token(args["preset"]), ctx)

    @tool("preset_delete", "Delete a preset. Refused, with a list of what uses it, while anything does. force also "
          "deletes its child presets and the objects placed from them. preset_undo brings the presets back, then "
          "undo the objects.",
          schema({"preset": ID, "force": {"type": "boolean"}}, ["preset"]), destructive=True)
    def preset_delete(self, args, ctx):
        return self.run("preset-delete " + quote_token(args["preset"]) + (" force" if args.get("force") else ""), ctx)

    @tool("preset_files", "Every file a preset needs, followed all the way down: models and the models in them, "
          "textures, animations, skeletons, sounds, and those of the presets it refers to (weapons, ammo, "
          "explosions...). Says where each one is (the mod, or which game archive) or that it is missing. own_only "
          "leaves the other presets out.",
          schema({"preset": ID, "own_only": {"type": "boolean"}}, ["preset"]), read_only=True)
    def preset_files(self, args, ctx):
        return self.run("preset-files " + quote_token(args["preset"]) + (" deep=no" if args.get("own_only") else ""), ctx)

    @tool("presets_check_files", "Check all presets, or those with some text in their name, for missing models, "
          "textures, animations and sounds.",
          schema({"name_contains": {"type": "string"}, "limit": {"type": "integer", "minimum": 1}}),
          read_only=True, long_running=True)
    def presets_check_files(self, args, ctx):
        return self.run("preset-files-check %s %d" % (quote_token(args.get("name_contains", "")),
                                                      args.get("limit", 100)), ctx)

    @tool("preset_file_import", "Copy models (.w3d), textures (.tga, .dds) and sounds (.wav, .mp3) from anywhere on the "
          "PC into the mod; paths can be files or whole folders. Give a model's textures in the same call. They go "
          "to the mod's Imported folder unless folder names another folder in the mod. Refuses to replace a file or "
          "to use the name of one of the game's own files unless overwrite is true (the old file is kept). The "
          "answer says what the models still need, and the ModelName to set with preset_set (phys.ModelName).",
          schema({"paths": {"type": "array", "items": {"type": "string"}, "minItems": 1},
                  "folder": {"type": "string"}, "overwrite": {"type": "boolean"}}, ["paths"]), destructive=True)
    def preset_file_import(self, args, ctx):
        command = "preset-file-import"
        if args.get("folder"):
            command += " " + quote_token("to=" + args["folder"])
        if args.get("overwrite"):
            command += " overwrite=yes"
        for path in args["paths"]:
            command += " " + quote_token(self.full_path(path, existing=True))
        return self.run(command, ctx)

    @tool("preset_package_export", "Save presets with everything they need (other presets, models, textures, sounds, "
          "strings) as a folder that preset_package_import loads into another mod. The game's own files are left out "
          "and listed, unless include_game_files. path is a new folder outside the mod.",
          schema({"presets": {"type": "array", "items": ID, "minItems": 1}, "path": PATH,
                  "children": {"type": "boolean"}, "include_game_files": {"type": "boolean"}}, ["presets", "path"]))
    def preset_package_export(self, args, ctx):
        command = "preset-package-export " + quote_token(self.full_path(args["path"]))
        for preset in args["presets"]:
            command += " " + quote_token(preset)
        command += (" children" if args.get("children") else "") + (" retail" if args.get("include_game_files") else "")
        return self.run(command, ctx)

    @tool("preset_package_import", "Load a preset package folder into this mod: its files, strings and presets. Refuses "
          "to replace files unless overwrite (old ones are kept). preset_undo takes the presets out again; the files "
          "stay.",
          schema({"path": PATH, "overwrite": {"type": "boolean"}, "temporary": {"type": "boolean"}}, ["path"]),
          destructive=True)
    def preset_package_import(self, args, ctx):
        return self.run("preset-package-import " + quote_token(self.full_path(args["path"], existing=True)) +
                        (" overwrite" if args.get("overwrite") else "") + (" temp" if args.get("temporary") else ""), ctx)

    @tool("presets_export", "Export all presets of a preset's class (or a class ID) to a text file that "
          "presets_import reads back (for spreadsheet editing).",
          schema({"preset_or_class": ID, "path": PATH}, ["preset_or_class", "path"]))
    def presets_export(self, args, ctx):
        path = self.full_path(args["path"])
        self.run("presets-export %s %s" % (quote_token(args["preset_or_class"]), quote_token(path)), ctx)
        return {"path": path}

    @tool("presets_import", "Import preset settings from a file made by presets_export.",
          schema({"path": PATH}, ["path"]), destructive=True)
    def presets_import(self, args, ctx):
        path = self.full_path(args["path"], existing=True)
        self.run("presets-import " + quote_token(path), ctx)
        return {"imported": path}


    def library(self, command, options, ctx):
        """options: (name, value) pairs.  A name the game cannot have is refused before it reaches the pipe."""
        for name, value in options:
            try:
                str(value).encode("latin-1")
            except UnicodeEncodeError:
                raise ToolError("%s has letters that game files and presets cannot have: %s" % (name, value))
            command += " " + quote_token("%s=%s" % (name, value))
        return self.run(command, ctx)

    @tool("library_status", "Whether the optional online asset library is on, its address, and whether this editor is "
          "connected to it, and as whom. Only a person can turn it on or change its address (Tools > Asset Library in the Level "
          "Editor window).", schema(), read_only=True)
    def library_status(self, args, ctx):
        return self.library("library-status", [], ctx)

    @tool("library_find_packages", "Search the packages of the online asset library by words, for example a unit, an author or "
          "a kind of thing (25 a page). Start here when you do not have an exact file name: it looks in package names, authors, "
          "descriptions, file names and preset names. No q lists every package. Each has id, version, type, author, rights and "
          "bytes; library_package tells more, library_install installs it.",
          schema({"q": {"type": "string"}, "type": {"type": "string", "enum": [
              "Buildings", "Vehicles", "Weapons", "Props", "Textures", "Sounds", "Levels", "Characters", "Mods", "Demos", "Tools"]},
                  "page": {"type": "integer", "minimum": 1}}), read_only=True)
    def library_find_packages(self, args, ctx):
        return self.library("library-find-packages", [(name, args[name]) for name in ("q", "type", "page") if name in args], ctx)

    @tool("library_find_presets", "Look up presets by name in the online asset library (50 a page). presets: what its "
          "packages have, with each package's id, version, author and rights. in_game: presets the unmodified game "
          "already has, which need no download. For packages by words use library_find_packages.",
          schema({"q": {"type": "string", "description": "words that must all be in the name"},
                  "class_id": {"type": "integer", "minimum": 0}, "page": {"type": "integer", "minimum": 1},
                  "source": {"type": "string", "enum": ["library", "game"], "description": "game: page through the "
                             "unmodified game's own presets instead"}}), read_only=True)
    def library_find_presets(self, args, ctx):
        return self.library("library-find-presets", [(short, args[name]) for name, short in
                                                     (("q", "q"), ("class_id", "class"), ("page", "page"), ("source", "source")) if name in args], ctx)

    @tool("library_resolve", "Which packages in the online asset library have these missing files and presets (up to 500 "
          "files, 200 presets). Get the names from presets_check_files or preset_files. in_game and in_game_presets need "
          "no download.",
          schema({"files": {"type": "array", "items": {"type": "string"}, "maxItems": 500},
                  "presets": {"type": "array", "items": {"type": "string"}, "maxItems": 200}}), read_only=True)
    def library_resolve(self, args, ctx):
        return self.library("library-resolve", [("file", os.path.basename(name.replace("/", "\\"))) for name in args.get("files", [])] +
                            [("preset", name) for name in args.get("presets", [])], ctx)

    @tool("library_package", "One package of the online asset library: author, rights, size, what it lacks, its presets "
          "and files.", schema({"id": {"type": "string"}}, ["id"]), read_only=True)
    def library_package(self, args, ctx):
        return self.library("library-package " + quote_token(args["id"]), [], ctx)

    @tool("library_install", "Install a package from the online asset library into this mod: downloads, checks and unpacks "
          "it, and imports its presets or files. It never replaces what the mod has. A person must say yes first: when the "
          "client cannot ask them itself, the first call returns a question and a confirm code; show the person the "
          "question, and call again with that code only after they say yes. files: only these files (not for preset "
          "packages). Use the id and version from the other library tools. In a shared session everybody gets it.",
          schema({"id": {"type": "string"}, "version": {"type": "integer", "minimum": 1},
                  "files": {"type": "array", "items": {"type": "string"}}, "confirm": {"type": "string"}}, ["id", "version"]),
          destructive=True, long_running=True)
    def library_install(self, args, ctx):
        return self.library_ask("library-install " + quote_token(args["id"]),
                                [("version", args["version"])] + [("file", name) for name in args.get("files", [])], args, ctx,
                                "Nothing was downloaded yet. Show the person the question, with the author and rights. Call "
                                "library_install again with this confirm code only if they say yes.")

    def library_ask(self, command, options, args, ctx, next_step):
        """A command that needs a person's yes: it is run once for the question, and again with its code."""
        if args.get("confirm"):
            return self.library(command, options + [("confirm", args["confirm"])], ctx)
        asked = self.library(command, options, ctx)
        if not asked.get("needs_a_yes"):
            return asked
        answer = ctx.ask(asked["question"])
        if answer is None:
            asked["next"] = next_step
            return asked
        if not answer:
            raise ToolError("the user said no to this; ask them what they want instead")
        return self.library(command, options + [("confirm", asked["confirm"])], ctx)

    @tool("library_connect", "Connect this editor to the asset library, for a private library or your own drafts. The first "
          "call gives a code and a web address: tell the person to open it, sign in and allow the code. Call again after "
          "that. again=true gets a new code.", schema({"again": {"type": "boolean"}}))
    def library_connect(self, args, ctx):
        return self.library("library-connect" + (" again" if args.get("again") else ""), [], ctx)

    @tool("library_disconnect", "End this editor's connection to the asset library: the library cancels its key, and it is "
          "deleted from this PC. Only when the person asks.", schema())
    def library_disconnect(self, args, ctx):
        return self.library("library-disconnect", [], ctx)

    def library_files(self, command, args, ctx):
        options = [(name, args[name]) for name in ("name", "sha256", "kind", "page") if name in args]
        return self.library(command, [(name, os.path.basename(value.replace("\\", "/")) if name == "name" else value)
                                      for name, value in options], ctx)

    @tool("library_find_files", "Who has a file, by its exact name, its SHA-256 or both: which packages of the online asset "
          "library, and in_game: which of the unmodified game's archives (no download needed). For words instead of an exact "
          "name use library_find_packages.",
          schema({"name": {"type": "string"}, "sha256": {"type": "string"}, "kind": {"type": "string", "enum": [
              "model", "texture", "sound", "text", "source", "level", "picture"]}, "page": {"type": "integer", "minimum": 1}}), read_only=True)
    def library_find_files(self, args, ctx):
        return self.library_files("library-find-files", args, ctx)

    @tool("library_find_textures", "Who has a texture: use it when one is missing. By exact name, SHA-256 or both; a .dds "
          "answers for a .tga and the other way round.",
          schema({"name": {"type": "string"}, "sha256": {"type": "string"}, "page": {"type": "integer", "minimum": 1}}), read_only=True)
    def library_find_textures(self, args, ctx):
        return self.library_files("library-find-textures", args, ctx)

    @tool("library_check_files", "For models, textures and sounds on this PC: is each one the game's own, in a library "
          "package, or unknown? paths can be files or folders (at most 1000 files in all). Only SHA-256 values are sent, "
          "not names or contents. Gives each file's SHA-256.",
          schema({"paths": {"type": "array", "items": {"type": "string"}, "minItems": 1, "maxItems": 200}}, ["paths"]),
          read_only=True, long_running=True)
    def library_check_files(self, args, ctx):
        return self.library("library-check-files" + "".join(" " + quote_token(path) for path in args["paths"]), [], ctx)

    @tool("library_updates", "Whether packages that were installed in this mod from the asset library have a newer version. "
          "It installs nothing.", schema(), read_only=True)
    def library_updates(self, args, ctx):
        return self.library("library-updates", [], ctx)

    @tool("library_update_plan", "What updating an installed package from the asset library to its newest version would change "
          "in this mod: downloads it beside the mod and compares. Changes nothing in the mod. Each item has a state: update (as "
          "installed), add, unchanged, changed_by_you, maybe_changed_by_you, name_clash (the mod's own, not from the package), "
          "removed_by_you, no_longer_in_package (stays), cannot. Those in needs_an_answer: ask the person for each whether to "
          "keep what the mod has (the default) or take the package's.",
          schema({"id": {"type": "string"}}, ["id"]), read_only=True, long_running=True)
    def library_update_plan(self, args, ctx):
        return self.library("library-update-plan " + quote_token(args["id"]), [], ctx)

    @tool("library_update_apply", "Update the package as planned, in place: placed objects stay linked. A person must say yes "
          "first: when the client cannot ask them itself, the first call returns a question and a confirm code; show the person "
          "the question, and call again with the same arguments and that code only after they say yes. plan: from "
          "library_update_plan. take, keep: the item codes of needs_an_answer, as the person chose; every one needs an answer, "
          "or set rest_keep. Refused when the mod changed since the plan. Presets need presets_save afterwards. In a shared "
          "session everybody gets the update; tell the person what changed_by_others_first lists.",
          schema({"plan": {"type": "string"}, "take": {"type": "array", "items": {"type": "string"}},
                  "keep": {"type": "array", "items": {"type": "string"}}, "rest_keep": {"type": "boolean"},
                  "confirm": {"type": "string"}}, ["plan"]), destructive=True, long_running=True)
    def library_update_apply(self, args, ctx):
        options = [("take", key) for key in args.get("take", [])] + [("keep", key) for key in args.get("keep", [])]
        return self.library_ask("library-update-apply " + quote_token(args["plan"]),
                                options + ([("rest", "keep")] if args.get("rest_keep") else []), args, ctx,
                                "Nothing was changed yet. Show the person the question. Call library_update_apply again with the "
                                "same arguments and this confirm code only if they say yes.")

    @tool("library_update_undo", "Undo the last package update from the asset library in this mod: presets, files, texts and the "
          "note of the installed version. A person must say yes first, as for library_update_apply.",
          schema({"confirm": {"type": "string"}}), destructive=True, long_running=True)
    def library_update_undo(self, args, ctx):
        return self.library_ask("library-update-undo", [], args, ctx, "Nothing was changed yet. Show the person the question. "
                                "Call library_update_undo again with this confirm code only if they say yes.")

    @tool("library_my_uploads", "What the connected person has uploaded to the asset library, with its review status.",
          schema(), read_only=True)
    def library_my_uploads(self, args, ctx):
        return self.library("library-my-uploads", [], ctx)


    @tool("level_settings", "Get or set the level settings: start and respawn scripts, the map screen's "
          "title (string ID or name), texture, scale and centre, and whether VTOL vehicles are allowed. "
          "Empty text clears a setting. Returns all settings.",
          schema({"start_script": {"type": "string"}, "respawn_script": {"type": "string"},
                  "map_title": {"type": ["integer", "string"]}, "map_texture": {"type": "string"},
                  "map_scale": PAIR, "map_center": PAIR, "vtol": {"type": "boolean"}}))
    def level_settings(self, args, ctx):
        command = "level-settings"
        for key in ("start_script", "respawn_script", "map_title", "map_texture"):
            if key in args:
                command += " %s %s" % (key, quote_token(args[key] if args[key] != "" else "none"))
        for key in ("map_scale", "map_center"):
            if key in args:
                command += " %s %s" % (key, self.vec(args[key], key))
        if "vtol" in args:
            command += " vtol " + ("on" if args["vtol"] else "off")
        return self.run(command, ctx)

    @tool("level_background", "Get or set background music, time of day (hh:mm), sun or moon light, moon "
          "shape, clouds [cover, gloominess 0-1], fog on/off, fog_range [start, end], fog_color [r g b 0-1], "
          "wind [heading, speed, variability], precipitation (none, rain, snow, ash with a density) and "
          "lightning. Returns all settings.",
          schema({"music": {"type": "string"}, "time": {"type": "string", "pattern": "^\\d{1,2}:\\d{2}$"},
                  "light": {"type": "string", "enum": ["sun", "moon"]},
                  "moon": {"type": "string", "enum": ["full", "part"]},
                  "clouds": PAIR, "fog": {"type": "boolean"}, "fog_range": PAIR, "fog_color": VEC, "wind": VEC,
                  "precipitation": {"type": "string", "enum": ["none", "rain", "snow", "ash"]},
                  "precipitation_density": NUM,
                  "lightning": {"type": "string", "enum": ["none", "lightning", "war_blitz"]},
                  "lightning_values": {"type": "array", "items": NUM, "minItems": 5, "maxItems": 5,
                                       "description": "intensity, start distance, end distance, heading, "
                                       "distribution"}}))
    def level_background(self, args, ctx):
        command = "background"
        if "music" in args:
            command += " music " + quote_token(args["music"] or "none")
        for key in ("time", "light", "moon"):
            if key in args:
                command += " %s %s" % (key, args[key])
        for key in ("clouds", "fog_range", "fog_color", "wind"):
            if key in args:
                command += " %s %s" % (key, self.vec(args[key], key))
        if "fog" in args:
            command += " fog " + ("on" if args["fog"] else "off")
        if "precipitation" in args:
            command += " precipitation " + args["precipitation"]
            if args["precipitation"] != "none":
                command += " " + number(args.get("precipitation_density", 0.5), "precipitation_density")
        if "lightning" in args:
            command += " lightning " + args["lightning"]
            if args["lightning"] != "none":
                if not args.get("lightning_values"):
                    raise ToolError("lightning_values are needed with lightning or war_blitz")
                command += " " + self.vec(args["lightning_values"], "lightning_values")
        return self.run(command, ctx)

    @tool("level_lighting", "Get or set the sun (on, yaw and pitch in degrees, intensity, colour), the ambient "
          "light colour and whether buildings are powered (lights on). Returns all values.",
          schema({"sun": {"type": "boolean"}, "yaw": NUM, "pitch": NUM, "intensity": NUM, "color": VEC,
                  "ambient": VEC, "building_power": {"type": "boolean"}}))
    def level_lighting(self, args, ctx):
        if "ambient" in args:
            self.run("ambient " + self.vec(args["ambient"], "ambient"), ctx)
        if "building_power" in args:
            self.run("building-power " + ("on" if args["building_power"] else "off"), ctx)
        command = "sunlight"
        if "sun" in args:
            command += " on" if args["sun"] else " off"
        for key in ("yaw", "pitch", "intensity"):
            if key in args:
                command += " %s %s" % (key, number(args[key], key))
        if "color" in args:
            command += " color " + self.vec(args["color"], "color")
        return self.run(command, ctx)

    @tool("light_solve", "Compute static vertex lighting (Lighting > Compute Vertex Solve). occlusion casts "
          "shadows; filtering smooths. Long on big maps.",
          schema({"occlusion": {"type": "boolean"}, "filtering": {"type": "boolean"}}),
          destructive=True, long_running=True)
    def light_solve(self, args, ctx):
        command = "light-solve"
        if args.get("occlusion"):
            command += " occlusion"
        if args.get("filtering"):
            command += " filtering"
        self.run(command, ctx, timeout=24 * 3600)
        return {"solved": True}

    @tool("lightmaps", "The terrain models' lightmaps (Lighting > Bake Lightmaps): soft shadows and light pools in textures, "
          "better than light_solve. status lists every terrain model and whether its bake is out of date; bake makes them from "
          "the level's lights, sun and ambient light and saves the models; remove takes them off again. replace: also those "
          "that came with a terrain. Not for heightfields. Bake after the lights are final.",
          schema({"action": {"type": "string", "enum": ["status", "bake", "remove"]},
                  "quality": {"type": "string", "enum": ["draft", "normal", "high"]}, "replace": {"type": "boolean"}}),
          destructive=True, long_running=True)
    def lightmaps(self, args, ctx):
        action = args.get("action", "status")
        command = "lightmaps-" + action
        if action == "bake":
            command += " quality=" + args.get("quality", "normal")
            if args.get("replace"):
                command += " replace=true"
        return self.run(command, ctx, timeout=24 * 3600)

    @tool("lights_export", "Export the level's lights to a .wlt file.", schema({"path": PATH}, ["path"]))
    def lights_export(self, args, ctx):
        path = self.full_path(args["path"])
        self.run("export-lights " + quote_token(path), ctx)
        return {"path": path}

    @tool("lights_import", "Import lights from a .wlt file (sun_only: take only its sun settings).",
          schema({"path": PATH, "sun_only": {"type": "boolean"}}, ["path"]), destructive=True)
    def lights_import(self, args, ctx):
        path = self.full_path(args["path"], existing=True)
        self.run(("import-sunlight " if args.get("sun_only") else "import-lights ") + quote_token(path), ctx)
        return {"imported": path}


    @tool("vis_discard", "Throw away the level's VIS data.", schema(), destructive=True)
    def vis_discard(self, args, ctx):
        return self.run("vis-discard", ctx)

    @tool("vis_optimize", "Optimize VIS data (merge identical sectors and objects). Returns before and after counts.",
          schema(), destructive=True, long_running=True)
    def vis_optimize(self, args, ctx):
        return self.run("vis-optimize", ctx, timeout=6 * 3600)

    @tool("vis_stats", "VIS statistics: the heaviest VIS sectors by visible polygons, with textures.",
          schema({"limit": {"type": "integer", "minimum": 0}}), read_only=True)
    def vis_stats(self, args, ctx):
        return self.run("vis-stats %d" % args.get("limit", 30), ctx)

    @tool("vis_point", "Record a manual VIS sample from a camera position looking at a target.",
          schema({"camera": VEC, "target": VEC}, ["camera", "target"]))
    def vis_point(self, args, ctx):
        return self.run("vis-point %s %s" % (self.vec(args["camera"], "camera"),
                                             self.vec(args["target"], "target")), ctx)

    @tool("vis_import", "Import VIS data from .vis files (several files, for example from a VIS farm, are merged).",
          schema({"paths": {"type": "array", "items": PATH, "minItems": 1}}, ["paths"]),
          destructive=True, long_running=True)
    def vis_import(self, args, ctx):
        paths = [self.full_path(p, existing=True) for p in args["paths"]]
        return self.run("import-vis " + " ".join(quote_token(p) for p in paths), ctx)

    @tool("culling_rebuild", "Repartition static objects, lights and sounds; optionally build the dynamic-object "
          "culling system from pathfind start points; then verify the culling systems.",
          schema({"dynamic": {"type": "boolean"}}), long_running=True)
    def culling_rebuild(self, args, ctx):
        self.run("repartition", ctx)
        if args.get("dynamic"):
            self.run("build-dynamic-culling", ctx, timeout=6 * 3600)
        return self.run("verify-culling", ctx)

    @tool("pathfind_raw_sectors", "Build the raw pathfind sectors only (no portals), to check coverage.",
          schema(), long_running=True)
    def pathfind_raw_sectors(self, args, ctx):
        return self.run("raw-sectors", ctx, timeout=6 * 3600)

    @tool("flight_data_generate", "Generate flight data (the height map flying vehicles use).",
          schema(), destructive=True, long_running=True)
    def flight_data_generate(self, args, ctx):
        self.run("flight-data", ctx, timeout=6 * 3600)
        return {"generated": True}

    @tool("pathfind_discard", "Throw away the level's pathfind data.", schema(), destructive=True)
    def pathfind_discard(self, args, ctx):
        return self.run("pathfind-discard", ctx)

    @tool("pathfind_import", "Import pathfind data from a file.", schema({"path": PATH}, ["path"]),
          destructive=True)
    def pathfind_import(self, args, ctx):
        path = self.full_path(args["path"], existing=True)
        self.run("import-pathfind " + quote_token(path), ctx)
        return {"imported": path}

    @tool("pathfind_show_sectors", "Show or hide pathfind sectors in the 3D view (for render_view).",
          schema({"show": {"type": "boolean"}}, ["show"]))
    def pathfind_show_sectors(self, args, ctx):
        return self.run("show-sectors " + ("on" if args["show"] else "off"), ctx)

    @tool("path_test", "Ask the pathfinder for a route between two points, as a soldier or a vehicle. "
          "Returns whether it was solved and the length in metres.",
          schema({"start": VEC, "end": VEC, "vehicle": {"type": "boolean"}}, ["start", "end"]), read_only=True)
    def path_test(self, args, ctx):
        return self.run("path-test %s %s %s" % (self.vec(args["start"], "start"), self.vec(args["end"], "end"),
                                                "vehicle" if args.get("vehicle") else "human"), ctx)


    @tool("strings_list", "List strings (ID, name, English text, category) whose name or text contains filter "
          "(first 200), and the string categories.",
          schema({"filter": {"type": "string"}}), read_only=True)
    def strings_list(self, args, ctx):
        return self.run("strings" + ((" " + quote_token(args["filter"])) if args.get("filter") else ""), ctx)

    @tool("string_add", "Add a string to the strings database (category name, or none).",
          schema({"name": {"type": "string"}, "text": {"type": "string"}, "category": {"type": "string"}},
                 ["name", "text"]), destructive=True)
    def string_add(self, args, ctx):
        return self.run("string-add %s %s %s" % (quote_token(args["name"]), quote_token(args.get("category") or "-"),
                                                 quote_token(args["text"])), ctx)

    @tool("strings_add", "Add several strings at once: dialogue, objectives, names. Names look like "
          "IDS_M99_LOGAN_01. sound is a sound preset that speaks the line, animation the speaker's gesture. "
          "New categories are made.",
          schema({"strings": {"type": "array", "minItems": 1, "maxItems": 200, "items": {
              "type": "object", "properties": {"name": {"type": "string"}, "text": {"type": "string"},
                                               "category": {"type": "string"}, "sound": {"type": "string"},
                                               "animation": {"type": "string"}},
              "required": ["name", "text"], "additionalProperties": False}}}, ["strings"]), destructive=True)
    def strings_add(self, args, ctx):
        added, problems = [], []
        for entry in args["strings"]:
            try:
                category = entry.get("category") or "-"
                if category != "-":
                    self.run("string-category " + quote_token(category), ctx)
                self.string_add({"name": entry["name"], "text": entry["text"], "category": category}, ctx)
                added.append(entry["name"])
                if "sound" in entry or "animation" in entry:
                    self.string_voice(dict({k: entry[k] for k in ("sound", "animation") if k in entry},
                                           string=entry["name"]), ctx)
            except ToolError as error:
                problems.append("%s: %s" % (entry["name"], error))
        return {"added": added, "problems": problems}

    @tool("string_get", "One string with its sound preset and animation.",
          schema({"string": {"type": ["integer", "string"]}}, ["string"]), read_only=True)
    def string_get(self, args, ctx):
        return self.run("string-voice " + quote_token(args["string"]), ctx)

    @tool("string_set", "Change a string (by name or ID): its English text, the sound preset that speaks it, or the "
          "speaker's animation (none clears).",
          schema({"string": {"type": ["integer", "string"]}, "text": {"type": "string"},
                  "sound": {"type": "string"}, "animation": {"type": "string"}}, ["string"]),
          destructive=True)
    def string_set(self, args, ctx):
        if "text" in args:
            self.run("string-set %s %s" % (quote_token(args["string"]), quote_token(args["text"])), ctx)
        return self.string_voice({k: v for k, v in args.items() if k != "text"}, ctx)

    @tool("string_delete", "Delete a string (by name or ID).",
          schema({"string": {"type": ["integer", "string"]}}, ["string"]), destructive=True)
    def string_delete(self, args, ctx):
        return self.run("string-delete " + quote_token(args["string"]), ctx)

    @tool("string_category_add", "Add a string category.", schema({"name": {"type": "string"}}, ["name"]))
    def string_category_add(self, args, ctx):
        return self.run("string-category " + quote_token(args["name"]), ctx)

    @tool("string_ids_export", "Write the string IDs as a C header (string_ids.h) for scripts.",
          schema({"path": PATH}, ["path"]))
    def string_ids_export(self, args, ctx):
        path = self.full_path(args["path"])
        self.run("export-string-ids " + quote_token(path), ctx)
        return {"path": path}

    @tool("string_ids_import", "Read string IDs from a C header into the strings database.",
          schema({"path": PATH}, ["path"]), destructive=True)
    def string_ids_import(self, args, ctx):
        path = self.full_path(args["path"], existing=True)
        self.run("import-string-ids " + quote_token(path), ctx)
        return {"imported": path}

    @tool("strings_missing_translations", "Write a report of strings with no translation in a language "
          "(1 = French, 2 = German, ...).",
          schema({"path": PATH, "language": {"type": "integer", "minimum": 1}}, ["path"]))
    def strings_missing_translations(self, args, ctx):
        path = self.full_path(args["path"])
        self.run("missing-translations %s %d" % (quote_token(path), args.get("language", 1)), ctx)
        return {"path": path}


    @tool("report_file_usage", "Write a report of which asset files the level uses.",
          schema({"path": PATH}, ["path"]))
    def report_file_usage(self, args, ctx):
        path = self.full_path(args["path"])
        self.run("file-usage " + quote_token(path), ctx)
        return {"path": path}

    @tool("package_export", "Export the mod package (.pkg).", schema({"path": PATH}, ["path"]),
          long_running=True)
    def package_export(self, args, ctx):
        path = self.full_path(args["path"])
        report = self.run("export-package " + quote_token(path), ctx, timeout=6 * 3600)
        return {"path": path, "report": report} if isinstance(report, dict) else {"path": path}

    @tool("always_export", "Export the always files (always.dat and friends) to a folder.",
          schema({"folder": PATH}, ["folder"]), long_running=True)
    def always_export(self, args, ctx):
        folder = self.full_path(args["folder"])
        report = self.run("export-always %s local" % quote_token(folder), ctx, timeout=6 * 3600)
        return {"folder": folder, "report": report} if isinstance(report, dict) else {"folder": folder}

    @tool("level_include", "Add a file (or a mask such as Cinematics\\*.txt, relative to the package's data folder) to the "
          "files packed into an exported .mix, for example cinematic scripts. Returns the include list.",
          schema({"file": {"type": "string"}}), destructive=True)
    def level_include(self, args, ctx):
        return self.run("include" + ((" " + quote_token(args["file"])) if args.get("file") else ""), ctx)

    @tool("package_include", "List the extra files packed into an exported .mix, or add one (file name or mask).",
          schema({"file": {"type": "string"}}))
    def package_include(self, args, ctx):
        return self.run("include" + ((" " + quote_token(args["file"])) if args.get("file") else ""), ctx)

    @tool("asset_checkin", "Check a changed file of the mod package into the asset database, with a comment.",
          schema({"file": {"type": "string"}, "comment": {"type": "string"}}, ["file"]), destructive=True)
    def asset_checkin(self, args, ctx):
        command = "checkin " + quote_token(args["file"])
        if args.get("comment"):
            command += " " + quote_token(args["comment"])
        return self.run(command, ctx)

    @tool("level_autosave", "Write a recovery copy of the open level now. Returns its path.", schema())
    def level_autosave(self, args, ctx):
        return self.run("autosave", ctx)

    @tool("git_remote", "Test, pull from or push to the asset database's Git remote. Push only when the user "
          "has asked for that push in this conversation.",
          schema({"action": {"type": "string", "enum": ["test", "pull", "push"]}}, ["action"]),
          destructive=True, long_running=True)
    def git_remote(self, args, ctx):
        return self.run("git-" + args["action"], ctx, timeout=3600)


    @tool("groups_list", "List object groups and their members.", schema(), read_only=True)
    def groups_list(self, args, ctx):
        return self.run("groups", ctx)

    @tool("group_create", "Make a group from objects (selects them, then adds them to the group).",
          schema({"name": {"type": "string"}, "ids": IDS}, ["name", "ids"]))
    def group_create(self, args, ctx):
        self.run("select " + self.id_list(args["ids"]), ctx)
        return self.run("group-create " + quote_token(args["name"]), ctx)

    @tool("group_select", "Select a group's objects.", schema({"name": {"type": "string"}}, ["name"]))
    def group_select(self, args, ctx):
        return self.run("group-select " + quote_token(args["name"]), ctx)

    @tool("group_delete", "Delete a group (its objects stay).", schema({"name": {"type": "string"}}, ["name"]),
          destructive=True)
    def group_delete(self, args, ctx):
        return self.run("group-delete " + quote_token(args["name"]), ctx)

    @tool("camera_settings", "Camera: mode (default, fly, orbit), automatic view distance on or off, level the "
          "camera, and move it to the VIS camera.",
          schema({"mode": {"type": "string", "enum": ["default", "fly", "orbit"]},
                  "auto_view_distance": {"type": "boolean"}, "level": {"type": "boolean"},
                  "vis_camera": {"type": "boolean"}}))
    def camera_settings(self, args, ctx):
        result = {}
        if "mode" in args:
            result["mode"] = self.run("camera-mode " + args["mode"], ctx)
        if "auto_view_distance" in args:
            result["auto_view_distance"] = self.run(
                "auto-view-distance " + ("on" if args["auto_view_distance"] else "off"), ctx)
        if args.get("level"):
            result["level"] = self.run("auto-level", ctx)
        if args.get("vis_camera"):
            result["vis_camera"] = self.run("vis-camera", ctx)
        return result


    @tool("harvester_check", "Check everything a team's harvester needs for its loop: the refinery controller "
          "and its harvester preset, dock point, unload animation, tiberium field zone, war factory or "
          "airstrip with creation point, construction zone and delivery waypath, pathfind data, and vehicle "
          "routes dock to field, field to dock and factory to dock. Each check says how to fix it.",
          schema({"team": {"type": "string", "enum": ["gdi", "nod", "both"]}, "test_routes": {"type": "boolean"}}),
          read_only=True, long_running=True)
    def harvester_check(self, args, ctx):
        command = "harvester-check"
        if args.get("team", "both") != "both":
            command += " " + args["team"]
        if args.get("test_routes") is False:
            command += " nopaths"
        return self.run(command, ctx, timeout=3600)

    @tool("harvester_setup", "Set up a team's whole harvester loop with nothing placed by hand. Places what "
          "is missing: the refinery and factory building controllers (on the team's building meshes), the "
          "refinery dock point (7 m out from the REF_TIB_DUMP animation; the harvester backs in along "
          "heading_deg), the tiberium field zone (over the nearest tiberium, else 20 m beyond the dock), the "
          "factory creation point, the construction zone and a ground-vehicle delivery waypath out of the "
          "factory. Give dock, field, creation, construction or path to override a part. "
          "generate_pathfind regenerates pathfind afterwards so the route checks can run. Ends with "
          "harvester_check.",
          schema({"team": {"type": "string", "enum": ["gdi", "nod"]},
                  "dock": {"type": "object", "properties": {"position": VEC, "heading_deg": NUM},
                           "required": ["position", "heading_deg"], "additionalProperties": False},
                  "field": {"type": "object", "properties": {"center": VEC, "size": PAIR},
                            "required": ["center"], "additionalProperties": False},
                  "creation": {"type": "object", "properties": {"position": VEC, "heading_deg": NUM},
                               "required": ["position", "heading_deg"], "additionalProperties": False},
                  "construction": {"type": "object", "properties": {"center": VEC, "size": PAIR},
                                   "required": ["center"], "additionalProperties": False},
                  "path": {"type": "array", "items": VEC},
                  "generate_pathfind": {"type": "boolean"}},
                 ["team"]), long_running=True)
    def harvester_setup(self, args, ctx):
        command = "harvester-setup " + args["team"]
        for key in ("dock", "creation"):
            if key in args:
                command += " %s %s %s" % (key, self.vec(args[key]["position"], key),
                                          number(args[key]["heading_deg"], "heading_deg"))
        for key, default in (("field", [30, 30]), ("construction", [12, 12])):
            if key in args:
                size = args[key].get("size", default)
                command += " %s %s %s" % (key, self.vec(args[key]["center"], key), self.vec(size, "size"))
        if args.get("path"):
            command += " path " + " ".join(self.vec(p, "path") for p in args["path"])
        result = self.run(command, ctx, timeout=3600)
        if args.get("generate_pathfind"):
            self.run("pathfind", ctx, timeout=6 * 3600)
            result["check"] = [self.run("harvester-check " + args["team"], ctx, timeout=3600)["teams"][0]]
            result["pathfind"] = "generated"
        return result



    @tool("objects_find", "Find objects by some text (Edit > Find). look_in: names (name, preset name or ID, the "
          "default), scripts (script names and their parameters, of the object or its preset), models, comments or "
          "all. found_in says what matched.",
          schema({"text": {"type": "string"}, "limit": {"type": "integer", "minimum": 1}, "look_in": LOOK_IN}, ["text"]),
          read_only=True)
    def objects_find(self, args, ctx):
        return self.run("find %s %d in=%s" % (quote_token(args["text"]), args.get("limit", 100),
                                              args.get("look_in", "names")), ctx)

    @tool("camera_goto", "Move the editor camera to an object (Goto Object) or to a position (Goto Location). "
          "Give id or position.", schema({"id": ID, "position": VEC}))
    def camera_goto(self, args, ctx):
        if "position" in args:
            return self.run("goto " + self.vec(args["position"], "position"), ctx)
        if "id" not in args:
            raise ToolError("give id or position")
        return self.run("goto " + quote_token(args["id"]), ctx)

    @tool("object_sphere", "Read or set the attenuation sphere radius (metres) of a light or a sound "
          "(Increase/Decrease Sphere).", schema({"id": ID, "radius": NUM}, ["id"]))
    def object_sphere(self, args, ctx):
        command = "sphere " + quote_token(args["id"])
        if "radius" in args:
            command += " " + number(args["radius"], "radius")
        return self.run(command, ctx)

    @tool("object_settings", "Read or change the settings a placed light or sound keeps for itself, apart from "
          "its preset (the third tab of its settings dialog). Without parameter, lists the settings. Other "
          "objects: use object_set_script, zone_set_size, object_rename/comment/set_position or preset_set.",
          schema({"id": ID, "parameter": {"type": ["string", "integer"], "description": "Name or index"},
                  "value": {"type": ["string", "number", "boolean"]}}, ["id"]))
    def object_settings(self, args, ctx):
        command = "instance-settings " + quote_token(args["id"])
        if "parameter" in args:
            if "value" not in args:
                raise ToolError("give a value with the parameter")
            value = args["value"]
            if isinstance(value, bool):
                value = "true" if value else "false"
            command += " %s %s" % (quote_token(args["parameter"]), quote_token(value))
        return self.run(command, ctx)

    @tool("path_test_objects", "Test Goto: can a soldier (or a vehicle) get from one object to another on the "
          "pathfind data? animate also walks the object there in the editor, as the menu command does (that "
          "moves it in the level; undo afterwards).",
          schema({"from": ID, "to": ID, "vehicle": {"type": "boolean"}, "animate": {"type": "boolean"}},
                 ["from", "to"]), read_only=True)
    def path_test_objects(self, args, ctx):
        command = "test-goto %s %s" % (quote_token(args["from"]), quote_token(args["to"]))
        if args.get("vehicle"):
            command += " vehicle"
        if args.get("animate"):
            command += " animate"
        return self.run(command, ctx, timeout=600)


    @tool("vis_report", "VIS debug report: VIS points, bad points and the worst samples with their positions.",
          schema({"limit": {"type": "integer", "minimum": 0}}), read_only=True)
    def vis_report(self, args, ctx):
        return self.run("vis-report %d" % args.get("limit", 25), ctx)

    @tool("vis_run_job", "Run a VIS farm job file (.job), as VIS > Run Job File. It loads the job's level.",
          schema({"path": PATH}, ["path"]), destructive=True, long_running=True)
    def vis_run_job(self, args, ctx):
        path = self.full_path(args["path"], existing=True)
        self.run("run-vis-job " + quote_token(path), ctx, timeout=48 * 3600)
        return {"ran": path}

    @tool("vis_remap_export", "Export the VIS remap table (.vrt).", schema({"path": PATH}, ["path"]))
    def vis_remap_export(self, args, ctx):
        path = self.full_path(args["path"])
        self.run("export-vis-remap " + quote_token(path), ctx)
        return {"path": path}

    @tool("vis_remap_import", "Import a VIS remap table (.vrt).", schema({"path": PATH}, ["path"]),
          destructive=True)
    def vis_remap_import(self, args, ctx):
        path = self.full_path(args["path"], existing=True)
        self.run("import-vis-remap " + quote_token(path), ctx)
        return {"imported": path}


    @tool("asset_tree", "Read, or set, the editor's asset folder (File > Change Asset Tree). Setting it is "
          "saved for every later editor session; restart the editor afterwards.",
          schema({"path": {"type": "string", "description": "Absolute folder path"}}))
    def asset_tree(self, args, ctx):
        if "path" in args:
            return self.run("asset-tree " + quote_token(args["path"]), ctx)
        return self.run("asset-tree", ctx)

    @tool("asset_database", "Read, or set, the editor's asset database file (Select Asset Database). Setting it "
          "is saved and takes effect when the editor restarts.",
          schema({"path": {"type": "string", "description": "Absolute file path"}}))
    def asset_database(self, args, ctx):
        if "path" in args:
            return self.run("asset-database " + quote_token(args["path"]), ctx)
        return self.run("asset-database", ctx)


    @tool("levels_batch_export", "Export several levels to .mix files (File > Batch Export). Each level is opened "
          "in turn, so save the open level first; the last one stays open.",
          schema({"levels": {"type": "array", "items": PATH, "minItems": 1}, "output_dir": PATH,
                  "subfolders": {"type": "boolean"}}, ["levels", "output_dir"]),
          destructive=True, long_running=True)
    def levels_batch_export(self, args, ctx):
        levels = [self.full_path(p, existing=True) for p in args["levels"]]
        out = self.full_path(args["output_dir"])
        return self.run("batch-export %s %s %s" % (quote_token(out), "yes" if args.get("subfolders") else "no",
                                                   " ".join(quote_token(p) for p in levels)),
                        ctx, timeout=24 * 3600)

    @tool("strings_export_language", "Export one language version of the strings (File > Export Language "
          "Version): game strings go into a strings database in the given file's folder; installer: true "
          "writes the installer strings to the file itself.",
          schema({"path": PATH, "language": {"type": "string", "enum": ["english", "french", "german", "spanish",
                                                                          "chinese", "japanese", "korean"]},
                  "installer": {"type": "boolean"}}, ["path", "language"]), long_running=True)
    def strings_export_language(self, args, ctx):
        path = self.full_path(args["path"])
        command = "export-language %s %s" % (quote_token(path), args["language"])
        if args.get("installer"):
            command += " installer"
        return self.run(command, ctx, timeout=3600)


    CONVERSATION_OPTIONS = {
        "state": {"type": "string", "enum": ["idle", "secondary", "search", "combat"]},
        "orators": {"type": "array", "items": {"type": "object", "properties": {
            "slot": {"type": "integer", "minimum": 0, "maximum": 5}, "type": {"type": "integer"},
            "invisible": {"type": "boolean"}}, "required": ["slot"], "additionalProperties": False}},
        "remarks": {"type": "array", "items": {"type": "object", "properties": {
            "orator": {"type": "integer", "minimum": 0, "maximum": 5},
            "string": {"type": ["string", "integer"], "description": "String ID or name from the strings table"},
            "animation": {"type": "string"}}, "required": ["orator", "string"], "additionalProperties": False}},
        "look_at": {"type": "integer", "description": "Object ID the speakers look at"},
        "innate": {"type": "boolean"}, "key": {"type": "boolean"}, "interruptable": {"type": "boolean"},
        "probability": NUM, "priority": {"type": "integer"}, "max_dist": NUM}

    def conversation_options(self, args):
        parts = []
        if "name" in args and "id" in args:
            parts.append("name=" + str(args["name"]))
        if "state" in args:
            parts.append("state=" + args["state"])
        for orator in args.get("orators", []):
            text = "orator=%d" % orator["slot"]
            if "type" in orator:
                text += ":%d" % orator["type"]
            if orator.get("invisible"):
                text += ":invisible"
            parts.append(text)
        for remark in args.get("remarks", []):
            text = "remark=%d:%s" % (remark["orator"], remark["string"])
            if remark.get("animation"):
                text += ":" + remark["animation"]
            parts.append(text)
        if "look_at" in args:
            parts.append("look=%d" % args["look_at"])
        for key in ("innate", "key", "interruptable"):
            if key in args:
                parts.append("%s=%s" % (key, "yes" if args[key] else "no"))
        for key, word in (("probability", "probability"), ("priority", "priority"), ("max_dist", "maxdist")):
            if key in args:
                parts.append("%s=%s" % (word, number(args[key], key)))
        return " ".join(quote_token(p) for p in parts)

    @tool("conversations_list", "List the conversations: global ones (shared by all levels) and this level's own.",
          schema({"category": {"type": "string", "enum": ["all", "global", "level"]}}), read_only=True)
    def conversations_list(self, args, ctx):
        return self.run("conversations " + args.get("category", "all"), ctx)

    @tool("conversation_get", "One conversation in full: speakers, remarks with their text, and options.",
          schema({"id": ID}, ["id"]), read_only=True)
    def conversation_get(self, args, ctx):
        return self.run("conversation " + quote_token(args["id"]), ctx)

    @tool("conversation_create", "Add a conversation to this level (Edit Conversations). Speakers are orator slots "
          "0 to 5; each remark names its speaker's slot and a string from the strings table.",
          schema(dict({"name": {"type": "string"}}, **CONVERSATION_OPTIONS), ["name"]))
    def conversation_create(self, args, ctx):
        return self.run(("conversation-add %s %s" % (quote_token(args["name"]),
                                                     self.conversation_options(args))).strip(), ctx)

    @tool("conversation_update", "Change one of this level's conversations. Orators or remarks, when given, "
          "replace the whole list. Global conversations are edited in the editor window.",
          schema(dict({"id": ID, "name": {"type": "string"}}, **CONVERSATION_OPTIONS), ["id"]))
    def conversation_update(self, args, ctx):
        return self.run(("conversation-set %s %s" % (quote_token(args["id"]),
                                                     self.conversation_options(args))).strip(), ctx)

    @tool("conversation_delete", "Delete one of this level's conversations.", schema({"id": ID}, ["id"]),
          destructive=True)
    def conversation_delete(self, args, ctx):
        return self.run("conversation-delete " + quote_token(args["id"]), ctx)


    @tool("scripts_list", "List the scripts in the editor's script DLL whose name contains filter, with their "
          "parameters.", schema({"filter": {"type": "string"}}), read_only=True)
    def scripts_list(self, args, ctx):
        return self.run("script-list" + ((" " + quote_token(args["filter"])) if args.get("filter") else ""), ctx)

    @tool("scripts_build", "Compile the mod's own scripts (the .cpp files in its Scripts folder) together with "
          "Westwood's into scripts2.dll (TT's scripts.dll loads it) and load it into the editor. Returns the compiler's errors. check_only "
          "compiles without loading. Needs Visual Studio's C++ tools.",
          schema({"check_only": {"type": "boolean"}}), destructive=True, long_running=True)
    def scripts_build(self, args, ctx):
        return self.run("script-build" + (" check" if args.get("check_only") else ""), ctx, timeout=1800)

    @tool("mission_file", "The mod's script (.cpp, .h) and cinematic (.txt) files, and Westwood's mission script "
          "source to learn from (read only, names start with kit:, for example kit:Mission01.cpp). action: list; "
          "search (text; kit true for Westwood's source); read (name, first_line, line_count); write (name, text: "
          "the whole file); edit (old_text, found once, becomes new_text).",
          schema({"action": {"type": "string", "enum": ["list", "read", "search", "write", "edit"]},
                  "name": {"type": "string"}, "text": {"type": "string"}, "old_text": {"type": "string"},
                  "new_text": {"type": "string"}, "kit": {"type": "boolean"},
                  "first_line": {"type": "integer", "minimum": 1}, "line_count": {"type": "integer", "minimum": 1}},
                 ["action"]), destructive=True)
    def mission_file(self, args, ctx):
        action = args["action"]
        if action == "list":
            return self.run("mission-files", ctx)
        if action == "search":
            return self.run("mission-file-search %s%s" % ("kit " if args.get("kit") else "",
                                                          quote_token(args.get("text", ""))), ctx)
        name = quote_token(args.get("name", ""))
        if action == "read":
            return self.run("mission-file-read %s %d %d" % (name, args.get("first_line", 1),
                                                            args.get("line_count", 0)), ctx)
        keys = ["text"] if action == "write" else ["old_text", "new_text"]
        texts = []
        for key in keys:
            if key not in args:
                raise ToolError("%s is missing" % key)
            try:
                texts.append(args[key].replace("\r\n", "\n").replace("\n", "\r\n").encode("latin-1"))
            except UnicodeEncodeError as error:
                raise ToolError("the file can only hold Latin-1 text: %s" % error)
        return self.run_with_files("mission-file-%s %s" % (action, name), texts, ctx)

    @tool("fixed_camera_create", "Make a cinematic with a camera that stands still, for every player who is in the "
          "game: makes the camera, its cinematic <name>.txt and the object that starts it at the start of the map, and "
          "puts the files on the include list. Without position, heading_deg or tilt_deg (down is positive) it takes "
          "them from the editor's own view. start (default 5) and length (default 10): seconds after the start of the "
          "map. The same name again changes the camera. Needs TT 4.x scripts in the game.",
          schema({"name": {"type": "string", "description": "at most 11 letters, digits, _ and -"}, "position": VEC,
                  "heading_deg": {"type": "number"}, "tilt_deg": {"type": "number", "minimum": -89, "maximum": 89},
                  "start": {"type": "number", "minimum": 0}, "length": {"type": "number", "minimum": 0.5}}, ["name"]))
    def fixed_camera_create(self, args, ctx):
        position = args.get("position")
        words = [number(value, "position") for value in position] if position else ["-"] * 3
        words += [number(args[key], key) if key in args else "-" for key in ("heading_deg", "tilt_deg", "start", "length")]
        return self.run("fixed-camera %s %s" % (quote_token(args["name"]), " ".join(words)), ctx)

    @tool("cinematic_music", "Play chosen parts of music during a cinematic (a .txt, for example one from "
          "fixed_camera_create), for every player. Each part plays from..to of file, starting at 'at'. 'at' counts "
          "from the start of the cinematic (the start of the map for one from fixed_camera_create), NOT from when its "
          "camera comes on: never add the camera's start to it. Times are seconds or \"m:ss\". The parts are cut out "
          "of the .mp3 or .wav into the mod. file: a full path, a path in the mod, or the name of one of "
          "the game's own tracks. parts replaces all of the cinematic's earlier parts; [] takes the music off; without "
          "parts it shows them. The map's own music does not come back by itself.",
          schema({"name": {"type": "string"}, "parts": {"type": "array", "maxItems": 20, "items": schema(
              {"file": {"type": "string"}, "at": TIME, "from": TIME, "to": TIME, "fade_in": TIME},
              ["file", "at", "from", "to"])}}, ["name"]))
    def cinematic_music(self, args, ctx):
        command = "cinematic-music " + quote_token(args["name"])
        parts = args.get("parts")
        if parts is not None and not parts:
            command += " none"
        for part in parts or []:
            for key in ("at", "from", "to", "fade_in", "file"):
                command += " " + quote_token(part.get(key, 0))
        return self.run(command, ctx)

    def run_with_files(self, command, texts, ctx, timeout=None):
        """Runs a command whose last arguments are files that hold these texts."""
        if not self.link.is_running():
            self.link.start()
        paths = []
        try:
            for index, data in enumerate(texts):
                path = os.path.join(self.link.serve_out, "argument-%d.tmp" % index)
                with open(path, "wb") as f:
                    f.write(data)
                paths.append(path)
                command += " " + quote_token(path)
            return self.run(command, ctx, timeout=timeout)
        finally:
            for path in paths:
                try:
                    os.remove(path)
                except OSError:
                    pass

    @tool("spawn_points", "A spawner's extra spawn points: list them, add one, move one or remove one (index from "
          "the list). points adds several at once.",
          schema({"spawner": ID, "action": {"type": "string", "enum": ["list", "add", "move", "remove"]},
                  "index": {"type": "integer", "minimum": 0}, "position": VEC, "heading_deg": NUM,
                  "points": {"type": "array", "items": {"type": "object", "properties": {
                      "position": VEC, "heading": NUM}, "required": ["position"], "additionalProperties": False}}},
                 ["spawner", "action"]))
    def spawn_points(self, args, ctx):
        action = args["action"]
        spawner = quote_token(args["spawner"])
        if action == "list":
            return self.run("spawn-points " + spawner, ctx)
        if action in ("move", "remove") and "index" not in args:
            raise ToolError("index is missing")
        if action in ("add", "move") and "position" not in args:
            points = args.get("points") or []
            if not points:
                raise ToolError("position is missing")
            result = None
            for point in points[:1] if action == "move" else points:
                one = dict(args, position=point["position"], heading_deg=point.get("heading", 0))
                result = self.spawn_points(one, ctx)
            return result
        command = "spawn-point-%s %s" % (action, spawner)
        if action != "add":
            command += " %d" % args["index"]
        if action != "remove":
            command += " %s %s" % (self.vec(args["position"], "position"),
                                   number(args.get("heading_deg", 0), "heading_deg"))
        return self.run(command, ctx)

    @tool("string_voice", "The voice sound (a sound preset) and animation played with a string. Without sound and "
          "animation it only shows them; sound \"none\" takes the voice off.",
          schema({"string": {"type": ["integer", "string"]}, "sound": {"type": "string"},
                  "animation": {"type": "string"}}, ["string"]), destructive=True)
    def string_voice(self, args, ctx):
        command = "string-voice " + quote_token(args["string"])
        if "sound" in args or "animation" in args:
            command += " " + quote_token(args.get("sound", "-"))
        if "animation" in args:
            command += " " + quote_token(args["animation"])
        return self.run(command, ctx)


    MESH_VALUE = {"type": ["number", "string", "boolean", "array"]}
    MESH_REGION = {"type": "object", "additionalProperties": MESH_VALUE,
                   "description": "Where: {shape: box|zone|selection|cylinder|tube|profile|sphere|prism|path|inside|all, "
                                  "plus that shape's values, e.g. min/max, center/size/heading, zone, radius/height, "
                                  "from/to, points, waypath, width. inside: a building's rooms, "
                                  "solid=<its meshes>, solid_proxies=<interior proxies>}"}
    MESH_ARGS = {"type": "object", "additionalProperties": MESH_VALUE,
                 "description": "The command's key=value settings (see mesh_history action=help). [x,y,z] becomes "
                                "x,y,z; [[x,y],[x,y]] becomes x,y;x,y; text such as \"TERR*,!ROCK*\" is passed as it is."}

    @staticmethod
    def mesh_value(value, key):
        if isinstance(value, bool):
            return "true" if value else "false"
        if isinstance(value, (int, float)):
            return repr(value) if isinstance(value, float) else str(value)
        if isinstance(value, str):
            return value
        if isinstance(value, list):
            parts = []
            for item in value:
                if isinstance(item, list):
                    parts.append(",".join(Tools.mesh_value(v, key) for v in item))
                else:
                    parts.append(Tools.mesh_value(item, key))
            sep = ";" if value and isinstance(value[0], list) else ","
            return sep.join(parts)
        raise ToolError("%s: settings must be numbers, text, true/false or lists" % key)

    def mesh_line(self, command, settings):
        line = "mesh-" + command
        for key, value in settings:
            if any(ch in key for ch in ' \t="'):
                raise ToolError("bad setting name %r" % key)
            line += " " + quote_token("%s=%s" % (key, self.mesh_value(value, key)))
        return line

    @tool("mesh_open", "Open a .w3d model for editing with the mesh tools: node = a terrain object's id (its model, "
          "in world coordinates), or file = a .w3d path (relative to the mod folder; mix files are searched too), "
          "or model = a model name placed in the level. One model is open at a time.",
          schema({"node": ID, "file": {"type": "string"}, "model": {"type": "string"},
                  "placement": {"type": "boolean"}, "discard": {"type": "boolean"}}))
    def mesh_open(self, args, ctx):
        return self.run(self.mesh_line("open", args.items()), ctx)

    @tool("mesh_edit", "Change the open model; it shows in the editor at once and mesh_history can undo it. "
          "command: cut, crop, split (into=NAME), delete-faces, subdivide (edge=), deform (op=move|raise|flatten|"
          "ramp|follow|smooth|noise|scale|rotate|terrace|drape|snap, falloff=), add (type=grid|box|wall|ramp|plane|"
          "prism|cylinder|tube|road, texture=), paint (color=), uv, import (file=, meshes=, to=, heading=; "
          "replace=OLD* swaps a building in place; proxies=), delete-proxies (name=), rename, model-rename, delete, duplicate, "
          "transform, flags, texture, merge, normals. New terrain: add type=grid, shape it with deform, join it to "
          "the old ground with deform op=drape onto=<meshes>. To open a building's lower floors: cut with region "
          "{shape: inside, solid: <building meshes>, solid_proxies: <interior proxies>} removes ground only inside its rooms.",
          schema({"command": {"type": "string", "enum": ["cut", "crop", "split", "delete-faces", "subdivide",
                                                         "deform", "add", "paint", "uv", "import", "delete-proxies", "rename",
                                                         "model-rename", "delete", "duplicate", "transform",
                                                         "flags", "texture", "merge", "normals"]},
                  "meshes": {"type": "string", "description": "which meshes, e.g. TERR*,!ROCK* (default all)"},
                  "region": MESH_REGION, "args": MESH_ARGS, "apply": {"type": "boolean"}}, ["command"]))
    def mesh_edit(self, args, ctx):
        return self.run(self.mesh_line(args["command"], self.mesh_settings(args)), ctx)

    @tool("mesh_query", "Read the open model: info (meshes, triangles, textures, collision), height (ground z at "
          "x,y), raycast (from, to), vertices (in a region), check (degenerate triangles, open edges), proxies "
          "(interiors, doors and VIS the model places), inside (is x,y,z in the rooms of solid=/solid_proxies=).",
          schema({"command": {"type": "string", "enum": ["info", "height", "raycast", "vertices", "check", "proxies", "inside"]},
                  "meshes": {"type": "string"}, "region": MESH_REGION, "args": MESH_ARGS}, ["command"]),
          read_only=True)
    def mesh_query(self, args, ctx):
        return self.run(self.mesh_line(args["command"], self.mesh_settings(args)), ctx)

    def mesh_settings(self, args):
        settings = []
        for key, value in args.items():
            if key == "command":
                continue
            if key in ("region", "args"):
                if not isinstance(value, dict):
                    raise ToolError("%s must be an object" % key)
                settings.extend(value.items())
            else:
                settings.append((key, value))
        return settings

    @tool("mesh_history", "The open model: undo/redo (steps), apply (show it in the editor now), status, close "
          "(discard=true drops unsaved changes and shows the saved file again), help (every mesh command and "
          "setting).",
          schema({"action": {"type": "string", "enum": ["undo", "redo", "apply", "status", "close", "help"]},
                  "steps": {"type": "integer", "minimum": 1}, "discard": {"type": "boolean"}}, ["action"]))
    def mesh_history(self, args, ctx):
        settings = [(k, v) for k, v in args.items() if k != "action"]
        return self.run(self.mesh_line(args["action"], settings), ctx)

    @tool("mesh_save", "Write the open model to its .w3d (or to file). rename = a new model name (the file becomes "
          "<name>.w3d unless file is given). The first overwrite keeps the original as .orig. Regenerate "
          "pathfind and VIS after terrain changes. show = true also places a new model in the level (at 0,0,0, "
          "with a temporary terrain preset).",
          schema({"file": {"type": "string"}, "rename": {"type": "string"}, "backup": {"type": "boolean"},
                  "show": {"type": "boolean"}}),
          destructive=True)
    def mesh_save(self, args, ctx):
        return self.run(self.mesh_line("save", args.items()), ctx)

    MESH_REPEAT = {"type": "object", "properties": {
        "along": {"type": "array", "minItems": 2, "items": VEC}, "every": {"type": "number", "exclusiveMinimum": 0},
        "start": {"type": "number", "minimum": 0, "description": "metres before the first copy (default 0)"}},
        "required": ["along", "every"], "additionalProperties": False}

    @tool("mesh_batch", "Run many mesh edits (and queries) in one call, in order: much faster than one mesh_edit each, "
          "one undo step, and the editor refreshes once at the end. Each edit is what mesh_edit takes. repeat makes "
          "copies along a route, for frames, posts, fences or lamps: {along: [[x,y,z],...], every: <metres>}. It works "
          "for add and import. Positions in the edit (center, from, to, points) are then relative to each stop: x = "
          "forward along the route, y = left, z = up, and the copy turns with the route. Copies are named NAME_01, "
          "NAME_02... Give repeat once for the whole batch, or on single edits. It stops at the first error; the edits "
          "before it stay, so send only the rest again.",
          schema({"edits": {"type": "array", "minItems": 1, "maxItems": 200, "items": {
              "type": "object", "properties": {
                  "command": {"type": "string", "description": "a mesh_edit or mesh_query command"},
                  "meshes": {"type": "string"}, "region": {"type": "object"}, "args": {"type": "object"},
                  "repeat": MESH_REPEAT}, "required": ["command"], "additionalProperties": False}},
              "repeat": MESH_REPEAT}, ["edits"]), long_running=True)
    def mesh_batch(self, args, ctx):
        return self.run_with_files("mesh-batch", [json.dumps(args).encode("utf-8")], ctx, timeout=1800)


    @tool("game_test", "Run the open level in a separate test copy of the game, minimised and muted, and watch for "
          "faults: missing objects, scripts, presets, conversations and files, objects that fall through the ground, "
          "crashes. Only when the user asked for a test. steps play the mission: go (to an object or zone), visit (a "
          "position), poke, kill, custom (a custom event), wait. It returns at once; then call game_test_report with "
          "wait.",
          schema({"seconds": {"type": "integer", "minimum": 10, "maximum": 1800}, "immortal": {"type": "boolean"},
                  "steps": {"type": "array", "maxItems": 200, "items": {"type": "object", "properties": {
                      "do": {"type": "string", "enum": ["go", "visit", "poke", "kill", "custom", "wait"]},
                      "id": {"type": "integer"}, "position": VEC, "type": {"type": "integer"},
                      "param": {"type": "integer"},
                      "wait": {"type": "number", "description": "seconds before the next step (default 2)"}},
                      "required": ["do"], "additionalProperties": False}}}), destructive=True, long_running=True)
    def game_test(self, args, ctx):
        plan = ["immortal"] if args.get("immortal") else []
        for step in args.get("steps", []):
            kind = step.get("do")
            line = kind
            if kind == "visit":
                if "position" not in step:
                    raise ToolError("a visit step needs a position")
                line += " " + self.vec(step["position"], "position")
            elif kind == "custom":
                line += " %d %d %d" % (step.get("id", 0), step.get("type", 0), step.get("param", 0))
            elif kind in ("go", "poke", "kill"):
                if "id" not in step:
                    raise ToolError("a %s step needs an id" % kind)
                line += " %d" % step["id"]
            elif kind != "wait":
                raise ToolError("unknown step %s" % kind)
            plan.append(line + " " + number(step.get("wait", 2), "wait"))
        data = "".join(line + "\r\n" for line in plan).encode("latin-1")
        return self.run_with_files("game-test %d" % args.get("seconds", 60), [data], ctx, timeout=600)

    @tool("game_test_report", "The faults and events of the running or last game test. wait: seconds to wait for its "
          "end (up to 300).", schema({"wait": {"type": "integer", "minimum": 0, "maximum": 300}}), read_only=True)
    def game_test_report(self, args, ctx):
        end = time.time() + min(args.get("wait", 0), 300)
        while True:
            report = self.run("game-test-report", ctx)
            if not isinstance(report, dict) or not report.get("running") or time.time() >= end:
                return report
            if ctx and ctx.cancel.wait(1):
                raise ToolError("cancelled")
            if not ctx:
                time.sleep(1)

    @tool("game_test_stop", "Stop the running game test.", schema())
    def game_test_stop(self, args, ctx):
        return self.run("game-test-stop", ctx)

    @tool("game_test_setup", "Get or set the test game: the .exe of a separate copy of the game (never the installed "
          "one), and its arguments with {map}. Ask the user for the path.",
          schema({"exe": {"type": "string"}, "arguments": {"type": "string"}}), destructive=True)
    def game_test_setup(self, args, ctx):
        command = "game-test-setup"
        if "exe" in args:
            command += " " + quote_token(args["exe"])
            if "arguments" in args:
                command += " " + quote_token(args["arguments"])
        elif "arguments" in args:
            raise ToolError("give exe with arguments")
        return self.run(command, ctx)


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


    def ask(self, question, timeout=600):
        """Asks the person through the client: True or False, or None when the client cannot ask."""
        if not self.server.can_ask:
            return None
        reply = self.server.request("elicitation/create", {
            "message": question, "requestedSchema": {"type": "object", "properties": {}}}, timeout, self.cancel)
        if reply is None or "result" not in reply:
            return False
        return reply["result"].get("action") == "accept"


class Server:
    can_ask = False

    def __init__(self, config):
        self.asked = {}
        self.asked_lock = threading.Lock()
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

    def request(self, method, params, timeout, cancel):
        """A request from us to the client; None when no answer came."""
        waiting = [threading.Event(), None]
        with self.asked_lock:
            request_id = "ask-%d-%d" % (os.getpid(), int(time.time() * 1000))
            self.asked[request_id] = waiting
        self.send({"jsonrpc": "2.0", "id": request_id, "method": method, "params": params})
        deadline = time.time() + timeout
        while not waiting[0].wait(0.2) and time.time() < deadline and not cancel.is_set():
            pass
        with self.asked_lock:
            self.asked.pop(request_id, None)
        return waiting[1]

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

        if method is None:
            with self.asked_lock:
                waiting = self.asked.get(request_id) if isinstance(request_id, str) else None
            if waiting is not None:
                waiting[1] = message
                waiting[0].set()
            return

        if method == "initialize":
            self.can_ask = "elicitation" in (params.get("capabilities") or {})
            wanted = params.get("protocolVersion")
            version = wanted if wanted in PROTOCOL_VERSIONS else PROTOCOL_VERSIONS[0]
            self.reply(request_id, {
                "protocolVersion": version,
                "capabilities": {"tools": {"listChanged": False}},
                "serverInfo": {"name": SERVER_NAME, "version": SERVER_VERSION},
                "instructions": "Drives the Renegade Level Editor. Open a level with level_open first. Objects "
                                "are addressed by node ID. Object edits undo with undo, preset edits with "
                                "preset_undo. Nothing is written to disk until level_save, level_save_copy, "
                                "presets_save or an export (temporary presets and imported files are written "
                                "at once). New permanent presets need presets_save as well as level_save. "
                                "Call presets_save when your preset changes are done; closing the editor also "
                                "saves changed presets, but not the level."})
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
        self.link.stop(final=True)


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
