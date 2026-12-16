"""Drive the REA MCP server over stdio with JSON-RPC, for scripted reverse checks."""
import json
import os
import subprocess
import sys
import time

NODE = r"C:\Users\haoyu.yang\AppData\Local\Programs\nodejs\node.exe"
REA = r"C:\Users\haoyu.yang\AppData\Local\Programs\nodejs\node_modules\rea-agents\scripts\rea.mjs"

ENV = dict(os.environ)
ENV.update({
    "REA_ANALYSIS_PROVIDER": "ghidra",
    "GHIDRA_INSTALL_DIR": r"C:\tools\ghidra_12.1.4_PUBLIC",
    "JAVA_HOME": r"C:\tools\jdk-21.0.12.1+1",
    "REA_GHIDRA_STARTUP_TIMEOUT_MS": "3000000",
})


class Rea:
    def __init__(self):
        self.p = subprocess.Popen([NODE, REA, "mcp"], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                  env=ENV, text=True, encoding="utf-8",
                                  bufsize=1)
        self.n = 0
        self.call("initialize", {
            "protocolVersion": "2024-11-05",
            "capabilities": {},
            "clientInfo": {"name": "probe", "version": "1"},
        })
        self.notify("notifications/initialized", {})

    def send(self, obj):
        self.p.stdin.write(json.dumps(obj) + "\n")
        self.p.stdin.flush()

    def notify(self, method, params):
        self.send({"jsonrpc": "2.0", "method": method, "params": params})

    def call(self, method, params, timeout=1800):
        self.n += 1
        self.send({"jsonrpc": "2.0", "id": self.n, "method": method,
                   "params": params})
        want = self.n
        t0 = time.time()
        while True:
            line = self.p.stdout.readline()
            if not line:
                err = self.p.stderr.read()[-2000:]
                raise RuntimeError("server closed: %s" % err)
            line = line.strip()
            if not line:
                continue
            try:
                msg = json.loads(line)
            except json.JSONDecodeError:
                continue
            if msg.get("id") == want:
                return msg
            if time.time() - t0 > timeout:
                raise TimeoutError("no reply after %ds" % timeout)

    def tool(self, name, args, timeout=1800):
        r = self.call("tools/call", {"name": name, "arguments": args}, timeout)
        if "error" in r:
            return {"__error__": r["error"]}
        c = r.get("result", {}).get("content") or []
        out = []
        for part in c:
            if part.get("type") == "text":
                out.append(part["text"])
        txt = "\n".join(out)
        try:
            return json.loads(txt)
        except json.JSONDecodeError:
            return txt

    def close(self):
        try:
            self.p.stdin.close()
        except Exception:
            pass
        try:
            self.p.wait(timeout=10)
        except Exception:
            self.p.kill()


if __name__ == "__main__":
    target = sys.argv[1]
    r = Rea()
    try:
        print("open:", json.dumps(r.tool("open_binary", {"path": target}))[:400])
        ov = r.tool("binary_overview", {})
        print("overview:", json.dumps(ov)[:1500])
    finally:
        r.close()
