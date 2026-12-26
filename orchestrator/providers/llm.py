"""Local language models. LlmProvider.generate_json(role, prompt, schema) returns a checked document."""
import json, queue, re, threading, time

import httpx

from ..documents import write_json
from ..feedback import fault, of_schema
from . import NoAnswer, ProviderError, Unavailable, WrongAnswer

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


def checked(role, answer, schema):
    wrong = of_schema(answer, schema)
    if wrong:
        raise WrongAnswer(role, wrong, answer)
    return answer


class CutOff(Exception):
    pass


def in_background(items, waiting):
    """Passes on what a slow iterator gives. In between, `waiting` is called a few times a second and may raise to give up."""
    box, given_up = queue.Queue(), threading.Event()

    def work():
        try:
            for item in items:
                if given_up.is_set():
                    break
                box.put((item, None))
            box.put((None, StopIteration()))
        except Exception as error:
            box.put((None, error))
        finally:
            items.close()  # Ends the request, so that the server stops too.

    threading.Thread(target=work, name="model", daemon=True).start()
    try:
        while True:
            try:
                item, end = box.get(timeout=0.3)
            except queue.Empty:
                waiting()
                continue
            if isinstance(end, StopIteration):
                return
            if end:
                raise end
            yield item
    finally:
        given_up.set()


class LlmProvider:
    name = "none"
    alone = False  # Whether it may be asked while nobody waits for an answer. Not an agent, which would have to stay.
    spent = None  # What the last answer took: {"prompt": tokens read, "answer": tokens written, "thinking": how many of those were thoughts}, if the server says.

    def generate_json(self, role, prompt, schema, system="", check=lambda: None, attempt=0, think=False, waiting=lambda: None):
        """`check` is called with every piece of the answer, thoughts included, and `waiting` while nothing comes. Both may
        raise to give up. `attempt` changes the seed, so a second try differs.
        `think` lets the model think first, unless the settings say that it never does."""
        raise NotImplementedError

    def build(self):
        """What tells this build of the model from others, for the production report: a sha256 or a version. May be empty."""
        return {}

    def ready(self):
        """None, or what is missing."""

    def release(self):
        """Gives memory back, because the renderer may need the graphics card."""


class LocalLlm(LlmProvider):
    """Any server with an OpenAI-compatible endpoint. Ollama is recognised and gets its own API, because the
    OpenAI one cannot set the context length, which Ollama otherwise cuts silently."""
    alone = True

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
                raise Unavailable(f"No language model answers at {self.endpoint}. Start Ollama, or set llm.endpoint in config.json.") from None
            except httpx.HTTPError as error:  # Not known yet, and a wrong guess would cut long prompts.
                raise Unavailable(f"The language model at {self.endpoint} does not answer properly: {error}") from None
            except ValueError:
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

    def build(self):
        try:
            if self._is_ollama():
                known = next((m.get("digest") for m in self.http.get(self._root() + "/api/tags").json()["models"] if m["name"] in (self.name, self.name + ":latest")), None)
                return {"sha256": known.removeprefix("sha256:")} if known else {}
        except (ProviderError, httpx.HTTPError, ValueError, KeyError):
            pass
        return {}

    def generate_json(self, role, prompt, schema, system="", check=lambda: None, attempt=0, think=False, waiting=lambda: None):
        self.spent = None
        messages = [{"role": "system", "content": system}] if system else []
        messages.append({"role": "user", "content": prompt})
        try:
            text = ""
            for piece in in_background(self._stream(messages, bare(schema), attempt, think and self.effort != "none"), waiting):
                check()
                text += piece
        except CutOff as cut:
            raise WrongAnswer(role, [fault("the answer was cut off, because it was too long", measured=f"{cut} tokens were used, thoughts included", fix="write shorter texts and fewer items")], cut=True) from None
        except httpx.ConnectError:
            raise Unavailable(f"No language model answers at {self.endpoint}.") from None
        except httpx.TimeoutException:
            raise NoAnswer(f"The model {self.name} did not answer in time. A smaller model or a larger llm.timeout_s may help.") from None
        except httpx.HTTPError as error:
            raise ProviderError(f"The language model failed: {error}") from None
        try:
            answer = parse(text)
        except ValueError as error:
            raise WrongAnswer(role, [fault(f"it is not JSON: {error}", wrote=text[-120:] or "nothing", fix="answer with one JSON object and nothing else")]) from None
        if role == "infographic designer":
            answer["infographics"] = answer["infographics"][:schema["properties"]["infographics"]["minItems"]]
        return checked(role, answer, schema)

    def _temperature(self, think):
        return 0.7 if self.warmth is None else self.warmth

    def _extras(self, think):
        """What a server with an OpenAI-compatible endpoint is asked besides."""
        return {"reasoning_effort": self.effort} if think else {}

    def _count(self, text):
        """How many tokens a text has, or None if the server cannot tell."""

    def _stream(self, messages, schema, attempt, think):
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
                if answer.status_code in (429, 502, 503, 504):
                    raise Unavailable(f"The language model is busy or still starting ({answer.status_code}): {message}")
                raise ProviderError(f"The language model refused the request ({answer.status_code}): {message}", permanent=answer.status_code in (401, 403, 404))
            cut = False
            for line in answer.iter_lines():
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
                raise CutOff(self.spent["answer"] if self.spent else f"up to {most}")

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

    def generate_json(self, role, prompt, schema, system="", check=lambda: None, attempt=0, think=False, waiting=lambda: None):
        self.folder.mkdir(parents=True, exist_ok=True)
        number = 1 + max([int(file.name.split(".")[0]) for file in self.folder.glob("*.json") if file.name.split(".")[0].isdigit()], default=0)
        question, reply = self.folder / f"{number:04}.json", self.folder / f"{number:04}.answer.json"
        write_json(question, {"role": role, "system": system, "prompt": prompt, "schema": schema})
        begun = time.monotonic()
        while True:
            waiting()
            if reply.exists():
                try:
                    answer = json.loads(reply.read_text(encoding="utf-8-sig"))
                    break
                except (ValueError, OSError):  # It may be half written.
                    if time.time() - reply.stat().st_mtime > 5:
                        raise WrongAnswer(role, [fault("it is not JSON", field=reply.name)]) from None
            if time.monotonic() - begun > self.patience:
                raise ProviderError(f"Nobody answered {question} in {self.patience} seconds.")
            time.sleep(0.3)
        check()
        return checked(role, answer, schema)


class FakeLlm(LlmProvider):
    """Gives answers from a file, the same every time. For tests. In "line": "*", the first line on offer is meant."""
    name = "fake"

    def __init__(self, answers, broken=()):
        self.answers, self.asked, self.broken = answers, [], list(broken)

    def generate_json(self, role, prompt, schema, system="", check=lambda: None, attempt=0, think=False, waiting=lambda: None):
        check()
        self.asked.append((role, prompt))
        if role in self.broken:  # Once for every time it is listed.
            self.broken.remove(role)
            raise ProviderError(f"The {role} is told to fail.")
        answer = self.answers[role]
        if role == "illustrator":
            answer = json.loads(json.dumps(next(a for kind, a in answer.items() if f"The kind of picture is {kind}:" in prompt)))
        else:
            answer = json.loads(json.dumps(answer[min(sum(r == role for r, _ in self.asked), len(answer)) - 1]))
        if role == "illustrator":
            lines = schema["properties"]["beats"]["items"]["anyOf"][0]["properties"]["line"]["enum"]
            for beat in answer["beats"]:
                beat["line"] = lines[0] if beat["line"] == "*" else beat["line"]
            answer = {name: answer[name] for name in schema["properties"]}
        if role == "animation director":
            parts = schema["properties"]["parts"]
            answer["parts"] = [{name: part[name] for name in parts["items"]["properties"]} for part in answer["parts"][:parts["minItems"]]]
        return checked(role, answer, schema)
