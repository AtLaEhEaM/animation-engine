"""The part of the web interface that shows and controls the language model."""
from fastapi import Request

from .. import providers
from ..control import Refused
from ..providers import ProviderError
from ..providers.local_model import GgufLlm


def about(llm):
    """What the dashboard shows. `state` is ready, starting, stopped, missing or failed; `message` is for people."""
    if isinstance(llm, GgufLlm):
        state, message = llm.status()
        return {"state": state, "name": llm.name, "message": message, "folder": str(llm.folder or ""), "choices": [{"file": model.path.name, "bytes": model.bytes} for model in llm.choices()]}
    missing = llm.ready()
    return {"state": "missing" if missing else "ready", "name": llm.name, "message": missing or f"The model is ready at {llm.endpoint}.", "folder": "", "choices": []}


def add_routes(app, desk, worker, envelope):
    def own():
        llm = providers.make(desk.config)["llm"]
        if not isinstance(llm, GgufLlm):
            raise Refused("Another program runs this model, so start and stop it there.")
        return llm

    @app.get("/api/v1/model", name="model.show")
    def show(request: Request):
        return envelope(request, about(providers.make(desk.config)["llm"]))

    @app.post("/api/v1/model/start", name="model.start")
    def start(request: Request):
        llm = own()
        try:
            llm.start()
        except ProviderError as error:
            raise Refused(str(error)) from None
        return envelope(request, about(llm))

    @app.post("/api/v1/model/stop", name="model.stop")
    def stop(request: Request):
        llm = own()
        if desk.store.rows("SELECT id FROM stages WHERE status = 'running' AND activity IN ('waiting_for_model', 'model_generating')"):
            raise Refused("A video is using the model now. Pause or cancel it first.")
        llm.release()
        return envelope(request, about(llm))
