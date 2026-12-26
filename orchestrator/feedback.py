"""How the language model is told what failed. Every retry of every role uses this form.

A fault is one line of text that says where the mistake is, what is wrong, what the model wrote there, what was
measured, what is allowed, and what to do. It is ordinary text, so it can be stored in notes, logged and shown to a
person as it is. `block` puts faults into a prompt, with the answer that they are about.
"""
import json

SHOWN = 160     # Letters of a value that are quoted.
ANSWER = 3500   # Letters of the last answer that fit into the next prompt beside everything else.
MOST = 6        # Faults at a time. Small models lose the thread with more.


def quoted(value, most=SHOWN):
    text = value if isinstance(value, str) else json.dumps(value, ensure_ascii=False)
    return text if len(text) <= most else text[:most].rstrip() + " ..."


def fault(problem, *, chunk=None, shot=None, line=None, says=None, beat=None, action=None, field=None, at_ms=None, wrote=None, measured=None, allowed=None, fix=None):
    """One mistake. Give whatever is known.

    chunk, shot, line   IDs, such as chunk_03 and line_07. `says` is the text of that line.
    beat, action        The number of the beat, counted from 1, and its action.
    field               The path in the answer, such as props.nodes[2].label.
    at_ms               When it shows in the video.
    wrote               The value that is wrong, as the model wrote it.
    measured, allowed   What was found, and what it has to be: "38 px from the edge", "at least 60 px".
    fix                 What to do, as an instruction."""
    where = [chunk, shot, line and (f'{line} ("{quoted(says, 70)}")' if says else line), beat and (f"beat {beat} ({action})" if action else f"beat {beat}"), field, at_ms is not None and f"{at_ms / 1000:.1f} s into the video"]
    sentence = lambda text: text if text.endswith((".", "!", "?")) else text + "."
    out = [sentence((", ".join(str(part) for part in where if part) + ": " if any(where) else "") + " ".join(str(problem).split()))]
    out += [sentence(f"{name}: {quoted(value)}") for name, value in (("You wrote", wrote), ("Measured", measured), ("Allowed", allowed)) if value is not None]
    if fix:
        out.append(sentence(f"Do this: {fix}"))
    return " ".join(out)


def block(faults, answer=None):
    """The end of the next prompt."""
    faults = list(dict.fromkeys(map(str, faults)))
    more = len(faults) - MOST
    text = "\n\nYour last answer could not be used. This is exactly what failed, and where:\n" + "\n".join(f"{i}. {each}" for i, each in enumerate(faults[:MOST], 1))
    if more > 0:
        text += f"\nThere are {more} more mistakes of this kind."
    if answer is not None:
        shown = answer if isinstance(answer, str) else json.dumps(answer, ensure_ascii=False)
        if len(shown) <= ANSWER:
            text += f"\n\nYour last answer was:\n{shown}"
    return text + "\n\nCorrect every one of these places, keep what was right, and give the whole answer again."


def path_of(parts):
    """props.nodes[2].label"""
    out = ""
    for part in parts:
        out += f"[{part}]" if isinstance(part, int) else f".{part}" if out else str(part)
    return out


def of_schema(answer, schema):
    """What is wrong with the form of an answer. Of several allowed forms, the one that was meant is explained."""
    from jsonschema import Draft7Validator
    from .documents import _schemas

    def meant(error):
        if not error.context:
            return [error]
        branches = {}
        for each in error.context:
            branches.setdefault(each.schema_path[0], []).append(each)
        # A form whose fixed value, such as the name of the action, was not written is not the one that was meant.
        best = min(branches.values(), key=lambda errors: (any(e.validator == "const" for e in errors), len(errors)))
        if any(e.validator == "const" for e in best):
            wanted = [e.validator_value for errors in branches.values() for e in errors if e.validator == "const"]
            best = [e for e in best if e.validator == "const"][:1]
            best[0].choices = list(dict.fromkeys(wanted))
            return best
        return [deeper for each in best for deeper in meant(each)]

    def told(error):
        kind, value, given = error.validator, error.validator_value, error.instance
        field = path_of(error.absolute_path) or "the whole answer"
        if kind == "required":
            missing = [name for name in value if name not in given]
            return fault(f"{', '.join(missing)} is missing", field=field, fix=f"add {', '.join(missing)}")
        if kind == "additionalProperties":
            extra = [name for name in given if name not in error.schema.get("properties", {})]
            return fault(f"{', '.join(extra)} does not belong here", field=field, allowed=", ".join(error.schema.get("properties", {})) or "nothing", fix="leave it out")
        if kind in ("enum", "const"):
            return fault("this value does not exist", field=field, wrote=given, allowed=", ".join(map(str, getattr(error, "choices", value if kind == "enum" else [value]))))
        if kind in ("maxLength", "minLength"):
            return fault("the text is too long" if kind == "maxLength" else "the text is too short", field=field, wrote=given, measured=f"{len(given)} letters", allowed=f"at {'most' if kind == 'maxLength' else 'least'} {value} letters")
        if kind in ("maxItems", "minItems"):
            return fault("there are too many items" if kind == "maxItems" else "there are too few items", field=field, measured=f"{len(given)} items", allowed=f"at {'most' if kind == 'maxItems' else 'least'} {value} items")
        if kind in ("maximum", "minimum"):
            return fault("the number is too large" if kind == "maximum" else "the number is too small", field=field, wrote=given, allowed=f"at {'most' if kind == 'maximum' else 'least'} {value}")
        if kind == "type":
            return fault("this has the wrong type", field=field, wrote=given, allowed=value)
        return fault(error.message, field=field)

    found = sorted(Draft7Validator(schema, registry=_schemas()[1]).iter_errors(answer), key=lambda e: [str(p) for p in e.absolute_path])
    return list(dict.fromkeys(told(each) for error in found for each in meant(error)))


def of_engine(error, **where):
    """A diagnostic of the engine (common.schema.json). `where` is what the caller knows about the place, as for `fault`."""
    allowed = error.get("allowed_values")
    if error.get("time_ms") is not None:
        where.setdefault("at_ms", error["time_ms"])
    return fault(error["message"], allowed=", ".join(map(str, allowed[:20])) if allowed else None, fix=error.get("suggestion"), **where)
