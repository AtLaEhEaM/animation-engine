"""Writes the dialogue, and changes it when the reviewer or the clock says so."""
import re

from ..feedback import block, fault
from ..pipeline.moves import NAMES
from . import CHANNEL, bullets, many, obj, one_of, text
from .doubts import numbers
from .researcher import as_text

ACTIONS = {"balthazar": ["gesture", "shrug", "think", "point", "check_watch", "react", "jump", "look_at", *NAMES["balthazar"]], "octopus": ["explain", "point", "think", "react", "jump", "wave", "look_at", *NAMES["octopus"]]}
LEAST, MOST = 100, 160  # Words. ASKED is what the writer is told, a little less, because models overshoot; the length of the recording decides.
ASKED = "110 to 150"
# Signs that are said. A minus stands between numbers or single letters; any other dash is a pause.
SPOKEN = ((r"(\w)\((?!s\))([^()]+)\)", r"\1 of \2"), (r"\s*\u00d7\s*|(?<=[\w)])\*(?=[\w(])|(?<=[\w)]) \* (?=[\w(])", "times"), (r"\s*==?\s*", "equals"), (r"(?<=[\w)])\s*\+\s*(?=[\w(])", "plus"),
          (r"(?<=\d) [-\u2212\u2013] (?=\d)|(?<=\b[a-z])\s?[-\u2212\u2013]\s?(?=\d)|(?<=\b[A-Za-z]) [-\u2212\u2013] (?=[A-Za-z]\b)", "minus"))
# About a kitchen, because small models copy examples, and there a copy is plain to see.
EXAMPLE = """OCTOPUS: You just put a fork in the microwave.
OCTOPUS: Your whole damn kitchen is about to explode.
BALTHAZAR: It said three minutes on the box!"""
SWEARING = re.compile(r"\b(?:\w*fuck\w*|\w*shit\w*|damn\w*|goddamn|hell|\w*ass(?:es|hole)?|bastards?|crap\w*|piss\w*|bloody|bitch\w*)\b", re.I)


def bare(line):
    """The letters alone, to see whether two lines say the same."""
    return re.sub(r"\W", "", line.lower())


COPIES = {bare(line.split(": ", 1)[1]) for line in EXAMPLE.splitlines()}


def count_words(lines):
    return sum(len(line["text"].split()) for line in lines)


def clean(line):
    """What the voice cannot say goes, and spaces around dashes do not make words."""
    for sign, word in SPOKEN:
        line = re.sub(sign, word if "\\" in word else f" {word} ", line)
    line = re.sub(r"[*_`#\[\]{}<>|~]|\([^)]*\)", "", line).replace("\u2019", "'").replace("\u2018", "'").replace("\u201c", '"').replace("\u201d", '"')
    line = re.sub(r"\s*(?:\u2014|\u2013| - )\s*", ", ", line).replace("\u2026", "...")
    return " ".join(word for word in line.split() if re.search(r"[A-Za-z0-9]", word))


# ---- The idea ----

def plan(ask, brief, sheet, previous=None, wrong=()):
    """The formula of every video, filled in for this topic: what the viewer just did, the absurd consequence, how it
    comes to that step by step with a clock and a counter, and how to avoid it."""
    prompt = f"""{CHANNEL}

Every video follows one formula:
1. An absurd accusation: Octavius tells Balthazar what he just did.
2. An absurd consequence, which just happened or is about to happen. Swearing is welcome.
3. Why that happens: a clock runs, a counter climbs, and it gets worse and worse until the disaster is there.
4. How to avoid it.

Fill in this formula for a new video.

Topic: {brief['topic']}
Audience: {brief['audience']}
{"Wishes:" + chr(10) + bullets(brief['details']) if brief['details'] else ""}
The facts:
{as_text(sheet)}

- mistake: the one concrete thing that a beginner does wrong here, or does without knowing better. An action, not an opinion. If the topic is an attack, it is what the victim does.
- truth: what this really leads to, technically. One sentence.
- statement: the accusation, at most 10 words. It begins with "You just", names the action from the mistake, and sounds like a crime.
- consequence: at most 10 words, with a swear word. A wild exaggeration of the truth, about a thing or a person that everybody can picture: something burns, explodes, drowns, gets buried, robbed or fired. Not a technical term.
- counter: what is counted while it gets worse, one or two words in the plural. Something that really grows in this example and can be drawn many times.
- growth: how fast it grows and why, calculated with real numbers.
- steps: three or four moments. clock: when it is, such as a second, a minute, an hour or a day, at most 14 letters, later every time, on a scale that is true for this example. count: the counter at that moment, a round number that follows from the growth, higher every time. The first is small and harmless, the last is the disaster. happens: what is true at that moment and why, one sentence with one new fact in it. seen: one thing that can be seen then, big and funny.
- fix: what exactly to do instead, and why the counter then stays low. One or two sentences with the actual name of the thing to use.
- joke: a silly detail that belongs to this story and can come back at the end. One sentence.

Only the exaggeration in statement, consequence, seen and joke is invented. Mistake, truth, growth, happens and fix have to be true."""
    if previous:
        prompt += block(wrong, previous)
    schema = obj(mistake=text(160), truth=text(200), statement=text(90), consequence=text(90), counter=text(20), growth=text(220),
                 steps=many(obj(clock=text(14), count={"type": "integer", "minimum": 0}, happens=text(200), seen=text(160)), 3, 4), fix=text(260), joke=text(160))
    return ask("story editor", prompt, schema, "You invent absurd, funny stories that teach something true.", think=True)


def flaws(idea):
    """What code can see in the idea."""
    out, counts = [], [step["count"] for step in idea["steps"]]
    for i, (before, after) in enumerate(zip(counts, counts[1:]), 1):
        if after <= before:
            out.append(fault("the counter does not climb", field=f"steps[{i}].count", wrote=after, allowed=f"more than {before}", fix="give every step a higher count than the one before"))
    clocks = [bare(step["clock"]) for step in idea["steps"]]
    if len(set(clocks)) < len(clocks):
        out.append(fault("two steps have the same time", field="steps", measured=", ".join(step["clock"] for step in idea["steps"]), fix="give every step a later time"))
    if not idea["statement"].lower().startswith("you"):
        out.append(fault("the accusation is not about what he did", field="statement", wrote=idea["statement"], fix='begin with "You just"'))
    if not SWEARING.search(idea["consequence"]):
        out.append(fault("the consequence is too polite", field="consequence", wrote=idea["consequence"], fix="put a swear word into it"))
    if bare(idea["statement"]) in COPIES or bare(idea["consequence"]) in COPIES:
        out.append(fault("this is copied from an example", field="statement", wrote=idea["statement"], fix="write one about the topic"))
    return out


def as_idea(idea):
    steps = "\n".join(f"  Step {i}. {step['clock']}, {step['count']:,} {idea['counter']}: {step['happens']} To see: {step['seen']}" for i, step in enumerate(idea["steps"], 1))
    return f"""Accusation: {idea['statement']}
Consequence: {idea['consequence']}
What is behind it: {idea['mistake']} {idea['truth']}
The counter: {idea['counter']}. {idea['growth']}
{steps}
How to avoid it: {idea['fix']}
Running joke: {idea['joke']}"""


# ---- The dialogue ----

def script(ask, brief, sheet, cast, revision, idea, previous=None, changes=()):
    """`cast` has the expressions and moods of each character from the manifest. `changes` are what must be better than in `previous`."""
    def line(speaker):
        fields = {"annotation": text(60), "expression": one_of(cast[speaker]["expressions"])}
        if cast[speaker]["moods"]:
            fields["mood"] = one_of(cast[speaker]["moods"])
        return obj(**fields, actions=many(one_of(a for a in ACTIONS[speaker] if a in cast[speaker]["actions"] or a in NAMES[speaker]), 0, 1), text=text(140, 3))

    prompt = f"""{CHANNEL}

Write the dialogue of a video of about a minute.

Topic: {brief['topic']}
Audience: {brief['audience']}
{"Wishes:" + chr(10) + bullets(brief['details']) if brief['details'] else ""}
The facts. Say nothing technical that is not here or in the story:
{as_text(sheet)}

The story, which you turn into dialogue:
{as_idea(idea)}

How such a video begins, from one about something else. Use none of these words:
{EXAMPLE}

The form:
- statement, consequence: Octavius says the accusation and the consequence, dry and certain, like a doctor with bad news. reaction: Balthazar defends himself or panics.
- steps: one for each step of the story, in order. In each, Octavius says one or two lines, and Balthazar one. The first line of Octavius says the time and the count out loud, exactly as in the story. Together the lines say what happens and why. Balthazar gets more desperate with every step, and jokes, bargains or misunderstands. What he says answers what he just heard.
- question, fix: Balthazar asks how to get out of this, and Octavius tells him exactly what to do and why that works.
- joke, lesson: Balthazar brings the running joke back, and Octavius ends with a complete sentence that a viewer remembers, with the main idea in it.

Rules:
- {ASKED} spoken words in all, never more than {MOST}. Most lines have 5 to 10 words, none more than 14. Every line is complete and ends with a full stop, a question mark or an exclamation mark.
- They swear like friends who have worked all night: three to six swear words in the video, such as fuck, shit, damn, hell or ass, where they make it funnier, and never at a group of people.
- Present tense. Short sentences. Dry humour. Concrete things that can be seen and drawn, with their actual names and numbers. No greeting, no introduction, no "Exactly!", and no line that only repeats what was just said.
- Balthazar never explains.
- Write everything as it is spoken: "O of one", not "O(1)". No symbols, no code, no stage directions in the text.
- annotation: the feeling and the movement in a few words, for example "whispering, leaning in". A different one in every line. One or two lines in the whole dialogue are shouted and one is whispered, where a real person would do it: begin their annotation with "shouting" or "whispering". They sound best short.
- mood of the octopus: red for warning or anger, yellow for excitement, purple for explaining, green for calm and approval.
- title: at most six words, funny, about this story."""
    if previous:
        prompt += block(changes, f"{as_script(previous)}\n({previous['word_count']} words)")
    balthazar, octavius = line("balthazar"), line("octopus")
    schema = obj(title=text(60), statement=octavius, consequence=octavius, reaction=balthazar, steps=many(obj(octopus=many(octavius, 1, 2), balthazar=balthazar), len(idea["steps"]), len(idea["steps"])),
                 question=balthazar, fix=many(octavius, 1, 3), joke=balthazar, lesson=octavius)
    answer = ask("scriptwriter", prompt, schema, f"You write short, funny and exact dialogue. {'You improve your own drafts.' if previous else ''}".strip(), think=True)
    spoken = [("statement", "octopus", answer["statement"], None), ("consequence", "octopus", answer["consequence"], None), ("consequence", "balthazar", answer["reaction"], None)]
    climbs = not any("counter" in flaw for flaw in flaws(idea))
    for step, said in zip(idea["steps"], answer["steps"]):
        gauge = {"clock": step["clock"], "count": step["count"], "unit": idea["counter"]} if climbs else None
        spoken += [("step", "octopus", each, None if i else gauge) for i, each in enumerate(said["octopus"])] + [("step", "balthazar", said["balthazar"], None)]
    spoken += [("fix", "balthazar", answer["question"], None), *(("fix", "octopus", each, None) for each in answer["fix"]), ("lesson", "balthazar", answer["joke"], None), ("lesson", "octopus", answer["lesson"], None)]
    seen, lines = set(), []
    for part, speaker, each, gauge in spoken:  # Small models sometimes get caught in a loop and say the same again.
        said = clean(each["text"])
        if bare(said) and (gauge or bare(said) not in seen):
            lines.append({"id": f"line_{len(lines) + 1:02}", "speaker": speaker, **each, "text": said, "part": part, **({"gauge": gauge} if gauge else {})})
        seen.add(bare(said))
    return {"schema_version": "1.0", "kind": "script", "revision": revision, "title": clean(answer["title"]) or brief["topic"], "central_idea": sheet["central_idea"], "word_count": count_words(lines), "lines": lines}


def as_script(document):
    """The script as models read it. The parts of the formula are headings."""
    out, before = [], None
    for line in document["lines"]:
        gauge, part = line.get("gauge"), line.get("part")
        if gauge or part != before:
            out.append(f"[{part}{', on screen: {clock}, {count:,} {unit}'.format(**gauge) if gauge else ''}]")
        before = part
        out.append(f"{line['id']} {line['speaker'].upper()} ({line['annotation']}): {line['text']}")
    return "\n".join(out)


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
        out.append(fault("the script is too short", measured=f"It has only {words} words", allowed=ASKED, fix=f"add {125 - words} words by adding lines to the steps"))
    if words > MOST:
        out.append(fault("the script is too long", measured=f"It has {words} words", allowed=ASKED, fix=f"take out {words - 140} words by leaving out or shortening lines"))
    seen = {}
    for line in lines:
        here, count, key = {"line": line["id"], "says": line["text"]}, len(line["text"].split()), bare(line["text"])
        if count > 18:
            out.append(fault("the line is too long", **here, measured=f"{count} words", allowed="at most 14 words", fix="split it into two lines or shorten it"))
        if not re.search(r"[.!?]\"?$", line["text"]):
            out.append(fault("the sentence is not complete", **here, fix="end it, with a full stop, a question mark or an exclamation mark"))
        if key in seen:
            out.append(fault(f"this is the same as {seen[key]}", **here, fix="say something new there"))
        seen.setdefault(key, line["id"])
        if key in COPIES:
            out.append(fault("this is copied from the example, which is about something else", **here, fix="write a new line about the topic of this video"))
        gauge = line.get("gauge")
        if gauge and float(gauge["count"]) not in numbers(line["text"]):
            out.append(fault("the count on the screen is not said", **here, allowed=f"the line says {gauge['clock']} and {gauge['count']:,} {gauge['unit']}", fix="say this time and this number in this line"))
    texts = {line["id"]: line["text"] for line in lines}
    out += [fault(f"this repeats the words of {earlier}", line=later, says=texts[later], fix="say something new there") for earlier, later in repeated(lines)]
    swearing = len(SWEARING.findall(" ".join(texts.values())))
    if swearing < 2:
        out.append(fault("this is too polite", measured=f"{swearing} swear words", allowed="three to six", fix="let them swear where it makes a line funnier, above all in the consequence"))
    return out
