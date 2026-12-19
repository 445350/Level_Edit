"""A tiny stdio MCP client for testing leveledit_mcp.py."""

import json
import os
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.join(HERE, "..", "leveledit_mcp.py")


class Client:
    def __init__(self, server_args, log_path=None):
        self.process = subprocess.Popen([sys.executable, SERVER] + server_args, stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=open(log_path or os.devnull, "w"),
                                        text=True, encoding="utf-8", bufsize=1)
        self.next_id = 1
        self.responses = {}
        self.progress = []
        self.cond = threading.Condition()
        threading.Thread(target=self.read_loop, daemon=True).start()

    def read_loop(self):
        for line in self.process.stdout:
            message = json.loads(line)
            with self.cond:
                if "id" in message and ("result" in message or "error" in message):
                    self.responses[message["id"]] = message
                elif message.get("method") == "notifications/progress":
                    self.progress.append(message["params"])
                self.cond.notify_all()

    def send(self, message):
        self.process.stdin.write(json.dumps(message) + "\n")
        self.process.stdin.flush()

    def request(self, method, params=None, progress_token=None, wait=True):
        request_id = self.next_id
        self.next_id += 1
        params = dict(params or {})
        if progress_token is not None:
            params["_meta"] = {"progressToken": progress_token}
        self.send({"jsonrpc": "2.0", "id": request_id, "method": method, "params": params})
        return self.wait(request_id) if wait else request_id

    def wait(self, request_id, timeout=3600):
        deadline = time.time() + timeout
        with self.cond:
            while request_id not in self.responses:
                if not self.cond.wait(timeout=max(0.1, deadline - time.time())) and time.time() > deadline:
                    raise TimeoutError("no answer to request %d" % request_id)
            return self.responses.pop(request_id)

    def initialize(self):
        result = self.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                             "clientInfo": {"name": "test", "version": "0"}})
        self.send({"jsonrpc": "2.0", "method": "notifications/initialized"})
        return result

    def call(self, name, args=None, progress_token=None, expect_error=False):
        start = time.time()
        response = self.request("tools/call", {"name": name, "arguments": args or {}}, progress_token)
        result = response["result"]
        elapsed = time.time() - start
        text = "".join(c.get("text", "") for c in result["content"] if c["type"] == "text")
        if result.get("isError") and not expect_error:
            raise RuntimeError("%s failed: %s" % (name, text))
        data = result.get("structuredContent")
        if data is None:
            try:
                data = json.loads(text)
            except ValueError:
                data = text
        return data, result, elapsed

    def cancel(self, request_id):
        self.send({"jsonrpc": "2.0", "method": "notifications/cancelled",
                   "params": {"requestId": request_id, "reason": "test"}})

    def close(self):
        self.process.stdin.close()
        self.process.wait(timeout=120)
