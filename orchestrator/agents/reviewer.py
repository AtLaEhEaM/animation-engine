"""Reads the script against the facts. The number of words and the length are measured by code, not judged."""
from . import bullets, many, obj, text
from .researcher import as_text
from ..pipeline.pace import LONGEST
from .writer import LEAST, MOST, as_script

JUDGED = {
    "accuracy": "nothing in it is false or contradicts the facts, also not as a simplification that misleads. Calculate every step of the example again and compare each number and name; one wrong number means that it did not pass",
    "completeness": "a beginner knows the central idea afterwards, and the video has an end",
    "clarity": "every step follows from the one before, and new words are explained",
    "opening": "the first line makes people want to know more",
    "dialogue": "it sounds like people talking, and answers fit the questions",
    "personality": "Balthazar is impatient and curious, the octopus knows everything and is friendly underneath",
    "repetition": "nothing is said twice"}
MUST = ("accuracy", "completeness", "word_count", "duration")  # The others are wishes: worth a rewrite, but not worth failing for.
WORDS_PER_SECOND = 2.35  # Of the stock voices, with the pauses between lines.


def review(ask, sheet, script):
    prompt = f"""Check the script of a lesson of about a minute before it is recorded.

The facts:
{as_text(sheet)}

The script:
{as_script(script)}

Judge each of these, strictly but fairly. A joke or an exaggeration by Balthazar that the octopus corrects is not a mistake.
{bullets(f"{name}: {meaning}" for name, meaning in JUDGED.items())}

For each, write a note of one sentence first, then whether it passed.
Then list the changes that are needed for what did not pass, at most 4, each with the line, the problem and an instruction to the writer. If everything passed, the list is empty."""
    ids = [line["id"] for line in script["lines"]]
    schema = obj(checks=obj(**{name: obj(notes=text(200), passed={"type": "boolean"}) for name in JUDGED}),
                 required_changes=many(obj(line_id={"type": "string", "enum": ids}, problem=text(200), instruction=text(240)), 0, 4))
    answer = ask("script reviewer", prompt, schema, "You are a strict technical editor. You know what is true about computers and do not let a mistake pass.")
    checks = [{"id": name, "passed": found["passed"], "notes": found["notes"]} for name, found in answer["checks"].items()]
    words, seconds = script["word_count"], script["word_count"] / WORDS_PER_SECOND
    checks.append({"id": "word_count", "passed": LEAST <= words <= MOST, "notes": f"{words} words"})
    checks.append({"id": "duration", "passed": 38 <= seconds <= LONGEST / 1000, "notes": f"about {seconds:.0f} seconds when spoken"})
    failed = {check["id"] for check in checks if not check["passed"]}
    changes = answer["required_changes"] if failed else []
    if failed and not changes:
        changes = [{"problem": f"{check['id']}: {check['notes']}", "instruction": f"Mend this, so that {JUDGED.get(check['id'], 'the length fits')}."} for check in checks if not check["passed"]]
    return {"schema_version": "1.0", "kind": "script_review", "script_revision": script["revision"], "verdict": "revise" if failed else "approved", "checks": checks, "required_changes": changes}


def serious(review):
    return [check for check in review["checks"] if not check["passed"] and check["id"] in MUST]


def wishes(review):
    return [f"{change['line_id'] + ': ' if 'line_id' in change else ''}{change['problem']} {change['instruction']}" for change in review["required_changes"]]
