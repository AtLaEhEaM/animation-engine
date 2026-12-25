"""Compiles a storyboard and lets the engine judge it, until the engine has nothing left to say.

Decoration that does not fit is left out, pictures that do not fit get smaller. What only a new picture can mend is
raised as PictureError, with the engine's words for the model.
"""
from ..engine import EngineError
from ..documents import write_json
from .compiler import Compiler


class PictureError(Exception):
    """`mistakes` has the messages for each chunk, and `beats` the numbers of the beats that caused them."""

    def __init__(self, mistakes, beats):
        self.mistakes, self.beats = mistakes, beats
        super().__init__("; ".join(f"{chunk}: {message}" for chunk, messages in mistakes.items() for message in messages[:2]))


def build(engine, folder, project_id, script, storyboard, alignments, assets, terms, check=lambda: None):
    """Writes project.json and timeline/timeline.json into the folder, whose audio/ is there already. Returns the engine's last answer."""
    actions = engine.capabilities("actions")
    scales, dropped, no_screen = {}, set(), set()
    owners = {}
    for chunk in storyboard["chunks"]:
        for visual in chunk["visuals"]:
            owners.setdefault(visual["id"], chunk["id"])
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
                said = f"beat {place[1] + 1}: {error['message']} {error.get('suggestion', '')}".strip()
                if said not in mistakes.setdefault(place[0], []):
                    mistakes[place[0]].append(said)
                beats.setdefault(place[0], set()).add(place[1])
            elif clip and clip not in dropped:
                dropped.add(clip)
                again = True
            elif error.get("object_id") in compiler.origin:
                chunk = owners[compiler.origin[error["object_id"]]]
                said = f"props: {error['message']} {error.get('suggestion', '')}".strip()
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
                elif code == "W_TEXT_TOO_SMALL" or scales.get(id, 1) < 0.5:
                    raise PictureError({owners[compiler.origin[id]]: [f"There is too much in the picture, so it cannot be read ({warning['message']}) Use fewer items and shorter texts."]}, {})
                else:
                    scales[id] = scales.get(id, 1) * 0.9
                again = True
        if not again:
            return result
    return result
