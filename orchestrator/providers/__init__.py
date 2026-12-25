"""Everything outside the orchestrator that makes something: language model, voices, facts and pictures.

Each kind has one interface, so that a stage never knows who answers, and a fake for tests.
"""


class ProviderError(Exception):
    """A provider is missing or failed. `permanent` means that trying again will not help."""

    def __init__(self, message, permanent=False):
        super().__init__(message)
        self.permanent = permanent


class Unavailable(ProviderError):
    """The provider cannot be reached now. The question was fine, so it is worth waiting and asking again."""


def make(config):
    """The providers that the settings ask for: llm, tts and research."""
    from ..config import secret
    from . import llm, research, tts
    settings = config["llm"]
    return {"llm": llm.LocalLlm(settings, secret(settings.get("secret_ref"))), "tts": tts.make(config["tts"], config.path), "research": research.Research(config["research"], config.home)}
