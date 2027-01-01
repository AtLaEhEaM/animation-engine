"""The web interface of the orchestrator (SPEC.md section 13.4). Only this computer can reach it (section 13.6)."""
import asyncio, json, os, secrets, shutil, subprocess, sys, time, uuid
from pathlib import Path
from typing import Annotated

from fastapi import Body, FastAPI, Request
from fastapi.exceptions import RequestValidationError
from fastapi.responses import FileResponse, JSONResponse, StreamingResponse
from pydantic import BaseModel, ConfigDict
from starlette.exceptions import HTTPException

from .. import __version__, kinds
from ..agents.stylist import SCHEMES
from ..config import Config
from ..control import Missing, Refused
from ..documents import HOME, utc_now, write_json
from . import model
from .studio import add_routes

OPEN_SECTIONS = ("llm", "tts", "research", "render", "limits", "approvals", "image_generation", "asset_library")  # What PATCH /config may change. Never which programs are started.


def token(config):
    """The key for everything that changes something. Made at the first start, and only the current user can read it."""
    path = config.database.with_name("api_token")
    if not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w") as file:
            file.write(secrets.token_urlsafe(32))
        if os.name == "nt":
            icacls = Path(os.environ["SystemRoot"]) / "System32/icacls.exe"
            subprocess.run([str(icacls), str(path), "/inheritance:r", "/grant:r", f"{os.environ['USERNAME']}:F"], check=True, capture_output=True)
    return path.read_text().strip()


class Closed(BaseModel):
    model_config = ConfigDict(extra="forbid")


class NewJob(Closed):
    topic: str
    details: list[str] = []
    notes: str | None = None
    audience: str | None = None
    format: str = "wide"
    target_duration_ms: int = 50000
    approvals_required: list[str] | None = None
    priority: int = 0
    kind: str | None = None  # What can be chosen here: GET /api/v1/choices.
    form: str | None = None
    true: bool | None = None
    cast: str | None = None
    swearing: bool | None = None
    scheme: str | None = None
    music: str | None = None


class Comment(Closed):
    comment: str | None = None
    chunk: str | None = None


class Download(Closed):
    sounds: bool = True
    music: bool = True


def machine(config):
    import psutil
    memory, disk = psutil.virtual_memory(), shutil.disk_usage(config.home)
    out = {"cpu_percent": psutil.cpu_percent(), "memory": {"used": memory.total - memory.available, "total": memory.total}, "disk": {"free": disk.free, "total": disk.total}, "gpu": None}
    smi = shutil.which("nvidia-smi")
    if smi:
        try:
            done = subprocess.run([smi, "--query-gpu=name,utilization.gpu,memory.used,memory.total", "--format=csv,noheader,nounits"], capture_output=True, text=True, timeout=5)
            name, busy, used, total = (part.strip() for part in done.stdout.splitlines()[0].split(","))
            out["gpu"] = {"name": name, "percent": int(busy), "memory": {"used": int(used) << 20, "total": int(total) << 20}}
        except (subprocess.TimeoutExpired, OSError, ValueError, IndexError):
            pass
    return out


def make_app(desk, worker, config_path=HOME / "config.json"):
    app = FastAPI(title="Animation Engine", version=__version__, docs_url=None, redoc_url=None, openapi_url="/api/v1/openapi.json")
    config, key = desk.config, token(desk.config)
    ports = {config["orchestrator"]["port"], config["dashboard"].get("port")}
    hosts = {f"{name}:{config['orchestrator']['port']}" for name in ("127.0.0.1", "localhost")}
    origins = {f"http://{name}:{port}" for name in ("127.0.0.1", "localhost") for port in ports}

    def envelope(request, data=None, job=None, error=None, status=200):
        route = request.scope.get("route")
        body = {"ok": error is None, "operation": getattr(route, "name", None) or "unknown", "api_version": "1", "engine_version": __version__, "request_id": getattr(request.state, "id", "none"),
                "outputs": [], "warnings": [], "timing": {"started_at": getattr(request.state, "started", utc_now()), "duration_ms": round((time.monotonic() - getattr(request.state, "begun", time.monotonic())) * 1000)}}
        if job:
            body["job_id"] = job
        if data is not None:
            body["data"] = data
        if error:
            body["errors"] = [{"code": error[0], "severity": "error", "message": error[1]}]
        return JSONResponse(body, status)

    @app.middleware("http")
    async def guard(request: Request, go_on):
        request.state.id, request.state.started, request.state.begun = uuid.uuid4().hex, utc_now(), time.monotonic()
        if request.headers.get("host") not in hosts:
            return envelope(request, error=("E_NOT_PERMITTED", "Only this computer may use this server."), status=403)
        if request.headers.get("origin", "null-") not in origins | {"null-"}:
            return envelope(request, error=("E_NOT_PERMITTED", "This web page may not use this server."), status=403)
        if request.method not in ("GET", "HEAD"):
            given = request.headers.get("authorization", "").removeprefix("Bearer ")
            if not secrets.compare_digest(given.encode(), key.encode()):
                return envelope(request, error=("E_NOT_PERMITTED", f"This needs the header \"Authorization: Bearer <token>\". The token is in {config.database.with_name('api_token').name}, beside the database."), status=401)
        return await go_on(request)

    @app.exception_handler(Refused)
    async def refused(request, error):
        return envelope(request, error=("E_REF_UNKNOWN" if isinstance(error, Missing) else "E_PARAMS", str(error)), status=404 if isinstance(error, Missing) else 409)

    @app.exception_handler(RequestValidationError)
    async def invalid(request, error):
        return envelope(request, error=("E_PARAMS", "; ".join(f"{'/'.join(map(str, e['loc'][1:]))}: {e['msg']}" for e in error.errors())), status=422)

    @app.exception_handler(HTTPException)
    async def failed(request, error):
        return envelope(request, error=("E_REF_UNKNOWN" if error.status_code == 404 else "E_PARAMS", str(error.detail)), status=error.status_code)

    def post(path, name, action):
        """A route that changes one job. The path's parts and the comment go to the action."""
        def route(request: Request, id: str, stage: str = None, chunk: str = None, checkpoint: str = None, body: Annotated[Comment | None, Body()] = None):
            parts = {k: v for k, v in request.path_params.items() if k != "id"}
            return envelope(request, action(id, body or Comment(), **parts), id)
        app.post("/api/v1/jobs/{id}" + path, name=name)(route)

    # ---- Jobs ----

    @app.post("/api/v1/jobs", name="jobs.submit")
    def submit(request: Request, body: NewJob):
        job = desk.submit(body.topic, body.details, body.audience, body.format, body.target_duration_ms, body.approvals_required, body.priority, body.notes, body.kind, body.form, body.true, body.cast, body.swearing, body.scheme, body.music)
        return envelope(request, job, job["id"], status=201)

    @app.get("/api/v1/choices", name="choices")
    def choices(request: Request):
        """What can be chosen for a new video."""
        return envelope(request, {**kinds.choices(), "schemes": list(SCHEMES)})

    @app.get("/api/v1/jobs", name="jobs.list")
    def jobs(request: Request, state: str | None = None, limit: int = 100):
        return envelope(request, {"jobs": desk.store.jobs(state, max(1, min(limit, 500)))})

    @app.get("/api/v1/jobs/{id}", name="jobs.show")
    def show(request: Request, id: str):
        return envelope(request, {**desk.job(id), "waits_for": desk.store.open_question(id)}, id)

    post("/pause", "jobs.pause", lambda id, body: desk.pause(id))
    post("/resume", "jobs.resume", lambda id, body: desk.resume(id))
    post("/cancel", "jobs.cancel", lambda id, body: desk.cancel(id))
    post("/delete", "jobs.delete", lambda id, body: desk.delete(id))
    post("/stages/{stage}/retry", "jobs.retry", lambda id, body, stage: desk.retry(id, stage))
    post("/chunks/{chunk}/regenerate", "jobs.regenerate", lambda id, body, chunk: desk.regenerate(id, chunk, body.comment))
    post("/rerender", "jobs.rerender", lambda id, body: desk.rerender(id))
    post("/approvals/{checkpoint}/reject", "jobs.reject", lambda id, body, checkpoint: desk.reject(id, checkpoint, body.comment, body.chunk))
    post("/approvals/{checkpoint}", "jobs.approve", lambda id, body, checkpoint: desk.approve(id, checkpoint, body.comment))

    @app.post("/api/v1/jobs/{id}/download", name="jobs.download")
    def download(request: Request, id: str, body: Download):
        return envelope(request, {"path": desk.download(id, body.sounds, body.music)}, id)

    @app.get("/api/v1/jobs/{id}/files", name="jobs.files")
    def files(request: Request, id: str):
        return envelope(request, {"files": desk.files(id)}, id)

    @app.get("/api/v1/jobs/{id}/files/{path:path}", name="jobs.file")
    def file(id: str, path: str):
        # Text written by a model must never run as a page in the browser.
        return FileResponse(desk.file(id, path), headers={"X-Content-Type-Options": "nosniff", "Content-Security-Policy": "sandbox"})

    # ---- Logs ----

    @app.get("/api/v1/logs", name="logs")
    def logs(request: Request, job: str | None = None, stage: str | None = None, severity: str | None = None, after: int = 0, limit: int = 200):
        return envelope(request, {"events": desk.store.events(after, job, stage, severity, max(1, min(limit, 1000)), newest=not after)})

    @app.get("/api/v1/events", name="events")
    async def events(request: Request, job: str | None = None):
        """Live events. A client that lost the connection goes on after the last one it saw."""
        last = request.headers.get("last-event-id", "")
        newest = await asyncio.to_thread(desk.store.events, 0, job, None, None, 1, True)
        after = int(last) if last.isdigit() else newest[0]["number"] if newest else 0

        async def stream():
            nonlocal after
            quiet, shown = time.monotonic(), None
            yield ": connected\n\n"
            while not worker.runner.stopping.is_set() and not await request.is_disconnected():
                for event in await asyncio.to_thread(desk.store.events, after, job):
                    after, quiet = event["number"], time.monotonic()
                    yield f"id: {after}\nevent: log\ndata: {json.dumps(event, ensure_ascii=False)}\n\n"
                now = await asyncio.to_thread(desk.store.rows, "SELECT job, id AS stage, status, activity, done, total, unit FROM stages WHERE status = 'running' AND (? IS NULL OR job = ?)", job, job)
                if now != shown:
                    shown, quiet = now, time.monotonic()
                    yield f"event: progress\ndata: {json.dumps(now)}\n\n"
                if time.monotonic() - quiet > 15:
                    quiet = time.monotonic()
                    yield ": still here\n\n"
                await asyncio.sleep(0.5)
        return StreamingResponse(stream(), media_type="text/event-stream", headers={"Cache-Control": "no-cache"})

    # ---- Everything else ----

    @app.get("/api/v1/assets", name="assets.list")
    def assets(request: Request):
        return envelope(request, worker.engine.do("assets.list")["data"])

    @app.get("/api/v1/config", name="config.show")
    def settings(request: Request):
        return envelope(request, desk.config.document)

    @app.patch("/api/v1/config", name="config.change")
    def change(request: Request, body: dict):
        closed = [section for section in body if section not in OPEN_SECTIONS]
        if closed:
            raise Refused(f"These settings can only be changed in config.json: {', '.join(closed)}.")
        new = {**desk.config.document}
        for section, value in body.items():
            new[section] = {**new.get(section, {}), **value} if isinstance(value, dict) and isinstance(new.get(section, {}), dict) else value
        try:
            made = Config(new, desk.config.home)
        except ValueError as error:
            raise Refused(str(error)) from None
        write_json(config_path, new)
        desk.config = made
        worker.use(made)
        return envelope(request, new)

    @app.get("/api/v1/system", name="system")
    def system(request: Request):
        return envelope(request, {**machine(desk.config), "current_job": worker.now, "model": {"name": worker.runner.llm.name, "requests": desk.store.rows("SELECT job, id AS stage, activity FROM stages WHERE activity IN ('waiting_for_model', 'model_generating')")}})

    add_routes(app, desk, worker, envelope)
    model.add_routes(app, desk, worker, envelope)
    return app


def serve(desk, worker):
    """Runs until Ctrl+C."""
    import uvicorn
    address = desk.config["orchestrator"]
    if address["host"] != "127.0.0.1":
        sys.exit("orchestrator.host has to be 127.0.0.1.")
    server = uvicorn.Server(uvicorn.Config(make_app(desk, worker), host="127.0.0.1", port=address["port"], log_level="warning", timeout_graceful_shutdown=3))
    print(f"The orchestrator runs at http://127.0.0.1:{address['port']}/api/v1. Stop it with Ctrl+C.", flush=True)
    server.run()
