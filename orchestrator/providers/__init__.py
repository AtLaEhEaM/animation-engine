"""Everything outside the orchestrator that makes something: language model, voices, facts and pictures.

Each kind has one interface, so that a stage never knows who answers, and a fake for tests.
"""


class ProviderError(Exception):
    """A provider is missing or failed. `permanent` means that trying again will not help."""

    def __init__(self, message, permanent=False):
        super().__init__(message)
        self.permanent = permanent


def make(config):
    """The providers that the settings ask for: llm, tts and research."""
    from ..config import secret
    from . import llm, local_model, research, tts
    settings = config["llm"]
    agent = settings.get("provider") == "agent"
    own = settings.get("provider", "server") == "gguf"
    return {"llm": llm.AgentLlm(settings, config.path(settings.get("folder", "database/questions"))) if agent else local_model.GgufLlm(settings, config) if own else llm.LocalLlm(settings, secret(settings.get("secret_ref"))), "tts": tts.make(config["tts"], config.path), "research": research.Research(config["research"], config.home)}
