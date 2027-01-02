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


class WrongAnswer(ProviderError):
    """The model answered, but not in a form that can be used. `faults` say what is wrong where (feedback.py), `answer` is what it wrote.
    `cut` means that its thoughts or its answer took all the room there was."""

    def __init__(self, role, faults, answer=None, cut=False):
        super().__init__(f"The answer of the {role} cannot be used. " + " ".join(faults[:4]))
        self.role, self.faults, self.answer, self.cut = role, list(faults), answer, cut


class NoAnswer(ProviderError):
    """The provider took the question and then said nothing for so long that it must be stuck."""


def make(config):
    """The providers that the settings ask for: llm, tts and research."""
    from ..config import secret
    from . import llm, local_model, research, tts
    settings = config["llm"]
    agent = settings.get("provider") == "agent"
    own = settings.get("provider", "server") == "gguf"
    return {"llm": llm.AgentLlm(settings, config.path(settings.get("folder", "database/questions"))) if agent else local_model.GgufLlm(settings, config) if own else llm.LocalLlm(settings, secret(settings.get("secret_ref"))), "tts": tts.make(config["tts"], config.path), "research": research.Research(config["research"], config.home)}
