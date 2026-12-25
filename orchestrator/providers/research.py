"""Where facts come from: your own notes, then Wikipedia if it is allowed. Returns documents to read, not facts."""
import re, time
from pathlib import Path

import httpx

COMMON = set("a an and are as at be by do does for from how in into is it its of on or that the their this to vs what when where which why with work works you your explain about between".split())
AGENT = "animation-engine/1.0 (local video tool)"


def words_of(text):
    return {w.rstrip("s") for w in re.findall(r"[a-z0-9+#]{2,}|c\b", text.lower())} - COMMON


def from_notes(folder, topic, most=2, length=6000):
    """The notes that share the most words with the topic. A note's name and first lines count most."""
    wanted, found = words_of(topic), []
    for path in sorted(Path(folder).rglob("*")) if Path(folder).is_dir() else []:
        if path.suffix.lower() not in (".md", ".txt") or path.name.lower() == "readme.md":
            continue
        text = path.read_text("utf-8", errors="replace")
        top = wanted & words_of(path.stem + " " + text[:200])
        if len(top) >= min(2, len(wanted)) > 0:  # One word in common says little, unless the topic is one word.
            found.append((-3 * len(top) - len(wanted & words_of(text)), path.name, {"title": path.stem.replace("_", " "), "location": "notes/" + path.relative_to(folder).as_posix(), "text": text[:length]}))
    return [each[2] for each in sorted(found, key=lambda f: f[:2])[:most]]


def from_wikipedia(topic, most=2, length=6000, transport=None):
    """The openings of the articles that match the topic best. Nothing about the user is sent, only the topic."""
    with httpx.Client(base_url="https://en.wikipedia.org", headers={"User-Agent": AGENT}, timeout=20, follow_redirects=True, transport=transport) as http:
        query = {"action": "query", "format": "json", "formatversion": 2, "generator": "search", "gsrsearch": topic, "gsrlimit": most + 1, "prop": "info|pageprops", "inprop": "url"}
        first = http.get("/w/api.php", params=query)
        first.raise_for_status()
        pages = sorted(first.json().get("query", {}).get("pages", []), key=lambda p: p.get("index", 99))
        out = []
        for page in [p for p in pages if "disambiguation" not in p.get("pageprops", {})][:most]:
            answer = http.get("/w/api.php", params={"action": "query", "format": "json", "formatversion": 2, "prop": "extracts", "explaintext": 1, "pageids": page["pageid"]})
            answer.raise_for_status()
            text = answer.json()["query"]["pages"][0].get("extract", "")
            if text:
                out.append({"title": page["title"], "location": page.get("fullurl", f"https://en.wikipedia.org/?curid={page['pageid']}"), "text": text[:length]})
        return out


class Research:
    waits = (2, 6)  # Seconds between the tries.

    def __init__(self, settings, home, transport=None):
        self.provider, self.notes, self.transport = settings.get("provider", "none"), Path(home) / settings.get("notes", "notes"), transport

    def documents(self, topic):
        """Documents and a list of what did not work. No documents is not an error."""
        found, trouble = from_notes(self.notes, topic), []
        if self.provider == "wikipedia" and len(found) < 2:
            for wait in (*self.waits, None):  # Without documents the facts are worse, so one lost connection is no reason to give up.
                try:
                    found += from_wikipedia(topic, 2 - len(found), transport=self.transport)
                    break
                except (httpx.HTTPError, KeyError, ValueError) as error:
                    if wait is None:
                        trouble.append(f"Wikipedia could not be read ({type(error).__name__}).")
                    else:
                        time.sleep(wait)
        return found, trouble
