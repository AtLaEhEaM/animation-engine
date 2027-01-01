"""What a person can choose for a video: its kind, who is in it, how long it is, its colours, music and language.

Without any choice a video is what it always was: the roast, in which Lord Octavius accuses Balthazar of something, about a
minute long. agents/writer.py writes that one. Every other kind is only described here, and agents/freeform.py writes it.
"""

DEFAULT_LENGTH = 50000  # In ms. "About a minute": from 40 to 75 seconds.
SHORTEST, LONGEST, LONGEST_ROAST = 20000, 300000, 90000

# label and about: for people. true: what it says has to be facts. cards: infographics fit. cast: who is in it if nobody chooses.
# task, opening, middle and ending: what the writer is told.
KINDS = {
    "roast": {"label": "Absurd accusation", "about": "You did something silly, this is the absurd disaster, and this is how to avoid it", "true": True, "cards": True, "cast": "both"},
    "explainer": {"label": "Explanation", "about": "How something works, clearly and calmly", "true": True, "cards": True, "cast": "both",
                  "task": "It explains one thing so well that somebody who never heard of it could explain it to a friend.",
                  "opening": "a surprising fact or a question about the thing that one wants answered", "middle": "one step of understanding after the other, each built on the one before, with the real parts and their real names", "ending": "the answer in one sentence"},
    "story": {"label": "Story", "about": "An invented story with people, trouble and an ending", "true": False, "cards": False, "cast": "narrator",
              "task": "It tells an invented story with somebody who wants something, something in the way, a turn that nobody expects, and an end that follows from it.",
              "opening": "the middle of a moment in which something is already wrong", "middle": "what happens next, and why. Each scene changes something, and it gets harder before it gets better", "ending": "how it ends, and what is different now"},
    "history": {"label": "True story", "about": "Something that really happened: history, a life, a crime, a discovery", "true": True, "cards": True, "cast": "narrator",
                "task": "It tells what really happened, as a gripping story, in the order in which it happened.",
                "opening": "the most dramatic moment, with the place and the time", "middle": "what led to it and what followed, with the real people, places and years, and why they did it", "ending": "how it ended and what is left of it today"},
    "list": {"label": "List", "about": "The best, strangest or worst of something, one after the other", "true": True, "cards": False, "cast": "narrator",
             "task": "It counts down a list. Every entry is a different thing with one fact that makes people stop.",
             "opening": "what is counted, and a promise about number one", "middle": "one entry in each scene, which begins with its number and its name. The numbers count down to one, and the strongest comes last", "ending": "a short last thought about number one"},
    "howto": {"label": "Instructions", "about": "How to do or make something, step by step", "true": True, "cards": True, "cast": "octopus",
              "task": "It shows how to do something, so that the viewer can do it right afterwards.",
              "opening": "what comes out at the end, and why it is worth it", "middle": "one step in each scene, in the right order: what to take, what to do, how much or how long, and how to see that it is right. Say the mistake that most people make where they make it", "ending": "the finished thing, and one tip"},
    "product": {"label": "Product clip", "about": "Shows a product, an app, a shop or an event", "true": True, "cards": False, "cast": "narrator",
                "task": "It makes people want something, honestly. Say only what the notes and wishes say about it: no invented features, prices, numbers, prizes or customers.",
                "opening": "the everyday annoyance that it ends, or the nicest moment with it", "middle": "one benefit in each scene: what it does for the viewer, and how that looks", "ending": "the name of it, and what to do now"},
    "news": {"label": "News and opinion", "about": "What is going on, what it means, and both sides of it", "true": True, "cards": True, "cast": "octopus",
             "task": "It tells what is going on and what it means for the viewer, and is fair to both sides. What is an opinion is called one.",
             "opening": "the news itself, in one sentence", "middle": "what happened, why, who is for and against it, and what it changes", "ending": "what to watch for next"},
    "own": {"label": "My own kind", "about": "Anything else: you describe it in your own words", "true": False, "cards": False, "cast": "both",
            "task": "A person described what kind of video it is. Their words decide everything about its form.",
            "opening": "whatever pulls the viewer in at once and fits this kind of video", "middle": "what this kind of video needs, one idea in each scene", "ending": "an end that feels like one"}}
CASTS = {"both": "Balthazar and Octavius talk", "octopus": "Octavius alone", "balthazar": "Balthazar alone", "narrator": "Only a voice and pictures, no characters"}
MUSIC = {"upbeat": "Upbeat", "none": "None"}
LENGTHS = {30000: "30 seconds", DEFAULT_LENGTH: "About a minute", 90000: "1½ minutes", 120000: "2 minutes", 180000: "3 minutes", 300000: "5 minutes"}


def name_of(brief):
    return brief.get("kind", "roast")


def kind_of(brief):
    return KINDS[name_of(brief)]


def cast_of(brief):
    return brief.get("cast") or kind_of(brief)["cast"]


def swears(brief):
    """Swearing belongs to the roast. Anywhere else a person has to ask for it."""
    return brief.get("swearing", name_of(brief) == "roast")


def facts_count(brief):
    """Whether what it says has to be true."""
    return brief.get("true", kind_of(brief)["true"])


def length_of(brief):
    return brief.get("target_duration_ms", DEFAULT_LENGTH)


def choices():
    """For the page on which a video is ordered."""
    return {"kinds": [{"id": id, **{key: each[key] for key in ("label", "about", "true", "cast")}} for id, each in KINDS.items()], "casts": [{"id": id, "label": label} for id, label in CASTS.items()],
            "music": [{"id": id, "label": label} for id, label in MUSIC.items()], "lengths": [{"ms": ms, "label": label} for ms, label in LENGTHS.items()], "default_length": DEFAULT_LENGTH, "longest_roast": LONGEST_ROAST}


def wrong(brief):
    """What does not go together, in words for people."""
    out = []
    if name_of(brief) == "roast":
        if length_of(brief) > LONGEST_ROAST:
            out.append(f"An absurd accusation is funny for {LONGEST_ROAST // 1000} seconds at most. Choose a shorter length or another kind of video.")
        if cast_of(brief) != "both":
            out.append("An absurd accusation needs both characters. Choose another kind of video for one character or only a voice.")
    if name_of(brief) == "own" and not brief.get("form", "").strip():
        out.append("Describe your own kind of video, for example: a bedtime story told by a pirate.")
    return out
