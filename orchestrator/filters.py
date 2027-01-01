"""The filters that redraw the whole picture of every new video. Which are on is kept in settings/filters.json, which an
update leaves alone, and is written into the project of each video, so that a finished video stays as it is."""
from .documents import read_json, write_json

FILTERS = ("hand_drawn", "dots")  # In the order in which the engine applies them.


def file_of(config):
    return config.home / "settings/filters.json"


def active(config):
    """The filters that are on, as "filters" in project.json wants them."""
    try:
        kept = read_json(file_of(config))["filters"]
        return [name for name in FILTERS if name in kept]
    except (OSError, ValueError, KeyError, TypeError):
        return []


def switch(config, name, on):
    if name not in FILTERS:
        raise ValueError(f"There is no filter called {name}. The filters are: {', '.join(FILTERS)}.")
    wanted = set(active(config)) - {name} | ({name} if on else set())
    write_json(file_of(config), {"filters": [each for each in FILTERS if each in wanted]})
