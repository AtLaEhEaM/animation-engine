"""Local language models. LlmProvider.generate_json(role, prompt, schema) returns a checked document."""
import json, re, time

import httpx

from ..documents import problems, write_json
from . import ProviderError

THINKING = 6000  # The most tokens that a model may think before each answer, if it may think.
NOT_IN_GRAMMARS = ("description", "default", "examples", "title", "$schema", "$id")


def bare(schema):
    """A schema with only what grammars of local servers handle well."""
    if isinstance(schema, dict):
        return {k: ({name: bare(v) for name, v in value.items()} if k == "properties" else bare(value)) for k, value in schema.items() if k not in NOT_IN_GRAMMARS}
    return [bare(each) for each in schema] if isinstance(schema, list) else schema


def parse(text):
    """The JSON in an answer. Some servers wrap it in a code fence or in thoughts, whatever they are told."""
    text = re.sub(r"<think>.*?</think>", "", text, flags=re.S).strip()
    fenced = re.search(r"```(?:json)?\s*(.*?)```", text, re.S)
    text = fenced[1] if fenced else text
    begin = text.find("{")
    if begin < 0:
        raise ValueError("The answer has no JSON object.")
    return json.JSONDecoder().raw_decode(text[begin:])[0]


class LlmProvider:
    name = "none"
    spent = None  # What the last answer took: {"prompt": tokens read, "answer": tokens written, "thinking": how many of those were thoughts}, if the server says.

    def generate_json(self, role, prompt, schema, system="", check=lambda: None, attempt=0, think=False):
        """`check` is called while waiting and may raise to give up. `attempt` changes the seed, so a second try differs.
        `think` lets the model think first, unless the settings say that it never does."""
        raise NotImplementedError

    def ready(self):
        """None, or what is missing."""

    def release(self):
        """Gives memory back, because the renderer may need the graphics card."""


class LocalLlm(LlmProvider):
    """Any server with an OpenAI-compatible endpoint. Ollama is recognised and gets its own API, because the
    OpenAI one cannot set the context length, which Ollama otherwise cuts silently."""

    def __init__(self, settings, key=None, transport=None):
        self.endpoint = settings["endpoint"].rstrip("/")
        self.name = settings["model"]
        self.context = settings.get("context_tokens", 16384)
        self.effort = settings.get("reasoning_effort", "none")
        self.warmth = settings.get("temperature")
        headers = {"Authorization": f"Bearer {key}"} if key else {}
        # A local model may think long before its first word, and reading a prompt sends nothing at all.
        self.http = httpx.Client(timeout=httpx.Timeout(settings["timeout_s"], connect=10), headers=headers, transport=transport, trust_env=False)
        self.ollama = None
        self.most = 6000  # Tokens in one answer, without the thoughts.

    def _root(self):
        return self.endpoint.removesuffix("/v1")

    def _is_ollama(self):
        if self.ollama is None:
            try:
                answer = self.http.get(self._root() + "/api/version")
                self.ollama = answer.status_code == 200 and "version" in answer.json()
            except httpx.ConnectError:
                raise ProviderError(f"No language model answers at {self.endpoint}. Start Ollama, or set llm.endpoint in config.json.") from None
            except (httpx.HTTPError, ValueError):
                self.ollama = False
        return self.ollama

    def ready(self):
        try:
            if self._is_ollama():
                names = {m["name"] for m in self.http.get(self._root() + "/api/tags").json()["models"]}
                if not {self.name, self.name + ":latest"} & names:
                    return f"Ollama does not have the model {self.name}. Get it with: ollama pull {self.name}"
            else:
                self.http.get(self.endpoint + "/models").raise_for_status()
        except (ProviderError, httpx.HTTPError) as error:
            return str(error)
        return None

    def generate_json(self, role, prompt, schema, system="", check=lambda: None, attempt=0, think=False):
        self.spent = None
        messages = [{"role": "system", "content": system}] if system else []
        messages.append({"role": "user", "content": prompt})
        try:
            text = "".join(self._stream(messages, bare(schema), attempt, check, think and self.effort != "none"))
        except httpx.TimeoutException:
            raise ProviderError(f"The model {self.name} did not answer in time. A smaller model or a larger llm.timeout_s may help.") from None
        except httpx.HTTPError as error:
            raise ProviderError(f"The language model failed: {error}") from None
        try:
            answer = parse(text)
        except ValueError as error:
            raise ProviderError(f"The {role} answered with something that is not JSON ({error}). It ended with: {text[-120:]!r}") from None
        wrong = problems(answer, schema)
        if wrong:
            raise ProviderError(f"The {role}'s answer has the wrong form: " + "; ".join(wrong))
        return answer

    def _temperature(self, think):
        return 0.7 if self.warmth is None else self.warmth

    def _extras(self, think):
        """What a server with an OpenAI-compatible endpoint is asked besides."""
        return {"reasoning_effort": self.effort} if think else {}

    def _count(self, text):
        """How many tokens a text has, or None if the server cannot tell."""

    def _stream(self, messages, schema, attempt, check, think):
        most, thoughts, said = self.most + (THINKING if think else 0), "", ""
        if self._is_ollama():
            url = self._root() + "/api/chat"
            body = {"model": self.name, "messages": messages, "stream": True, "format": schema, "think": self.effort if think else False, "keep_alive": "15m",
                    "options": {"num_ctx": self.context, "temperature": self._temperature(think), "seed": 1000 + attempt, "num_predict": most}}
        else:
            url = self.endpoint + "/chat/completions"
            body = {"model": self.name, "messages": messages, "stream": True, "temperature": self._temperature(think), "seed": 1000 + attempt, "max_tokens": most, "stream_options": {"include_usage": True},
                    "response_format": {"type": "json_schema", "json_schema": {"name": "answer", "strict": True, "schema": schema}}}
            body.update(self._extras(think))
        with self.http.stream("POST", url, json=body) as answer:
            if answer.status_code != 200:
                message = answer.read().decode(errors="replace")[:300]
                raise ProviderError(f"The language model refused the request ({answer.status_code}): {message}", permanent=answer.status_code in (401, 403, 404))
            cut = False
            for line in answer.iter_lines():
                check()
                line = line.removeprefix("data: ").strip()
                if not line or line == "[DONE]" or line.startswith(":"):
                    continue
                part = json.loads(line)
                if "error" in part:
                    raise ProviderError(f"The language model failed: {part['error']}")
                if part.get("usage"):
                    self.spent = {"prompt": part["usage"].get("prompt_tokens", 0), "answer": part["usage"].get("completion_tokens", 0)}
                if "message" in part:
                    if part.get("done"):
                        self.spent = {"prompt": part.get("prompt_eval_count", 0), "answer": part.get("eval_count", 0)}
                    piece, thought, end = part["message"].get("content"), part["message"].get("thinking"), part.get("done_reason")
                elif part.get("choices"):
                    delta = part["choices"][0].get("delta", {})
                    piece, thought, end = delta.get("content"), delta.get("reasoning_content"), part["choices"][0].get("finish_reason")
                else:
                    continue
                cut, thoughts, said = cut or end == "length", thoughts + (thought or ""), said + (piece or "")
                yield piece or ""
            if self.spent:  # Servers count thoughts and answer together. If they cannot count a text, its share of the letters is close.
                exact = self._count(thoughts) if thoughts else 0
                self.spent["thinking"] = min(self.spent["answer"], round(self.spent["answer"] * len(thoughts) / len(thoughts + said)) if exact is None else exact)
            if cut:  # Only now, because the number of tokens comes last.
                raise ProviderError("The answer was cut off, because it was too long.")

    def release(self):
        if self.ollama:
            try:
                self.http.post(self._root() + "/api/generate", json={"model": self.name, "keep_alive": 0})
            except httpx.HTTPError:
                pass


class AgentLlm(LlmProvider):
    """An agent, such as Claude, takes the place of the model. Each question becomes a file in a folder, <number>.json
    with role, system, prompt and schema. The agent writes its answer to <number>.answer.json beside it."""

    def __init__(self, settings, folder):
        self.name, self.folder, self.patience = settings.get("model", "agent"), folder, settings["timeout_s"]

    def generate_json(self, role, prompt, schema, system="", check=lambda: None, attempt=0, think=False):
        self.folder.mkdir(parents=True, exist_ok=True)
        number = 1 + max([int(file.name.split(".")[0]) for file in self.folder.glob("*.json") if file.name.split(".")[0].isdigit()], default=0)
        question, reply = self.folder / f"{number:04}.json", self.folder / f"{number:04}.answer.json"
        write_json(question, {"role": role, "system": system, "prompt": prompt, "schema": schema})
        begun = time.monotonic()
        while True:
            check()
            if reply.exists():
                try:
                    answer = json.loads(reply.read_text(encoding="utf-8-sig"))
                    break
                except (ValueError, OSError):  # It may be half written.
                    if time.time() - reply.stat().st_mtime > 5:
                        raise ProviderError(f"{reply.name} is not JSON.") from None
            if time.monotonic() - begun > self.patience:
                raise ProviderError(f"Nobody answered {question} in {self.patience} seconds.")
            time.sleep(0.3)
        wrong = problems(answer, schema)
        if wrong:
            raise ProviderError(f"The {role}'s answer has the wrong form: " + "; ".join(wrong))
        return answer


class FakeLlm(LlmProvider):
    """Gives answers from a file, the same every time. For tests. In "line": "*", the first line on offer is meant."""
    name = "fake"

    def __init__(self, answers, broken=()):
        self.answers, self.asked, self.broken = answers, [], list(broken)

    def generate_json(self, role, prompt, schema, system="", check=lambda: None, attempt=0, think=False):
        check()
        self.asked.append((role, prompt))
        if role in self.broken:  # Once for every time it is listed.
            self.broken.remove(role)
            raise ProviderError(f"The {role} is told to fail.")
        answer = self.answers[role]
        if role == "illustrator":
            answer = json.loads(json.dumps(next(a for kind, a in answer.items() if f"The kind of picture is {kind}:" in prompt)))
            lines = schema["properties"]["beats"]["items"]["anyOf"][0]["properties"]["line"]["enum"]
            for beat in answer["beats"]:
                beat["line"] = lines[0] if beat["line"] == "*" else beat["line"]
            answer = {name: answer[name] for name in schema["properties"]}
        else:
            answer = json.loads(json.dumps(answer[min(sum(r == role for r, _ in self.asked), len(answer)) - 1]))
        if role == "animation director":
            answer["parts"] = answer["parts"][:schema["properties"]["parts"]["minItems"]]
        wrong = problems(answer, schema)
        if wrong:
            raise ProviderError(f"The {role}'s answer has the wrong form: " + "; ".join(wrong))
        return answer
