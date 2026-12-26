"""The language model that the engine runs itself: a GGUF file in a folder, and llama.cpp's server as a program of its own.

The files are only read. The server starts when a job needs the model, listens on this computer only, and stops
before a render. When nothing uses it for long it frees its memory, and it ends together with the orchestrator.
"""
import atexit, collections, os, re, secrets, socket, subprocess, threading, time
from pathlib import Path

import httpx

from . import NoAnswer, ProviderError, Unavailable
from .llm import THINKING, LocalLlm

PART = re.compile(r"-(\d{5})-of-(\d{5})\.gguf$", re.I)
NOT_MODELS = ("mmproj", "imatrix", "mtp-")  # Helpers that lie beside a model. They cannot write text alone.
LOADING_S = 900  # Tens of gigabytes from a hard disk take minutes.
IDLE_S = 900

Model = collections.namedtuple("Model", "path name bytes")
State = collections.namedtuple("State", "state message")


def models(folder):
    """The models in a folder, largest first, and what is wrong with those that are not complete."""
    files = {p.name: p for p in folder.iterdir() if p.suffix.lower() == ".gguf" and not p.name.lower().startswith(NOT_MODELS) and p.is_file()}
    sets, whole, broken = {}, [], []
    for name, path in files.items():
        part = PART.search(name)
        # A model in several files is opened by its first one.
        sets.setdefault((PART.sub("", name), int(part[2])) if part else (name[:-5], 0), []).append(path)
    for (name, count), paths in sets.items():
        missing = [each for each in (f"{name}-{i:05}-of-{count:05}.gguf" for i in range(1, count + 1)) if each.lower() not in {p.name.lower() for p in paths}]
        paths.sort(key=lambda path: path.name.lower())
        if missing:
            broken.append(f"{name} is not complete: {', '.join(missing[:3])}{' and more' if len(missing) > 3 else ''} is missing in {folder}. Download it again.")
            continue
        damaged = next((path.name for path in paths if not is_gguf(path)), None)
        if damaged:
            broken.append(f"{damaged} in {folder} is not a complete GGUF file. Download it again.")
            continue
        whole.append(Model(paths[0], name, sum(path.stat().st_size for path in paths)))
    return sorted(whole, key=lambda model: (-model.bytes, model.name)), broken


def is_gguf(path):
    with open(path, "rb") as file:
        return file.read(4) == b"GGUF"


def launch(program):
    """The beginning of the command. Tests put another program here."""
    return [str(program)]


def die_with_us(process):
    """A program outlives the one that started it. This ends it even if the orchestrator is killed. Call the answer when it has ended."""
    if os.name != "nt":
        # A shell waits for the end of its input, which comes when we end, however that happens.
        guard = subprocess.Popen(["/bin/sh", "-c", 'read -r _; kill -9 "$1" 2>/dev/null', "guard", str(process.pid)], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)

        def let_go():
            guard.kill()  # First, so that it never ends another program that got the same number.
            guard.wait()
            guard.stdin.close()
        return let_go
    import ctypes
    from ctypes import wintypes

    class Basic(ctypes.Structure):
        _fields_ = [("process_time", ctypes.c_int64), ("job_time", ctypes.c_int64), ("flags", wintypes.DWORD), ("least", ctypes.c_size_t), ("most", ctypes.c_size_t),
                    ("processes", wintypes.DWORD), ("affinity", ctypes.c_size_t), ("priority", wintypes.DWORD), ("scheduling", wintypes.DWORD)]

    class Extended(ctypes.Structure):
        _fields_ = [("basic", Basic), ("io", ctypes.c_uint64 * 6), ("sizes", ctypes.c_size_t * 4)]

    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateJobObjectW.restype = wintypes.HANDLE
    kernel.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
    kernel.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
    kernel.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    job, limits = kernel.CreateJobObjectW(None, None), Extended()
    limits.basic.flags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    if not job or not kernel.SetInformationJobObject(job, 9, ctypes.byref(limits), ctypes.sizeof(limits)) or not kernel.AssignProcessToJobObject(job, int(process._handle)):
        raise ctypes.WinError(ctypes.get_last_error())
    return lambda: kernel.CloseHandle(job)


class Server:
    """The one llama-server of this process."""

    def __init__(self):
        self.lock = threading.RLock()
        self.http = httpx.Client(timeout=2, trust_env=False)
        self.process = self.plan = self.log = self.address = self.key = None
        self.healthy, self.stopped, self.close_job = False, True, None

    def start(self, plan, log):
        """Begins to load the model, unless it is loaded already. Does not wait."""
        with self.lock:
            if self.plan == plan and self.process and self.process.poll() is None:
                return
            self.stop()
            with socket.socket() as free:
                free.bind(("127.0.0.1", 0))
                port = free.getsockname()[1]
            # The key keeps web pages and other programs on this computer away from the server.
            self.address, self.key = f"http://127.0.0.1:{port}", secrets.token_urlsafe(24)
            env = {**{k: v for k, v in os.environ.items() if not k.startswith("LLAMA_")}, "LLAMA_API_KEY": self.key}
            log.parent.mkdir(parents=True, exist_ok=True)
            self.plan, self.log, self.healthy, self.stopped = plan, log, False, False
            try:
                with open(log, "wb") as out:
                    self.process = subprocess.Popen([*plan, "--port", str(port)], env=env, stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            except OSError as error:
                self.process = None
                log.write_text(f"error: {error}", "utf-8")
                return
            self.close_job = die_with_us(self.process)

    def stop(self):
        with self.lock:
            process, self.process, self.stopped, self.healthy, self.plan = self.process, None, True, False, None
            if process and process.poll() is None:
                process.terminate()
                try:
                    process.wait(10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
            if self.close_job:
                self.close_job()
                self.close_job = None

    def state(self, plan):
        """stopped, starting, ready or failed, for the model of this plan."""
        with self.lock:
            if self.stopped or self.plan != plan:
                return "stopped"
            if not self.process or self.process.poll() is not None:
                return "failed"
            if not self.healthy:
                try:
                    self.healthy = self.http.get(self.address + "/health").status_code == 200
                except httpx.HTTPError:
                    pass
            return "ready" if self.healthy else "starting"

    def said(self):
        return self.log.read_text("utf-8", errors="replace") if self.log and self.log.exists() else ""

    def lacks_memory(self):
        low = self.said().lower()
        return any(sign in low for sign in ("out of memory", "failed to allocate", "unable to allocate", "outofdevicememory", "bad_alloc"))

    def why(self):
        """Why the server ended, in words that help."""
        code, text = self.process.returncode if self.process else None, self.said()
        low = text.lower()
        if code in (0xC0000135, -1073741515):
            return "A Windows component is missing. Install the \"Microsoft Visual C++ Redistributable\" (x64) from Microsoft and try again."
        if "unknown model architecture" in low:
            return "This version of llama.cpp does not know this kind of model. Put a newer one on this computer and name its llama-server under paths.llama_server in config.json."
        if "not within the file bounds" in low:
            return "The model file is not complete. Download it again."
        if self.lacks_memory():
            return "There is not enough free memory for the model. Close other programs and try again."
        lines = [re.sub(r"^[\d.]+ [A-Z] ", "", line).strip() for line in text.splitlines() if line.strip()]
        said = [line for line in lines if "error" in line.lower() or "failed" in line.lower()] or lines[-1:]
        return f"llama.cpp stopped: {said[0][:300] if said else f'exit code {code}'}. Everything it said is in {self.log}."


SERVER = Server()
atexit.register(SERVER.stop)


class GgufLlm(LocalLlm):
    """A model file that the engine runs itself."""

    def __init__(self, settings, config, server=SERVER):
        super().__init__({**settings, "endpoint": "http://127.0.0.1/v1"})
        self.ollama, self.server, self.log = False, server, config.database.with_name("model_server.log")
        self.program = config.tool("llama_server")
        self.wanted = config.tool_path("llama_server")
        given = settings.get("model_folder", "").strip().strip('"').strip()
        self.folder, self.file = config.path(given) if given else None, settings.get("model_file", "")
        if self.folder and self.folder.suffix.lower() == ".gguf":
            self.folder, self.file = self.folder.parent, self.folder.name
        self.thinks = self.effort != "none"

    # ---- The files ----

    def choices(self):
        try:
            return models(self.folder)[0] if self.folder else []
        except OSError:
            return []

    def model(self):
        """The chosen model, or the largest one in the folder. Raises ProviderError if there is none."""
        if not self.folder:
            raise ProviderError("No model folder is chosen. Choose the folder with your .gguf file under Settings.", permanent=True)
        try:
            whole, broken = models(self.folder)
        except FileNotFoundError:
            raise ProviderError(f"The model folder {self.folder} does not exist. Is the drive connected? Otherwise choose another folder under Settings.", permanent=True) from None
        except OSError as error:
            raise ProviderError(f"The model folder {self.folder} cannot be read: {error.strerror or error}.", permanent=True) from None
        if not whole:
            raise ProviderError(broken[0] if broken else f"There is no language model in {self.folder}. It needs a .gguf file.", permanent=True)
        return next((model for model in whole if self.file and model.path.name.lower() == self.file.lower()), whole[0])

    @property
    def name(self):
        try:
            return self.model().name
        except ProviderError:
            return "none"

    @name.setter
    def name(self, value):
        """The base class sets the name from llm.model, which is for other servers."""

    def ready(self):
        try:
            self.model()
        except ProviderError as error:
            return str(error)
        return None if self.program else f"llama.cpp, the program that runs the model, is missing: {self.wanted}. Close the video service and start it again, which gets it, or run: python tools/get_llama.py"

    # ---- The server ----

    def plan(self):
        """The command that runs the model. llama.cpp itself puts as much on the graphics card as fits, and reads very
        large lookup tables from the disk; giving it the place of any part by hand would turn that off. What it remembers of
        a text is kept in 8 bits: that way an 8B with 16384 tokens fits on a card with 8 GB, and is twice as fast."""
        model = self.model()
        return (*launch(self.program), "--model", str(model.path), "--alias", model.name, "--host", "127.0.0.1", "--ctx-size", str(self.context), "--parallel", "1", "--cache-type-k", "q8_0", "--cache-type-v", "q8_0",
                "--reasoning", "on" if self.thinks else "off", "--reasoning-budget", str(THINKING if self.thinks else 0), "--sleep-idle-seconds", str(IDLE_S), "--offline", "--no-ui")

    def status(self):
        missing = self.ready()
        if missing:
            return State("missing", missing)
        state = self.server.state(self.plan())
        return State(state, {"stopped": "The model is found. It starts by itself when a video needs it.", "starting": "The model is loading. This can take a few minutes.",
                             "ready": "The model is loaded.", "failed": ""}[state] or self.server.why())

    def start(self):
        missing = self.ready()
        if missing:
            raise ProviderError(missing, permanent=True)
        self.server.start(self.plan(), self.log)

    def _load(self, check):
        self.start()
        begun, plan = time.monotonic(), self.plan()
        while (state := self.server.state(plan)) != "ready":
            check()
            if state == "failed":
                # Memory comes back when another program ends, so that is worth waiting for.
                raise (Unavailable if self.server.lacks_memory() else ProviderError)(f"The model {self.name} could not be started. {self.server.why()}")
            if state == "stopped":
                raise ProviderError("The model was stopped while it was loading.")
            if time.monotonic() - begun > LOADING_S:
                self.server.stop()
                raise ProviderError(f"The model {self.name} was not loaded after {LOADING_S // 60} minutes.")
            time.sleep(0.3)
        self.endpoint = self.server.address + "/v1"
        self.http.headers["Authorization"] = f"Bearer {self.server.key}"

    def generate_json(self, role, prompt, schema, system="", check=lambda: None, attempt=0, think=False, waiting=lambda: None):
        self.spent = None
        self._load(waiting)
        try:
            return super().generate_json(role, prompt, schema, system, check, attempt, think, waiting)
        except NoAnswer:
            self.server.stop()  # It is stuck. The next question starts it anew.
            raise

    def build(self):
        """The size of the files. Reading tens of gigabytes for a hash would take minutes."""
        try:
            return {"version": f"{self.model().bytes} bytes"}
        except ProviderError:
            return {}

    def _count(self, text):
        try:
            return len(self.http.post(self._root() + "/tokenize", json={"content": text}).json()["tokens"])
        except (httpx.HTTPError, ValueError, KeyError):
            return None

    def _effort(self):
        """The wanted effort, or "high" where the model's template does not know it: Qwen4 has no medium."""
        caps = self.http.get(self._root() + "/props").json().get("chat_template_caps") or {}
        return "high" if self.effort in (caps.get("reasoning_effort_rejected") or []) else self.effort

    # What Qwen recommends with and without thinking. Its penalty for repeated words is left out: JSON has to repeat its keys.
    def _temperature(self, think):
        return (1.0 if think else 0.7) if self.warmth is None else self.warmth

    def _extras(self, think):
        """The model's template turns thinking off. Qwen4's refuses an effort beside that, and Qwen3's ignores efforts."""
        return {"top_p": 0.95 if think else 0.8, "top_k": 20, "min_p": 0.0, **({"reasoning_effort": self._effort()} if think else {"chat_template_kwargs": {"enable_thinking": False}})}

    def release(self):
        self.server.stop()
