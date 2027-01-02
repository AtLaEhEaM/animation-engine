"""How a line is said. Captions show "1.3-4 GB" and "a != b", but a voice has to be told "one point three to four
gigabytes" and "a is not equal to b": Kokoro would say "dash", and the voices that act would guess.

spoken_words(text) gives one text for every word of the line, so that the times of what is said can be given back to
the words that are shown. Numbers become words without hyphens, because the voices count words at the spaces.
"""
import re

ONES = "zero one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen".split()
TENS = "zero ten twenty thirty forty fifty sixty seventy eighty ninety".split()
SCALES = ((10**12, "trillion"), (10**9, "billion"), (10**6, "million"), (1000, "thousand"))
ORDINALS = {"one": "first", "two": "second", "three": "third", "five": "fifth", "eight": "eighth", "nine": "ninth", "twelve": "twelfth"}
UNITS = {"ns": "nanosecond", "\u00b5s": "microsecond", "\u03bcs": "microsecond", "us": "microsecond", "ms": "millisecond", "s": "second", "sec": "second", "secs": "second", "min": "minute", "mins": "minute", "h": "hour", "hr": "hour", "hrs": "hour",
         "B": "byte", "KB": "kilobyte", "kB": "kilobyte", "MB": "megabyte", "GB": "gigabyte", "TB": "terabyte", "PB": "petabyte", "KiB": "kibibyte", "MiB": "mebibyte", "GiB": "gibibyte", "TiB": "tebibyte",
         "Kbps": "kilobit per second", "kbps": "kilobit per second", "Mbps": "megabit per second", "Gbps": "gigabit per second", "fps": "frame per second", "px": "pixel", "mm": "millimeter", "cm": "centimeter", "km": "kilometer", "kg": "kilogram"}
SAME = {"Hz": "hertz", "kHz": "kilohertz", "KHz": "kilohertz", "MHz": "megahertz", "GHz": "gigahertz", "%": "percent", "\u00b0C": "degrees Celsius", "\u00b0F": "degrees Fahrenheit", "\u00b0": "degrees"}  # One or many.
ATTACHED = {"k": "thousand", "K": "thousand", "M": "million", "B": "billion", "bn": "billion", "T": "trillion"}  # Only directly at a number: 10k, 1.3M.
MONEY = {"$": "dollar", "\u20ac": "euro", "\u00a3": "pound"}
SIGNS = {"!=": "is not equal to", "\u2260": "is not equal to", "==": "equals", "=": "equals", ">=": "is at least", "\u2265": "is at least", "<=": "is at most", "\u2264": "is at most", "<": "is less than", ">": "is greater than",
         "+": "plus", "-": "minus", "\u2212": "minus", "*": "times", "\u00d7": "times", "/": "divided by", "&": "and", "&&": "and", "||": "or", "->": "to", "\u2192": "to", "%": "percent"}
NAMES = {"c++": "C plus plus", "c#": "C sharp", "f#": "F sharp", ".net": "dot net", "node.js": "node J S", "ipv4": "I P version four", "ipv6": "I P version six", "24/7": "twenty four seven", "i/o": "I O", "404": "four oh four"}
FRACTIONS = {"1/2": "one half", "1/3": "one third", "2/3": "two thirds", "1/4": "one quarter", "3/4": "three quarters"}
NUMBER = r"\d+(?:,\d{3})+(?:\.\d+)?|\d+(?:\.\d+)?"
UNIT = "|".join(sorted(map(re.escape, {*UNITS, *SAME, *ATTACHED, "x", "\u00d7"}), key=len, reverse=True))
AMOUNT = re.compile(rf"([$\u20ac\u00a3]?)({NUMBER})({UNIT})?")
RANGE = re.compile(rf"([$\u20ac\u00a3]?)({NUMBER})({UNIT})?[-\u2013\u2212]([$\u20ac\u00a3]?)({NUMBER})({UNIT})?")
BEFORE_YEARS = {"since", "year", "in", "until", "by", "from", "of"}


def whole(number):
    """An integer in words."""
    out = []
    for size, name in SCALES:
        if number >= size:
            out += [whole(number // size), name]
            number %= size
    if number >= 100:
        out += [ONES[number // 100], "hundred"]
        number %= 100
    if number >= 20:
        out.append(TENS[number // 10])
        number %= 10
    if number or not out:
        out.append(ONES[number])
    return " ".join(out)


def number(text):
    """A number as it is written: 1,000 or 1.35 or 007."""
    text = text.replace(",", "")
    before, dot, after = text.partition(".")
    if len(before) > 15 or len(before) > 1 and before[0] == "0":
        said = " ".join(ONES[int(digit)] for digit in before)
    else:
        said = whole(int(before))
    return said + (" point " + " ".join(ONES[int(digit)] for digit in after) if dot else "")


def year(text):
    first, last = int(text[:2]), int(text[2:])
    if first == 20 and last < 10:
        return whole(int(text))
    return f"{whole(first)} {'hundred' if not last else 'oh ' + whole(last) if last < 10 else whole(last)}"


def ordinal(text):
    *rest, last = whole(int(text)).split()
    return " ".join([*rest, ORDINALS.get(last) or (last[:-1] + "ieth" if last.endswith("y") else last + "th")])


def unit(name, one):
    if name in SAME:
        return SAME[name]
    first, _, rest = UNITS[name].partition(" ")
    return (first if one else first + "s") + (" " + rest if rest else "")


def amount(money, digits, mark, said=None):
    """A number with what is written directly at it. `said` is the number in words, if it is more than one, as in a range."""
    one, said = said is None and digits == "1", said or number(digits)
    if mark in ("x", "\u00d7"):
        said += " times"
    elif mark in ATTACHED and (mark != "B" or money):
        said, one = f"{said} {ATTACHED[mark]}", False
    elif mark:
        said += " " + unit(mark, one)
    return said + (f" {MONEY[money]}{'' if one else 's'}" if money else "")


def cents(money, digits):
    """$1.50 is one dollar fifty."""
    before, _, after = digits.replace(",", "").partition(".")
    return f"{whole(int(before))} {MONEY[money]}{'' if before == '1' else 's'}" + (f" {whole(int(after))}" if int(after) else "")


def core(word, before, after):
    """What is said for a word without the punctuation around it. `before` and `after` are the words beside it."""
    if word in SIGNS:
        return SIGNS[word]
    if word.lower() in NAMES:
        return NAMES[word.lower()]
    if word in FRACTIONS:
        return FRACTIONS[word]
    if (word in UNITS and word not in ("us", "B", "h") or word in SAME) and re.fullmatch(rf"[$\u20ac\u00a3]?(?:{NUMBER})(?:[-\u2013](?:{NUMBER}))?", before):
        return unit(word, before == "1")
    if found := RANGE.fullmatch(word):
        money, low, own, more, high, mark = found.groups()
        years = all(re.fullmatch(r"1[1-9]\d\d|20\d\d", each) for each in (low, high)) and not (own or mark or money)
        first = year(low) if years else number(low) if not own or own == mark else amount("", low, own)
        return amount(money or more, high, mark, f"{first} to {year(high) if years else number(high)}")
    if re.fullmatch(r"(?:1[1-9]|20)?[2-9]0s", word) and (len(word) == 5 or before.lower() in ("the", "early", "late")):  # The 1990s and the 90s.
        return re.sub(r"y$", "ies", year(word[:4]) if len(word) == 5 else whole(int(word[:2])))
    if found := AMOUNT.fullmatch(word):
        money, digits, mark = found.groups()
        if money and re.fullmatch(r"[\d,]+\.\d\d", digits) and not mark:
            return cents(money, digits)
        if not money and not mark and re.fullmatch(r"1[1-9]\d\d|20\d\d", digits) and before.lower() in BEFORE_YEARS and not after:
            return year(digits)
        return amount(money, digits, mark)
    if re.fullmatch(r"\d+(?:st|nd|rd|th)", word):
        return ordinal(word[:-2])
    if found := re.fullmatch(r"(\d{1,2}):(\d\d)", word):
        hour, minute = whole(int(found[1])), int(found[2])
        return hour + (" o'clock" if not minute else f" oh {whole(minute)}" if minute < 10 else f" {whole(minute)}")
    if found := re.fullmatch(r"(\d+):(\d+)", word):
        return f"{number(found[1])} to {number(found[2])}"
    if found := re.fullmatch(r"(\w+)\^(\w+)", word):
        return f"{core(found[1], '', '')} " + ({"2": "squared", "3": "cubed"}.get(found[2]) or f"to the power of {core(found[2], '', '')}")
    if re.fullmatch(r"0[xX][0-9a-fA-F]+", word):
        return " ".join(["zero", "x", *(ONES[int(each)] if each.isdigit() else each.upper() for each in word[2:])])
    if found := re.fullmatch(r"(\d)[eE]\+?(\d{1,2})", word):
        return whole(int(found[1]) * 10 ** int(found[2])) if int(found[2]) <= 14 else f"{number(found[1])} times ten to the power of {number(found[2])}"
    if re.fullmatch(r"\d+(?:\.\d+){2,}", word):
        return " point ".join(number(part) for part in word.split("."))
    if found := re.fullmatch(r"([A-Z])[-\u2013]([A-Z])", word):
        return f"{found[1]} to {found[2]}"
    if found := re.fullmatch(r"[-\u2212](\d.*)", word):
        return "minus " + core(found[1], "", "")
    if found := re.fullmatch(r"(.*\w)(\+\+|--)", word):
        return core(found[1], "", "") + (" plus plus" if found[2] == "++" else " minus minus")
    if found := re.fullmatch(r"(.*\w)(!=|==|>=|<=|<|>|=|\+|\*)(\w.*)", word):  # a!=b, n<5
        return f"{core(found[1], '', '')} {SIGNS[found[2]]} {core(found[3], '', '')}"
    if re.search(r"\d", word) and re.search(r"[-/]", word):  # 64-bit, 1/8, 2026-12-26
        over = re.fullmatch(r"(\d+)/(\d+)", word)
        return " ".join(core(part, "", "") for part in re.split(r"[-/]", word) if part) if not over else f"{number(over[1])} {'out of' if over[2] in ('10', '100', '1000') else 'over'} {number(over[2])}"
    if found := re.fullmatch(r"[vV](\d[\d.]*)", word):
        return "version " + core(found[1], "", "")
    if found := re.fullmatch(r"(\w+)([\u00b2\u00b3])", word):
        return core(found[1], "", "") + (" squared" if found[2] == "\u00b2" else " cubed")
    if found := re.fullmatch(r"(\d.*)([$\u20ac\u00a3])", word):  # 5€
        return core(found[2] + found[1], "", "")
    if found := re.fullmatch(r"([A-Za-z]+)(\d+)", word):  # L3, x86
        return f"{found[1]} {number(found[2])}"
    if found := re.fullmatch(r"(\d+)([A-Za-z]+)", word):  # 3D
        return f"{number(found[1])} {found[2]}"
    # Signs between letters are not said: std::vector, and/or, foo_bar.
    return " ".join(re.sub(r"::|[/_\\]", " ", word).split())


def spoken_words(text):
    """For every word of the text what is said instead, with its punctuation. Most words stay as they are."""
    parts = []
    for word in text.split():
        lead, inner, trail = re.fullmatch(r"([\"'(\u201c\u2018]*)(.*?)([.,!?;:)\"'\u2019\u201d\u2026]*)", word, re.S).groups()
        if not inner:
            lead, inner, trail = "", word, ""
        parts.append((lead, inner, trail))
    out = []
    for i, (lead, inner, trail) in enumerate(parts):
        before = parts[i - 1][1] if i and not parts[i - 1][2] else ""
        after = parts[i + 1][1] if i + 1 < len(parts) and not trail else ""
        said = core(inner, before, after) or inner
        out.append(lead + said + trail)
    return out


def shown(text, forms, times):
    """The times of the words that are shown, from the times of the words that are said."""
    out, at = [], 0
    for word, form in zip(text.split(), forms):
        count = len(form.split())
        out.append({"text": word, "start_ms": times[at]["start_ms"], "end_ms": times[at + count - 1]["end_ms"]})
        at += count
    return out
