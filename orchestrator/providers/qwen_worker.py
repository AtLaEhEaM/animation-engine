"""Speaks lines with Qwen3-TTS. The orchestrator starts this with the Python that has the package qwen-tts, because
that package wants other versions than the rest. Reads one JSON object per line and answers with one.

Usage: python qwen_worker.py <model folder>
"""
import json, sys, wave


def main():
    answers, sys.stdout = sys.stdout, sys.stderr  # Packages print what they like, but not into the answers.

    def answer(**what):
        print(json.dumps(what), file=answers, flush=True)

    try:
        import numpy as np
        import torch
        from qwen_tts import Qwen3TTSModel
        card = torch.cuda.is_available()
        model = Qwen3TTSModel.from_pretrained(sys.argv[1], device_map="cuda:0" if card else "cpu", dtype=torch.bfloat16 if card else torch.float32, attn_implementation="sdpa")
    except Exception as error:
        return answer(error=f"{type(error).__name__}: {error}"[:400])
    answer(ready=True)
    for asked in sys.stdin:
        try:
            asked = json.loads(asked)
            torch.manual_seed(asked["seed"])
            made, rate = model.generate_custom_voice(text=asked["text"], language="English", speaker=asked["speaker"], instruct=asked["direction"])
            samples = np.clip(np.asarray(made[0], dtype=np.float64), -1, 1)
            with wave.open(asked["out"], "wb") as file:
                file.setnchannels(1), file.setsampwidth(2), file.setframerate(rate)
                file.writeframes(np.round(samples * 32767).astype("<i2").tobytes())
            answer(done=True)
        except Exception as error:
            answer(error=f"{type(error).__name__}: {error}"[:400])


if __name__ == "__main__":
    main()
