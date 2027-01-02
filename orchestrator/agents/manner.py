"""How a line is said: loud, whispered or normal, and the direction for a voice that can act.

The writer gives every line a feeling and a note such as "whispering, leaning in". Code turns them into a direction
in plain words, because the same words then always give the same voice.
"""
import re

SHOUT, WHISPER = re.compile(r"shout|yell|scream|bellow|roar"), re.compile(r"whisper|under (?:his|her|their) breath|mutter|hush")
FEELINGS = {
    "neutral": "calmly and clearly", "happy": "warmly, with a smile", "excited": "with great excitement and joy, fast and bright", "confused": "puzzled, with a rising voice", "worried": "nervously, a little too fast",
    "angry": "angrily, with a hard, tense voice", "annoyed": "annoyed, with a sharp edge", "surprised": "very surprised, with a high voice", "shocked": "shocked, almost out of breath", "panicked": "in panic, fast and high",
    "smug": "in a smug, amused tone, slowly, with a hidden smile", "satisfied": "content and relaxed", "sad": "very sadly, slowly, with a falling voice", "exhausted": "tired and worn out, slowly, with little energy", "focused": "with full attention, precisely", "skeptical": "with doubt, slowly"}
COLORS = re.compile(r"\b(?:red|yellow|purple|green)\b,?\s*", re.I)  # Moods of the octopus, which mean nothing to an actor.
LOUDNESS = {"shout": 1.4, "normal": 1.0, "whisper": 0.55}  # Against the usual level of speech.


def volume(line):
    note = line.get("annotation", "").lower()
    if WHISPER.search(note):
        return "whisper"
    return "shout" if SHOUT.search(note) or line.get("expression") == "panicked" and line["text"].rstrip().endswith("!") else "normal"


def direction(line):
    """What a director would tell the actor."""
    how = {"shout": "Shout at the top of your voice, ", "whisper": "Whisper very quietly and breathily, like sharing a secret, ", "normal": "Speak "}[volume(line)]
    note = COLORS.sub("", re.sub(r"[^\w ,'-]", "", line.get("annotation", ""))).strip(" ,")
    return how + FEELINGS.get(line.get("expression"), "naturally") + "." + (f" The mood: {note}." if note else "")
