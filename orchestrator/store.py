"""The database: which jobs there are and how far they are (SPEC.md section 13.5). What the jobs made is in their folders."""
import json, sqlite3, threading
from pathlib import Path

from .documents import utc_now

MIGRATIONS = ["""
CREATE TABLE jobs (id TEXT PRIMARY KEY, title TEXT NOT NULL, brief TEXT NOT NULL, state TEXT NOT NULL, wish TEXT, approvals TEXT NOT NULL, priority INTEGER NOT NULL, created_at TEXT NOT NULL, updated_at TEXT NOT NULL, directory TEXT NOT NULL, current_stage TEXT);
CREATE TABLE stages (job TEXT NOT NULL REFERENCES jobs(id), id TEXT NOT NULL, place INTEGER NOT NULL, status TEXT NOT NULL, activity TEXT NOT NULL, attempt INTEGER NOT NULL, max_attempts INTEGER NOT NULL, started_at TEXT, completed_at TEXT, done INTEGER, total INTEGER, unit TEXT, input_hash TEXT, inputs TEXT NOT NULL, outputs TEXT NOT NULL, errors TEXT NOT NULL, PRIMARY KEY (job, id));
CREATE TABLE attempts (number INTEGER PRIMARY KEY, job TEXT NOT NULL, stage TEXT NOT NULL, attempt INTEGER NOT NULL, started_at TEXT NOT NULL, ended_at TEXT, result TEXT, message TEXT);
CREATE TABLE events (number INTEGER PRIMARY KEY, time TEXT NOT NULL, severity TEXT NOT NULL, component TEXT NOT NULL, job TEXT, stage TEXT, message TEXT NOT NULL, data TEXT);
CREATE TABLE approvals (job TEXT NOT NULL, checkpoint TEXT NOT NULL, version TEXT NOT NULL, decision TEXT, comment TEXT, asked_at TEXT NOT NULL, decided_at TEXT);
CREATE TABLE asset_reviews (number INTEGER PRIMARY KEY, file TEXT NOT NULL, sha256 TEXT NOT NULL, decision TEXT NOT NULL, comment TEXT, decided_at TEXT NOT NULL);
CREATE INDEX events_of_job ON events(job, number);
""", """
CREATE TABLE drawings (number INTEGER PRIMARY KEY, name TEXT NOT NULL, called TEXT NOT NULL, said TEXT NOT NULL, parts TEXT, state TEXT NOT NULL, job TEXT, tries INTEGER NOT NULL, verdict TEXT, comment TEXT, created_at TEXT NOT NULL, decided_at TEXT, decided_by TEXT);
"""]
CRASHES = 5  # So many times in a row may the same stage take the orchestrator down with it.
STAGE_LISTS = ("inputs", "outputs", "errors")


class Store:
    """One connection, shared by the threads of one process. Commands and agents open the file too; SQLite lets one write at a time."""

    def __init__(self, path):
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        self.lock = threading.RLock()
        self.news = threading.Condition(self.lock)  # Woken by every event.
        self.db = sqlite3.connect(path, check_same_thread=False, isolation_level=None, timeout=20)
        self.db.row_factory = sqlite3.Row
        self.db.execute("PRAGMA journal_mode=WAL")
        self.db.execute("CREATE TABLE IF NOT EXISTS schema_migrations (version INTEGER PRIMARY KEY, applied_at TEXT NOT NULL)")
        have = self.db.execute("SELECT COALESCE(MAX(version), 0) FROM schema_migrations").fetchone()[0]
        for version, script in enumerate(MIGRATIONS[have:], have + 1):
            self.db.executescript(f"BEGIN; {script} INSERT INTO schema_migrations VALUES ({version}, '{utc_now()}'); COMMIT;")

    def rows(self, sql, *values):
        with self.lock:
            return [dict(row) for row in self.db.execute(sql, values)]

    def run(self, sql, *values):
        with self.lock:
            return self.db.execute(sql, values).rowcount

    def close(self):
        with self.lock:
            self.db.close()

    # ---- Jobs ----

    def add_job(self, id, title, brief, approvals, priority, directory, stages, max_attempts):
        now = utc_now()
        with self.lock:
            self.db.execute("BEGIN")
            self.db.execute("INSERT INTO jobs VALUES (?,?,?,?,?,?,?,?,?,?,?)", (id, title, json.dumps(brief), "queued", None, json.dumps(approvals), priority, now, now, directory, None))
            for place, (stage, inputs) in enumerate(stages):
                self.db.execute("INSERT INTO stages (job, id, place, status, activity, attempt, max_attempts, inputs, outputs, errors) VALUES (?,?,?,'pending','none',0,?,?,'[]','[]')", (id, stage, place, max_attempts, json.dumps(inputs)))
            self.db.execute("COMMIT")

    def job(self, id):
        """The job as job.schema.json has it, or None."""
        found = self.rows("SELECT * FROM jobs WHERE id = ?", id)
        return self._shape(found[0]) if found else None

    def jobs(self, state=None, limit=100):
        return [self._shape(row) for row in self.rows("SELECT * FROM jobs WHERE ? IS NULL OR state = ? ORDER BY created_at DESC, id DESC LIMIT ?", state, state, limit)]

    def _shape(self, row):
        out = {"schema_version": "1.0", "kind": "job", "id": row["id"], "title": row["title"], "brief": json.loads(row["brief"]), "state": row["state"], "approvals_required": json.loads(row["approvals"]),
               "priority": row["priority"], "created_at": row["created_at"], "updated_at": row["updated_at"], "directory": row["directory"]}
        if row["current_stage"]:
            out["current_stage"] = row["current_stage"]
        out["stages"] = []
        for stage in self.rows("SELECT * FROM stages WHERE job = ? ORDER BY place", row["id"]):
            shaped = {key: stage[key] for key in ("id", "status", "activity", "attempt", "max_attempts")}
            shaped.update({key: stage[key] for key in ("started_at", "completed_at", "input_hash") if stage[key]})
            if stage["total"]:
                shaped["progress"] = {"done": stage["done"], "total": stage["total"], "unit": stage["unit"]}
            shaped.update({key: json.loads(stage[key]) for key in STAGE_LISTS})
            if not shaped["errors"]:
                del shaped["errors"]
            out["stages"].append(shaped)
        return out

    def remove_job(self, id):
        """Forgets a job and everything about it."""
        with self.lock:
            self.db.execute("BEGIN")
            for table in ("stages", "attempts", "events", "approvals"):
                self.db.execute(f"DELETE FROM {table} WHERE job = ?", (id,))
            self.db.execute("DELETE FROM jobs WHERE id = ?", (id,))
            self.db.execute("COMMIT")

    def set_job(self, id, **fields):
        self.run(f"UPDATE jobs SET {', '.join(f'{name} = ?' for name in fields)}, updated_at = ? WHERE id = ?", *fields.values(), utc_now(), id)

    def set_stage(self, job, stage, **fields):
        fields = {name: json.dumps(value) if name in STAGE_LISTS else value for name, value in fields.items()}
        self.run(f"UPDATE stages SET {', '.join(f'{name} = ?' for name in fields)} WHERE job = ? AND id = ?", *fields.values(), job, stage)

    def wish(self, id):
        """What a person asked for since the job was last looked at: pause, cancel or nothing."""
        found = self.rows("SELECT wish FROM jobs WHERE id = ?", id)
        return found[0]["wish"] if found else "cancel"

    def next_job(self):
        """Takes the most urgent waiting job, for one worker only."""
        with self.lock:
            found = self.rows("SELECT id FROM jobs WHERE state = 'queued' ORDER BY priority DESC, created_at, id LIMIT 1")
            if not found:
                return None
            self.set_job(found[0]["id"], state="running", wish=None)
            return found[0]["id"]

    def recover(self):
        """After a crash: what was running goes back into the queue. Finished stages stay finished. What a person asked
        for in the meantime is done, and a stage that crashes everything again and again does not get another turn."""
        self.run("UPDATE attempts SET ended_at = ?, result = 'interrupted' WHERE result IS NULL", utc_now())
        self.run("UPDATE stages SET status = 'pending', activity = 'none' WHERE status = 'running'")
        jobs = self.rows("SELECT id, wish, current_stage FROM jobs WHERE state = 'running'")
        for id, wish, stage in [(row["id"], row["wish"], row["current_stage"]) for row in jobs]:
            last = [row["result"] for row in self.rows("SELECT result FROM attempts WHERE job = ? AND stage = ? ORDER BY number DESC LIMIT ?", id, stage, CRASHES)]
            if wish in ("cancel", "pause"):
                self.set_job(id, state={"cancel": "cancelled", "pause": "paused"}[wish], wish=None)
                self.event({"cancel": "Cancelled.", "pause": "Paused. What is finished is kept."}[wish], job=id)
                continue
            if last == ["interrupted"] * CRASHES:
                said = f"The orchestrator stopped {CRASHES} times in a row during {stage}, so this job may be the reason. The jobs after it go on. To try again: job resume."
                self.set_stage(id, stage, status="failed", errors=[{"code": "E_STAGE", "severity": "error", "message": said}])
                self.set_job(id, state="failed", wish=None)
                self.event(said, job=id, stage=stage, severity="error")
                continue
            self.set_job(id, state="queued")
            self.event("The orchestrator had stopped during this job. It goes on from the last finished stage.", job=id, severity="warning")
        return [row["id"] for row in jobs]

    # ---- Approvals ----

    def ask(self, job, checkpoint, version):
        """The decision on this version: approved, rejected or None. A version that nobody was asked about yet is noted."""
        found = self.rows("SELECT decision FROM approvals WHERE job = ? AND checkpoint = ? AND version = ? ORDER BY rowid DESC LIMIT 1", job, checkpoint, version)
        if not found:
            self.run("INSERT INTO approvals (job, checkpoint, version, asked_at) VALUES (?,?,?,?)", job, checkpoint, version, utc_now())
        return found[0]["decision"] if found else None

    def open_question(self, job):
        """The checkpoint that waits for a person, or None."""
        found = self.rows("SELECT checkpoint FROM approvals WHERE job = ? AND decision IS NULL ORDER BY rowid DESC LIMIT 1", job)
        return found[0]["checkpoint"] if found else None

    def decide(self, job, checkpoint, decision, comment=None):
        return self.run("UPDATE approvals SET decision = ?, comment = ?, decided_at = ? WHERE job = ? AND checkpoint = ? AND decision IS NULL", decision, comment, utc_now(), job, checkpoint)

    # ---- Events ----

    def event(self, message, job=None, stage=None, severity="info", component="orchestrator", data=None):
        with self.news:
            self.db.execute("INSERT INTO events (time, severity, component, job, stage, message, data) VALUES (?,?,?,?,?,?,?)", (utc_now(), severity, component, job, stage, message, json.dumps(data) if data is not None else None))
            self.news.notify_all()

    def events(self, after=0, job=None, stage=None, severity=None, limit=200, newest=False):
        found = self.rows(f"SELECT * FROM events WHERE number > ? AND (? IS NULL OR job = ?) AND (? IS NULL OR stage = ?) AND (? IS NULL OR severity = ?) ORDER BY number {'DESC' if newest else ''} LIMIT ?", after, job, job, stage, stage, severity, severity, limit)
        for event in found:
            event["data"] = json.loads(event["data"]) if event["data"] else None
        return found[::-1] if newest else found
