"""Voices. TtsProvider.synthesize(text, voice, speed) returns the samples and when each word is said.

Only Kokoro's stock voices are used (Apache 2.0). Nobody's voice is cloned.
"""
import base64, hashlib, io, math, re, wave
from dataclasses import dataclass, field
from pathlib import Path

from . import ProviderError, Unavailable

DURATIONS = "/encoder/Clip_output_0"  # Where Kokoro keeps the length of each sound, in steps of 25 ms.
MARKS = "\u02c8\u02cc\u02d0"  # Stress and length: no sounds of their own.
PUNCTUATION = ".,!?;:\"'()\u2014\u2026"
LEVEL = 0.1  # Average level of the speech, so that all voices are equally loud. -20 dB.


@dataclass
class Speech:
    samples: object  # Floats from -1 to 1.
    rate: int
    words: list      # {"text", "start_ms", "end_ms"}, one for each word of the text split at spaces.
    phonemes: list = field(default_factory=list)


class TtsProvider:
    name = "none"

    def synthesize(self, text, voice, speed=1.0):
        raise NotImplementedError

    def ready(self):
        """None, or what is missing."""

    def version(self):
        """Which build of the voices this is, or None if nobody can tell."""


def check_voice(voice):
    if not re.fullmatch(r"[a-z]{2}_[a-z]+", voice):
        raise ProviderError(f"\"{voice}\" is not the name of a Kokoro stock voice.", permanent=True)


class KokoroOnnx(TtsProvider):
    """Kokoro in this process. Word and sound times come from the model's own plan of how long to hold each sound."""
    name = "kokoro_onnx"

    def __init__(self, model, voices):
        self.model, self.voices, self.kokoro = Path(model), Path(voices), None

    def ready(self):
        for path in (self.model, self.voices):
            if not path.is_file():
                return f"The voice file {path} is missing. Get it with: python tools/get_kokoro.py"
        try:
            import kokoro_onnx, onnx
        except ImportError as error:
            return f"The Python package {error.name} is missing. Run: pip install -r orchestrator/requirements.txt"
        return None

    def version(self):
        from ..documents import digest
        return digest(self.model, self.voices)

    def _load(self):
        if self.kokoro:
            return
        missing = self.ready()
        if missing:
            raise ProviderError(missing, permanent=True)
        import onnx
        from kokoro_onnx import Kokoro
        timed = self.model.with_suffix(".timed.onnx")  # The same model, which also tells its plan. Made once.
        if not timed.exists():
            graph = onnx.load(self.model)
            graph.graph.node.append(onnx.helper.make_node("Identity", [DURATIONS], ["duration"]))
            graph.graph.output.append(onnx.helper.make_tensor_value_info("duration", onnx.TensorProto.FLOAT, None))
            half = timed.with_suffix(".tmp")
            onnx.save(graph, half)
            half.replace(timed)
        self.kokoro = Kokoro(str(timed), str(self.voices))

    def synthesize(self, text, voice, speed=1.0):
        check_voice(voice)
        self._load()
        if voice not in self.kokoro.voices:
            raise ProviderError(f"Kokoro has no stock voice called {voice}.", permanent=True)
        language = "en-gb" if voice[0] == "b" else "en-us"
        words = text.split()
        say = lambda what: self.kokoro.tokenizer.phonemize(what, language)
        phonemes = say(text).split()
        if len(phonemes) != len(words):  # Some short words were joined, so say each on its own.
            phonemes = ["".join(say(word).split()) for word in words]
        if not all(phonemes):
            raise ProviderError(f"Some of this cannot be spoken: {text}")
        samples, rate, sounds = self.kokoro.create_timed(" ".join(phonemes), voice, speed, language, is_phonemes=True)

        spoken = [[]]
        for sound in sounds:
            if sound.phoneme == " ":
                spoken.append([])
            else:
                spoken[-1].append(sound)
        if len(spoken) != len(words):
            raise ProviderError(f"Cannot tell the words apart in: {text}")
        ms = lambda seconds: round(seconds * 1000)
        timed_words, timed_sounds = [], []
        for word, parts in zip(words, spoken):
            real = [part for part in parts if part.phoneme not in PUNCTUATION]
            if not real:
                raise ProviderError(f"\"{word}\" cannot be spoken in: {text}")
            timed_words.append({"text": word, "start_ms": ms(real[0].start), "end_ms": max(ms(real[-1].end), ms(real[0].start) + 1)})
            start = None
            for part in real:
                if part.phoneme == "\u02d0" and timed_sounds:
                    timed_sounds[-1]["end_ms"] = ms(part.end)
                elif part.phoneme in MARKS:
                    start = part.start if start is None else start
                else:
                    timed_sounds.append({"symbol": part.phoneme, "start_ms": ms(part.start if start is None else start), "end_ms": ms(part.end)})
                    start = None
        return Speech(samples, rate, timed_words, [sound for sound in timed_sounds if sound["end_ms"] > sound["start_ms"]])


def match_words(text, pieces):
    """Gives each word of the text the times of the server's pieces, which may split off punctuation or join words."""
    plain = lambda s: re.sub(r"[^a-z0-9]", "", s.lower())
    spans, at = [], 0
    for piece in pieces:  # Where each piece is in the letters of the whole text.
        size = len(plain(piece["word"]))
        if size:
            spans.append((at, at + size, piece["start_time"], piece["end_time"]))
            at += size
    if not spans:
        raise ProviderError("The voice server gave no word times.")
    whole, words, at = max(1, sum(len(plain(w)) for w in text.split())), [], 0
    scale = spans[-1][1] / whole  # The server may write numbers as words.
    for word in text.split():
        size = max(1, len(plain(word)))
        touching = [s for s in spans if s[0] < (at + size) * scale and s[1] > at * scale] or [spans[-1]]
        start = max(round(touching[0][2] * 1000), words[-1]["end_ms"] if words else 0)
        words.append({"text": word, "start_ms": start, "end_ms": max(round(touching[-1][3] * 1000), start + 1)})
        at += len(plain(word))
    return words


class KokoroServer(TtsProvider):
    """A Kokoro-FastAPI server. Its route for word times is under /dev and may change, so pin the server's version."""
    name = "kokoro_fastapi"

    def __init__(self, endpoint, transport=None):
        import httpx
        self.endpoint = endpoint.rstrip("/")
        self.http = httpx.Client(timeout=120, transport=transport, trust_env=False)

    def ready(self):
        import httpx
        try:
            self.http.get(self.endpoint + "/v1/audio/voices").raise_for_status()
        except httpx.HTTPError as error:
            return f"No Kokoro server answers at {self.endpoint}: {error}"
        return None

    def synthesize(self, text, voice, speed=1.0):
        import httpx
        import numpy as np
        check_voice(voice)
        try:
            answer = self.http.post(self.endpoint + "/dev/captioned_speech", json={"model": "kokoro", "input": text, "voice": voice, "speed": speed, "response_format": "wav", "stream": False})
            answer.raise_for_status()
            body = answer.json()
            data = base64.b64decode(body["audio"])
        except httpx.ConnectError:
            raise Unavailable(f"No voice server answers at {self.endpoint}.") from None
        except (httpx.HTTPError, KeyError, ValueError) as error:
            raise ProviderError(f"The voice server failed: {error}") from None
        at = data.find(b"data", 12)
        if data[:4] != b"RIFF" or at < 0:
            raise ProviderError("The voice server did not send a WAV file.")
        with wave.open(io.BytesIO(data)) as file:
            rate, channels, width = file.getframerate(), file.getnchannels(), file.getsampwidth()
        if width != 2:
            raise ProviderError("The voice server sent a WAV file that is not 16-bit.")
        raw = data[at + 8:]  # Streaming servers write a wrong length into the header, so take everything.
        samples = np.frombuffer(raw[:len(raw) // (2 * channels) * 2 * channels], "<i2").reshape(-1, channels).mean(axis=1) / 32768
        return Speech(samples, rate, match_words(text, body["timestamps"]))


class FakeTts(TtsProvider):
    """Hums a tone for every word, always the same for the same text. For tests."""
    name = "fake"

    def synthesize(self, text, voice, speed=1.0):
        import numpy as np
        rate, now, words, parts = 24000, 60, [], [np.zeros(24 * 60)]
        for word in text.split():
            length = round((110 + 42 * len(re.sub(r"\W", "", word))) / speed)
            words.append({"text": word, "start_ms": now, "end_ms": now + length})
            t = np.arange(24 * length) / rate
            parts.append(0.3 * np.sin(2 * math.pi * (140 if voice.startswith("a") else 105) * t) * np.minimum(1, np.minimum(t, t[::-1]) * 60))
            pause = 220 if word[-1] in ".!?," else 25
            parts.append(np.zeros(24 * pause))
            now += length + pause
        return Speech(np.concatenate(parts), rate, words)


def save_line(folder, line_id, text, speech, provider, voice, speed):
    """Writes audio/<id>.wav and its alignment as the engine wants them, and returns the length in ms."""
    import numpy as np
    from ..documents import write_bytes, write_json
    samples = np.asarray(speech.samples, dtype=np.float64)
    loud = np.abs(samples) > 0.02
    if not loud.any():
        raise ProviderError(f"The voice said nothing for: {text}")
    samples = np.tanh(samples * (LEVEL / np.sqrt(np.mean(samples[loud] ** 2))) / 0.9) * 0.9  # Equally loud, rare peaks rounded off.
    rate = speech.rate
    whole = len(samples) // (rate // 1000) * (rate // 1000)  # So that the length is a whole number of milliseconds.
    data = np.round(samples[:whole] * 32767).astype("<i2").tobytes()
    length = whole * 1000 // rate
    for item in speech.words + speech.phonemes:
        item["start_ms"], item["end_ms"] = min(item["start_ms"], length), min(item["end_ms"], length)
    out = io.BytesIO()
    with wave.open(out, "wb") as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(rate)
        file.writeframes(data)
    alignment = {"schema_version": "1.0", "kind": "alignment", "line_id": line_id, "audio_sha256": hashlib.sha256(data).hexdigest(), "duration_ms": length,
                 "granularity": "word", "method": "provider", "words": speech.words}
    if speech.phonemes:
        alignment["phonemes"] = speech.phonemes
    alignment["voice"] = {"provider": provider, "voice_id": voice, "settings": {"speed": speed, "license": "Apache-2.0"}}
    write_bytes(Path(folder) / f"{line_id}.wav", out.getvalue())
    write_json(Path(folder) / f"{line_id}.alignment.json", alignment)
    return length


def make(settings, path):
    """The provider that the config asks for. `path` turns a configured path into a real one."""
    kind = settings["provider"]
    if kind == "kokoro_onnx":
        return KokoroOnnx(path(settings.get("model", "tools/kokoro/kokoro-v1.0.onnx")), path(settings.get("voices_file", "tools/kokoro/voices-v1.0.bin")))
    return KokoroServer(settings["endpoint"]) if kind == "kokoro_fastapi" else FakeTts()
