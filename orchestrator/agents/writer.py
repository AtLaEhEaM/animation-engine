"""Writes the dialogue, and changes it when the reviewer or the clock says so."""
import math, re

from ..feedback import block, fault
from ..kinds import DEFAULT_LENGTH, length_of, swears
from ..pipeline.moves import NAMES
from ..pipeline.pace import size
from ..providers.spoken import UNITS
from . import CHANNEL, bullets, many, obj, one_of, text
from .doubts import mixed_up, numbers
from .researcher import as_text
from .subject import climbing, programming

ACTIONS = {"balthazar": ["gesture", "shrug", "think", "point", "check_watch", "react", "jump", "look_at", *NAMES["balthazar"]], "octopus": ["explain", "point", "think", "react", "jump", "wave", "look_at", *NAMES["octopus"]]}
# Signs that are said. A minus stands between numbers or single letters; any other dash is a pause.
SPOKEN = ((r"(\w)\((?!s\))([^()]+)\)", r"\1 of \2"), (r"\s*\u00d7\s*|(?<=[\w)])\*(?=[\w(])|(?<=[\w)]) \* (?=[\w(])", "times"), (r"(?<![!<>=])\s*(?<![!<>=])={1,3}(?![=>])\s*", "equals"), (r"(?<=[\w)])\s*\+\s*(?=[\w(])", "plus"),
          (r"(?<=\d) [-\u2212\u2013] (?=\d)|(?<=\b[a-z])\s?[-\u2212\u2013]\s?(?=\d)|(?<=\b[A-Za-z]) [-\u2212\u2013] (?=[A-Za-z]\b)", "minus"))
COMPARISONS = ("!=", "<=", ">=", "<", ">")
AMOUNTS = r"(?:%|percent|times|x\b|" + "|".join(sorted(map(re.escape, UNITS), key=len, reverse=True)) + r"|(?:nano|micro|milli)?seconds?|minutes?|hours?|days?|weeks?|months?|years?|(?:kilo|mega|giga|tera)?bytes?|bits?|lines?|items?)"
# What is brought into one form first. "1.3 - 4 seconds" is a range, "5 - 3" is not.
WRITTEN = ((r"\s*(?:\u2192|[-=]>)\s*", " to "), (r"\s*(?:!==?|\u2260)\s*", " != "), (r"\s*(?:<=|\u2264)\s*", " <= "), (r"\s*(?:>=|\u2265)\s*", " >= "), (r"(?<=[\w)])([<>])(?=\d)", r" \1 "), (r"\s+&&?\s+", " and "), (r"\s+\|\|\s+", " or "),
           (r"(?<!\w)#(?=\d)", "number "), (r"~(?=[$\u20ac\u00a3]?\d)", "about "), (r"(?<=\w)_+(?=\w)", " "), (r"(?<=\d)[\u2013\u2212](?=[$\u20ac\u00a3]?\d)", "-"),
           (rf"(\d) [-\u2013\u2212] (?=[$\u20ac\u00a3]?\d[\d.,]*\s?{AMOUNTS})", r"\1-"))
# About a kitchen, because small models copy examples, and there a copy is plain to see.
EXAMPLE = """OCTOPUS: You just put a fork in the microwave.
OCTOPUS: Your whole damn kitchen is about to explode.
BALTHAZAR: It said three minutes on the box!"""
SWEARS = '"what the hell is", "a fucking" thing, "holy shit, that is" or "your damn" thing'
LINE = re.compile(r"line_\d+")
MOST_FAULTS = 8  # Lines that are written anew at a time.
ALONE = re.compile(r"[.!?,]\s*(?:fuck|shit|damn|hell|ass|crap)\W*$", re.I)
ABOUT = {"octopus": r"\b(?:Balthazar(?:'s| is| has| was)|Octavius(?:'s)? )", "balthazar": r"\b(?:Octavius(?:'s| is| has| was)|Balthazar(?:'s)? )"}
SPEAKER = re.compile(r"^\W*(balthazar|lord octavius|octavius|octopus)\W*:\s*", re.I)
SWEARING = re.compile(r"\b(?:\w*fuck\w*|\w*shit\w*|damn\w*|goddamn|hell|(?:dumb|bad|jack|smart|lazy|fat|hard|half|kick)?-?ass(?:es|holes?)?|bastards?|crap\w*|piss\w*|bloody|bitch\w*)\b", re.I)


def plain(text):
    """Words without endings."""
    return [word if len(word) < 4 or word.endswith("ss") else word.removesuffix("s") for word in re.findall(r"[a-z0-9]+", text.lower())]


def bare(line):
    """The letters alone, to see whether two lines say the same."""
    return re.sub(r"\W", "", line.lower())


COPIES = {bare(line.split(": ", 1)[1]) for line in EXAMPLE.splitlines()}


def count_words(lines):
    return sum(len(line["text"].split()) for line in lines)


def clean(line):
    """What nobody can say goes, and spaces around dashes do not make words. Comparisons and ranges stay as they are
    written, because the captions show them; providers/spoken.py knows how they are said."""
    for sign, instead in WRITTEN:
        line = re.sub(sign, instead, line)
    for sign, word in SPOKEN:
        line = re.sub(sign, word if "\\" in word else f" {word} ", line)
    line = re.sub(r"(?<=\d)\s*%", " percent", line)
    line = re.sub(r"[*_`\[\]{}|~]|(?<!\b[CF])#|\([^)]*\)", "", re.sub(r"(?<! )[<>](?!=)|[<>](?![ =])", " ", line)).replace("\u2019", "'").replace("\u2018", "'").replace("\u201c", '"').replace("\u201d", '"')
    line = re.sub(r"\s*(?:\u2014|\u2013| - )\s*", ", ", line).replace("\u2026", "...")
    return " ".join(word for word in line.split() if word in COMPARISONS or re.search(r"[A-Za-z0-9]", word))


STRONG = ((r"\b(?:mother)?fuck(?:ing|in\b'?)\s+|\bgoddamn\s+", ""), (r"\bholy (?:shit|fuck)\b", "holy cow"), (r"\bthe fuck\b", "the heck"), (r"\bbull\s?shit\b", "nonsense"), (r"\bshit\s?(?:show|storm)\b", "disaster"), (r"\bfuck(?:ed|s)?\s+up\b|\bfucked\b", "wrecked"), (r"\bshitty\b", "lousy"),
          (r"\b(?:assholes?|motherfuckers?|bitch(?:es)?|cunts?)\b", "clown"), (r"\w*(?:fuck|\bshit|shit\b)\w*", "mess"))


def decent(title):
    """A title without strong swearing, which the sites hide or do not pay for. In the video itself it is welcome."""
    out = title
    for word, instead in STRONG:
        out = re.sub(word, lambda found: instead.title() if found[0][0].isupper() else instead, out, flags=re.I)
    if out == title:
        return title
    out = re.sub(r"\b([Aa]) (?=[aeiouAEIOU])", r"\1n ", " ".join(out.split()))
    return out[:1].upper() + out[1:]


def after(gauge, text):
    """What is said after code has announced the time and the count, without announcing them once more."""
    rest = re.sub(rf"^{gauge['clock']}\b[^.!?]*[.!?:]\s*(?:(?:{gauge['count']:,}|{gauge['count']})\b[^.!?]*[.!?]\s*)?(?=\w)", "", text, flags=re.I) if gauge else text
    return rest if len(rest.split()) >= 4 else text


# ---- The idea ----

TIMES = {"second": 1, "minute": 60, "hour": 3600, "day": 86400, "week": 604800, "month": 2592000, "year": 31536000}
CLIMB = 50  # The last count is at least so many times the first.


def plan(ask, brief, sheet, previous=None, wrong=()):
    """The formula of every video, filled in for this topic: what the viewer just did, the absurd consequence, how it
    comes to that step by step, and how to avoid it. A clock and a counter only run where something really piles up."""
    clocked = climbing(brief["topic"], as_text(sheet))
    fewest = max(2, (3 if clocked else 4) + round((length_of(brief) - DEFAULT_LENGTH) / 20000))  # A longer video has more steps, not longer ones.
    most = int(fewest + 1)
    third = "a clock runs, a counter climbs, and it gets worse and worse until the disaster is there" if clocked else "step by step, each with a real fact about how the thing works, and each closer to the disaster"
    heap = f"""- counter: what piles up while it gets worse, one or two words in the plural. Something solid that one could trip over, such as boxes, letters, bills or people. Not an event such as an error, a leak or an attack. They have to come from the mistake itself: whoever does not make it has none of them.
- rate, per: how many of them come in one second, minute, hour or day in a busy real case. A number that is possible{"" if programming(brief["topic"]) else ", and that stands in the facts"}.
- growth: why the mistake brings so many of them, one true sentence.
- steps: {fewest} to {most} moments, each later than the one before. number and time: when it is, for example 1 and minute. The last is at least {CLIMB} times as late as the first. How many there are by then is calculated from the rate, so do not write numbers. happens: what is true at that moment and why, one short sentence of plain fact, with a new fact in every step, so that all steps together explain the whole thing. seen: what the heap or the crowd does to Balthazar at that moment, big and funny."""
    facts = f"""- steps: {fewest} to {most} facts, in the order in which one leads to the next. Together they are the answer. thing: the one real part or thing that this step is about, one to three words, such as a part of a machine or an organ. A different one in every step. happens: what it does and what follows from that, one whole sentence that somebody who never heard of it understands, with its real number if there is one. seen: how that brings Balthazar one step closer to the disaster, big and funny. Invent no numbers, no times and no statistics."""
    prompt = f"""{CHANNEL}

Every video follows one formula:
1. An absurd accusation: Octavius tells Balthazar what he just did.
2. An absurd consequence, which just happened or is about to happen.{' Swearing is welcome.' if swears(brief) else ''}
3. Why that happens: {third}.
4. How to avoid it.
At the end the viewer has laughed, and can answer the question of the topic.

Fill in this formula for a new video.

Topic: {brief['topic']}
Audience: {brief['audience']}
{"Wishes:" + chr(10) + bullets(brief['details']) if brief['details'] else ""}
The facts:
{as_text(sheet)}

- answer: the answer to the topic, as one tells a friend, in one or two short sentences. If the topic asks what something is, say what it is, what it is made of and why that matters.
- must_say: two to four words or names without which nobody understands the answer, copied from the answer. They are heard in the video.
- mistake: the one concrete thing that people do wrong with this, or do without knowing better. Something he does with his hands, not something he thinks. If the topic only asks what something is, he buys, uses or breaks one and has no idea what is inside, for example. If it is an attack, it is what the victim does.
- truth: what this really leads to. One sentence.
- statement: the accusation, at most 10 words. It begins with "You just", names the action from the mistake, and sounds like a crime. Never "You just thought" or "You just assumed".
- consequence: something terrible for him, at most 10 words{', with fucking, damn or shit inside the sentence, the way people really talk' if swears(brief) else ', without any swearing'}. A wild exaggeration of the truth, about a thing or a person that everybody can picture: something burns, explodes, drowns, gets buried, robbed or fired. Not a technical term.
{heap if clocked else facts}
- fix: what exactly to do instead, and why that works. One or two sentences with the actual name of the thing to use.
- joke: a silly detail that belongs to this story and can come back at the end. One sentence.

First give three pitches: three different accusations, each with its consequence. Then work out the funniest one that also explains the topic best.

Only the exaggeration in statement, consequence, seen and joke is invented. Mistake, truth, growth, happens and fix have to be true."""
    if previous:
        prompt += block(wrong, previous)
    counting = dict(counter=text(30), rate={"type": "integer", "minimum": 1, "maximum": 1000000}, per=one_of(TIMES), growth=text(200), steps=many(obj(number={"type": "integer", "minimum": 1, "maximum": 999}, time=one_of(TIMES), happens=text(200), seen=text(160)), fewest, most))
    schema = obj(pitches=many(obj(statement=text(130), consequence=text(130)), 3, 3), answer=text(260), must_say=many(text(24), 2, 4), mistake=text(160), truth=text(200), statement=text(130), consequence=text(130),
                 **(counting if clocked else {"steps": many(obj(thing=text(30), happens=text(200), seen=text(160)), fewest, most)}), fix=text(260), joke=text(160))
    answer = ask("story editor", prompt, schema, "You invent absurd, funny stories that teach something true.", think=True)
    answer.update({name: answer[name].rstrip(" *,") for name in ("statement", "consequence")})
    if not clocked:
        return {**answer, "must_say": keys(answer)}
    many_by = lambda step: answer["rate"] * step["number"] * TIMES[step["time"]] / TIMES[answer["per"]]
    return {**answer, "steps": [{"clock": clock(step), "count": rounded(many_by(step)), **step} for step in answer["steps"]]}


def keys(idea):
    """The words that have to be heard: those that the model names, and every number of the answer with what it counts,
    such as eight cylinders, because without them nobody has learned what it is."""
    found = [f"{number} {thing}" for number, thing in re.findall(r"\b(\d+|two|three|four|five|six|seven|eight|nine|ten|twelve)[- ]([a-z]{3,})", idea["answer"], re.I)]
    out = []
    for each in [*found, *idea["must_say"]]:
        if not any(said_in(each, other) for other in out):
            out.append(each)
    return out[:5]


def clock(step):
    """Minute 60 is hour 1."""
    seconds = step["number"] * TIMES[step["time"]]
    unit = next(unit for unit in ("year", "day", "hour", "minute", "second") if seconds % TIMES[unit] == 0)
    return f"{unit} {seconds // TIMES[unit]}"


def rounded(count):
    """Two digits and zeros, which can be said and read at a glance."""
    return int(round(count, 1 - math.floor(math.log10(count)))) if count >= 100 else round(count)


def counted(text, counter):
    """Whether a text gives a number of what piles up, as in "ten chunks" when the counter says 60,000 memory chunks."""
    thing = re.escape((counter.split() or [""])[-1].lower().rstrip("s"))
    amount = r"(?:\d[\d,.]*|two|three|four|five|six|seven|eight|nine|ten|dozens?|hundreds?|thousands?|millions?|billions?)"
    return bool(thing and re.search(rf"\b{amount}\b(?:\s+(?:of\s+)?[\w-]+){{0,2}}?\s+{thing}s?\b", text, re.I))


def flaws(idea, sheet=None, swearing=True):
    """What code can see in the idea."""
    out = []
    if "counter" in idea:
        out += heaped(idea, sheet)
    else:
        things = [bare(step["thing"]) for step in idea["steps"]]
        out += [fault("two steps are about the same thing", field=f"steps[{i}].thing", wrote=idea["steps"][i]["thing"], fix="take another real part or thing") for i, thing in enumerate(things) if thing in things[:i]]
    if "answer" in idea:
        out += [fault("this is not in the answer", field="must_say", wrote=each, fix="copy the words from the answer") for each in idea["must_say"] if not said_in(each, idea["answer"])]
    if not idea["statement"].lower().startswith("you"):
        out.append(fault("the accusation is not about what he did", field="statement", wrote=idea["statement"], fix='begin with "You just"'))
    if re.match(r"you(?: just|'ve just)? (?:thought|assumed|believed|think|assume|believe|said|claimed)\b", idea["statement"], re.I):
        out.append(fault("this is an opinion, and nobody can see it", field="statement", wrote=idea["statement"], fix="accuse him of something that he did with his hands"))
    if swearing and not SWEARING.search(idea["consequence"]):
        out.append(fault("the consequence is too polite", field="consequence", wrote=idea["consequence"], fix="say it with fucking, damn or shit in the middle of the sentence, for example before the thing that explodes"))
    foreign = re.findall(r"[^\u0000-\u024f\u2000-\u22ff]+", " ".join([*(value for value in idea.values() if isinstance(value, str)), *(step[key] for step in idea["steps"] for key in ("happens", "seen"))]))
    if foreign:
        out.append(fault("there are words in another language", wrote=", ".join(foreign[:4]), fix="write everything in English"))
    if bare(idea["statement"]) in COPIES or bare(idea["consequence"]) in COPIES:
        out.append(fault("this is copied from an example", field="statement", wrote=idea["statement"], fix="write one about the topic"))
    return out


def said_in(words, text):
    """Whether these words are in the text, in any order and as one or many."""
    has = plain(text)
    return all(word in has for word in plain(words))


def heaped(idea, sheet):
    """What is wrong with the clock and the counter."""
    out, counts, clocks = [], [step["count"] for step in idea["steps"]], ", ".join(f"{step['clock']} with {step['count']:,}" for step in idea["steps"])
    if sheet and not programming(sheet["topic"]) and float(idea["rate"]) not in numbers(as_text(sheet)):
        out.append(fault("nobody knows this rate, it is made up", field="rate", wrote=idea["rate"], fix="take a number that stands in the facts, with its unit of time"))
    if not climbs(idea):
        out.append(fault("the counter does not climb with every step", field="steps", measured=clocks, fix="give every step a later time than the one before"))
    elif counts[-1] < CLIMB * max(counts[0], 1):
        out.append(fault("the counter climbs so slowly that nobody is scared", field="steps", measured=clocks, allowed=f"at the end at least {CLIMB} times as many as at the start", fix="let much more time pass between the steps"))
    if counts[0] < 2:
        out.append(fault("there is nothing to count in the first step", field="steps[0]", measured=clocks, fix="begin later, or take a higher rate"))
    if len(idea["counter"].split()) > 2 or len(idea["counter"]) > 20:
        out.append(fault("the name of what piles up is too long for the screen", field="counter", wrote=idea["counter"], allowed="one or two words, at most 20 letters", fix="name only the thing itself, in the plural"))
    for i, step in enumerate(idea["steps"]):
        if counted(step["happens"], idea["counter"]):
            out.append(fault(f"the number of {idea['counter']} is calculated from the rate, and this one is another", field=f"steps[{i}].happens", wrote=step["happens"], fix="say what is true and why, without this number"))
    return out


def climbs(idea):
    """Whether there is a counter, and it goes up with every step."""
    if "counter" not in idea:
        return False
    counts = [step["count"] for step in idea["steps"]]
    return all(before < after for before, after in zip(counts, counts[1:]))


def as_idea(idea):
    heap = "counter" in idea
    steps = "\n".join(f"  - {step['clock']}, {step['count']:,} {idea['counter']}. {step['happens']}" if heap else f"  - {step['thing']}: {step['happens']} ({step['seen']})" for step in idea["steps"])
    return f"""Accusation: {idea['statement']}
Consequence: {idea['consequence']}
What is behind it: {idea['mistake']} {idea['truth']}
{"What the viewer has to know at the end: " + idea['answer'] if 'answer' in idea else ""}
{f"What piles up: {idea['counter']}. {idea['growth']}" if heap else "The steps:"}
{steps}
How to avoid it: {idea['fix']}
Running joke: {idea['joke']}"""


# ---- The dialogue ----

def script(ask, brief, sheet, cast, revision, idea, previous=None, changes=()):
    """`cast` has the expressions and moods of each character from the manifest. `changes` are what must be better than in
    `previous`. If each of them names a line, only those lines are written anew, because small models copy the rest anyway."""
    if previous and changes and all(LINE.match(change) for change in changes):
        return mended(ask, previous, revision, idea, changes)

    def line(speaker):
        fields = {"annotation": text(60), "expression": one_of(cast[speaker]["expressions"])}
        if cast[speaker]["moods"]:
            fields["mood"] = one_of(cast[speaker]["moods"])
        return obj(**fields, actions=many(one_of(a for a in ACTIONS[speaker] if a in cast[speaker]["actions"] or a in NAMES[speaker]), 0, 1), text=text(160, 3))

    prompt = f"""{CHANNEL}

Write the dialogue of a video of {size(length_of(brief)).spoken}.

Topic: {brief['topic']}
Audience: {brief['audience']}
{"Wishes:" + chr(10) + bullets(brief['details']) if brief['details'] else ""}
The facts. Say nothing technical that is not here or in the story:
{as_text(sheet)}

The story, which you turn into dialogue:
{as_idea(idea)}

How such a video begins, from one about something else. Use none of these words:
{EXAMPLE if swears(brief) else EXAMPLE.replace('damn ', '')}

The form:
- statement: Octavius says only the accusation, dry and certain, like a doctor with bad news. consequence: he says only the consequence. reaction: Balthazar defends himself or panics.
- steps: one for each step of the story, in order. {"The time and the count are announced before each, so do not repeat them. " if climbs(idea) else "Each names its real thing. "}Octavius says in one line what happens and why, in his own words, and Balthazar answers with one. Balthazar gets more desperate with every step, and jokes, bargains or misunderstands. What he says takes up a word or a fact from the line he just heard.
- question, fix: Balthazar asks how to get out of this, and Octavius tells him exactly what to do and why that works. Octavius never asks here.
- joke, lesson: Balthazar brings the running joke back, and Octavius ends with a complete sentence that a viewer remembers, with the main idea in it.
{"- These words are heard in what Octavius says: " + ", ".join(idea["must_say"]) + "." if idea.get("must_say") else ""}

Rules:
- {"Every line has 5 to 12 words." if climbs(idea) else "What Octavius explains in a step has 10 to 18 words, every other line 5 to 12."} It is a short video, so leave out everything that is not needed. Every line is a whole sentence with a verb, and ends with a full stop, a question mark or an exclamation mark. Never a heading with a colon, never a list of keywords.
- The viewer has never heard of any of this. Octavius says what a thing is and what it does before he uses its name for anything else.
- {"They swear like friends who have worked all night, in three to six lines, never at a group of people. The swear word stands inside the sentence, as in "+ SWEARS + ", and never alone at the end." if swears(brief) else "Nobody swears, not even mildly."}
- They talk to each other: Octavius says "you" to Balthazar and never tells about him.
- Present tense. Short sentences. Dry humour. Concrete things that can be seen and drawn, with their actual names and numbers. No greeting, no introduction, no "Exactly!", and no line that only repeats what was just said.
- Balthazar never explains.
- Write everything as it is spoken: "O of one", not "O(1)". No symbols, no code, no stage directions in the text.
- annotation: the feeling and the movement in a few words, for example "whispering, leaning in". A different one in every line. One or two lines in the whole dialogue are shouted and one is whispered, where a real person would do it: begin their annotation with "shouting" or "whispering". They sound best short.
- mood of the octopus: red for warning or anger, yellow for excitement, purple for explaining, green for calm and approval.
- title: at most six words, funny, about this story, and without swearing, because the sites hide videos with it."""
    if previous:
        prompt += block(changes, f"{as_script(previous)}\n({previous['word_count']} words)")
    balthazar, octavius = line("balthazar"), line("octopus")
    schema = obj(title=text(60), statement=octavius, consequence=octavius, reaction=balthazar, steps=many(obj(octopus=octavius, balthazar=balthazar), len(idea["steps"]), len(idea["steps"])),
                 question=balthazar, fix=many(octavius, 1, 3), joke=balthazar, lesson=octavius)
    answer = ask("scriptwriter", prompt, schema, f"You write short, funny and exact dialogue. {'You improve your own drafts.' if previous else ''}".strip(), think=True)
    spoken = [("statement", "octopus", answer["statement"], None), ("consequence", "octopus", answer["consequence"], None), ("consequence", "balthazar", answer["reaction"], None)]
    for number, (step, said) in enumerate(zip(idea["steps"], answer["steps"]), 1):
        if climbs(idea) and len(idea["counter"].strip()) <= 20 and (programming(brief["topic"]) or float(idea["rate"]) in numbers(as_text(sheet))):  # Code announces the time and the count, so that what is said and what is shown are always the same.
            gauge = {"clock": step["clock"], "count": step["count"], "unit": idea["counter"].strip().lower()}
            spoken.append(("step", "octopus", {**said["octopus"], "annotation": f"counting, step {number}", "actions": [a for a in ("point",) if a in cast["octopus"]["actions"]], "text": f"{gauge['clock'].capitalize()}. {gauge['count']:,} {gauge['unit']}."}, gauge))
        spoken += [("step", "octopus", said["octopus"], None), ("step", "balthazar", said["balthazar"], None)]
    spoken += [("fix", "balthazar", answer["question"], None), *(("fix", "octopus", each, None) for each in answer["fix"]), ("lesson", "balthazar", answer["joke"], None), ("lesson", "octopus", answer["lesson"], None)]
    seen, lines = set(), []
    for part, speaker, each, gauge in spoken:  # Small models sometimes get caught in a loop and say the same again.
        name = SPEAKER.match(each["text"])  # Or they write who speaks, and that may be the other one.
        said = after(lines[-1].get("gauge") if lines else None, clean(SPEAKER.sub("", each["text"])))
        if name and not gauge and (name[1].lower() == "balthazar") != (speaker == "balthazar"):
            continue
        if bare(said) and (gauge or bare(said) not in seen):
            lines.append({"id": f"line_{len(lines) + 1:02}", "speaker": speaker, **each, "text": said, "part": part, **({"gauge": gauge} if gauge else {})})
        seen.add(bare(said))
    return {"schema_version": "1.0", "kind": "script", "revision": revision, "title": decent(clean(answer["title"]) or brief["topic"]), "central_idea": sheet["central_idea"], "word_count": count_words(lines), "lines": lines}


def broken(document, changes, answers=True):
    """{line: what is wrong with it}, as many as can be written anew at a time. With `answers`, also the replies to them."""
    wrong = {}
    for change in changes:
        wrong.setdefault(LINE.match(change)[0], []).append(change)
    wrong = {id: said for id, said in wrong.items() if any(line["id"] == id and "gauge" not in line for line in document["lines"])}
    wrong = dict(list(wrong.items())[:MOST_FAULTS])
    for line, answer in zip(document["lines"], document["lines"][1:]) if answers else ():  # An answer to words that are gone answers nothing.
        if line["id"] in wrong and line["speaker"] == "octopus" and answer["speaker"] == "balthazar" and answer["id"] not in wrong:
            wrong[answer["id"]] = [fault(f"{line['id']} gets new words, and this has to answer them", line=answer["id"], says=answer["text"], fix=f"answer the new {line['id']}")]
    return wrong


def mended(ask, document, revision, idea, changes):
    """The script with new words in the lines that the changes name."""
    wrong = broken(document, changes)
    if not wrong:
        return {**document, "revision": revision}
    prompt = f"""{CHANNEL}

This is the script of a short video. Octavius accuses Balthazar of something, says what absurd thing will happen, explains step by step why, and then how to avoid it.

{as_script(document)}

What is true here: {idea.get('answer', "")} {idea['mistake']} {idea['truth']} {idea['fix']}

Some lines are not good enough. Write a new text for each of them, and only for them:
{bullets(" ".join(said) for said in wrong.values())}

Each new line has 5 to {12 if climbs(idea) else 16} words, is a whole sentence with a verb and without a colon, says something new, fits between the lines around it and sounds like that speaker. Octavius says "you" to Balthazar. Write only what is spoken, without the name of the speaker."""
    answer = ask("script doctor", prompt, obj(**{id: text(160, 3) for id in wrong}), "You make single lines of dialogue shorter, truer and funnier.", think=True)
    lines = [{**line, "text": clean(SPEAKER.sub("", answer[line["id"]])) or line["text"]} if line["id"] in answer else line for line in document["lines"]]
    return {**document, "revision": revision, "word_count": count_words(lines), "lines": lines}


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


OCTOPUS = re.compile(r"\bmy (?:\w+ )?(?:monocle|top hat|tentacles?|mous?tache|bow ?tie|suckers?)\b", re.I)


def stuck(text, least=3):
    """Whether a line says the same few words more than twice."""
    words = re.findall(r"[a-z0-9']+", text.lower())
    runs = [tuple(words[i:i + least]) for i in range(len(words) - least + 1)]
    return any(runs.count(run) > 2 for run in runs)


ASKS = re.compile(r"^(?:so,? )?(?:i |do i |should i |can i |how do i |what do i |wait|but i )", re.I)  # Balthazar asks like this.


def asked_for(text):
    """The thing in "What the hell is a file stream?", or None."""
    found = re.search(r"\bwh(?:at|o)(?:'s| (?:the \w+ |exactly )?(?:is|are)) (?:an? |the )?([\w'+# -]{3,40})\?", text, re.I)
    words = [word for word in found[1].split() if word.lower() not in ("this", "that", "it", "going", "happening", "wrong", "on", "in", "even", "with")] if found else []
    return " ".join(words) if 0 < len(words) <= 3 else None


def faults(document, topic="", idea=None, facts="", allowed=size(), swearing=True):
    """What code can see. The writer has to mend these before anybody reviews the script."""
    out, lines, words = [], document["lines"], document["word_count"]
    if words < allowed.least:
        out.append(fault("the script is too short", measured=f"It has only {words} words", allowed=allowed.asked, fix=f"add {round(allowed.least * 1.25) - words} words by adding lines to the steps"))
    if words > allowed.most:
        out += shorter(document, words - allowed.most + 10)
    known = numbers(f"{facts} {topic} {idea if climbs(idea or {}) else ''}") if facts else None
    spoken = " ".join(line["text"] for line in lines if line["speaker"] == "octopus")
    missing = [each for each in (idea or {}).get("must_say", []) if not said_in(each, spoken)]
    places = [line for line in lines if line["speaker"] == "octopus" and line.get("part") in ("step", "fix", "lesson") and "gauge" not in line]
    for each, line in zip(missing, sorted(places, key=lambda line: -len(set(plain(line["text"])) & set(plain((idea or {}).get("answer", "")))))):
        out.append(fault(f'nobody ever says "{each}", and without it the question is not answered', line=line["id"], says=line["text"], fix=f'say it here, with the words "{each}"'))
    seen, begins = {}, {}
    for place, line in enumerate(lines):
        here, count, key = {"line": line["id"], "says": line["text"]}, len(line["text"].split()), bare(line["text"])
        if count > 18 and words <= allowed.most:
            out.append(fault("the line is too long", **here, measured=f"{count} words", allowed="at most 12 words", fix="say only the most important part"))
        if not re.search(r"[.!?]\"?$", line["text"]):
            out.append(fault("the sentence is not complete", **here, fix="end it, with a full stop, a question mark or an exclamation mark"))
        if key in seen:
            out.append(fault(f"this is the same as {seen[key]}", **here, fix="say something new there"))
        seen.setdefault(key, line["id"])
        if key in COPIES:
            out.append(fault("this is copied from the example, which is about something else", **here, fix="write a new line about the topic of this video"))
        if count > 2 and ALONE.search(line["text"]):
            out.append(fault("the swear word stands alone at the end, and nobody talks like that", **here, fix="put it inside the sentence, or leave it out"))
        if line["speaker"] == "octopus" and line.get("part") in ("fix", "lesson") and (ASKS.match(line["text"]) and line["text"].rstrip().endswith("?")):
            out.append(fault("Balthazar would say this, but it is Octavius who speaks", **here, fix="let him explain it, with certainty"))
        if "gauge" not in line and re.match(r"[^.!?:]{2,40}: ", line["text"]):
            out.append(fault("this is a heading with keywords, and nobody talks like that", **here, fix="say it as a whole sentence with a verb, which somebody understands who never heard of it"))
        made_up = sorted(value for value in numbers(line["text"]) - known if value > 12) if known and "gauge" not in line else []
        if made_up:
            out.append(fault("this number is not in the facts", **here, wrote=", ".join(f"{value:g}" for value in made_up), fix="leave the number out"))
        if stuck(line["text"]):
            out.append(fault("it says the same words again and again", **here, fix="say it once, and add something new"))
        if line["speaker"] == "balthazar" and OCTOPUS.search(line["text"]):
            out.append(fault("only Octavius has such a thing, so Balthazar cannot say this about himself", **here, fix="let him talk about his own room, his things or his clothes"))
        names = mixed_up(topic, line["text"])
        if names:
            out.append(fault("this belongs to another way of doing it, which is not the topic", **here, fix=f"use the names of the topic: {names}"))
        if re.search(ABOUT[line["speaker"]], line["text"]):
            out.append(fault("he talks about somebody who is in the same room, or about himself like a stranger", **here, fix='say "you" and "I"'))
        told = lines[place - 1].get("gauge") if place else None
        if told and (re.search(rf"\b{told['clock']}\b", line["text"], re.I) or numbers(line["text"]) & {float(told["count"])}):
            out.append(fault("the time and the count were announced in the line before", **here, fix="leave them out and say only what happens and why"))
        elif told and "gauge" not in line and counted(line["text"], told["unit"]):
            out.append(fault(f"it gives another number of {told['unit']} than the {told['count']:,} that were just announced", **here, fix="leave the number out and say only what happens and why"))
        asked = asked_for(line["text"]) if line["speaker"] == "balthazar" and place + 1 < len(lines) else None
        if asked and not any(said_in(asked, each["text"]) for each in lines[place + 1:place + 4] if each["speaker"] == "octopus"):
            following = next((each for each in lines[place + 1:place + 4] if each["speaker"] == "octopus" and "gauge" not in each), None)
            if following:
                out.append(fault(f'Balthazar has just asked what {asked} is, and nobody answers', line=following["id"], says=following["text"], fix=f'say here in one simple sentence what it is, with the words "{asked}"'))
        clock = re.search(r"\b(?:second|minute|hour|day|week|month|year) \d[\d,]*\b", line["text"], re.I)
        announced = [each["gauge"]["clock"].lower() for each in lines[:place + 1] if each.get("gauge")]
        if clock and announced and "gauge" not in line and clock[0].lower() != announced[-1]:
            out.append(fault(f"the clock already stands at {announced[-1]}", **here, wrote=clock[0], fix="leave the time out"))
        begin = (line["speaker"], *re.findall(r"[a-z0-9']+", line["text"].lower())[:3])
        begins.setdefault(begin, []).append(line["id"])
        if len(begins[begin]) == 3 and "gauge" not in line:
            out.append(fault(f"it begins like {' and '.join(begins[begin][:2])}", **here, fix="begin differently, with another kind of joke"))
    texts = {line["id"]: line["text"] for line in lines}
    out += [fault(f"this repeats the words of {earlier}", line=later, says=texts[later], fix="say something new there") for earlier, later in repeated(lines)]
    found = len(SWEARING.findall(" ".join(texts.values())))
    if not swearing:
        out += [fault("nobody swears in this video", line=line["id"], says=line["text"], fix="say it without the swear word") for line in lines if SWEARING.search(line["text"])]
    elif found < 2:
        polite = [line for line in lines if not SWEARING.search(line["text"]) and (line["speaker"] == "balthazar" and line.get("part") == "step" or line.get("part") == "consequence")]
        out += [fault("this is too polite for two friends in a disaster", line=line["id"], says=line["text"], fix="swear inside the sentence, with fucking, damn, shit or what the hell") for line in polite[:3]]
    return out


def shorter(document, words):
    """Which lines have to become shorter, so that the script loses so many words: always the longest, and never the two that open the video."""
    left = {line["id"]: len(line["text"].split()) for line in document["lines"][2:] if "gauge" not in line} or {line["id"]: len(line["text"].split()) for line in document["lines"]}
    has = dict(left)
    while words > 0 and max(left.values()) > 6:
        left[max(left, key=left.get)] -= 1
        words -= 1
    texts, cut = {line["id"]: line["text"] for line in document["lines"]}, sorted((id for id in left if left[id] < has[id]), key=lambda id: left[id] - has[id])[:MOST_FAULTS]
    return [fault("the whole script is too long, and this is one of its longest lines", line=id, says=texts[id], measured=f"{has[id]} words", allowed=f"at most {max(6, left[id])} words", fix="keep the joke and the swearing in it, and leave out the rest") for id in cut]
