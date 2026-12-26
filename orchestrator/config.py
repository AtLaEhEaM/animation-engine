"""Settings from config.json in the engine's folder, or config.example.json until there is one."""
import json, os, shutil
from pathlib import Path

from .documents import HOME, require

TOOLS = {"llama_server": "tools/llama/llama-server.exe"}


class Config:
    def __init__(self, document, home=HOME):
        self.document, self.home = require(document, "config"), Path(home)

    def __getitem__(self, section):
        return self.document.get(section, {})

    def path(self, value):
        """Paths in the file are relative to the engine's folder. The example names Windows programs, so .exe is optional elsewhere."""
        path = self.home / value
        if os.name != "nt" and path.suffix == ".exe":
            path = path.with_suffix("")
        return path

    @property
    def engine(self):
        return self.path(self["paths"]["engine"])

    @property
    def jobs(self):
        return self.path(self["paths"]["jobs"])

    @property
    def database(self):
        return self.path(self["paths"]["database"])

    def tool_path(self, name):
        """Where a program should be. Older settings do not name all of them."""
        return self.path(self["paths"].get(name, TOOLS.get(name, name)))

    def tool(self, name):
        """ffmpeg, ffprobe or llama_server: the configured file, or the system's."""
        path = self.tool_path(name)
        return str(path) if path.is_file() else shutil.which(name.replace("_", "-"))


def load(path=None):
    path = Path(path) if path else next(p for p in (HOME / "config.json", HOME / "config.example.json") if p.exists())
    try:
        return Config(json.loads(path.read_text("utf-8")))
    except ValueError as error:
        raise SystemExit(f"{path}: {error}")


def secret(name):
    """A secret from the operating system's store. Config files hold only its name."""
    if not name:
        return None
    import keyring
    value = keyring.get_password("animation-engine", name)
    if value is None:
        raise RuntimeError(f"There is no secret called \"{name}\". Store it with: python -m keyring set animation-engine {name}")
    return value
