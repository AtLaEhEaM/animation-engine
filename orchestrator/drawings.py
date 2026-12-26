"""The drawings that the model made, and how they get into the library (SPEC.md section 11).

A video that needs a thing nobody drew yet shows its name instead and notes it here. When no video waits, the model
draws it and looks at it once more. What it recognises goes into the library, and what it does not waits for a person,
who can also take out any drawing. What was taken out stays out. From then
on every new video finds it like the ready ones in pictures/props.py. A video keeps a copy of what it shows, so old
videos never change.

A drawing is `wanted`, then `waiting` or `failed`, then `approved` or `rejected`.
"""
import json, re, time

from .agents import artist
from .documents import utc_now
from .errors import Missing, Refused
from .pictures import props as kit
from .pictures.shapes import around, draw
from .providers import ProviderError, WrongAnswer

LATER = 600  # Seconds until the model is asked again after it could not be reached.
ARTICLES = re.compile(r"^(?:an?|the)\s+", re.I)


def named(what):
    """The name of a drawing: what was asked for, in small letters and without its article."""
    return ARTICLES.sub("", " ".join(re.findall(r"[\w'-]+", what.lower())))[:40].strip()


def svg(parts):
    """The drawing as a picture for the browser, from the same shapes as the engine's."""
    left, top, right, bottom = around(parts)
    k = 400 / max(right - left, bottom - top, 1)
    number = lambda value: f"{float(value):g}"
    out = []
    for part in parts:
        for shape in draw(part, k, (left, top), 6.0):
            x, y = shape["transform"]["position"]
            fill = "none" if shape["fill"] == "#00000000" else shape["fill"]
            line = f' stroke="{shape["stroke"]}" stroke-width="{number(shape["stroke_width"])}"' if "stroke" in shape else ""
            out.append(f'<path d="{shape["path"]}" transform="translate({number(x)} {number(y)}) rotate({number(shape["transform"].get("rotation", 0))})" fill="{fill}"{line}/>')
    width, height = round((right - left) * k) + 40, round((bottom - top) * k) + 40
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="-20 -20 {width} {height}" stroke-linejoin="round" stroke-linecap="round">{"".join(out)}</svg>'


class Drawings:
    def __init__(self, store):
        self.store = store

    # ---- What there is ----

    def all(self):
        """Every drawing without its parts, the newest first."""
        rows = self.store.rows("SELECT number AS id, name, called, said, state, job, tries, verdict, comment, created_at, decided_at, decided_by, parts IS NOT NULL AS drawn FROM drawings ORDER BY number DESC")
        titles = {row["id"]: row["title"] for row in self.store.rows("SELECT id, title FROM jobs")}
        return [{**row, "drawn": bool(row["drawn"]), "called": json.loads(row["called"]), "video": titles.get(row["job"])} for row in rows]

    def one(self, id):
        found = self.store.rows("SELECT * FROM drawings WHERE number = ?", id)
        if not found:
            raise Missing(f"There is no drawing {id}.")
        return {**found[0], "called": json.loads(found[0]["called"]), "parts": json.loads(found[0]["parts"]) if found[0]["parts"] else None}

    def picture(self, id):
        parts = self.one(id)["parts"]
        if not parts:
            raise Missing("This is not drawn yet.")
        return svg(parts)

    def words(self):
        """The parts of every approved drawing, by the words for it. For props.find()."""
        out = {}
        for row in self.store.rows("SELECT name, called, parts FROM drawings WHERE state = 'approved' ORDER BY number"):
            for said in (row["name"], *json.loads(row["called"])):
                out.setdefault(tuple(kit.plain(said)), json.loads(row["parts"]))
        return out

    def _taken(self, said, but=None):
        """What has this name already: a ready drawing, or one of these. Words without a letter or digit name nothing."""
        words = tuple(kit.plain(said))
        if words in kit.NAMES:
            return kit.NAMES[words].replace("_", " ")
        for row in self.store.rows("SELECT number, name, called FROM drawings"):
            if row["number"] != but and any(tuple(kit.plain(each)) == words for each in (row["name"], *json.loads(row["called"]))):
                return row["name"]
        return None

    # ---- What videos need ----

    def want(self, what, said, job=None, parts=None):
        """Notes that a video had no drawing of this. With `parts`, the model drew it for that video. What was asked for before is left as it is."""
        name = named(what)
        if not kit.plain(name):
            return
        with self.store.lock:
            if not self._taken(name):
                self.store.run("INSERT INTO drawings (name, called, said, parts, state, job, tries, created_at) VALUES (?,'[]',?,?,?,?,?,?)", name, said[:400], json.dumps(parts) if parts else None, "waiting" if parts else "wanted", job, 1 if parts else 0, utc_now())

    # ---- Decisions ----

    def approve(self, id, name=None, called=(), by="person", comment=None):
        """Puts a drawing into the library, under this name and these other words."""
        with self.store.lock:
            row = self.one(id)
            if row["state"] not in ("waiting", "rejected") or not row["parts"]:
                raise Refused("Only a finished drawing that waits can be approved.")
            name = named(name or row["name"])
            called = list(dict.fromkeys(filter(None, map(named, called))))
            for said in (name, *called):
                if not kit.plain(said):
                    raise Refused("The drawing needs a name with letters.")
                if taken := self._taken(said, row["number"]):
                    raise Refused(f"\"{said}\" is a name of the drawing \"{taken}\" already. Choose another one.")
            self.store.run("UPDATE drawings SET name = ?, called = ?, state = 'approved', comment = ?, decided_at = ?, decided_by = ? WHERE number = ?", name, json.dumps([each for each in called if each != name]), comment, utc_now(), by, id)
            self.store.event(f"The drawing \"{name}\" is in the library now." + (" The model approved it." if by == "model" else ""), component="assets")
            return self.one(id)

    def reject(self, id, comment=None):
        """Takes a drawing out of the review or out of the library. The model does not draw this thing by itself again."""
        row = self.one(id)
        self.store.run("UPDATE drawings SET state = 'rejected', comment = ?, decided_at = ?, decided_by = 'person' WHERE number = ?", comment, utc_now(), id)
        self.store.event(f"The drawing \"{row['name']}\" was rejected." + (f" {comment}" if comment else ""), component="assets")

    def again(self, id, comment=None):
        """Has the model draw it anew, with what a person would like to be different."""
        row = self.one(id)
        if row["state"] == "approved":
            raise Refused("This drawing is in the library. Take it out first.")
        self.store.run("UPDATE drawings SET state = 'wanted', parts = NULL, verdict = NULL, comment = ?, decided_at = NULL, decided_by = NULL WHERE number = ?", comment, id)


class Homework:
    """What the model does for the library while no video waits: one drawing or one review at a time."""

    def __init__(self, store):
        self.store, self.drawings, self.rests, self.told = store, Drawings(store), 0.0, None

    def next(self, settings):
        """The next thing to do, or None. Reviews come first, because they are quick."""
        look = "SELECT number FROM drawings WHERE state = ? AND verdict IS NULL ORDER BY number LIMIT 1"
        for state, wanted, action in (("waiting", settings.get("auto_review", True), self.review), ("wanted", settings.get("draw_missing", True), self.draw)):
            if wanted and (found := self.store.rows(look, state)):
                return action, self.drawings.one(found[0]["number"])
        return None

    def step(self, llm, settings, check):
        """Does one thing and returns whether there was one. `check` is called often and raises to give up; then nothing is lost."""
        if not llm.alone or time.monotonic() < self.rests:
            return False
        found = self.next(settings)
        if not found:
            return False
        action, row = found
        asked = row["tries"] * 10

        def ask(role, prompt, schema, system="", think=False):
            nonlocal asked
            asked += 1
            try:
                return llm.generate_json(role, prompt, schema, system, check, asked, think, check)
            except ProviderError as error:
                error.permanent = not isinstance(error, WrongAnswer)  # A model that is away says nothing about the drawing.
                raise

        try:
            action(row, ask)
            self.told = None
        except ProviderError as error:
            self.rests = time.monotonic() + LATER
            if self.told != str(error):  # Once, and not every ten minutes of a night.
                self.told = str(error)
                self.store.event(f"The model could not work on the drawing \"{row['name']}\": {error} It tries again later.", severity="warning", component="assets")
        return True

    # What a person decided in the meantime stays: each change asks for the state that the work began with.

    def draw(self, row, ask):
        wish = f" A person said about an earlier drawing: {row['comment']}" if row["comment"] else ""
        parts = artist.draw(ask, row["name"], row["said"] + wish)
        self.store.run("UPDATE drawings SET state = ?, parts = ?, tries = tries + 1 WHERE number = ? AND state = 'wanted'", "waiting" if parts else "failed", json.dumps(parts) if parts else None, row["number"])
        self.store.event(f"Drew \"{row['name']}\" for the library. It waits for a review." if parts else f"No good drawing of \"{row['name']}\" came out.", component="assets")

    def review(self, row, ask):
        try:
            fine, verdict = artist.recognised(ask, row["name"], row["parts"])
        except WrongAnswer:
            fine, verdict = False, "The model gave no clear answer about it."
        if not self.store.run("UPDATE drawings SET verdict = ? WHERE number = ? AND state = 'waiting' AND tries = ?", verdict, row["number"], row["tries"]):
            return
        if fine:
            try:
                self.drawings.approve(row["number"], by="model", comment=verdict)
            except Refused:  # A person decided a moment ago, or gave the name to another drawing. It is theirs to decide.
                pass
