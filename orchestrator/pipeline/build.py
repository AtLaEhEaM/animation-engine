"""Compiles a storyboard and lets the engine judge it, until the engine has nothing left to say.

Decoration that does not fit is left out, pictures that do not fit get smaller. What only a new picture can mend is
raised as PictureError, with the engine's words for the model.
"""
from ..engine import EngineError
from ..documents import write_json
from ..feedback import fault, of_engine, path_of
from .compiler import Compiler


class PictureError(Exception):
    """`mistakes` has the messages for each chunk, and `beats` the numbers of the beats that caused them."""

    def __init__(self, mistakes, beats):
        self.mistakes, self.beats = mistakes, beats
        super().__init__("; ".join(f"{chunk}: {message}" for chunk, messages in mistakes.items() for message in messages[:2]))


def spot(error, key, content):
    """The field that a diagnostic points to and what the model wrote there. `content` is what lies under `key`."""
    parts = [int(part) if part.isdigit() else part for part in error.get("pointer", "").split("/")[1:]]
    if key not in parts:  # The engine means the whole action.
        return {"wrote": content} if key == "params" and content else {}
    parts = parts[parts.index(key):]
    try:
        for part in parts[1:]:
            content = content[part]
    except (KeyError, IndexError, TypeError):  # The compiler added it.
        content = None
    return {"field": path_of(parts), **({"wrote": content} if content is not None and len(parts) > 1 else {})}


def build(engine, folder, project_id, script, storyboard, alignments, assets, terms, check=lambda: None):
    """Writes project.json and timeline/timeline.json into the folder, whose audio/ is there already. Returns the engine's last answer."""
    actions = engine.capabilities("actions")
    scales, dropped, no_screen = {}, set(), set()
    owners, texts = {}, {line["id"]: line["text"] for line in script["lines"]}
    drawn = {}
    for chunk in storyboard["chunks"]:
        for visual in chunk["visuals"]:
            owners.setdefault(visual["id"], chunk["id"])
            drawn[chunk["id"]] = visual
    for _ in range(14):
        check()
        compiler = Compiler(project_id, script, storyboard, alignments, actions, assets, scales, dropped, terms, no_screen)
        project, timeline = compiler.compile()
        write_json(folder / "timeline/timeline.json", timeline)
        write_json(folder / "project.json", project)
        result = engine.call("project.validate", project=str(folder))
        mistakes, beats, again = {}, {}, False
        for error in result.get("errors", []):
            clip = error.get("clip_id", "").partition("/")[0]
            place = compiler.origin.get(clip)
            if isinstance(place, tuple):
                beat = drawn[place[0]]["beats"][place[1]]
                line = beat["at"].get("ref")
                said = of_engine(error, chunk=place[0], line=line, says=texts.get(line), beat=place[1] + 1, action=beat["action"], **spot(error, "params", beat.get("params", {})))
                if said not in mistakes.setdefault(place[0], []):
                    mistakes[place[0]].append(said)
                beats.setdefault(place[0], set()).add(place[1])
            elif clip and clip not in dropped:
                dropped.add(clip)
                again = True
            elif error.get("object_id") in compiler.origin:
                chunk = owners[compiler.origin[error["object_id"]]]
                said = of_engine(error, chunk=chunk, **{"field": "props", **spot(error, "props", drawn[chunk]["props"])})
                if said not in mistakes.setdefault(chunk, []):
                    mistakes[chunk].append(said)
        if mistakes:
            raise PictureError(mistakes, beats)
        if again:
            continue
        if not result["ok"]:
            raise EngineError(result)
        for warning in result["warnings"]:
            id, code = warning.get("object_id"), warning["code"]
            if warning.get("clip_id") and code == "W_UNNATURAL_SPEED":
                dropped.add(warning["clip_id"])
                again = True
            elif id in compiler.origin and code in ("W_OUTSIDE_SAFE_AREA", "W_CHARACTER_COVERS_CONTENT", "W_TEXT_TOO_SMALL"):
                if id.endswith("_tv") and (code != "W_OUTSIDE_SAFE_AREA" and scales.get(id, 1) < 0.8 or code == "W_TEXT_TOO_SMALL"):
                    no_screen.add(compiler.origin[id])  # The monitor shows the title instead. The picture has its own shots.
                elif drawn[owners[compiler.origin[id]]]["component"] == "scene" and scales.get(id, 1) < 0.6:  # A scene is good without this label or word.
                    if not scales[id]:
                        continue
                    scales[id] = 0
                elif code == "W_TEXT_TOO_SMALL" or scales.get(id, 1) < 0.5:
                    raise PictureError({owners[compiler.origin[id]]: [fault("there is too much in the picture, so it does not fit or cannot be read", chunk=owners[compiler.origin[id]], field="props", at_ms=warning.get("time_ms"), measured=warning["message"], fix="use fewer items and shorter texts")]}, {})
                else:
                    scales[id] = scales.get(id, 1) * 0.9
                again = True
        if not again:
            return result
    return result
