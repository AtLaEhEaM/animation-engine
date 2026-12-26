"""What the engine can draw but should not: pictures that small models fill with the example or with numbers of their own."""
import re

SMALL = dict(zip("zero one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen".split(), range(20)))
TENS = dict(zip("twenty thirty forty fifty sixty seventy eighty ninety".split(), range(20, 100, 10)))
LARGE = {"hundred": 100, "thousand": 1000, "million": 10**6, "billion": 10**9}
NAMES = {"id", "kind", "style", "color", "direction", "language", "status", "winner"}  # Not words that anybody reads.


def plain(value):
    return re.sub(r"[^a-z0-9]", "", str(value).lower())


def readable(value, key=""):
    """All texts of the props that are seen in the picture."""
    if isinstance(value, dict):
        return [each for k, v in value.items() for each in readable(v, k)]
    if isinstance(value, list):
        return [each for v in value for each in readable(v, key)]
    return [plain(value)] if isinstance(value, str) and key not in NAMES and len(plain(value)) > 2 else []


def numbers(words):
    """Every number in a text, also if it is written as a word: "two hundred and five" is 205."""
    out, now, group = set(), None, 0
    for word in [*re.findall(r"\d+(?:,\d{3})+|\d+(?:\.\d+)?|[a-z]+|[.,;:!?]", words.lower()), "."]:
        if word in SMALL or word in TENS:
            group, now = group + SMALL.get(word, TENS.get(word, 0)), now or 0
        elif word in LARGE:
            if word == "hundred":
                now, group = now or 0, max(group, 1) * 100
            else:
                now, group = (now or 0) + max(group, 1) * LARGE[word], 0
        elif word != "and" or now is None:
            if now is not None:
                out.add(float(now + group))
            now, group = None, 0
            if word[0].isdigit():
                out.add(float(word.replace(",", "")))
                now, group = (0, int(float(word.replace(",", "")))) if "." not in word else (None, 0)
    return out


def copied(props, example, known):
    """Texts taken from the example of the component, although nobody speaks of them."""
    theirs, known = set(readable(example)), plain(known)
    mine = readable(props)
    found = [each for each in mine if each in theirs and each not in known]
    return found if len(found) >= 2 and len(found) * 2 >= len(mine) else []


def doubts(component, props, example, said, facts=""):
    """What is wrong with the content of a picture, in words for the model."""
    out, known = [], f"{said} {facts}"
    if found := copied(props, example, said):
        out.append(f"It shows the example of the instructions ({', '.join(found[:4])}), which is about something else. Fill in what is said in this part.")
    if component == "diagram.chart":
        series, told = [each["values"] for each in props["series"]], numbers(known)
        if len(series) == 1 and len(series[0]) > 2 and series[0] == list(range(int(series[0][0]), int(series[0][0]) + len(series[0]))):
            out.append("The chart only counts up by one, which shows nothing. Compare real numbers from the script.")
        elif len(series) == 1 and sum(float(value) in told for value in series[0]) * 2 < len(series[0]):
            out.append("Most numbers of the chart are neither in the script nor in the facts. Use only numbers from there.")
    if component == "diagram.steps":
        items = props["items"]
        if len(items) > 3 and sum(len(item.split()) == 1 for item in items) * 2 > len(items):
            out.append("The list is only loose words. Write two to four points, each a phrase of two to five words that says what happens.")
    return out


# Names that small models mix up, though they must not be mixed: a sign of the topic, what is wrong then, what is right.
MIXED = ((r"\bdelete\b|\bnew\b.*(?:memory|leak|C\+\+|heap)", r"\bmalloc\b|\bfree\(|\bfree of\b|\bcall(?:ing|s)? free\b", "new and delete"), (r"\bmalloc\b", r"\bcall(?:ing|s)? delete\b|\bdelete after\b", "malloc and free"))


def names_of(topic):
    """The names that belong to the topic where others are easily taken for them, or None."""
    return next(((others, instead) for names, others, instead in MIXED if re.search(names, topic, re.I) and not re.search(others, topic, re.I)), None)


def mixed_up(topic, text):
    """The names that should be used instead, if the text has those of something else."""
    found = names_of(topic)
    return found[1] if found and re.search(found[0], text, re.I) else None
