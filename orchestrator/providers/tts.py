"""Voices. TtsProvider.synthesize(text, voice, speed, direction, take) returns the samples and when each word is said.

The text is what the captions show. The voices get it as it is said (spoken.py), and the times are those of the shown words.

Only the stock voices of Kokoro and Qwen3-TTS are used (both Apache 2.0). Nobody's voice is cloned.
"""
import base64, hashlib, io, json, math, os, queue, re, subprocess, tempfile, threading, wave
from dataclasses import dataclass, field
from pathlib import Path

from . import ProviderError, Unavailable
from .spoken import shown, spoken_words

DURATIONS = "/encoder/Clip_output_0"  # Where Kokoro keeps the length of each sound, in steps of 25 ms.
MARKS = "\u02c8\u02cc\u02d0"  # Stress and length: no sounds of their own.
PUNCTUATION = ".,!?;:\"'()\u2014\u2026"
PATIENCE = 900  # Seconds for one line, or for loading. Without a graphics card a long line takes minutes.
LEVEL = 0.1  # Average level of the speech, so that all voices are equally loud. -20 dB.


@dataclass
class Speech:
    samples: object  # Floats from -1 to 1.
    rate: int
    words: list      # {"text", "start_ms", "end_ms"}, one for each word of the text split at spaces.
    phonemes: list = field(default_factory=list)


class TtsProvider:
    name = "none"

    def synthesize(self, text, voice, speed=1.0, direction="", take=0):
        """`direction` is for voices that act. Another `take` is the same line said a little differently."""
        raise NotImplementedError

    def ready(self):
        """None, or what is missing."""

    waiting = staticmethod(lambda: None)  # Called while a program works on a line. May raise to give up.

    def build(self, voice):
        """What tells this build of the voices from others, for the production report. May be empty."""
        return {}

    def name_of(self, voice):
        """Who speaks with this voice."""
        return self.name

    def acts(self, voice):
        """Whether this voice follows a direction, such as "whisper"."""
        return False

    def release(self):
        """Gives back the graphics card's memory."""


def varied(speed, take):
    """The voices that do not act say a line always in the same way. So a new take is a little faster or slower."""
    return min(2.0, max(0.5, speed * (1, 1.03, 0.97, 1.05, 0.95)[take % 5]))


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

    def build(self, voice):
        from ..documents import digest
        return {"sha256": digest(self.model, self.voices)}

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

    def synthesize(self, text, voice, speed=1.0, direction="", take=0):
        import numpy as np
        check_voice(voice)
        self._load()
        if voice not in self.kokoro.voices:
            raise ProviderError(f"Kokoro has no stock voice called {voice}.", permanent=True)
        language = "en-gb" if voice[0] == "b" else "en-us"
        forms = spoken_words(text)
        words = " ".join(forms).split()
        say = lambda what: self.kokoro.tokenizer.phonemize(what, language)
        phonemes = say(" ".join(words)).split()
        if len(phonemes) != len(words):  # Some short words were joined, so say each on its own.
            phonemes = ["".join(say(word).split()) for word in words]
        if not all(phonemes):
            raise ProviderError(f"Some of this cannot be spoken: {text}")
        style = self.kokoro.voices[voice]  # One row for every length of a text. A neighbour is the same voice in another mood, for another take.
        if take:
            style = style[(np.arange(len(style)) + 12 * take) % len(style)]
        samples, rate, sounds = self.kokoro.create_timed(" ".join(phonemes), style, varied(speed, take), language, is_phonemes=True)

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
        return Speech(samples, rate, shown(text, forms, timed_words), [sound for sound in timed_sounds if sound["end_ms"] > sound["start_ms"]])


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

    def synthesize(self, text, voice, speed=1.0, direction="", take=0):
        import httpx
        import numpy as np
        check_voice(voice)
        forms = spoken_words(text)
        said = " ".join(forms)
        try:
            answer = self.http.post(self.endpoint + "/dev/captioned_speech", json={"model": "kokoro", "input": said, "voice": voice, "speed": varied(speed, take), "response_format": "wav", "stream": False})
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
        return Speech(samples, rate, shown(text, forms, match_words(said, body["timestamps"])))


SPEAKERS = {"qw_aiden": "Aiden", "qw_ryan": "Ryan", "qw_dylan": "Dylan", "qw_fu": "Uncle_Fu"}
PAUSE = 0.32  # Seconds of silence in a line. The acting voices like to wait much longer.


def tightened(samples, rate):
    """The recording without silence around it and with shorter pauses in it."""
    import numpy as np
    hop = rate // 100
    count = len(samples) // hop
    if not count:
        return samples
    loud = np.sqrt((samples[:count * hop].reshape(count, hop) ** 2).mean(axis=1))
    said = np.flatnonzero(loud > max(0.0015, 0.03 * np.percentile(loud, 98)))
    if not len(said):
        return samples
    parts, last = [], max(0, said[0] - 6)
    for here, after in zip(said, said[1:]):
        if after - here > PAUSE * 100:
            half = round(PAUSE * 50)
            parts.append(samples[last * hop:(here + half) * hop])
            last = after - half
    parts.append(samples[last * hop:(said[-1] + 12) * hop])
    return np.concatenate(parts)


def stretched(samples, rate, speed):
    """The recording faster or slower, with the same pitch: pieces of 40 ms, each laid where it continues the one before best."""
    import numpy as np
    if abs(speed - 1) < 0.005:
        return samples
    size, reach = rate // 25, rate // 100
    hop = size // 2
    window = np.hanning(size + 1)[:size]
    padded = np.concatenate([np.zeros(reach), samples, np.zeros(size + hop + reach)])
    count = max(1, math.ceil(len(samples) / speed / hop))
    out, last = np.zeros(count * hop + size), None
    for i in range(count):
        at = reach + min(len(samples), round(i * hop * speed))
        if last is not None:
            goes_on = padded[last + hop:last + hop + size]
            at += int(np.argmax(np.correlate(padded[at - reach:at + reach + size], goes_on, "valid"))) - reach
        out[i * hop:i * hop + size] += padded[at:at + size] * window
        last = at
    return out[:round(len(samples) / speed)]


class QwenTts(TtsProvider):
    """Qwen3-TTS: voices that act. It runs as a program of its own, only while there are lines to say, because the
    graphics card has no room for it beside the language model. `guide` is a Kokoro that says every line too, from
    which the word times are taken."""
    name = "qwen3_tts"

    def __init__(self, python, model, guide):
        self.python, self.model, self.guide, self.process = python, model, guide, None

    def acts(self, voice):
        return True

    def ready(self):
        if not self.python or not self.model:
            return "The expressive voices are not installed. Set tts.expressive in config.json, or choose another voice on the Characters page."
        for what in (self.python, self.model):
            if not Path(what).exists():
                return f"The expressive voices need {what}, which does not exist."
        return self.guide.ready()

    def _answer(self, seconds):
        answer, silent = None, 0
        while silent < seconds:
            try:
                answer = self.answers.get(timeout=0.5)
                break
            except queue.Empty:
                silent += 0.5  # Counted waits, not the clock: the computer may have slept.
                self.waiting()
        if answer is None:
            self.release()
            raise ProviderError("The expressive voices stopped answering.")
        if "error" in answer:
            raise ProviderError(f"The expressive voices failed: {answer['error']}")
        return answer

    def _start(self):
        if self.process and self.process.poll() is None:
            return
        missing = self.ready()
        if missing:
            raise ProviderError(missing, permanent=True)
        self.process = subprocess.Popen([str(self.python), str(Path(__file__).with_name("qwen_worker.py")), str(self.model)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, encoding="utf-8",
                                        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        if os.name == "nt":
            from .local_model import die_with_us
            self.close_job = die_with_us(self.process)
        self.answers = queue.Queue()

        def listen(process, answers):
            for line in process.stdout:
                if line.startswith("{"):
                    answers.put(json.loads(line))
            answers.put(None)
        threading.Thread(target=listen, args=(self.process, self.answers), daemon=True).start()
        try:
            self._answer(PATIENCE)
        except ProviderError:
            self.release()
            raise

    def release(self):
        process, self.process = self.process, None
        if process:
            process.kill()
            process.wait()

    def synthesize(self, text, voice, speed=1.0, direction="", take=0):
        import numpy as np
        from .align import aligned
        if voice not in SPEAKERS:
            raise ProviderError(f"There is no expressive voice called {voice}.", permanent=True)
        self._start()
        known, best = self.guide.synthesize(text, "am_michael"), None
        usual = known.words[-1]["end_ms"] - known.words[0]["start_ms"]
        with tempfile.TemporaryDirectory() as folder:
            for seed in range(1000 + 10 * take, 1003 + 10 * take):
                out = Path(folder) / f"{seed}.wav"
                self.process.stdin.write(json.dumps({"text": " ".join(spoken_words(text)), "speaker": SPEAKERS[voice], "direction": direction or "Speak naturally.", "seed": seed, "out": str(out)}) + "\n")
                self.process.stdin.flush()
                self._answer(PATIENCE)
                with wave.open(str(out)) as file:
                    rate, samples = file.getframerate(), np.frombuffer(file.readframes(file.getnframes()), "<i2") / 32768
                samples = tightened(samples, rate)
                away = abs(math.log(max(1, len(samples) * 1000 / rate) / usual))
                if best is None or away < best[0]:
                    best = away, samples, rate
                if away < math.log(1.9):  # Now and then such a model says half of the line, or goes on and on.
                    break
        _, samples, rate = best
        samples = stretched(samples, rate, speed)  # The model knows no speed.
        words = aligned(known.samples, known.rate, known.words, samples, rate)
        return Speech(samples, rate, words, aligned(known.samples, known.rate, known.phonemes, samples, rate))


class Voices(TtsProvider):
    """The stock voices and the ones that act, by the name of the voice."""

    def __init__(self, stock, acting):
        self.stock, self.acting, self.name = stock, acting, stock.name

    def of(self, voice):
        return self.acting if voice.startswith("qw_") else self.stock

    def ready(self):
        return self.stock.ready()

    def name_of(self, voice):
        return self.of(voice).name

    def acts(self, voice):
        return self.of(voice).acts(voice)

    def release(self):
        self.acting.release()

    def build(self, voice):
        return self.of(voice).build(voice)

    @property
    def waiting(self):
        return self.acting.waiting

    @waiting.setter
    def waiting(self, value):
        self.acting.waiting = value

    def synthesize(self, text, voice, speed=1.0, direction="", take=0):
        return self.of(voice).synthesize(text, voice, speed, direction, take)


class FakeTts(TtsProvider):
    """Hums a tone for every word, always the same for the same text. For tests."""
    name = "fake"

    def synthesize(self, text, voice, speed=1.0, direction="", take=0):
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


def save_line(folder, line_id, text, speech, provider, voice, speed, loudness=1.0):
    """Writes audio/<id>.wav and its alignment as the engine wants them, and returns the length in ms."""
    import numpy as np
    from ..documents import write_bytes, write_json
    samples = np.asarray(speech.samples, dtype=np.float64)
    loud = np.abs(samples) > min(0.02, 0.1 * np.abs(samples).max())
    loud &= np.abs(samples) > 0.002
    if not loud.any():
        raise ProviderError(f"The voice said nothing for: {text}")
    samples = np.tanh(samples * (LEVEL * loudness / np.sqrt(np.mean(samples[loud] ** 2))) / 0.9) * 0.9  # Equally loud, rare peaks rounded off.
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
                 "granularity": "word", "method": "forced_alignment" if provider == QwenTts.name else "provider", "words": speech.words}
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
        stock, more = KokoroOnnx(path(settings.get("model", "tools/kokoro/kokoro-v1.0.onnx")), path(settings.get("voices_file", "tools/kokoro/voices-v1.0.bin"))), settings.get("expressive", {})
        return Voices(stock, QwenTts(*(path(more[key]) if more.get(key) else None for key in ("python", "model")), stock))
    return KokoroServer(settings["endpoint"]) if kind == "kokoro_fastapi" else FakeTts()
