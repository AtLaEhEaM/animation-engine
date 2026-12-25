"""Mends mistakes that small models make again and again, however clearly they are told. Only what has one sensible
meaning is changed; everything else goes to the engine, whose words go back to the model."""
import copy, re


def mend(visual, running=None):
    """The picture without its usual mistakes. `running` is the picture that it goes on with."""
    visual = copy.deepcopy(visual)
    work = {"diagram.chart": chart, "diagram.table": table, "diagram.math": formula, "memory.stack_heap": stack_heap, "diagram.steps": steps, "diagram.flowchart": net, "diagram.graph": net}.get(visual["component"])
    visual["beats"] = [beat for i, beat in enumerate(visual["beats"]) if not i or (beat["action"], beat.get("params")) != (visual["beats"][i - 1]["action"], visual["beats"][i - 1].get("params"))]
    if work and (not running or work is stack_heap):
        work(visual, running)
    return visual


def chart(visual, _):
    """Names under the points that do not fit the number of points are left out. A chart is always drawn, not just there."""
    props = visual["props"]
    axes, most = props.get("axes", {}), max(len(series["values"]) for series in props["series"])
    if len([name for name in axes.get("categories", []) if str(name).strip()]) != most:
        axes.pop("categories", None)
    values = props["series"][0]["values"]
    if props["kind"] in ("race", "pie", "icons"):  # What these cannot show becomes ordinary bars.
        if len(props["series"]) > 1 or not 2 <= most <= 8 or min(values) < 0 or max(values) <= 0 or "categories" not in axes:
            props["kind"] = "bar"
    if props["kind"] == "bar" and most > 12:
        props["kind"] = "line"
    if most == 1 and props["kind"] == "line":  # A line needs two points.
        props["kind"] = "bar"
    if not any(beat["action"] == "draw" for beat in visual["beats"]):
        visual["beats"].insert(0, {"at": visual["beats"][0]["at"], "action": "draw"} if "at" in visual["beats"][0] else {"action": "draw"})


def table(visual, _):
    """Every row gets as many cells as there are columns. Rows that were counted with the header are counted without it."""
    props = visual["props"]
    count = len(props["columns"])
    props["rows"] = [(row + [""] * count)[:count] for row in props["rows"]]
    named = [beat["params"] for beat in visual["beats"] if "row" in beat.get("params", {})]
    if any(params["row"] > len(props["rows"]) for params in named) and all(2 <= params["row"] <= len(props["rows"]) + 1 for params in named):
        for params in named:
            params["row"] -= 1


def formula(visual, _):
    """Environments such as aligned are not needed for one formula: its lines go one after another."""
    latex = re.sub(r"\\(begin|end)\{[a-z]+\*?\}", "", visual["props"]["latex"]).replace("&", " ").replace("$", "")
    lines = [" ".join(line.split()) for line in latex.split("\\\\")]
    lines = [line for line in lines if line][:3]
    while len(lines) > 1 and len(re.sub(r"\\[a-z]+|[{}_^ ]", "", "".join(lines))) > 40:  # All in one row, they would be too small to read.
        lines.pop()
    visual["props"]["latex"] = re.sub(r",(?=\s*=)", "", ", ".join(lines)) or visual["props"]["latex"]


def steps(visual, _):
    """Models go on counting after the last step, and bring the points in out of order. More than five are too many to read."""
    visual["props"]["items"] = visual["props"]["items"][:5]
    visual["beats"] = [beat for beat in visual["beats"] if beat.get("params", {}).get("step", 1) <= len(visual["props"]["items"])] or visual["beats"][:1]
    for action in ("reveal_step", "complete_step"):
        named = [beat["params"] for beat in visual["beats"] if beat["action"] == action]
        for params, step in zip(named, sorted(min(params["step"], len(visual["props"]["items"])) for params in named)):
            params["step"] = step


def net(visual, _):
    """Edges are arrows already, so a label that is only an arrow says nothing."""
    for edge in visual["props"].get("edges", []):
        if "label" in edge:
            edge["label"] = re.sub(r"\s*(?:[-=]+>|<[-=]+|[\u2190-\u21ff])\s*", " ", edge["label"]).strip()
            if not edge["label"]:
                del edge["label"]


def stack_heap(visual, running):
    """IDs are used once. What an action brings in is not there before, and a second thing of the same name, as in
    recursion, gets a name of its own, which the actions after it mean from then on."""
    props, brings = visual["props"], {"push_frame", "add_variable", "allocate"}
    taken, now = set(), {}

    def new(id):
        name, number = id, 1
        while name in taken:
            number += 1
            name = f"{id}_{number}"
        taken.add(name)
        now[id] = name
        return name

    if running:
        frames, blocks = running["props"].get("stack_frames", []), running["props"].get("blocks", [])
        for each in [*frames, *(v for f in frames for v in f.get("variables", [])), *blocks, *(b["params"] for b in running["beats"] if b["action"] in brings)]:
            taken.add(each["id"])
            now[re.sub(r"_\d+$", "", each["id"])] = now[each["id"]] = each["id"]
    else:
        later = {(beat["action"], beat["params"].get("frame"), beat["params"]["id"]) for beat in visual["beats"] if beat["action"] in brings}
        props["stack_frames"] = [frame for frame in props.get("stack_frames", []) if ("push_frame", None, frame["id"]) not in later]
        for frame in props["stack_frames"]:
            frame["variables"] = [v for v in frame.get("variables", []) if ("add_variable", frame["id"], v["id"]) not in later]
        props["blocks"] = [block for block in props.get("blocks", []) if ("allocate", None, block["id"]) not in later]
        for block in props["blocks"]:
            block["id"] = new(block["id"])
        pointers = []
        for frame in props["stack_frames"]:
            frame.setdefault("label", frame["id"])
            frame["id"] = new(frame["id"])
            for variable in frame["variables"]:
                variable.setdefault("label", variable["id"])
                variable["id"] = new(variable["id"])
                pointers.append(variable)
        for variable in pointers:
            if "points_to" in variable:
                variable["points_to"] = now.get(variable["points_to"], variable["points_to"])
                if variable["points_to"] not in taken:
                    del variable["points_to"]
    for beat in visual["beats"]:
        params = beat.get("params", {})
        for key in ("frame", "pointer", "from", "to") if beat["action"] in brings else ("id", "frame", "pointer", "from", "to"):
            if key in params:
                params[key] = now.get(params[key], params[key])
        if beat["action"] in brings:
            params.setdefault("label", params["id"])
            params["id"] = new(params["id"])
