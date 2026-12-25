"""Talks to `animator serve` as another program would (SPEC.md section 10.3), and runs every operation's example.

Usage: python serve_test.py <animator>        Videos are left out without FFmpeg, unless AE_REQUIRE_FFMPEG is set.
"""
import json, os, queue, shutil, subprocess, sys, tempfile, threading, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
PROGRAM = str(Path(sys.argv[1]).resolve())  # It starts in another folder.
HAS_FFMPEG = bool(shutil.which("ffmpeg")) or any((ROOT / "tools/ffmpeg/bin").glob("ffmpeg*"))
assert HAS_FFMPEG or not os.environ.get("AE_REQUIRE_FFMPEG"), "FFmpeg is missing"


class Client:
    def __init__(self, folder, *options):
        command = [PROGRAM, "--home", str(ROOT), "--workspace", str(folder), "--renderer", "cpu", *options, "serve"]
        self.process = subprocess.Popen(command, cwd=folder, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.lines = queue.Queue()
        self.notes = []
        self.last_id = 0
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.process.stdout:
            self.lines.put(json.loads(line))
        self.lines.put(None)

    def next(self):
        message = self.lines.get(timeout=120)
        assert message is not None, "the engine ended"
        return message

    def raw(self, text):
        self.process.stdin.write(text.encode() + b"\n")
        self.process.stdin.flush()

    def ask(self, method, params=None):
        """The whole answer. Notifications that come first are kept."""
        self.last_id += 1
        self.raw(json.dumps({"jsonrpc": "2.0", "id": self.last_id, "method": method} | ({"params": params} if params is not None else {})))
        while "id" not in (message := self.next()):
            self.notes.append(message)
        assert message["id"] == self.last_id, message
        return message

    def call(self, method, **params):
        return self.ask(method, params)["result"]

    def finished(self):
        while not self.notes or self.notes[-1]["method"] != "render.finished":
            self.notes.append(self.next())
        notes, self.notes = self.notes, []
        return notes

    def close(self):
        self.process.stdin.close()
        assert self.process.wait(timeout=60) == 0


with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temporary:
    work = Path(temporary)
    client = Client(work)

    # Every operation's example works, in the order of the registry. "my_video" is made by the example of project.create.
    listed = client.call("engine.capabilities", section="operations")["data"]["operations"]
    for operation in listed:
        renders = operation["name"].startswith("render.")
        if operation["name"] in ("render.cancel", "engine.gpu_check") or (renders and not HAS_FFMPEG):
            continue  # Nothing to cancel, and no card for sure. Both have tests of their own.
        result = client.call(operation["name"], **operation["example"])
        assert result["ok"], (operation["name"], result)
        if result["data"].get("started"):
            *progress, last = client.finished()
            last = last["params"]
            assert last["ok"] and last["render_id"] == result["render_id"] and last["project_id"] == "my_video", last
            assert all(p["method"] == "render.progress" and p["params"]["render_id"] == result["render_id"] for p in progress) and progress
            assert (work / "my_video" / last["outputs"][0]["path"]).exists()

    # Malformed calls
    code = lambda message: message["error"]["code"]
    client.raw("{nonsense")
    assert code(client.next()) == -32700
    client.raw('{"id": 5}')
    assert code(client.next()) == -32600
    missing = client.ask("render.finl")
    assert code(missing) == -32601 and 'Use "render.final"' in missing["error"]["message"]
    assert code(client.ask("engine.info", [1])) == -32602
    # A failed operation is a normal answer.
    assert client.call("project.validate", project="nowhere")["errors"][0]["code"] == "E_IO"
    assert client.call("project.validate", project="..")["errors"][0]["code"] == "E_PATH_FORBIDDEN"
    assert client.call("project.validate", projct="my_video")["errors"][0]["code"] == "E_PARAMS"
    # Batches, notifications without an answer, and empty lines
    client.raw("")
    client.raw('{"jsonrpc": "2.0", "method": "engine.info"}')
    client.raw('[{"jsonrpc": "2.0", "id": "a", "method": "scene.list"}, {"jsonrpc": "2.0", "method": "scene.list"}, 7]')
    answers = client.next()
    assert [a.get("id") for a in answers] == ["a", None] and code(answers[1]) == -32600, answers

    if HAS_FFMPEG:
        # Other questions are answered during a render. A second one has to wait. Then it is cancelled.
        shutil.copytree(ROOT / "examples/memory_leak", work / "long", ignore=shutil.ignore_patterns("previews", "final", ".animator", "mix.wav"))
        started = client.call("render.final", project="long", workers=1)
        assert started["data"] == {"started": True}, started
        assert client.call("render.preview", project="my_video")["errors"][0]["code"] == "E_BUSY"
        assert client.call("render.inspect", project="long")["data"]["running"]
        assert client.call("scene.preview", project="my_video", at_ms=0, profile="draft")["ok"]
        assert client.call("render.cancel", project="long")["ok"]
        last = client.finished()[-1]["params"]
        assert last["errors"][0]["code"] == "E_CANCELLED" and last["render_id"] == started["render_id"], last
        # A mistake that is found before the render starts comes with the first answer.
        assert client.call("render.final", project="nowhere")["errors"][0]["code"] == "E_IO"
        # When the client goes away, the render stops.
        started = client.call("render.final", project="long", workers=1)
        assert started["ok"], started
        began = time.time()
        client.close()
        assert time.time() - began < 30
        status = json.loads((work / "long/.animator/renders" / started["render_id"] / "status.json").read_text("utf-8"))
        assert status["state"] == "cancelled", status["state"]
    else:
        client.close()

    limited = Client(work, "--allow", "read")
    assert limited.call("scene.preview", project="my_video")["errors"][0]["code"] == "E_NOT_PERMITTED"
    limited.close()

print("ok")
