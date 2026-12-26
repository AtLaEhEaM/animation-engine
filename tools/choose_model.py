"""Finds the language models on this Linux computer, also on Windows drives, and sets the engine up with one.
Model files are only read, never downloaded, moved or changed. Windows drives are connected for reading only.

Usage: animation-engine model [name] | voices, or python tools/choose_model.py [name] [--voices | --connect | --auto]

name       a part of the name of the model to use, such as 8b. Without it, there is a list to choose from
--auto     asks nothing: takes the model that config.example.json names, or else the largest, and the voices that act if
           their model is there. Does nothing about what is set up already
--voices   sets up the voices that act, for which it needs the folder of Qwen3-TTS
--connect  connects the drive with the chosen model again, if it was connected when the model was chosen
"""
import argparse, json, os, re, subprocess, sys, tempfile, time, urllib.error, urllib.request
from pathlib import Path

HOME = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HOME))
from orchestrator.config import load  # noqa: E402
from orchestrator.documents import read_json, write_json  # noqa: E402
from orchestrator.providers.local_model import models  # noqa: E402

DRIVE, CAST = HOME / "settings/model_drive.json", HOME / "settings/cast.json"
VOICES = HOME / ".venv-voices"
VOICE = "qw_ryan"  # For Balthazar, as soon as there are voices that act.
SKIP = {"windows", "program files", "program files (x86)", "programdata", "$recycle.bin", "system volume information", "node_modules", "steamapps"}
OTHER = re.compile(r"tts|image|embed|rerank|whisper|flux|diffusion|vae|clip", re.I)  # Models that cannot write a script.
DEEP, PATIENCE_S = 6, 40


def ask(question):
    try:
        return input(question).strip()
    except EOFError:
        return ""


# ---- Drives ----

def drives():
    """Every partition: its device, name, kind, size, UUID, and where it is connected."""
    try:
        done = subprocess.run(["lsblk", "--json", "--list", "--bytes", "--output", "PATH,LABEL,FSTYPE,SIZE,UUID,MOUNTPOINTS"], capture_output=True, text=True, timeout=20)
        return json.loads(done.stdout)["blockdevices"]
    except (OSError, ValueError, KeyError, subprocess.TimeoutExpired):
        return []


def places(drive):
    return [each for each in drive.get("mountpoints") or [] if each]


def called(drive):
    return f"{drive['label'] or 'without a name'}, {int(drive['size'] or 0) / 1e9:.0f} GB, {drive['path']}"


def udisks(*command):
    """What the file manager uses too. It asks for the password itself if the system wants one. Returns what went wrong."""
    try:
        done = subprocess.run(["udisksctl", *command], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, timeout=300)
    except (OSError, subprocess.TimeoutExpired) as error:
        return str(error)
    return done.stderr.strip() or "it was refused" if done.returncode else None


def connect(drive):
    """Connects a drive for reading only. That also works if Windows was not shut down completely. Returns where it is."""
    print(f"Connecting the Windows drive {called(drive)}, for reading only. Your password may be needed.", flush=True)
    trouble = udisks("mount", "--block-device", drive["path"], "--options", "ro")
    now = next((each for each in drives() if each["path"] == drive["path"]), None)
    if now and places(now):
        return places(now)[0]
    print(f"It could not be connected: {trouble}")
    return None


def windows(kinds=("ntfs", "exfat")):
    """The drives of Windows that are not connected, largest first."""
    return sorted((drive for drive in drives() if (drive["fstype"] or "").lower() in kinds and not places(drive) and int(drive["size"] or 0) > 8e9), key=lambda drive: -int(drive["size"]))


def locked():
    """Drives that BitLocker encrypts and nobody has opened."""
    return [drive for drive in windows(("bitlocker",)) if not list(Path("/sys/class/block", Path(drive["path"]).name, "holders").glob("*"))]


def remember(folder):
    """So that the drive can be connected again after the computer was off."""
    folder, best = str(Path(folder).resolve()), ("", None)
    for drive in drives():
        for place in places(drive):
            if (folder + "/").startswith(place.rstrip("/") + "/") and len(place) > len(best[0]):
                best = place, drive["uuid"]
    if best[1] and best[0].startswith(("/run/media/", "/media/")):
        write_json(DRIVE, {"uuid": best[1]})
    else:
        DRIVE.unlink(missing_ok=True)


def connect_again():
    config = load()
    folder = config["llm"].get("model_folder")
    if config["llm"].get("provider") != "gguf" or not folder or config.path(folder).is_dir():
        return
    if DRIVE.exists():
        uuid = read_json(DRIVE)["uuid"]
        drive = next((each for each in windows() if each["uuid"] == uuid), None)
        if drive:
            connect(drive)
    if not config.path(folder).is_dir():
        print(f"The folder with the model, {folder}, is not there. Is the drive connected?")
        for drive in locked():
            print(f"The drive {called(drive)} is locked by BitLocker. Open it in the file manager with its password or recovery key.")


# ---- Looking for files ----

def is_voices(folder):
    try:
        about = read_json(folder / "config.json")
        return "tts" in str(about.get("model_type", "")).lower() and any(folder.glob("*.safetensors"))
    except (OSError, ValueError, AttributeError):
        return False


class Found:
    """What the drives hold: `models` for text, and `voices`, the folders with Qwen3-TTS."""

    def __init__(self):
        self.models, self.voices, self.seen = [], [], set()
        # The folder of the example, without its drive: models/Qwen4-35B-A3B/UD-Q4_K_M.
        self.usual = tuple(re.split(r"[\\/]", read_json(HOME / "config.example.json")["llm"].get("model_folder", "").lower())[-2:])

    def look(self, start):
        """Not deeper than people keep models, and not for ever. Folders called models come first."""
        until = time.monotonic() + PATIENCE_S
        for folder, inside, files in os.walk(start):
            at = os.path.realpath(folder)
            if at in self.seen or time.monotonic() > until:
                inside.clear()
                continue
            self.seen.add(at)
            depth = len(Path(folder).relative_to(start).parts)
            inside[:] = [] if depth >= DEEP else sorted((name for name in inside if not name.startswith(".") and name.lower() not in SKIP), key=lambda name: ("model" not in name.lower(), name))
            try:
                if any(name.lower().endswith(".gguf") for name in files):
                    # Smaller than a gigabyte is no model that writes a script.
                    self.models += [model for model in models(Path(folder))[0] if model.bytes > 1e9 and not OTHER.search(model.name)]
                if "config.json" in files and is_voices(Path(folder)):
                    self.voices.append(Path(folder))
            except OSError:
                pass

    def is_usual(self, model):
        return tuple(part.lower() for part in model.path.parent.parts[-len(self.usual):]) == self.usual

    def best(self):
        """The usual model, then the largest Qwen, then the largest."""
        return min(self.models, key=lambda model: (not self.is_usual(model), "qwen" not in model.name.lower(), -model.bytes), default=None)

    def everywhere(self, enough):
        """What is connected first. Then the Windows drives, one after the other, until there is enough."""
        system = ("/boot", "/efi", "/root", "/srv", "/var", "/tmp", "/usr", "/proc", "/sys", "/dev", "/nix", "/snap")
        for start in [str(Path.home()), "/mnt", "/media", *(place for drive in drives() for place in places(drive))]:
            if start not in ("/", "/home", "[SWAP]") and not any((start + "/").startswith(s + "/") for s in system):
                self.look(start)
        if enough(self):
            return
        for drive in windows():
            self.connected(drive)
            if enough(self):
                return
        for drive in locked() if sys.stdin.isatty() else []:
            print(f"The drive {called(drive)} is locked by BitLocker. To look there too, type its password or its recovery key, which is under https://account.microsoft.com/devices/recoverykey. Press Enter without one to leave it out.")
            before = {each["path"] for each in drives()}
            trouble = udisks("unlock", "--block-device", drive["path"])
            fresh = [each for each in windows() if each["path"] not in before]
            if not fresh:
                print(f"It stays locked. {trouble or ''}")
            for each in fresh:
                self.connected(each)
            if enough(self):
                return

    def connected(self, drive):
        """Connects a drive and looks there. If it holds nothing of use, it is let go again."""
        had, place = (len(self.models), len(self.voices)), connect(drive)
        if place:
            self.look(place)
            if (len(self.models), len(self.voices)) == had:
                udisks("unmount", "--block-device", drive["path"])


def pick(found, what, show, right):
    """Lets the person choose from a list or type a folder. Returns None if they do not want to."""
    print()
    for number, each in enumerate(found, 1):
        print(f"  {number}. {show(each)}")
    if not found:
        print(f"No {what} was found.")
    while True:
        said = ask(f"{'Type a number, or another' if found else 'Type the'} folder, or press Enter to change nothing: ").strip("'\"")
        if not said:
            return None
        if said.isdigit() and 1 <= int(said) <= len(found):
            return found[int(said) - 1]
        try:
            return right(Path(said).expanduser().resolve())
        except (OSError, ValueError) as error:
            print(f"That does not work: {error}")


# ---- Settings ----

def change(sections):
    """Through the video service if it runs, because it would not notice a change of the file."""
    config = load()
    address, key = config["orchestrator"], config.database.with_name("api_token")
    if key.exists():
        request = urllib.request.Request(f"http://127.0.0.1:{address['port']}/api/v1/config", json.dumps(sections).encode(), {"Content-Type": "application/json", "Authorization": f"Bearer {key.read_text().strip()}"}, method="PATCH")
        try:
            with urllib.request.build_opener(urllib.request.ProxyHandler({})).open(request, timeout=10):
                return
        except urllib.error.HTTPError as error:
            sys.exit(f"The video service refused the change: {error.read().decode(errors='replace')[:500]}")
        except OSError:
            pass  # It does not run.
    document = config.document
    for section, values in sections.items():
        document[section] = {**document.get(section, {}), **values}
    write_json(HOME / "config.json", document)


def use(model):
    change({"llm": {"provider": "gguf", "model_folder": str(model.path.parent), "model_file": model.path.name}})
    remember(model.path.parent)
    print(f"The engine now uses {model.name} in {model.path.parent}.")


def described(model):
    return f"{model.name} ({model.bytes / 1e9:.1f} GB) in {model.path.parent}"


def choose_model(name):
    connect_again()
    print("Looking for language models (.gguf files) ...", flush=True)
    found = Found()
    fits = lambda model: not name or name.lower() in str(model.path).lower()
    found.everywhere(lambda found: any(fits(model) for model in found.models))
    right = [model for model in found.models if fits(model)]
    if name and len(right) == 1:
        return use(right[0])

    def typed(path):
        file = path if path.suffix.lower() == ".gguf" else None
        whole, broken = models(file.parent if file else path)
        model = next((each for each in whole if not file or each.path == file), None)
        if not model:
            raise ValueError(broken[0] if broken else f"there is no .gguf file in {path}")
        return model
    model = pick(right or found.models, "language model", described, typed)
    if model:
        use(model)


def set_up_voices(folder):
    """Returns whether the voices work. Everything they need lies in a folder of its own."""
    python = VOICES / "bin/python"
    if not python.exists() or subprocess.run([str(python), "-c", "import qwen_tts, torch"], capture_output=True).returncode:
        print("Getting PyTorch and other packages for the expressive voices, about 3 GB. This happens once.", flush=True)
        uv = [str(HOME / "tools/uv/uv"), "--no-config", "--no-cache"]
        env = {**os.environ, "UV_PYTHON_INSTALL_DIR": str(HOME / "tools/python"), "UV_PYTHON_PREFERENCE": "only-managed"}
        for command in (["venv", "--clear", "--python", "3.12", str(VOICES)], ["pip", "install", "--python", str(python), "torch==2.6.0", "torchaudio==2.6.0", "qwen-tts==0.1.1"]):
            if subprocess.run([*uv, *command], env=env).returncode:
                print("That did not work. Check the internet connection and run this later: ./animation-engine voices")
                return False
    print("Trying the expressive voices. This can take some minutes ...", flush=True)
    with tempfile.TemporaryDirectory() as away:
        line = {"text": "Hello there.", "speaker": "Ryan", "direction": "Speak naturally.", "seed": 1000, "out": f"{away}/hello.wav"}
        try:
            done = subprocess.run([str(python), str(HOME / "orchestrator/providers/qwen_worker.py"), str(folder)], input=json.dumps(line) + "\n", capture_output=True, text=True, timeout=1200)
        except subprocess.TimeoutExpired:
            print("They did not answer. The normal voices stay.")
            return False
        if '"done"' not in done.stdout:
            print(f"They do not work here, so the normal voices stay. The reason:\n{(done.stdout + done.stderr)[-1500:]}")
            return False
    change({"tts": {"expressive": {"python": str(python), "model": str(folder)}}})
    if not DRIVE.exists():
        remember(folder)
    cast = read_json(CAST) if CAST.exists() else {"schema_version": "1.0", "kind": "cast", "characters": {}}
    if "voice" not in cast["characters"].get("balthazar", {}):
        offer = next(each for each in read_json(HOME / "templates/voices.json")["characters"]["balthazar"]["voices"] if each["id"] == VOICE)
        cast["characters"]["balthazar"] = {**cast["characters"].get("balthazar", {}), "voice": {"id": VOICE, "speed": offer["speed"]}}
        write_json(CAST, cast)
        print("Balthazar speaks with the voice Ryan now.")
    print("The expressive voices work. Choose them on the dashboard's Characters page.")
    return True


def choose_voices():
    connect_again()
    print("Looking for Qwen3-TTS ...", flush=True)
    found = Found()
    found.everywhere(lambda found: found.voices)

    def typed(path):
        if not is_voices(path):
            raise ValueError(f"{path} does not hold Qwen3-TTS")
        return path
    folder = found.voices[0] if len(found.voices) == 1 else pick(found.voices, "folder with Qwen3-TTS", str, typed)
    if folder and not set_up_voices(folder):
        sys.exit(1)


def automatic():
    config = load()
    folder = config["llm"].get("model_folder")
    if config["llm"].get("provider") != "gguf" or folder and config.path(folder).is_dir():
        return print("A model is set up already.")
    print("Looking for language models on every drive ...", flush=True)
    found = Found()
    found.everywhere(lambda found: any(found.is_usual(model) for model in found.models))
    model = found.best()
    if model:
        for each in found.models:
            print(f"  {described(each)}")
        use(model)
        if len(found.models) > 1:
            print("To use another one of these: ./animation-engine model")
    else:
        print("NO LANGUAGE MODEL WAS FOUND, so no video can be made yet. Nothing was downloaded instead.\n"
              "Open the drive with your .gguf files in the file manager, then run: ./animation-engine model")
    if found.voices and not config["tts"].get("expressive", {}).get("model"):
        set_up_voices(found.voices[0])


def main():
    if sys.platform != "linux":
        sys.exit("This is for Linux. On Windows, choose the model on the dashboard's Settings page.")
    options = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    options.add_argument("name", nargs="?", default="")
    for name in ("auto", "voices", "connect"):
        options.add_argument("--" + name, action="store_true")
    given = options.parse_args()
    if given.connect:
        connect_again()
    elif given.voices:
        choose_voices()
    elif given.auto:
        automatic()
    else:
        choose_model(given.name)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(1)
