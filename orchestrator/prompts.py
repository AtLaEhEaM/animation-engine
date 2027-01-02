"""Everything that the language model is told, for people to read and to change. It is taken from the source of the
functions that ask the model, so it cannot be out of date: nothing here repeats a prompt.

A prompt is a list of pieces: a text, {"slot": what is filled in for each video}, or {"if": condition, "then": pieces,
"else": pieces}. People edit it as text, with <<the topic>> for a slot and <<if ...>> <<otherwise>> <<end>> around what is
sent only sometimes. What a person changed is kept in settings/prompts.json, which an update leaves alone.

A changed prompt is filled in when the model is asked. The values are those that the asking function has at that moment:
only expressions from the program's own source are evaluated, never anything that a person wrote.
"""
import ast, functools, importlib, re
from pathlib import Path

from .agents import PROMPT_VERSION
from .documents import digest, read_json, utc_now, write_json
from .feedback import block

HERE = Path(__file__).parent
LONGEST = 20000  # Letters in a changed prompt.
STEPS = {  # The stage in which each role is asked, in order, and what for.
    "researcher": ("research", "Collects the facts that the video may use."),
    "material researcher": ("research", "Collects the facts of every other kind of video, or invents its people and world."),
    "story editor": ("script", "Invents the accusation, the consequence and the steps."),
    "scriptwriter": ("script", "Turns the story into dialogue."),
    "outline editor": ("script", "Plans the scenes of every other kind of video."),
    "screenwriter": ("script", "Writes what is spoken in every other kind of video."),
    "line editor": ("script", "Writes single lines of every other kind of video anew."),
    "script doctor": ("script", "Writes single lines anew that were not good enough."),
    "script reviewer": ("script_review", "Checks the script against the facts."),
    "script critic": ("script_review", "Checks the script of every other kind of video."),
    "animation director": ("segmentation", "Chooses what each part shows."),
    "infographic designer": ("segmentation", "Says what is on the cards of the infographics."),
    "art director": ("visual_planning", "Chooses colours, places and moving backgrounds."),
    "prop artist": ("visual_planning", "Draws a thing that is not in the kit."),
    "drawing judge": ("visual_planning", "Says what a drawing of the model looks like, without knowing what it should be."),
    "illustrator": ("visual_planning", "Fills in code, diagrams and charts."),
}
WORDS = {  # What stands in the source, in words. Anything else is shown as it is.
    "reading": "documents about the topic",
    "brief['topic']": "the topic",
    "sheet['topic']": "the topic",
    "brief['audience']": "the audience",
    "brief['details']": "there are wishes",
    "bullets(brief['details'])": "your wishes",
    "names": "the topic has names that are easily mixed up",
    "names[1]": "the right names",
    "as_text(sheet)": "the facts",
    "as_idea(idea)": "the story",
    "as_script(document)": "the script",
    "as_script(script)": "the script",
    "clocked": "something piles up over time",
    "climbs(idea)": "something piles up over time",
    "programming(brief['topic'])": "it is about programming",
    "previous": "it is another draft",
    "idea.get('must_say')": "the story names words that must be heard",
    "', '.join(idea['must_say'])": "those words",
    "idea.get('answer', '')": "the answer",
    "idea['answer']": "the answer",
    "idea['mistake']": "the mistake",
    "idea['truth']": "the truth",
    "idea['fix']": "the way out",
    "idea and idea.get('answer')": "the story has an answer",
    "idea and any(('thing' in step for step in idea['steps']))": "the story names real things",
    "', '.join((step['thing'] for step in idea['steps'] if 'thing' in step))": "those things",
    "bullets((' '.join(said) for said in wrong.values()))": "the lines, and what is wrong with each",
    "len(parts)": "how many",
    "len(places)": "how many infographics",
    "as_letters(parts)": "the drawing, as letters",
    "', '.join(choices)": "the things to choose from",
    "listing": "the parts, with what is said in each",
    "len(kinds) == 1": "only scenes can be drawn",
    "chr(10).join((f'    - {name}: {USES[name]}' for name in kinds))": "the kinds of pictures, with what each is for",
    "script['title']": "the title",
    "script['central_idea']": "the main idea",
    "sheet['central_idea']": "the main idea",
    "', '.join(names)": "some colour schemes",
    "chr(10).join((f\"- {name}: {PLACES[name]['about']}\" for name in rooms))": "the places",
    "chr(10).join((f'- {name}: {PATTERNS[name]}' for name in patterns))": "the moving backgrounds",
    "parts": "what each part shows",
    "looks": "the thing",
    "looks.split(',')[0]": "the thing in short",
    "picture": "what is said meanwhile",
    "said": "what is said meanwhile",
    "chunk['visual_concept']": "what this part shows",
    "sheet": "there are facts",
    "' '.join(sheet['examples'])": "the examples",
    "described(component)": "the kind of picture, with everything that it can show and do",
    "form": "your description of the kind of video",
    "task": "the kind of video",
    "true": "it has to be true",
    "both": "both characters are in it",
    "him": "Balthazar is in it",
    "who": "who is in it",
    "count": "how many scenes",
    "opening": "how this kind begins",
    "middle": "what is in the middle of this kind",
    "ending": "how this kind ends",
    "long": "how long it is",
    "allowed.spoken": "how long it is",
    "size(length_of(brief)).spoken": "how long it is",
    "fewest": "at least how many",
    "most": "at most how many",
    "words": "how many words a scene has",
    "first": "the first scene",
    "last": "the last scene",
    "lines": "something was written before",
    "so_far": "something was said before",
    "as_script({'lines': lines[-8:]})": "the lines before",
    "swears(brief)": "swearing is welcome",
    "as_outline(outline)": "the scenes",
    "outline['answer']": "what it has to say",
    "listed": "what is judged",
    "pictures": "you have pictures of your own for it",
    "', '.join(pictures)": "your pictures",
    "running": "the picture is already on the screen",
    "json.dumps(running['props'], ensure_ascii=False)": "what it shows",
    "chr(10).join((json.dumps({'action': b['action'], **({'params': b['params']} if b.get('params') else {})}, ensure_ascii=False) for b in running['beats'])) or 'nothing'": "what has happened to it",
}


def said(node):
    source = ast.unparse(node)
    return WORDS.get(source, source)


class Reader:
    """Reads the prompts in one function of a module."""

    def __init__(self, function, module):
        self.assigned, self.known = {}, dict(vars(module))
        arguments = function.args
        self.local = {a.arg for a in (*arguments.posonlyargs, *arguments.args, *arguments.kwonlyargs)}
        for node in ast.walk(function):
            if isinstance(node, ast.Name) and isinstance(node.ctx, ast.Store):
                self.local.add(node.id)
            if isinstance(node, ast.Assign):
                for target in node.targets:
                    pairs = zip(target.elts, node.value.elts) if isinstance(target, ast.Tuple) and isinstance(node.value, ast.Tuple) else [(target, node.value)]
                    self.assigned.update({name.id: value for name, value in pairs if isinstance(name, ast.Name) and name.id not in self.assigned})
        for name, value in self.assigned.items():  # Small helpers, such as one that shows an example.
            if isinstance(value, ast.Lambda):
                self.known[name] = eval(compile(ast.Expression(value), "prompt", "eval"), self.known)
                self.local.discard(name)

    def constant(self, node):
        """The text of an expression that is the same for every video, or None."""
        inside = [n for n in ast.walk(node) if isinstance(n, ast.Name)]
        own = {n.id for n in inside if isinstance(n.ctx, ast.Store)}
        if any(n.id in self.local - own for n in inside):
            return None
        try:
            return str(eval(compile(ast.Expression(node), "prompt", "eval"), self.known))
        except Exception:
            return None

    def pieces(self, node):
        if isinstance(node, ast.JoinedStr):
            return joined(piece for value in node.values for piece in self.pieces(value))
        if isinstance(node, ast.FormattedValue):
            return self.pieces(node.value)
        if isinstance(node, ast.IfExp):
            then, other = self.pieces(node.body), self.pieces(node.orelse)
            return [{"if": "there are documents" if ast.unparse(node.test) == "reading" else said(node.test), "source": ast.unparse(node.test), "then": then, "else": other}] if then or other else []
        if isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and node.func.id == "block":
            return []  # What was wrong with the last answer: see `after_mistakes`.
        if isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute) and node.func.attr == "strip" and isinstance(node.func.value, ast.JoinedStr):
            return self.pieces(node.func.value)
        text = self.constant(node)
        if text is not None:
            return [text] if text else []
        if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Add):
            return joined([*self.pieces(node.left), *self.pieces(node.right)])
        if isinstance(node, ast.Name) and isinstance(self.assigned.get(node.id), (ast.JoinedStr, ast.Constant, ast.IfExp, ast.BinOp)):
            return self.pieces(self.assigned[node.id])
        return [{"slot": said(node), "source": ast.unparse(node)}]


def joined(pieces):
    out = []
    for piece in pieces:
        if isinstance(piece, str) and out and isinstance(out[-1], str):
            out[-1] += piece
        elif piece:
            out.append(piece)
    return out


@functools.cache
def questions():
    """Every place in the program that asks the model, in the order of the steps."""
    found = []
    for path in sorted(HERE.rglob("*.py")):
        parts = path.relative_to(HERE).with_suffix("").parts
        if parts[0] == "tests" or "ask(" not in (source := path.read_text("utf-8")):
            continue
        functions = [node for node in ast.walk(ast.parse(source)) if isinstance(node, ast.FunctionDef)]
        for function in functions:
            for call in ast.walk(function):
                if not (isinstance(call, ast.Call) and getattr(call.func, "id", getattr(call.func, "attr", "")) == "ask" and len(call.args) >= 3 and isinstance(call.args[0], ast.Constant) and isinstance(call.args[0].value, str)):
                    continue
                reader = Reader(function, importlib.import_module(".".join((__package__, *parts))))
                more = {keyword.arg: keyword.value for keyword in call.keywords}
                system, think = call.args[3] if len(call.args) > 3 else more.get("system"), more.get("think")
                role = call.args[0].value
                stage, about = STEPS.get(role, (None, ""))
                found.append({"role": role, "stage": stage, "about": about, "source": f"{'/'.join((HERE.name, *parts))}.py", "thinks": think is not None and not (isinstance(think, ast.Constant) and not think.value),
                              "system": reader.pieces(system) if system is not None else [], "prompt": reader.pieces(call.args[1])})
    order = list(STEPS)
    return sorted(found, key=lambda each: order.index(each["role"]) if each["role"] in STEPS else len(order))


def after_mistakes():
    """What is added to a prompt when the last answer could not be used."""
    text = block(["\0"], "\1").strip()
    before, rest = text.split("\0")
    middle, after = rest.split("\1")
    return [before, {"slot": "each mistake, with its place"}, middle, {"slot": "the last answer"}, after]


# ---- As text ----

def as_text(pieces):
    out = ""
    for piece in pieces:
        if isinstance(piece, str):
            out += piece
        elif "slot" in piece:
            out += f"<<{piece['slot']}>>"
        elif piece["then"]:
            out += f"<<if {piece['if']}>>{as_text(piece['then'])}" + (f"<<otherwise>>{as_text(piece['else'])}" if piece["else"] else "") + "<<end>>"
        else:
            out += f"<<unless {piece['if']}>>{as_text(piece['else'])}<<end>>"
    return out


def names_in(pieces):
    """The slots and the conditions of a prompt: {name: source} of each."""
    slots, conditions = {}, {}
    for piece in pieces:
        if isinstance(piece, dict) and "slot" in piece:
            slots[piece["slot"]] = piece["source"]
        elif isinstance(piece, dict):
            conditions[piece["if"]] = piece["source"]
            for side in (piece["then"], piece["else"]):
                more = names_in(side)
                slots.update(more[0]), conditions.update(more[1])
    return slots, conditions


def parse(text, builtin):
    """The pieces of a text that a person wrote. ValueError says what is wrong with it. Only what the built-in prompt fills in is there."""
    slots, conditions = names_in(builtin)
    top = []
    here, open_ones = top, []
    for i, part in enumerate(re.split(r"<<\s*(.*?)\s*>>", text, flags=re.S)):
        if i % 2 == 0:
            if "<<" in part or ">>" in part:
                raise ValueError("There is a << or >> without its other half.")
            here += [part] if part else []
        elif part in slots:
            here.append({"slot": part, "source": slots[part]})
        elif part.startswith(("if ", "unless ")):
            word, name = part.split(" ", 1)
            if name.strip() not in conditions:
                raise ValueError(f"<<{part}>> is not known here. " + (f"There is: {', '.join(f'<<if {each}>>' for each in conditions)}." if conditions else "This prompt has no conditions."))
            piece = {"if": name.strip(), "source": conditions[name.strip()], "then": [], "else": []}
            here.append(piece)
            open_ones.append((here, piece))
            here = piece["then" if word == "if" else "else"]
        elif part == "otherwise":
            if not open_ones or here is not open_ones[-1][1]["then"]:
                raise ValueError("<<otherwise>> belongs between <<if ...>> and <<end>>.")
            here = open_ones[-1][1]["else"]
        elif part == "end":
            if not open_ones:
                raise ValueError("There is an <<end>> without an <<if ...>>.")
            here = open_ones.pop()[0]
        else:
            raise ValueError(f"<<{part}>> is not known here. " + (f"There is: {', '.join(f'<<{each}>>' for each in slots)}." if slots else "Nothing is filled in here."))
    if open_ones:
        raise ValueError(f"<<if {open_ones[-1][1]['if']}>> has no <<end>>.")
    return top


# ---- What a person changed ----

def file_of(config):
    return config.home / "settings/prompts.json"


def changes(config):
    """{role: {"system", "prompt", "builtin", "changed_at"}}, where `builtin` is the digest of what was there to change."""
    try:
        return read_json(file_of(config))["prompts"]
    except (OSError, ValueError, KeyError):
        return {}


def builtin(role):
    found = next((each for each in questions() if each["role"] == role), None)
    if not found:
        raise ValueError(f"There is no prompt for \"{role}\".")
    return found


def print_of(own):
    return digest(as_text(own["system"]), as_text(own["prompt"]))


def change(config, role, system, prompt):
    """Keeps a changed prompt. The next question to the model already uses it."""
    own = builtin(role)
    system, prompt = (text.replace("\r\n", "\n") for text in (system, prompt))
    if not prompt.strip():
        raise ValueError("The instructions are empty.")
    if max(len(system), len(prompt)) > LONGEST:
        raise ValueError(f"That is too long: at most {LONGEST:,} letters.")
    for name, text in (("system", system), ("prompt", prompt)):
        try:
            parse(text, own[name])
        except ValueError as error:
            raise ValueError(f"{'System prompt' if name == 'system' else 'Instructions'}: {error}") from None
    if (system, prompt) == (as_text(own["system"]), as_text(own["prompt"])):
        return reset(config, role)
    write(config, {**changes(config), role: {"system": system, "prompt": prompt, "builtin": print_of(own), "changed_at": utc_now()}})


def reset(config, role):
    builtin(role)
    write(config, {name: each for name, each in changes(config).items() if name != role})


def write(config, kept):
    file_of(config).parent.mkdir(parents=True, exist_ok=True)
    write_json(file_of(config), {"schema_version": "1.0", "prompts": kept})


def fill(pieces, values):
    out = ""
    for piece in pieces:
        if isinstance(piece, str):
            out += piece
        elif "slot" in piece:
            out += str(eval(piece["source"], values))
        else:
            out += fill(piece["then" if eval(piece["source"], values) else "else"], values)
    return out


def told(config, role, system, prompt, frame):
    """What the model is told instead, as (system, prompt, problem). `frame` is that of the function that asks. The end of the
    prompt that speaks of mistakes stays. If a change cannot be used, everything stays as it is, and `problem` says why."""
    mine = changes(config).get(role)
    if not mine:
        return system, prompt, None
    try:
        own, values = builtin(role), {**frame.f_globals, **frame.f_locals}
        before = fill(own["prompt"], values)
        if not prompt.startswith(before):
            raise ValueError("The built-in prompt could not be recognised.")
        return fill(parse(mine["system"], own["system"]), values).strip(), fill(parse(mine["prompt"], own["prompt"]), values) + prompt[len(before):], None
    except Exception as error:
        return system, prompt, str(error) or type(error).__name__


def catalog(store, config):
    """All prompts as they are used now, each with the newest text that was really sent."""
    out, changed = [], changes(config)
    for own in questions():
        each, mine = dict(own), changed.get(own["role"])
        each["builtin"] = {name: as_text(own[name]) for name in ("system", "prompt")}
        each["text"], each["edited"] = each["builtin"], None
        each["slots"] = list(names_in(own["prompt"])[0])
        out.append(each)
        if mine:
            each["text"], each["edited"] = {name: mine[name] for name in ("system", "prompt")}, {"at": mine["changed_at"], "outdated": mine["builtin"] != print_of(own), "problem": None, "left_out": []}
            try:
                each.update({name: parse(mine[name], own[name]) for name in ("system", "prompt")})
                each["edited"]["left_out"] = [slot for slot in each["slots"] if slot not in names_in(each["prompt"])[0]]
            except ValueError as error:
                each["edited"]["problem"] = str(error)
    for each in out:
        sent = store.rows("SELECT events.time, events.job, jobs.title, json_extract(events.data, '$.prompt') AS prompt FROM events LEFT JOIN jobs ON jobs.id = events.job WHERE events.component = 'model' AND events.message LIKE ? ORDER BY events.number DESC LIMIT 1", f"The {each['role']} answered in %")
        each["last"] = sent[0] if sent else None
    return {"version": PROMPT_VERSION, "prompts": out, "after_mistakes": after_mistakes()}
