"""The places where the two talk, how far away the sheets of their scenery are, and what moves on them.

The scenery is in templates/scenes, painted by tools/make_places.py. A sheet at depth 1 stays where it is on the
picture while the camera moves, as the moon does. One at 0 is as near as the characters, and one below 0 is nearer.
"""
import functools
from pathlib import Path

from ..documents import read_json

SCENES = Path(__file__).resolve().parents[2] / "templates/scenes"
PLAIN = "technical_studio"  # Has no depth. Storyboards that name no place are set there.
PLACES = {
    "loft": {"about": "a bright studio with big windows over the town: everyday programming, beginnings, anything else",
             "depth": {"loft_sky": 0.8, "loft_clouds": 0.7, "loft_town": 0.5, "loft_trees": 0.34, "loft_wall": 0.12, "loft_things": 0.1, "loft_near": -0.35},
             "moves": [("drift", "loft_clouds", 7)]},
    "server_room": {"about": "rows of machines with blinking lights: servers, databases, the cloud, networks, load, outages",
                    "depth": {"servers_dark": 0.8, "servers_far": 0.5, "servers_far_lights_1": 0.5, "servers_far_lights_2": 0.5, "servers_haze": 0.4, "servers_racks": 0.16, "servers_lights_1": 0.16, "servers_lights_2": 0.16, "servers_lights_3": 0.16, "servers_pipes": 0.08, "servers_near": -0.35},
                    "moves": [("blink", "servers_far_lights_1", 900, 0.25), ("blink", "servers_far_lights_2", 1400, 0.3), ("blink", "servers_lights_1", 500, 0.1), ("blink", "servers_lights_2", 800, 0.15)]},
    "city_night": {"about": "a roof over the city at night: security, hackers, traffic, the internet, many users, big systems",
                   "depth": {"city_sky": 0.9, "city_stars_1": 0.88, "city_stars_2": 0.88, "city_moon": 0.85, "city_clouds": 0.72, "city_far": 0.55, "city_haze": 0.5, "city_mid": 0.32, "city_roof": 0.06, "city_near": -0.3},
                   "moves": [("drift", "city_clouds", 9), ("blink", "city_stars_1", 2200, 0.3), ("blink", "city_stars_2", 3100, 0.35)]},
    "library": {"about": "an old hall full of books: looking things up, sorting, files, indexes, history, languages, rules",
                "depth": {"library_hall": 0.7, "library_arches": 0.5, "library_beams": 0.45, "library_back": 0.32, "library_shelves": 0.13, "library_ladder": 0.09, "library_lamps": 0.04, "library_near": -0.35},
                "moves": [("blink", "library_beams", 5200, 0.55)]},
    "inside_computer": {"about": "a town made of chips on a main board: memory, processors, pointers, bits, hardware, speed",
                        "depth": {"chips_case": 0.75, "chips_traces": 0.55, "chips_far": 0.4, "chips_haze": 0.35, "chips_mid": 0.16, "chips_fan_frame": 0.22, "chips_fan": 0.22, "chips_near": -0.35},
                        "moves": [("spin", "chips_fan", 420), ("loop", "chips_pulse_1", 520, 2600), ("loop", "chips_pulse_2", -520, 3400)]},
    "diner": {"about": "a kitchen where orders come in and dishes go out: queues, recipes, functions, scheduling, clients and requests",
              "depth": {"diner_street": 0.8, "diner_houses": 0.5, "diner_wall": 0.12, "diner_shelf": 0.1, "diner_lamps": 0.04, "diner_near": -0.35},
              "moves": [("loop", "diner_cars", 2100, 16000), ("blink", "diner_bulbs_1", 1000, 0.25), ("blink", "diner_bulbs_2", 1300, 0.25)]}}

# What holds the screen of each place. In shots of one character it is gone with the screen, which would hide most of the place.
HOLDERS = {"city_night": ("city_billboard",), "library": ("library_frame",), "inside_computer": ("chips_stand",), "diner": ("diner_menu", "diner_bulbs_1", "diner_bulbs_2")}


@functools.cache
def scene(place, tall):
    return read_json(SCENES / f"{place}{'.portrait' if tall else ''}.json")


def mark(name, tall):
    """Where a mark is. All places have the same."""
    return next(m["position"] for m in scene(PLAIN, tall)["marks"] if m["id"] == name)


def middle(place, sheet, tall):
    box = next(o["box"] for o in scene(place, tall)["objects"] if o["id"] == sheet)
    return box["x"] + box["width"] / 2


def bounds(tall):
    return scene(PLAIN, tall)["bounds"]


def slides(place, tall, begin, stop, first, last):
    """The clips that move the sheets while the camera goes from x `first` to x `last`: (sheet, fields of a tween)."""
    centre = (1080 if tall else 1920) / 2
    drifts = {sheet: speed for kind, sheet, speed, *_ in PLACES[place]["moves"] if kind == "drift"}
    for sheet, depth in PLACES[place]["depth"].items():
        at = middle(place, sheet, tall)
        x = lambda camera, ms: round(at + depth * (camera - centre) + drifts.get(sheet, 0) * (ms / 1000 - 30), 2)
        yield sheet, {"start_ms": begin, "duration_ms": stop - begin, "from": x(first, begin), "to": x(last, stop)}


def life(place, tall, end):
    """What moves by itself for the whole video: (sheet, property, keys)."""
    for kind, sheet, *how in PLACES[place]["moves"]:
        if kind == "blink":
            period, low = how
            times = range(0, end + 1, period // 2)
            keys = [{"offset_ms": ms, "value": low if i % 2 else 1, "easing": "ease_in_out"} for i, ms in enumerate(times)]
            yield sheet, "opacity", keys
        elif kind == "spin":  # In thirds of a turn, because an angle goes the shorter way round.
            step = round(120 / how[0] * 1000)
            yield sheet, "rotation", [{"offset_ms": ms, "value": 120 * i} for i, ms in enumerate(range(0, end + 1, step))]
        elif kind == "loop":
            (distance, period), at = how, middle(place, sheet, tall)
            keys = []
            for ms in range(0, end, period):
                stop = min(end, ms + period - 1)
                if stop > ms:
                    keys += [{"offset_ms": ms, "value": at - distance / 2}, {"offset_ms": stop, "value": round(at - distance / 2 + distance * (stop - ms) / (period - 1), 1), "easing": "step"}]
            yield sheet, "position.x", keys
