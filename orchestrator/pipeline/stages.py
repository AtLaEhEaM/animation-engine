"""The sixteen stages. Each reads files of the job and writes files into `ctx.out`, which the runner moves into place.

A stage that cannot use what an earlier one made raises GoBack with the reasons, and the runner starts again there.
"""
import contextlib, os, re, shutil, subprocess
from dataclasses import dataclass, field
from pathlib import Path

from .. import filters
from ..agents import PROMPT_VERSION, director, freeform, illustrator, infographics, manner, researcher, reviewer, stylist, writer
from ..documents import digest, file_digest, intact, problems, read_json, read_or_none, require, write_json
from ..drawings import Drawings
from ..engine import EngineError
from ..feedback import fault, of_engine
from ..kinds import DEFAULT_LENGTH, cast_of, facts_count, kind_of, length_of, name_of, swears
from ..pictures import own
from ..providers import ProviderError
from ..providers.spoken import spoken_words
from ..providers.tts import save_line
from . import busyness, pace, qa, scene_planning
from .build import PictureError, build
from .compiler import Compiler

REVIEWS = 3   # Rounds of writing and reviewing.
CALMER = 2  # So often the model may plan another picture for a chunk that is too full.
REPAIRS = 2   # How often quality assurance may send a chunk back.


class StageError(Exception):
    """The stage failed. `permanent` means that another attempt would fail the same way."""

    def __init__(self, message, permanent=False, errors=()):
        super().__init__(message)
        self.permanent, self.errors = permanent, list(errors)


class GoBack(Exception):
    """An earlier stage has to do better. `notes` is stored for it."""

    def __init__(self, stage, reasons, notes):
        super().__init__("; ".join(reasons))
        self.stage, self.reasons, self.notes = stage, reasons, notes


@dataclass
class Stage:
    id: str
    run: object
    inputs: list = field(default_factory=list)
    model: bool = False      # Asks the language model.
    engine: bool = False     # Its result depends on the engine.
    settings: object = None  # What in the config it depends on: a function of the context.


# ---- Shared ----

def words_of(ctx, script):
    return {line["id"]: read_json(ctx.job / f"audio/{line['id']}.alignment.json") for line in script["lines"]}


def asset_versions(ctx):
    return {a["id"]: a["version"] for a in ctx.engine.do("assets.list")["data"]["assets"]}


def workshop(ctx, script):
    """A folder in which storyboards are tried out, so that a half-made one never replaces the job's project."""
    folder = ctx.job / "state/workshop"
    shutil.rmtree(folder, ignore_errors=True)
    (folder / "audio").mkdir(parents=True)
    for line in script["lines"]:
        for end in (".wav", ".alignment.json"):
            source, target = ctx.job / f"audio/{line['id']}{end}", folder / f"audio/{line['id']}{end}"
            try:
                os.link(source, target)
            except OSError:
                shutil.copyfile(source, target)
    return folder


def timing(script, alignments, brief):
    allowed = pace.of(brief)
    fits, reason = pace.plan([alignments[line["id"]]["duration_ms"] for line in script["lines"]], allowed.longest, allowed.shortest)
    if not fits:
        raise StageError(reason, permanent=True)
    return dict(zip([line["id"] for line in script["lines"]], fits[0])), fits[1]


# ---- Words ----

def topic(ctx):
    given = ctx.brief
    write_json(ctx.out / "brief/brief.json", {"topic": given["topic"].strip(), "details": given.get("details", []), "audience": given.get("audience", "curious people who know nothing about it yet"),
                                              "target_duration_ms": given["target_duration_ms"], "format": given.get("format", "wide"), **{key: given[key] for key in ("notes", "kind", "form", "true", "cast", "swearing") if given.get(key) is not None}})


def research(ctx):
    brief = read_json(ctx.job / "brief/brief.json")
    documents, trouble = ctx.research.documents(brief["topic"]) if facts_count(brief) else ([], [])  # Nobody has to look up an invented story.
    if brief.get("notes"):  # They come first, and at most two documents fit into a small model.
        documents = [{"title": "Notes for this video", "location": "brief/brief.json", "text": brief["notes"]}, *documents][:2]
    for each in trouble:
        ctx.warn(each)
    if not documents and facts_count(brief):
        ctx.warn("No document on this topic was found, so the facts come from the language model alone. Notes in the folder notes/ make them safer.")
    ctx.log(f"Reading {len(documents)} documents.", {"documents": [d["location"] for d in documents]})
    doubted = ctx.notes("research").get("mistakes", [])
    sheets, mistakes = [], doubted
    for turn in range(ctx.attempts):
        sheet = (researcher.fact_sheet if name_of(brief) == "roast" else freeform.material)(ctx.ask, brief, documents, ctx.llm.name, mistakes)
        wrong = [*researcher.wrong_names(sheet, brief["topic"]), *researcher.made_up(sheet, documents)] if facts_count(brief) else []
        sheets.append((len(wrong), turn, sheet))
        if not wrong:
            break
        ctx.log(f"Fact sheet {turn + 1} does not hold yet: {' '.join(wrong)}")
        mistakes = [*doubted, *wrong]
    wrong, _, sheet = min(sheets, key=lambda each: each[:2])
    if wrong:
        ctx.warn(f"{wrong} places of the fact sheet are doubtful: names that belong to something else, or numbers that are in no document. Check the facts of this video.")
    write_json(ctx.out / "brief/fact_sheet.json", require(sheet, "fact_sheet"))


def script(ctx):
    brief, sheet = read_json(ctx.job / "brief/brief.json"), read_json(ctx.job / "brief/fact_sheet.json")
    cast = {c["id"]: c for c in ctx.engine.capabilities("characters")}
    notes, last = ctx.notes("script"), ctx.job / "script/script.json"
    changes, previous = notes.get("changes", []), read_json(last) if notes.get("changes") and last.exists() else None
    revision = (previous or {"revision": 0})["revision"] + 1
    planned = ctx.job / "script/plan.json"
    idea = read_json(planned) if previous and planned.exists() else story_idea(ctx, brief, sheet)
    write_json(ctx.out / "script/plan.json", idea)
    drafts, facts, allowed = [], f"{researcher.as_text(sheet)} {brief.get('notes', '')}", pace.of(brief)
    roast = name_of(brief) == "roast"
    write = writer.script if roast else freeform.script
    judged = lambda draft: writer.faults(draft, brief["topic"], idea, facts, allowed, swears(brief)) if roast else freeform.faults(draft, brief, idea, sheet)
    for turn in range(ctx.attempts + 2):  # Mending a few lines is quick.
        draft = write(ctx.ask, brief, sheet, cast, revision, idea, previous, changes)
        wrong = judged(draft)
        if draft["lines"] and draft["lines"][-1]["speaker"] and not problems(draft, "script"):
            drafts.append((len(wrong), turn, draft))
        if not wrong:
            break
        ctx.log(f"Draft {turn + 1} is not good enough yet: {' '.join(wrong)}")
        # Of a script that only got worse, the better one is mended again.
        best = min(drafts, key=lambda d: (d[0], -d[1])) if drafts else (0, 0, draft)
        previous, changes = best[2], judged(best[2]) or wrong
    if not drafts:
        raise StageError("The writer did not come up with a script that can be used.")
    best = min(drafts, key=lambda d: d[:2])[2]
    if not allowed.least * 0.75 <= best["word_count"] <= allowed.most * 1.19:
        raise StageError(f"The best script has {best['word_count']} words, which cannot take {allowed.shortest // 1000} to {allowed.longest // 1000} seconds.")
    write_json(ctx.out / "script/script.json", require(best, "script"))
    (ctx.out / "script/script.md").write_text(f"# {best['title']}\n\n" + "\n\n".join(f"**{line['speaker'].upper()}** ({line['annotation']}): \"{line['text']}\"" for line in best["lines"]) + "\n", encoding="utf-8")


def story_idea(ctx, brief, sheet):
    """The accusation, the consequence and the steps. The best of a few tries, kept for when the writer has to start again."""
    kept = ctx.job / "state/ideas" / (digest(brief, sheet, ctx.llm.name, PROMPT_VERSION, ctx.notes("script").get("again", 0)) + ".json")
    if kept.exists():
        return read_json(kept)
    ideas, wrong = [], []
    for turn in range(ctx.attempts):
        idea = (writer if name_of(brief) == "roast" else freeform).plan(ctx.ask, brief, sheet, ideas[-1][2] if ideas else None, wrong)
        wrong = writer.flaws(idea, sheet, swears(brief)) if name_of(brief) == "roast" else freeform.flaws(idea, sheet, brief)
        ideas.append((len(wrong), turn, idea))
        if not wrong:
            break
        ctx.log(f"Idea {turn + 1} is not good enough yet: {' '.join(wrong)}")
    best = min(ideas, key=lambda each: each[:2])[2]
    write_json(kept, best)
    return best


def script_review(ctx):
    sheet, said = read_json(ctx.job / "brief/fact_sheet.json"), read_json(ctx.job / "script/script.json")
    brief, planned = read_json(ctx.job / "brief/brief.json"), read_or_none(ctx.job / "script/plan.json")
    found = require(reviewer.review(ctx.ask, sheet, said, planned, pace.of(brief)) if name_of(brief) == "roast" else freeform.review(ctx.ask, sheet, said, planned, brief), "script_review")
    write_json(ctx.out / "script/script_review.json", found)
    if found["verdict"] == "approved":
        return
    rounds, serious = ctx.notes("script").get("round", 1), reviewer.serious(found)
    failed = ", ".join(check["id"] for check in found["checks"] if not check["passed"])
    if rounds < REVIEWS:
        raise GoBack("script", [f"The reviewer is not satisfied with: {failed}."], {"round": rounds + 1, "changes": reviewer.wishes(found, said)})
    if serious and "mistakes" not in ctx.notes("research"):  # The script and the facts may contradict each other for ever, so the facts are written anew, once.
        raise GoBack("research", [f"After {REVIEWS} rounds the reviewer still finds mistakes, so the facts are written anew."],
                     {"mistakes": [fault(f"a script made from the last facts did not pass the review: {c['notes']}", fix="write facts that are certainly right, about exactly the topic") for c in serious]})
    if serious:
        raise StageError(f"After {REVIEWS} rounds the reviewer still finds mistakes: " + "; ".join(f"{c['id']}: {c['notes']}" for c in serious), permanent=True)
    ctx.warn(f"The reviewer would still improve: {failed}. Facts, completeness and length are fine, so the video is made.")


def segmentation(ctx):
    sheet, said = read_json(ctx.job / "brief/fact_sheet.json"), read_json(ctx.job / "script/script.json")
    idea = read_or_none(ctx.job / "script/plan.json")
    brief = read_json(ctx.job / "brief/brief.json")
    pictures = own.about(ctx.pictures(), " ".join([brief["topic"], *brief["details"], brief.get("notes", ""), brief.get("form", ""), *(line["text"] for line in said["lines"])]))
    story = require(illustrator.concepts(ctx.ask, sheet, said, ctx.engine.capabilities("components"), idea, cast_of(brief), kind_of(brief)["cards"] and facts_count(brief), pictures), "story_chunks")
    if [line for chunk in story["chunks"] for line in chunk["line_ids"]] != [line["id"] for line in said["lines"]]:
        raise StageError("The chunks do not hold every line once, in order.")
    write_json(ctx.out / "script/story_chunks.json", story)


# ---- Voices ----

def voice(ctx):
    said = read_json(ctx.job / "script/script.json")
    lengths = []
    if any(ctx.tts.acts(ctx.voice_of(who)[0]) for who in ("balthazar", "octopus")):
        ctx.llm.release()  # Both do not fit on the graphics card.
    ctx.tts.waiting = ctx.check
    try:
        speak(ctx, said, lengths)
    finally:
        ctx.tts.release()
    allowed = pace.of(ctx.brief)  # The limit in the settings is for videos of the usual length. Another length was chosen for this one.
    fits, reason = pace.plan(lengths, min(allowed.longest, ctx.config["limits"]["max_duration_ms"]) if length_of(ctx.brief) == DEFAULT_LENGTH else allowed.longest, allowed.shortest)
    if not fits:
        tries = ctx.notes("script").get("lengths", 0)
        if tries >= 3:
            raise StageError(f"The script does not get the right length. {reason}", permanent=True)
        much = re.search(r"Take out about (\d+) words", reason)
        raise GoBack("script", [reason], {"lengths": tries + 1, "round": 1, "changes": writer.shorter(said, int(much[1])) if much else [reason]})
    ctx.log(f"The speech fits: {fits[1] / 1000:.1f} seconds.")


def speak(ctx, said, lengths):
    take = ctx.notes("voice").get("again", 0)  # How often a person wanted other recordings.
    for number, line in enumerate(said["lines"], 1):
        ctx.check()
        name, speed = ctx.voice_of(line["speaker"])
        loudness = manner.LOUDNESS[manner.volume(line)]
        direction = manner.direction(line) if ctx.tts.acts(name) else ""
        # Lines that were spoken before are kept, so a small change to the script costs one line.
        spoken = ctx.job / "state/voices" / digest(line["text"], spoken_words(line["text"]), name, speed, ctx.tts.name_of(name), loudness, direction, take)
        if not (read_or_none(spoken / "voice.alignment.json") and intact(spoken / "voice.wav")):
            save_line(spoken, "voice", line["text"], ctx.patiently(lambda: ctx.tts.synthesize(line["text"], name, speed, direction, take)), ctx.tts.name_of(name), name, speed, loudness)
        alignment = {**read_json(spoken / "voice.alignment.json"), "line_id": line["id"]}
        (ctx.out / "audio").mkdir(exist_ok=True)
        shutil.copyfile(spoken / "voice.wav", ctx.out / f"audio/{line['id']}.wav")
        write_json(ctx.out / f"audio/{line['id']}.alignment.json", require(alignment, "alignment"))
        lengths.append(alignment["duration_ms"])
        ctx.progress(number, len(said["lines"]), "lines")


# ---- Pictures ----

def visual_planning(ctx):
    sheet, said, story = (read_json(ctx.job / p) for p in ("brief/fact_sheet.json", "script/script.json", "script/story_chunks.json"))
    alignments, assets = words_of(ctx, said), asset_versions(ctx)
    starts, end = timing(said, alignments, ctx.brief)
    terms, kinds = illustrator.terms_of(sheet), illustrator.available(ctx.engine.capabilities("components"))
    lines, redo = {line["id"]: line for line in said["lines"]}, ctx.notes("visual_planning")
    folder, visuals, cast = workshop(ctx, said), {}, cast_of(ctx.brief)
    words = {id: each["words"] for id, each in alignments.items()}
    look = chosen_look(ctx, said, story)
    model = ctx.config["llm"]
    drawings, mine = Drawings(ctx.store), own.words(ctx.pictures())
    planner = scene_planning.Planner(sheet, said, scene_planning.drawer(ctx, model.get("picture_minutes", 15)) if model.get("own_drawings") else None, {**drawings.words(), **mine})

    def board():
        return director.Director(said, story, visuals, words, starts, end, look, cast).storyboard(ctx.brief)

    def attempt(chunk, visual):
        """Whether the engine accepts the video with this picture in it."""
        visuals[chunk["id"]] = visual
        try:
            build(ctx.engine, folder, project_id(ctx), said, board(), alignments, assets, terms, ctx.check)
        except (EngineError, ArithmeticError, LookupError, TypeError, ValueError) as error:  # One picture must not end the job.
            told = [of_engine(each, chunk=chunk["id"]) for each in getattr(error, "errors", [])[:5]] or [fault(f"it cannot be drawn: {type(error).__name__}: {error}", chunk=chunk["id"])]
            raise PictureError({chunk["id"]: told}, {}) from error

    def scores(chunk, visual):
        """How busy the shots of a chunk are with this picture in it."""
        before, visuals[chunk["id"]] = visuals.get(chunk["id"]), visual
        try:
            planned = board()
            made = Compiler(project_id(ctx), said, planned, alignments, actions, assets, terms=terms)
            made.compile()
            return busyness.measure(made, next(each for each in planned["chunks"] if each["id"] == chunk["id"]))
        finally:
            visuals[chunk["id"]] = before

    def calm(chunk, visual):
        """The picture made simpler by rules if it is too full, and what is still wrong with it."""
        settled, shots = busyness.settle(visual, lambda each: scores(chunk, each))
        if settled is not visual:
            try:
                attempt(chunk, settled)
                ctx.log(f"{chunk['id']} was too busy or too empty, so code made it simpler: {busyness.summary(shots)}.")
            except PictureError:
                attempt(chunk, visual)
                settled, shots = visual, scores(chunk, visual)
        measured[chunk["id"]] = shots
        return settled, busyness.wrong(shots)

    actions, measured = ctx.engine.capabilities("actions"), {}
    for number, chunk in enumerate(story["chunks"], 1):
        ctx.progress(number - 1, len(story["chunks"]), "chunks")
        spoken = [lines[id] for id in chunk["line_ids"]]
        asked = redo.get(chunk["id"], {"times": 0, "mistakes": []})
        # A picture that was found for exactly this is taken again: after a crash, or when another chunk is redone.
        kept = ctx.job / "state/pictures" / (digest(chunk, spoken, model.get("own_drawings", False), terms_key(terms), ctx.llm.name, PROMPT_VERSION, asked, *([cast] if cast != "both" else []), *([sorted((part["asset"], assets.get(part["asset"]), part["of"]) for [part] in mine.values())] if mine else [])) + ".json")
        found = read_or_none(kept)
        if found:
            try:
                attempt(chunk, found)
                measured[chunk["id"]] = scores(chunk, found)
                continue
            except PictureError:
                pass
        mistakes, last, found = list(asked["mistakes"]), None, None
        component = kinds[chunk["required_components"][0]]
        if component["id"] == "scene" and asked["times"] < REPAIRS:
            if mistakes:  # Something was wrong with it, or a person wants another one.
                try:
                    if chunk.get("info"):
                        parts = [[lines[id] for id in each["line_ids"]] for each in story["chunks"]]
                        chunk = {**chunk, "info": infographics.design(ctx.ask, sheet, said, parts, read_or_none(ctx.job / "script/plan.json"), number - 1, mistakes)[number - 1]}
                    else:
                        [again] = illustrator.shows(ctx.ask, sheet, [spoken], {"scene": component}, None, mistakes, chunk["shows"], cast)
                        chunk = {**chunk, "shows": {key: value for key, value in again.items() if key != "kind"}}
                except ProviderError as error:
                    if error.permanent:
                        raise
            found = planner.visual(chunk, spoken)
            while planner.missing:  # The model draws it when no video waits, for the next one.
                drawings.want(*planner.missing.pop(), ctx.id)
            try:
                if not found:
                    ctx.log(f"There is no drawing of {chunk['shows']['what']} for {chunk['id']}, so it shows the word.")
                    found = scene_planning.word_card(chunk, spoken, terms, illustrator.big_words)
                attempt(chunk, found)
                found, bad = calm(chunk, found)
                for _ in range(0 if chunk.get("info") else CALMER):  # Rules did not help, so the model thinks of something else.
                    if not bad:
                        break
                    kept_state = dict(vars(planner))
                    try:
                        [again] = illustrator.shows(ctx.ask, sheet, [spoken], {"scene": component}, None, busyness.told(chunk["id"], bad), chunk["shows"], cast)
                        other = planner.visual({**chunk, "shows": {key: value for key, value in again.items() if key != "kind"}}, spoken)
                        if not other:
                            continue
                        attempt(chunk, other)
                        other, left = calm(chunk, other)
                        if busyness.off_by(left) < busyness.off_by(bad):
                            found, bad = other, left
                    except (PictureError, ProviderError) as error:
                        if getattr(error, "permanent", False):
                            raise
                    finally:
                        vars(planner).update(kept_state)
                attempt(chunk, found)
                measured[chunk["id"]] = scores(chunk, found)
                if bad:
                    ctx.log(f"{chunk['id']} is still not calm enough: {' '.join(busyness.told(chunk['id'], bad))}")
            except PictureError as error:
                ctx.log(f"The picture of {chunk['id']} does not work: {error}")
                found = None
                if chunk.get("info"):  # Then it shows its thing instead.
                    with contextlib.suppress(PictureError):
                        plain = planner.visual({key: value for key, value in chunk.items() if key != "info"}, spoken)
                        if plain:
                            attempt(chunk, plain)
                            found = plain
        for turn in range(ctx.attempts if component["id"] != "scene" and asked["times"] < REPAIRS else 0):
            ctx.check()
            try:
                visual = illustrator.picture(ctx.ask, component, chunk, spoken, None, mistakes, sheet, last)
            except ProviderError as error:
                if error.permanent:
                    raise
                mistakes, last = getattr(error, "faults", None) or [str(error)], getattr(error, "answer", None) or ctx.last_answer
                continue
            try:
                attempt(chunk, visual)
                found = visual
                measured[chunk["id"]] = scores(chunk, visual)
                bad = busyness.wrong(measured[chunk["id"]])
                if bad and turn + 1 < ctx.attempts:
                    mistakes, last = busyness.told(chunk["id"], bad), ctx.last_answer
                    continue
                break
            except PictureError as error:
                mine = error.mistakes.get(chunk["id"]) or [str(error)]
                ctx.log(f"The picture of {chunk['id']} does not work yet: {' '.join(mine[:3])}")
                mistakes, last = mine, ctx.last_answer
                if turn + 1 == ctx.attempts:
                    found = salvage(chunk, visual, error, attempt) or found
        if not found and component["id"] not in ("scene", "diagram.steps") and "diagram.steps" in kinds and asked["times"] < REPAIRS:
            # A list is the simplest picture that still explains something.
            plan, last, mistakes = {**chunk, "visual_concept": f"The two to four main points of what is said, as a short list, each a phrase of two to five words. Each point appears when it is said. ({chunk['visual_concept']})"}, None, []
            for _ in range(2):
                listed = None
                try:
                    listed = illustrator.picture(ctx.ask, kinds["diagram.steps"], plan, spoken, None, mistakes, sheet, last)
                    attempt(chunk, listed)
                    found = listed
                except (PictureError, ProviderError) as error:
                    ctx.log(f"The list for {chunk['id']} does not work either: {error}")
                    found, mistakes = salvage(chunk, listed, error, attempt) if listed and isinstance(error, PictureError) else None, getattr(error, "faults", None) or getattr(error, "mistakes", {}).get(chunk["id"]) or [str(error)]
                    last = getattr(error, "answer", None) or ctx.last_answer
                if found:
                    ctx.log(f"{chunk['id']} shows a list instead.")
                    break
        if not found:
            found = scene_planning.word_card(chunk, spoken, terms, illustrator.big_words)
            attempt(chunk, found)
            ctx.warn(f"No diagram worked for {chunk['id']}, so it shows its most important words instead.")
        visuals[chunk["id"]] = found
        write_json(kept, found)
    ctx.log(f"How busy the pictures are: {busyness.summary(sum(measured.values(), []))}.", {"shots": [{key: value for key, value in each.items() if key in ("shot", "kind", "score", "at_ms")} for each in sum(measured.values(), [])]})
    final = board()
    final["chunks"] = [{k: v for k, v in chunk.items() if k != "effects" or v} for chunk in final["chunks"]]
    write_json(ctx.out / "storyboard/storyboard.json", require(final, "storyboard"))
    shutil.rmtree(folder, ignore_errors=True)


def chosen_look(ctx, said, story):
    """The colours of the video and what moves behind its pictures. Kept, so that a repaired picture does not repaint the rest."""
    wanted = ctx.brief.get("scheme")
    kept = ctx.job / "state/looks" / (digest(said["title"], [chunk["visual_concept"] for chunk in story["chunks"]], ctx.llm.name, PROMPT_VERSION, *([wanted] if wanted else [])) + ".json")
    if kept.exists():
        return read_json(kept)
    recent = []
    for board in sorted(ctx.job.parent.glob("*/storyboard/storyboard.json"), key=lambda path: path.stat().st_mtime, reverse=True)[:6]:
        if board.parent.parent != ctx.job:
            recent.append(read_json(board).get("look", {}).get("scheme"))
    try:
        found = stylist.look(ctx.ask, said, story, recent, ctx.brief["topic"], wanted)
        ctx.log(f"Colours: {found['scheme']} ({found['mood']}).")
    except ProviderError as error:
        if error.permanent:
            raise
        ctx.log(f"The model chose no colours that can be used, so a ready scheme is taken: {error}")
        found = stylist.fallback(said, story, recent, wanted)
    write_json(kept, found)
    return found


def terms_key(terms):
    return sorted(terms)


def salvage(chunk, visual, error, attempt):
    """After the last try: the picture without the beats that are wrong, if enough of it is left."""
    for _ in range(4):
        bad = error.beats.get(chunk["id"])
        left = [beat for i, beat in enumerate(visual["beats"]) if not bad or i not in bad]
        if not bad or not left:
            return None
        visual = {**visual, "beats": left}
        try:
            attempt(chunk, visual)
            return visual
        except PictureError as again:
            error = again
    return None


def project_id(ctx):
    return ctx.job.name


def timeline(ctx):
    sheet, said, board = (read_json(ctx.job / p) for p in ("brief/fact_sheet.json", "script/script.json", "storyboard/storyboard.json"))
    if problems(board, "storyboard"):
        raise StageError("storyboard/storyboard.json is not valid: " + "; ".join(problems(board, "storyboard")), permanent=True)
    folder = workshop(ctx, said)
    try:
        build(ctx.engine, folder, project_id(ctx), said, board, words_of(ctx, said), asset_versions(ctx), illustrator.terms_of(sheet), ctx.check)
    except PictureError as error:
        raise GoBack("visual_planning", [str(error)], redo_notes(ctx, error.mistakes)) from None
    project = read_json(folder / "project.json")
    for item in project["objects"]:  # What the person chose for the characters, kept in the project so that it stays reproducible.
        if item["type"] == "character" and ctx.cast(item["character"]).get("look"):  # Also their doubles in scenes.
            item["look"] = ctx.cast(item["character"])["look"]
    if filters.active(ctx.config):
        project["filters"] = filters.active(ctx.config)
    write_json(ctx.out / "project.json", project)
    write_json(ctx.out / "timeline/timeline.json", read_json(folder / "timeline/timeline.json"))
    shutil.rmtree(folder, ignore_errors=True)


def redo_notes(ctx, mistakes):
    """Notes for the planner: which chunks to draw anew and why. Raises if a chunk has had its chances."""
    notes = dict(ctx.notes("visual_planning"))
    for chunk, reasons in mistakes.items():
        times = notes.get(chunk, {"times": 0})["times"] + 1
        if times > REPAIRS:
            raise StageError(f"{chunk} still fails after {REPAIRS} repairs: {'; '.join(reasons)}", permanent=True)
        notes[chunk] = {"times": times, "mistakes": reasons}
    return notes


def scene_construction(ctx):
    checked = ctx.engine.do("project.validate", project=str(ctx.job))
    if checked["data"]["not_checked"]:
        raise StageError("The engine cannot draw all of it: " + "; ".join(checked["data"]["not_checked"]), permanent=True)
    write_json(ctx.out / "timeline/resolved.json", ctx.engine.do("timeline.resolve", project=str(ctx.job))["data"])


def animation(ctx):
    """A sheet with one picture for every second, for people and models that want to see the video at a glance."""
    checked = ctx.engine.do("project.validate", project=str(ctx.job))
    bad = [w for w in checked["warnings"] if w["code"] in qa.PICTURE]
    if bad:
        raise StageError("The engine warns: " + "; ".join(w["message"] for w in bad), errors=bad)
    frames, count = ctx.job / "state/frames", -(-checked["data"]["duration_ms"] // 1000)
    shutil.rmtree(frames, ignore_errors=True)
    for second in range(count):
        ctx.check()
        ctx.engine.do("scene.preview", project=str(ctx.job), at_ms=min(second * 1000 + 500, checked["data"]["duration_ms"] - 40), profile="draft", out=f"state/frames/{second:03}.png")
        ctx.progress(second + 1, count, "pictures")
    (ctx.out / "previews").mkdir(exist_ok=True)
    wide = ctx.brief.get("format", "wide") == "wide"
    columns = 6 if wide else 10
    done = subprocess.run([ctx.ffmpeg, "-v", "error", "-y", "-i", str(frames / "%03d.png"), "-vf", f"scale={320 if wide else 180}:-2,tile={columns}x{-(-count // columns)}:padding=4", "-frames:v", "1", str(ctx.out / "previews/contact_sheet.png")], capture_output=True, timeout=300)
    if done.returncode:
        raise StageError("FFmpeg could not make the contact sheet: " + done.stderr.decode(errors="replace")[:300])
    shutil.rmtree(frames, ignore_errors=True)


# ---- Sound and video ----

def audio_mix(ctx):
    mixed = ctx.engine.do("audio.mix", project=str(ctx.job))
    sound, loud = mixed["data"]["audio"], [w for w in mixed["warnings"] if w["code"] in ("W_LOUDNESS", "W_AUDIO_CLIPPING")]
    if sound["silent"] or loud:
        raise StageError("The sound is not right: " + ("it is silent" if sound["silent"] else loud[0]["message"]), permanent=True)
    ctx.made("audio/mix.wav")


def preview_render(ctx):
    ctx.llm.release()
    done = ctx.render("render.preview")
    keep(ctx, done, "state/preview_render.json")


def final_render(ctx):
    ctx.llm.release()
    for old in (ctx.job / "final").glob("video_without_*.mp4"):  # Made for a download from an earlier video.
        with contextlib.suppress(OSError):  # Open in a player. The next download replaces it.
            old.unlink()
    done = ctx.render("render.final", encoder=ctx.config["render"].get("video_encoder", "auto"))
    keep(ctx, done, "state/final_render.json")


def keep(ctx, done, name):
    for output in done["outputs"]:
        if output["path"] != "audio/mix.wav":  # That one belongs to the stage before.
            ctx.made(output["path"])
    write_json(ctx.out / name, {"data": done["data"], "outputs": done["outputs"], "warnings": done["warnings"]})


def judge(ctx, stage, scale):
    made = read_json(ctx.job / f"state/{stage}.json")
    video = next(o["path"] for o in made["outputs"] if o["kind"] == "video")
    files = {name: read_json(ctx.job / path) for name, path in (("project", "project.json"), ("timeline", "timeline/timeline.json"), ("resolved", "timeline/resolved.json"), ("script", "script/script.json"),
                                                               ("review", "script/script_review.json"), ("storyboard", "storyboard/storyboard.json"))}
    checks = qa.inspect(ctx.job / video, made["data"], made["warnings"], ffmpeg=ctx.ffmpeg, ffprobe=ctx.ffprobe, scale=scale, **files)
    return qa.report(checks, video, made["warnings"])


FIXES = {"no_frozen_picture": "add a beat on a word that is said at this time, or spread the beats over the lines", "text_size": "use fewer items and shorter texts, so that everything can be larger",
         "safe_area": "use fewer items and shorter texts, so that the picture gets smaller", "nothing_covered": "use fewer items, so that the picture leaves room for the characters"}


def seen_in_video(ctx, check):
    """A failed check of the finished pictures, in the words that go back to the model: when, during which line and in which shot."""
    warned = next((w for w in read_json(ctx.job / "state/preview_render.json")["warnings"] if w["message"] == check.get("measured")), {})
    at, where = warned.get("time_ms"), {}
    if at is not None:
        resolved = read_json(ctx.job / "timeline/resolved.json")
        line = next((l for l in resolved["audio"]["dialogue"] if l["start_ms"] <= at < l["end_ms"]), None)
        shot = next((s for s in reversed(resolved["shots"]) if s["start_ms"] <= at), None)
        where = {"at_ms": at, **({"line": line["id"], "says": line["text"]} if line else {}), **({"shot": shot["id"]} if shot else {})}
    return fault(str(check.get("measured")), chunk=check["chunk_id"], fix=FIXES.get(check["id"]), **where)


def preview_qa(ctx):
    found = require(judge(ctx, "preview_render", 0.5), "qa_report")
    write_json(ctx.out / "reports/preview_qa.json", found)
    failed = [c for c in found["checks"] if not c["passed"]]
    if not failed:
        return
    said = "; ".join(f"{c['id']}{' in ' + c['chunk_id'] if 'chunk_id' in c else ''}: {c.get('measured')}" for c in failed)
    blamed = {}
    for check in failed:
        if check["group"] == "animation" and "chunk_id" in check or check["id"] == "no_frozen_picture":
            blamed.setdefault(check["chunk_id"], []).append(seen_in_video(ctx, check))
    if len(failed) == sum(map(len, blamed.values())):
        raise GoBack("visual_planning", [said], redo_notes(ctx, blamed))
    raise StageError("The preview does not pass: " + said, permanent=True)


def final_qa(ctx):
    found = require(judge(ctx, "final_render", 1), "qa_report")
    write_json(ctx.out / "reports/final_qa.json", found)
    failed = [c for c in found["checks"] if not c["passed"]]
    if failed:
        raise StageError("The finished video does not pass: " + "; ".join(f"{c['id']}: {c.get('measured')}" for c in failed), permanent=True)


def packaging(ctx):
    made, info = read_json(ctx.job / "state/final_render.json"), ctx.engine.do("engine.info")["data"]
    line = read_json(ctx.job / "timeline/timeline.json")
    face = next((s for s in line["shots"] if s["preset"] == "character_closeup"), line["shots"][0])
    ctx.engine.do("scene.preview", project=str(ctx.job), at_ms=face["start_ms"] + 400, out="state/thumbnail.png")
    (ctx.out / "final").mkdir(exist_ok=True)
    shutil.move(ctx.job / "state/thumbnail.png", ctx.out / "final/thumbnail.png")
    kinds = {"final/video.mp4": "video", "final/video.srt": "subtitle", "final/video.vtt": "subtitle", "final/thumbnail.png": "frame", "script/script.json": "other", "brief/fact_sheet.json": "other", "storyboard/storyboard.json": "other",
             "project.json": "project", "timeline/timeline.json": "timeline", "timeline/resolved.json": "resolved_timeline", "reports/preview_qa.json": "report", "reports/final_qa.json": "report", "previews/contact_sheet.png": "contact_sheet", "audio/mix.wav": "audio"}
    kinds.update({f"audio/{l['id']}{end}": kind for l in line["audio"]["dialogue"] for end, kind in ((".wav", "audio"), (".alignment.json", "other"))})
    outputs = []
    for path, kind in kinds.items():
        file = ctx.out / path if (ctx.out / path).exists() else ctx.job / path
        if not file.is_file():
            raise StageError(f"{path} is missing.")
        outputs.append({"kind": kind, "path": path, "bytes": file.stat().st_size, "sha256": file_digest(file)})
    voices = {who: "{} at speed {}".format(*ctx.voice_of(who)) for who in ("balthazar", "octopus")}
    sums = {(a["id"], a["version"]): a["sha256"] for a in read_json(ctx.config.path(ctx.config["paths"]["assets"]) / "manifest.json")["assets"]}
    pinned = [{"id": a["id"], "version": a["version"], "sha256": sums[a["id"], a["version"]]} for a in read_json(ctx.job / "project.json")["assets"]]
    data = made["data"]
    write_json(ctx.out / "reports/production_report.json", require({
        "schema_version": "1.0", "kind": "production_report", "job_id": ctx.id, "engine_version": info["engine"]["version"],
        "schema_versions": {kind: "1.0" for kind in ("project", "timeline", "script", "storyboard")},
        "engine_sha256": file_digest(ctx.config.engine), "library_sha256": ctx.runner.library_digest(), "prompt_version": PROMPT_VERSION, "assets": pinned,
        "models": [{"role": "language model", "name": ctx.llm.name, **ctx.llm.build()}, *({"role": f"voice of {who}", "name": ctx.tts.name_of(ctx.voice_of(who)[0]), "version": name, **ctx.tts.build(ctx.voice_of(who)[0])} for who, name in voices.items()),
                   {"role": "renderer", "name": " ".join(str(v) for k, v in data["renderer"].items() if k in ("backend", "device", "library", "driver_version"))}, {"role": "video encoder", "name": data["video_encoder"], "version": data["ffmpeg"][:80]}],
        "duration_ms": round(data["frames"] * 1000 * data["fps"]["den"] / data["fps"]["num"]), "checks": read_json(ctx.job / "reports/final_qa.json")["checks"],
        "frames_hash": digest([chunk["frames_hash"] for chunk in data["chunks"]]), "outputs": outputs,
        "warnings": made["warnings"] + [{"code": "W_PRODUCTION", "severity": "warning", "message": message} for message in ctx.warnings()],
        "regenerated_chunks": sorted(ctx.notes("visual_planning")), "tokens": ctx.tokens()}, "production_report"))


BRIEF, SHEET, SCRIPT, STORY, BOARD, REVIEW = "brief/brief.json", "brief/fact_sheet.json", "script/script.json", "script/story_chunks.json", "storyboard/storyboard.json", "script/script_review.json"
FILES = ["project.json", "timeline/timeline.json"]
voices = lambda ctx: [ctx.tts.name, *(ctx.voice_of(who) for who in ("balthazar", "octopus"))]
looks = lambda ctx: [*(ctx.cast(who).get("look") for who in ("balthazar", "octopus")), *filters.active(ctx.config)]
STAGES = [
    Stage("topic", topic, settings=lambda ctx: ctx.brief),
    Stage("research", research, [BRIEF], model=True, settings=lambda ctx: ctx.config["research"]),
    Stage("script", script, [BRIEF, SHEET], model=True),
    Stage("script_review", script_review, [BRIEF, SHEET, SCRIPT], model=True),
    Stage("segmentation", segmentation, [BRIEF, SHEET, SCRIPT, "script/plan.json"], model=True),
    Stage("voice", voice, [SCRIPT], settings=voices),
    Stage("visual_planning", visual_planning, [SHEET, SCRIPT, STORY, "audio/"], model=True, engine=True),
    Stage("timeline", timeline, [SHEET, SCRIPT, BOARD, "audio/"], engine=True, settings=looks),
    Stage("scene_construction", scene_construction, FILES + ["audio/"], engine=True),
    Stage("animation", animation, FILES + ["audio/"], engine=True),
    Stage("audio_mix", audio_mix, FILES + ["audio/"], engine=True),
    Stage("preview_render", preview_render, FILES + ["audio/"], engine=True),
    Stage("preview_qa", preview_qa, ["state/preview_render.json", REVIEW, SCRIPT, *FILES]),
    Stage("final_render", final_render, FILES + ["audio/"], engine=True, settings=lambda ctx: ctx.config["render"].get("video_encoder", "auto")),
    Stage("final_qa", final_qa, ["state/final_render.json", REVIEW, SCRIPT, *FILES]),
    Stage("packaging", packaging, ["state/final_render.json", "reports/final_qa.json", "previews/contact_sheet.png", *FILES], engine=True)]
CHECKPOINTS = {"script_review": "script", "visual_planning": "storyboard", "preview_qa": "preview", "final_qa": "final"}  # Stages after which a person may want to look.
REJECTED = {"script": "script", "storyboard": "visual_planning", "preview": "visual_planning", "final": "visual_planning"}  # Where a "no" leads.
