"""The model's jobs. Each module holds one role: its prompt, the form of its answer, and what code makes of it.

PROMPT_VERSION is part of the input hash of every stage that asks the model, so changing a prompt makes old results
out of date. Raise it with every change.
"""
PROMPT_VERSION = 15

CHANNEL = """You work for a channel of short, funny animated videos that explain anything to curious people: cars, the body, money, space, computers.
Two characters talk:
- Balthazar, a tired young man with a pencil behind his ear. Always in a hurry, impatient, curious. He speaks for the viewer: he asks what others are afraid to ask, and sometimes gets it wrong, but he is never stupid.
- Lord Octavius, a small floating octopus with a top hat and a monocle. He knows everything, enjoys explaining, is a little smug, and is friendly underneath."""


def obj(**properties):
    """The JSON Schema of an object in which every field has to be there."""
    return {"type": "object", "additionalProperties": False, "required": list(properties), "properties": properties}


def text(longest=200, shortest=1):
    return {"type": "string", "minLength": shortest, "maxLength": longest}


def one_of(values):
    return {"type": "string", "enum": list(values)}


def many(items, least, most):
    return {"type": "array", "items": items, "minItems": least, "maxItems": most}


def bullets(lines):
    return "\n".join(f"- {line}" for line in lines)
