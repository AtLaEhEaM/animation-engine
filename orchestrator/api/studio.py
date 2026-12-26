"""The part of the web interface that only the dashboard needs: the asset inbox, what is missing, and opening a folder."""
import os, subprocess, sys

from fastapi import Request
from fastapi.responses import FileResponse
from pydantic import BaseModel, ConfigDict

from .. import prompts
from ..assets import LIMIT, Library
from ..control import Refused, doctor
from ..documents import utc_now
from ..providers import ProviderError, images

SAFE = {"X-Content-Type-Options": "nosniff", "Content-Security-Policy": "sandbox"}


class Approval(BaseModel):
    model_config = ConfigDict(extra="forbid")
    asset_id: str
    type: str
    scale: float = 0.5
    frames: dict | None = None
    tags: list[str] = []
    license: str | None = None
    comment: str | None = None


class Rejection(BaseModel):
    model_config = ConfigDict(extra="forbid")
    comment: str | None = None


class Wish(BaseModel):
    model_config = ConfigDict(extra="forbid")
    prompt: str
    name: str
    size: str = "1024x1024"
    transparent: bool = True


class Role(BaseModel):
    model_config = ConfigDict(extra="forbid")
    role: str


class Prompt(Role):
    system: str
    prompt: str


def show_folder(path):
    """Opens a folder in the file manager. The path is always one that this program made."""
    if os.name == "nt":
        os.startfile(path)
    else:
        subprocess.Popen(["open" if sys.platform == "darwin" else "xdg-open", str(path)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def add_routes(app, desk, worker, envelope):
    library = lambda: Library(desk.config, desk.store)

    @app.post("/api/v1/jobs/{id}/open", name="jobs.open_folder")
    def open_folder(request: Request, id: str):
        desk.job(id)
        folder = desk.config.jobs / id
        if not folder.is_dir():
            raise Refused("The job has no folder yet, because it has not started.")
        try:
            show_folder(folder)
        except OSError as error:
            raise Refused(f"The folder could not be opened: {error}") from None
        return envelope(request, {"folder": str(folder)}, id)

    @app.get("/api/v1/prompts", name="prompts")
    def all_prompts(request: Request):
        return envelope(request, prompts.catalog(desk.store, desk.config))

    @app.post("/api/v1/prompts", name="prompts.change")
    def change_prompt(request: Request, body: Prompt):
        try:
            prompts.change(desk.config, body.role, body.system, body.prompt)
        except ValueError as error:
            raise Refused(str(error)) from None
        return envelope(request, prompts.catalog(desk.store, desk.config))

    @app.post("/api/v1/prompts/reset", name="prompts.reset")
    def reset_prompt(request: Request, body: Role):
        try:
            prompts.reset(desk.config, body.role)
        except ValueError as error:
            raise Refused(str(error)) from None
        return envelope(request, prompts.catalog(desk.store, desk.config))

    @app.get("/api/v1/doctor", name="doctor")
    def health(request: Request):
        return envelope(request, {"checks": [{"name": name, "ok": fine, "message": text} for name, fine, text in doctor(desk.config, worker.engine)]})

    @app.get("/api/v1/assets/library", name="assets.library")
    def everything(request: Request):
        return envelope(request, {"assets": library().manifest()["assets"]})

    @app.get("/api/v1/assets/library/{id}/{version}", name="assets.file")
    def file(id: str, version: int):
        return FileResponse(library().file(id, version), headers=SAFE)

    @app.get("/api/v1/assets/inbox", name="assets.inbox")
    def inbox(request: Request):
        return envelope(request, {"files": library().waiting(), "image_model": desk.config["image_generation"].get("provider", "none") != "none"})

    @app.get("/api/v1/assets/inbox/{id}/file", name="assets.inbox_file")
    def waiting_file(id: str):
        return FileResponse(library().path(id), headers=SAFE)

    @app.post("/api/v1/assets/inbox", name="assets.add")
    async def add(request: Request, name: str):
        """The body is the file itself."""
        from starlette.concurrency import run_in_threadpool
        data = bytearray()
        async for part in request.stream():
            data += part
            if len(data) > LIMIT:
                raise Refused(f"The file is larger than {LIMIT // 1_000_000} MB.")
        return envelope(request, await run_in_threadpool(library().add, name, bytes(data)), status=201)

    @app.post("/api/v1/assets/inbox/{id}/approve", name="assets.approve")
    def approve(request: Request, id: str, body: Approval):
        return envelope(request, library().approve(id, **body.model_dump()))

    @app.post("/api/v1/assets/inbox/{id}/reject", name="assets.reject")
    def reject(request: Request, id: str, body: Rejection):
        library().reject(id, body.comment)
        return envelope(request, {})

    @app.post("/api/v1/assets/generate", name="assets.generate")
    def generate(request: Request, body: Wish):
        """Asks the image model for a picture, which then waits in the inbox like any other."""
        if not body.prompt.strip() or body.size not in images.SIZES:
            raise Refused(f"Describe the picture, and choose a size from {', '.join(images.SIZES)}.")
        try:
            model = images.make(desk.config["image_generation"])
            data = model.generate(body.prompt.strip(), body.size, body.transparent)
        except ProviderError as error:
            raise Refused(str(error)) from None
        about = {"kind": "generated", "provider": desk.config["image_generation"]["provider"], "model": model.name, "prompt": body.prompt.strip(), "created_at": utc_now()}
        return envelope(request, library().add((body.name.strip() or "picture") + ".png", data, about), status=201)
