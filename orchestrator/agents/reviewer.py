"""Reads the script against the facts. The number of words and the length are measured by code, not judged."""
from ..feedback import fault
from . import bullets, many, obj, text
from .doubts import names_of
from .researcher import as_text
from ..pipeline.pace import WORDS_PER_SECOND, size
from .writer import as_script

JUDGED = {
    "accuracy": "what it says about how things work is true and does not contradict the facts, also not as a simplification that misleads. Calculate every number again and compare each name; one wrong number a fix that would not work, or a fix with names that belong to something else than the topic means that it did not pass",
    "completeness": "somebody who knew nothing can answer the question of the topic afterwards, in his own words, and knows what to do or to look out for. Say that answer in the note, using only what the script says. If it is not in the script, this did not pass",
    "clarity": "every step follows from the one before and is worse than it, and new words are explained",
    "opening": "the first line accuses somebody of something concrete and absurd, and the second is a wild, funny consequence that belongs to it",
    "dialogue": "it sounds like people talking, and what Balthazar says answers the line just before it",
    "personality": "Balthazar is impatient and curious, the octopus knows everything and is friendly underneath",
    "repetition": "nothing is said twice"}
MUST = ("accuracy", "completeness", "word_count", "duration")  # The others are wishes: worth a rewrite, but not worth failing for.


def review(ask, sheet, script, idea=None, allowed=size()):
    names = names_of(sheet["topic"])
    prompt = f"""Check the script of a lesson of {allowed.spoken} before it is recorded.

The topic: {sheet['topic']}{f' (the right names are {names[1]}, whatever the facts say)' if names else ''}

The facts:
{as_text(sheet)}

The script:
{as_script(script)}
{chr(10) + "The answer that the viewer has to take home: " + idea["answer"] + chr(10) if idea and idea.get("answer") else ""}
Judge each of these, strictly but fairly. This channel exaggerates on purpose: the first two lines, the swearing and the jokes are wild and never a mistake, and neither is anything wrong that Balthazar says and the octopus corrects. What the octopus says from the first step on about how things work has to be true, and the clock and the counter have to be possible.
{bullets(f"{name}: {meaning}" for name, meaning in JUDGED.items())}

For each, write a note of one sentence first, then whether it passed.
Then list the changes that are needed for what did not pass, at most 4, each with the line, the problem and an instruction to the writer. If everything passed, the list is empty."""
    ids = [line["id"] for line in script["lines"]]
    schema = obj(checks=obj(**{name: obj(notes=text(200), passed={"type": "boolean"}) for name in JUDGED}),
                 required_changes=many(obj(line_id={"type": "string", "enum": ids}, problem=text(200), instruction=text(240)), 0, 4))
    answer = ask("script reviewer", prompt, schema, "You are a strict technical editor. You know what is true about this subject and do not let a mistake pass.", think=True)
    return verdict(answer, JUDGED, script, allowed)


def verdict(answer, judged, script, allowed):
    """The review as a file, with the checks that code makes."""
    checks = [{"id": name, "passed": found["passed"], "notes": found["notes"]} for name, found in answer["checks"].items()]
    words, seconds = script["word_count"], script["word_count"] / WORDS_PER_SECOND
    checks.append({"id": "word_count", "passed": allowed.least <= words <= allowed.most, "notes": f"{words} words"})
    checks.append({"id": "duration", "passed": allowed.shortest * 0.95 <= seconds * 1000 <= allowed.longest, "notes": f"about {seconds:.0f} seconds when spoken"})
    failed = {check["id"] for check in checks if not check["passed"]}
    changes = answer["required_changes"] if failed else []
    if failed and not changes:
        changes = [{"problem": f"{check['id']}: {check['notes']}", "instruction": f"Mend this, so that {judged.get(check['id'], 'the length fits')}."} for check in checks if not check["passed"]]
    return {"schema_version": "1.0", "kind": "script_review", "script_revision": script["revision"], "verdict": "revise" if failed else "approved", "checks": checks, "required_changes": changes}


def serious(review):
    return [check for check in review["checks"] if not check["passed"] and check["id"] in MUST]


def wishes(review, script):
    says = {line["id"]: line["text"] for line in script["lines"]}
    return [fault(change["problem"], line=change.get("line_id"), says=says.get(change.get("line_id")), fix=change["instruction"]) for change in review["required_changes"]]
