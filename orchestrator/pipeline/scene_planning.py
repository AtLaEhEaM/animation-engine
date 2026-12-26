"""Makes the scene of one chunk: idea, own drawings, a look at the result, and corrections, within the time that pictures may take."""
import time

from ..agents import scenes
from ..agents.illustrator import find_word
from ..feedback import fault
from ..pictures.shapes import around
from ..providers import ProviderError
from .build import PictureError

ROUNDS = 4  # How often a scene is designed at most.


class Budget:
    """The time that the pictures of a video may take. After that the model answers at once, so that the video gets done."""

    def __init__(self, minutes):
        self.end = time.monotonic() + minutes * 60
        self.drawn = {}  # What the model drew so far, by its description, so that a thing looks the same in every scene.

    def left(self):
        return time.monotonic() < self.end

    def share(self, count):
        """The part of one picture if so many are still to be made, so that a hard one does not use up the time of the rest."""
        out = Budget(0)
        out.end = min(self.end, time.monotonic() + max(0, self.end - time.monotonic()) / max(1, count) * 1.5)
        out.drawn = self.drawn
        return out


def assemble(chunk, lines, running, things, cast, beats, answer, drawings):
    by_id, order = {line["id"]: line for line in lines}, [line["id"] for line in lines]
    out, last = [], (0, -1)
    for beat in beats:
        word = find_word(by_id[beat["line"]], beat["word"])
        last = max((order.index(beat["line"]), word if word is not None else 0), last)
        out.append({"at": {"ref": order[last[0]], "edge": "start", "word": last[1]}, "action": beat["action"], "params": beat["params"]})
    props = running["props"] if running else {"place": answer["place"], "time": answer["time"], "cast": cast, "things": things, **({"drawings": drawings} if drawings else {})}
    return {"id": running["id"] if running else "v_" + chunk["id"], "component": "scene", "surface": "main_monitor#screen", "props": props, "beats": out}


def design(ctx, chunk, lines, running, mistakes, sheet, attempt, budget, counters=None):
    """A scene that the engine accepts, or None."""
    mistakes, last, spare, drawn, judged = list(mistakes), None, None, budget.drawn, 0
    for turn in range(ROUNDS):
        ctx.check()
        try:
            answer = scenes.scene(ctx.ask, chunk, lines, running, mistakes, sheet, last, budget.left())
        except ProviderError as error:
            if error.permanent:
                raise
            mistakes, last = getattr(error, "faults", None) or [str(error)], getattr(error, "answer", None)
            continue
        things, cast, beats = scenes.tidy(answer, running)
        scenes.recount(things, beats, counters or {})
        wrong = scenes.faults(things, cast, beats, lines, chunk, running)
        if wrong and turn:  # Small models repeat a mistake. Without the wrong beats the scene may still be good.
            fine = scenes.working(things, cast, beats, lines, chunk, running)
            if not scenes.faults(things, cast, fine, lines, chunk, running):
                ctx.log(f"The scene of {chunk['id']} is taken without {len(beats) - len(fine)} beats that do not work: {' '.join(wrong[:3])}")
                beats, wrong = fine, []
        if wrong:
            ctx.log(f"The scene of {chunk['id']} does not work yet: {' '.join(wrong[:3])}")
            mistakes, last = wrong, answer
            continue
        plain = assemble(chunk, lines, running, things, cast, beats, answer, {})
        # A critic who reads what is seen, before time goes into drawings.
        if budget.left() and judged < 2 and turn + 1 < ROUNDS:
            judged += 1
            try:
                wish = scenes.judge(ctx.ask, plain, lines, chunk)
            except ProviderError:
                wish = None
            if wish:
                ctx.log(f"The critic wants another scene for {chunk['id']}: {wish}")
                spare = spare or (answer, things, cast, beats)
                mistakes, last = [wish], answer
                continue
        found = finish(ctx, chunk, lines, running, things, cast, beats, answer, drawn, attempt, budget)
        if isinstance(found, dict):
            return found
        mistakes, last = found, answer
    if spare:  # The critic was never happy, but this one can be drawn.
        answer, things, cast, beats = spare
        found = finish(ctx, chunk, lines, running, things, cast, beats, answer, drawn, attempt, budget)
        return found if isinstance(found, dict) else None
    return None


def finish(ctx, chunk, lines, running, things, cast, beats, answer, drawn, attempt, budget):
    """Draws the things that are not in the kit and lets the engine check it all. Returns the visual, or what is wrong."""
    drawings = {}
    for each in things if not running else []:
        if each["drawing"] != scenes.OWN:
            continue
        ctx.check()
        if each["looks"] not in drawn:
            try:
                parts = scenes.draw(ctx.ask, each["looks"], chunk["visual_concept"], budget.left())
                drawn[each["looks"]] = parts or scenes.nearest(ctx.ask, each["looks"])
                ctx.log(f"Drew {each['id']} for {chunk['id']}: {each['looks']}" if parts else f"No good drawing of {each['id']} came out, so {chunk['id']} takes the ready {drawn[each['looks']]}.", {"parts": parts})
            except ProviderError as error:
                if error.permanent:
                    raise
                return [fault(f"the drawing of {each['id']} did not work", chunk=chunk["id"], field=f"things {each['id']}, drawing", fix="take ready things only")]
        if isinstance(drawn[each["looks"]], str):
            each["drawing"] = drawn[each["looks"]]
            continue
        drawings[each["id"]] = drawn[each["looks"]]
        left, top, right, bottom = around(drawings[each["id"]])
        if right - left < 2 or bottom - top < 2:
            return [fault(f"the drawing of {each['id']} is empty", chunk=chunk["id"], fix="take a ready thing instead")]
    visual = assemble(chunk, lines, running, things, cast, beats, answer, drawings)
    try:
        attempt(chunk, visual)
    except PictureError as error:
        wrong = error.mistakes.get(chunk["id"]) or [str(error)]
        ctx.log(f"The scene of {chunk['id']} does not work yet: {' '.join(wrong[:3])}")
        return wrong[:5]
    return visual
