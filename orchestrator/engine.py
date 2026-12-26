"""A connection to one `animator serve` process, for ordinary threads."""
import itertools, json, queue, subprocess, threading, time


SILENCE = 600  # Seconds. An engine that says nothing for so long hangs. Even slow computers draw a picture in less.


class EngineError(Exception):
    """The engine said no. `errors` are diagnostics as in common.schema.json."""

    def __init__(self, result):
        self.result, self.errors = result, result.get("errors") or []
        super().__init__("; ".join(f"{e['code']}: {e['message']}" for e in self.errors[:4]) or "The engine failed.")

    @property
    def codes(self):
        return {error["code"] for error in self.errors}


class Engine:
    def __init__(self, program, workspace, renderer="auto", ffmpeg=None, home=None):
        self.command = [str(program), "--workspace", str(workspace), "--renderer", renderer]
        self.command += ["--ffmpeg", str(ffmpeg)] if ffmpeg else []
        self.command += ["--home", str(home)] if home else []
        self.command.append("serve")
        self.process = None
        self.ids = itertools.count(1)
        self.lock = threading.Lock()
        self.answers, self.renders = {}, {}
        self.manifest = {}

    def _start(self):
        with self.lock:
            if self.process and self.process.poll() is None:
                return
            self.answers, self.renders = {}, {}
            self.process = subprocess.Popen(self.command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            threading.Thread(target=self._read, args=(self.process, self.answers, self.renders), daemon=True).start()

    def _read(self, process, answers, renders):
        for line in process.stdout:
            try:
                message = json.loads(line)
            except ValueError:  # Nothing after this can be trusted.
                process.kill()
                break
            method, params = message.get("method"), message.get("params")
            if method in ("render.progress", "render.finished"):
                self._box(renders, params["render_id"]).put((method, params))
            elif message.get("id") is not None:
                self._box(answers, message["id"]).put(message)
        try:  # It must be gone before anybody is told, or the next question would still go to it.
            process.wait(5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
        for box in [*list(answers.values()), *list(renders.values())]:
            box.put(None)  # The process has ended.

    def _box(self, boxes, key):
        with self.lock:
            return boxes.setdefault(key, queue.Queue())

    def _hangs(self, process):
        """Ends an engine that no longer answers. The next call starts a new one."""
        process.kill()
        process.wait()
        return ConnectionError(f"The engine said nothing for {SILENCE / 60:.0f} minutes and was stopped.")

    def call(self, method, **params):
        """The whole result of an operation, also if it failed."""
        self._start()
        number, silent, process = next(self.ids), 0, self.process  # Counted waits, not the clock: the computer may have slept.
        box = self._box(self.answers, number)
        try:
            with self.lock:
                self.process.stdin.write(json.dumps({"jsonrpc": "2.0", "id": number, "method": method, "params": params}).encode() + b"\n")
                self.process.stdin.flush()
        except OSError:
            raise ConnectionError("The engine stopped unexpectedly.") from None
        while True:
            try:
                message = box.get(timeout=1)
                break
            except queue.Empty:
                if process.poll() is not None and box.empty():
                    message = None
                    break
                silent += 1
                if silent >= SILENCE:
                    raise self._hangs(process) from None
        self.answers.pop(number, None)
        if message is None:
            raise ConnectionError("The engine stopped unexpectedly.")
        if "error" in message:
            raise ValueError(message["error"]["message"])
        return message["result"]

    def do(self, method, **params):
        """The result of an operation that has to succeed."""
        result = self.call(method, **params)
        if not result["ok"]:
            raise EngineError(result)
        return result

    def render(self, method, progress=lambda done, total: None, check=lambda: None, **params):
        """Waits for a render. `check` may raise to stop it; finished chunks are kept."""
        for _ in range(SILENCE):
            result = self.call(method, **params)
            if result["ok"] or {e["code"] for e in result["errors"]} != {"E_BUSY"}:
                break
            check()
            time.sleep(1)
        if not result["ok"]:
            raise EngineError(result)
        if not result["data"].get("started"):
            return result
        render_id = result["render_id"]
        box, process, silent = self._box(self.renders, render_id), self.process, 0
        try:
            while True:
                try:
                    message = box.get(timeout=0.5)
                except queue.Empty:
                    check()
                    silent += 0.5
                    if silent >= SILENCE:
                        raise self._hangs(process) from None
                    continue
                silent = 0
                if message is None:
                    raise ConnectionError("The engine stopped during a render. Its finished chunks are kept.")
                method, params_ = message
                if method == "render.finished":
                    if not params_["ok"]:
                        raise EngineError(params_)
                    return params_
                if params_.get("frames_total"):
                    progress(params_["frames_done"], params_["frames_total"])
                check()
        except ConnectionError:
            raise
        except EngineError:
            raise
        except BaseException:
            self.call("render.cancel", project=params["project"])
            try:
                while (message := box.get(timeout=60)) is not None and message[0] != "render.finished":
                    pass
            except queue.Empty:
                self._hangs(process)
            raise
        finally:
            self.renders.pop(render_id, None)

    def capabilities(self, section):
        if section not in self.manifest:
            self.manifest[section] = self.do("engine.capabilities", section=section)["data"][section]
        return self.manifest[section]

    def close(self):
        if self.process and self.process.poll() is None:
            try:
                self.process.stdin.close()
                self.process.wait(timeout=20)
            except (OSError, subprocess.TimeoutExpired):
                self.process.kill()
