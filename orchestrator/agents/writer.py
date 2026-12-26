"""Writes the dialogue, and changes it when the reviewer or the clock says so."""
import re

from ..pipeline.moves import NAMES
from . import CHANNEL, bullets, many, obj, one_of, text
from .researcher import as_text

ACTIONS = {"balthazar": ["gesture", "shrug", "think", "point", "check_watch", "react", "jump", "look_at", *NAMES["balthazar"]], "octopus": ["explain", "point", "think", "react", "jump", "wave", "look_at", *NAMES["octopus"]]}
LEAST, MOST = 100, 160  # Words. ASKED is what the writer is told, a little less, because models overshoot; the length of the recording decides.
ASKED = "110 to 150"
# Signs that are said. A minus stands between numbers or single letters; any other dash is a pause.
SPOKEN = ((r"(\w)\((?!s\))([^()]+)\)", r"\1 of \2"), (r"\s*\u00d7\s*|(?<=[\w)])\*(?=[\w(])|(?<=[\w)]) \* (?=[\w(])", "times"), (r"\s*==?\s*", "equals"), (r"(?<=[\w)])\s*\+\s*(?=[\w(])", "plus"),
          (r"(?<=\d) [-\u2212\u2013] (?=\d)|(?<=\b[a-z])\s?[-\u2212\u2013]\s?(?=\d)|(?<=\b[A-Za-z]) [-\u2212\u2013] (?=[A-Za-z]\b)", "minus"))
EXAMPLE = """BALTHAZAR (exhausted, checking his watch): My computer just died. Again.
OCTOPUS (purple, smug): You killed it. With one word.
BALTHAZAR (confused, both hands up): New? I only asked for an int!
OCTOPUS (purple, explaining): New takes a box of memory from the heap.
OCTOPUS (purple, pointing): And your pointer is the only map to it.
BALTHAZAR (smug): Fine. So I put it in a loop.
OCTOPUS (red, shocked): You did what?
OCTOPUS (red, explaining): Next time round, the pointer gets a new box. The old one is lost.
...
BALTHAZAR (excited): A pointer that does my chores? Sold.
OCTOPUS (green, satisfied): One new, one delete. Now go to bed."""


def bare(line):
    """The letters alone, to see whether two lines say the same."""
    return re.sub(r"\W", "", line.lower())


COPIES = {bare(line.split(": ", 1)[1]) for line in EXAMPLE.splitlines() if ": " in line}


def count_words(lines):
    return sum(len(line["text"].split()) for line in lines)


def clean(line):
    """What the voice cannot say goes, and spaces around dashes do not make words."""
    for sign, word in SPOKEN:
        line = re.sub(sign, word if "\\" in word else f" {word} ", line)
    line = re.sub(r"[*_`#\[\]{}<>|~]|\([^)]*\)", "", line).replace("\u2019", "'").replace("\u2018", "'").replace("\u201c", '"').replace("\u201d", '"')
    line = re.sub(r"\s*(?:\u2014|\u2013| - )\s*", ", ", line).replace("\u2026", "...")
    return " ".join(word for word in line.split() if re.search(r"[A-Za-z0-9]", word))


def script(ask, brief, sheet, cast, revision, previous=None, changes=()):
    """`cast` has the expressions and moods of each character from the manifest. `changes` are what must be better than in `previous`."""
    def line(speaker):
        fields = {"annotation": text(60), "expression": one_of(cast[speaker]["expressions"])}
        if cast[speaker]["moods"]:
            fields["mood"] = one_of(cast[speaker]["moods"])
        return obj(**fields, actions=many(one_of(a for a in ACTIONS[speaker] if a in cast[speaker]["actions"] or a in NAMES[speaker]), 0, 1), text=text(110, 3))

    prompt = f"""{CHANNEL}

Write the dialogue of a video of about a minute.

Topic: {brief['topic']}
Audience: {brief['audience']}
{"Wishes:" + chr(10) + bullets(brief['details']) if brief['details'] else ""}
The facts. Use only these, and say nothing technical that is not here:
{as_text(sheet)}

This is the tone, from a video about something else. Write lines of your own, and use none of these:
{EXAMPLE}

Rules:
- The dialogue is 6 exchanges. In each, Balthazar says one line and Octavius answers with one, two or three. That makes 15 to 20 lines and {ASKED} spoken words in all, never more than {MOST}. Most lines have 5 to 10 words, none more than 14.
- The first line is a shocking or funny problem that Balthazar has right now, in his own words. No greeting, no introduction, no title.
- Balthazar asks what the viewer would ask, misunderstands and jokes. He never explains. Octavius answers exactly what he said.
- Explain one idea with one concrete example, step by step, in a way that can be drawn. Say the actual names and numbers at every step, and calculate them correctly. Present tense. Short sentences.
- Say what goes wrong, why, and how to do it right.
- Dry humour. One running joke, which comes back in the last lines.
- The last line is by the octopus: a complete sentence that a viewer remembers, with the main idea in it.
- Write everything as it is spoken: "O of one", not "O(1)". No symbols, no code, no stage directions in the text.
- annotation: the feeling and the movement in a few words, for example "whispering, leaning in". A different one in every line. One or two lines in the whole dialogue are shouted and one is whispered, where a real person would do it: begin their annotation with "shouting" or "whispering". They sound best short.
- mood of the octopus: red for warning or anger, yellow for excitement, purple for explaining, green for calm and approval."""
    if previous:
        prompt += f"""

You wrote this version:
{as_script(previous)}

It has {previous['word_count']} words. It must change:
{bullets(changes)}
Keep what is good, and write the whole dialogue again with these changes."""
    schema = obj(title=text(60), exchanges=many(obj(balthazar=line("balthazar"), octopus=many(line("octopus"), 1, 3)), 5, 7))
    answer = ask("scriptwriter", prompt, schema, f"You write short, funny and exact dialogue. {'You improve your own drafts.' if previous else ''}".strip())
    lines = []
    spoken = [{"speaker": speaker, **each} for turn in answer["exchanges"] for speaker, said in (("balthazar", [turn["balthazar"]]), ("octopus", turn["octopus"])) for each in said]
    seen = set()
    fresh = []
    for each in spoken:  # Small models sometimes get caught in a loop and say the same again.
        key = bare(clean(each["text"]))
        if key and key not in seen:
            fresh.append(each)
        seen.add(key)
    for number, each in enumerate(fresh, 1):
        lines.append({"id": f"line_{number:02}", **each, "text": clean(each["text"])})
    return {"schema_version": "1.0", "kind": "script", "revision": revision, "title": clean(answer["title"]) or brief["topic"], "central_idea": sheet["central_idea"], "word_count": count_words(lines), "lines": lines}


def as_script(document):
    return "\n".join(f"{line['id']} {line['speaker'].upper()} ({line['annotation']}): {line['text']}" for line in document["lines"])


def repeated(lines, least=6):
    """Pairs of lines that share a run of words. Models like to have Balthazar ask what he was just told."""
    out, before = [], {}
    for line in lines:
        words = re.findall(r"[a-z0-9']+", line["text"].lower())
        runs = {tuple(words[i:i + least]) for i in range(len(words) - least + 1)}
        earlier = next((before[run] for run in runs if run in before), None)
        if earlier:
            out.append((earlier, line["id"]))
        for run in runs:
            before.setdefault(run, line["id"])
    return out


def faults(document):
    """What code can see. The writer has to mend these before anybody reviews the script."""
    out, lines, words = [], document["lines"], document["word_count"]
    if words < LEAST:
        out.append(f"It has only {words} words. Write {ASKED}: add {125 - words} words by adding lines to the explanation.")
    if words > MOST:
        out.append(f"It has {words} words. Write {ASKED}: take out {words - 140} words by leaving out lines.")
    for line in lines:
        if len(line["text"].split()) > 18:
            out.append(f"{line['id']} has {len(line['text'].split())} words. Split it or shorten it to at most 12.")
    seen = set()
    for line in lines:
        key = bare(line["text"])
        if key in seen:
            out.append(f"{line['id']} says the same as an earlier line. Every line must be new.")
        seen.add(key)
    out += [f"{later} repeats the words of {earlier}. Say something new there." for earlier, later in repeated(lines)]
    copied = [line["id"] for line in lines if bare(line["text"]) in COPIES]
    if copied:
        out.append(f"{', '.join(copied)}: copied from the example, which is about something else. Write new lines about the topic of this video instead.")
    if not re.search(r"[.!?]\"?$", lines[-1]["text"]):
        out.append("The last line is not a complete sentence.")
    return out
