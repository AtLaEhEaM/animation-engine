"""Checks of the preview and of the finished video (SPEC.md section 13.2). Each result says what was measured, what
was expected and, if it can be told, which chunk is to blame."""
import json, re, subprocess

from ..documents import utc_now
from . import pace

EXPECTED = {"wide": (1920, 1080), "vertical": (1080, 1920)}
PICTURE = {"W_OUTSIDE_SAFE_AREA": "safe_area", "W_TEXT_TOO_SMALL": "text_size", "W_CHARACTER_COVERS_CONTENT": "nothing_covered", "W_LONG_STILL": "no_frozen_picture"}


def probe(ffprobe, video):
    out = subprocess.run([ffprobe, "-v", "error", "-show_streams", "-show_format", "-of", "json", str(video)], capture_output=True, timeout=120)
    if out.returncode:
        raise ValueError(out.stderr.decode(errors="replace").strip() or "FFprobe cannot read the file.")
    return json.loads(out.stdout)


def steady(picture):
    """30 frames a second all the way. The average may be a hair off, because joining chunks rounds their lengths: 4377600/145919 is 0.3 ms in 47.5 s."""
    frames, _, seconds = picture.get("avg_frame_rate", "").partition("/")
    return picture.get("r_frame_rate") == "30/1" and abs(int(frames or 0) / (int(seconds or 0) or 1) - 30) < 0.003


def black_parts(ffmpeg, video):
    """Start and end of black pictures, in ms."""
    out = subprocess.run([ffmpeg, "-hide_banner", "-nostats", "-i", str(video), "-an", "-vf", "scale=320:-2,blackdetect=d=0.03:pic_th=0.99:pix_th=0.02", "-f", "null", "-"], capture_output=True, timeout=600)
    if out.returncode:
        raise ValueError("FFmpeg cannot decode the file.")
    return [(round(float(a) * 1000), round(float(b) * 1000)) for a, b in re.findall(r"black_start:([\d.]+) black_end:([\d.]+)", out.stderr.decode(errors="replace"))]


class Checks:
    def __init__(self, chunks):
        self.chunks, self.list = chunks, []

    def chunk_at(self, ms):
        return next((c["id"] for c in self.chunks if c["start_ms"] <= ms < c["end_ms"]), self.chunks[-1]["id"])

    def add(self, id, group, passed, measured=None, expected=None, ms=None):
        out = {"id": id, "group": group, "passed": bool(passed)}
        out.update({k: v for k, v in (("measured", measured), ("expected", expected)) if v is not None})
        if ms is not None:
            out["chunk_id"] = self.chunk_at(ms)
        self.list.append(out)


def inspect(video, result, warnings, project, timeline, resolved, script, review, storyboard, ffmpeg, ffprobe, scale=1.0):
    """All checks. `result` is the render's data, `warnings` what the engine warned about, `resolved` its timeline.resolve."""
    checks = Checks(timeline["chunks"])
    width, height = (round(v * scale) for v in EXPECTED[storyboard.get("format", "wide")])

    # Technical
    found = probe(ffprobe, video)
    streams = {s["codec_type"]: s for s in found["streams"]}
    picture = streams.get("video", {})
    checks.add("picture_size", "technical", (picture.get("width"), picture.get("height")) == (width, height), f"{picture.get('width')}x{picture.get('height')}", f"{width}x{height}")
    checks.add("frame_rate", "technical", steady(picture), f"{picture.get('r_frame_rate')}, {picture.get('avg_frame_rate')} on average", "30/1")
    checks.add("streams", "technical", (picture.get("codec_name"), streams.get("audio", {}).get("codec_name")) == ("h264", "aac"), ", ".join(s.get("codec_name", "?") for s in found["streams"]), "h264, aac")
    length, allowed = round(float(found["format"]["duration"]) * 1000), pace.of(storyboard)
    checks.add("duration", "technical", allowed.shortest <= length <= allowed.longest + 50, length, f"{allowed.shortest} to {allowed.longest} ms")
    fades = [(s["start_ms"], s["start_ms"] + s["transition_in"]["duration_ms"]) for s in timeline["shots"] if s.get("transition_in", {}).get("type") == "fade_black"]
    black = [(a, b) for a, b in black_parts(ffmpeg, video) if not any(a >= x - 50 and b <= y + 50 for x, y in fades)]
    checks.add("no_black_picture", "technical", not black, len(black), 0, black[0][0] if black else None)
    sound = result["audio"]
    checks.add("loudness", "technical", not sound["silent"] and abs(sound["loudness_lufs"] + 14) <= 1, sound.get("loudness_lufs"), "-14 +/- 1 LUFS")
    checks.add("true_peak", "technical", not sound["silent"] and sound["true_peak_db"] <= -0.95, sound.get("true_peak_db"), "at most -1 dBTP")

    # Animation: what the engine saw in the finished pictures
    for code, name in PICTURE.items():
        seen = [w for w in warnings if w["code"] == code]
        if not seen:
            checks.add(name, "technical" if code == "W_LONG_STILL" else "animation", True)
        for warning in seen:
            checks.add(name, "technical" if code == "W_LONG_STILL" else "animation", False, warning["message"], "no warning", warning.get("time_ms", 0))
    clips = {clip["id"]: clip for clip in resolved["clips"]}
    spoken = {line["id"]: line for line in resolved["audio"]["dialogue"]}
    frame = 1000 / 30
    late = [line for line, said in spoken.items() if f"{line}_talk" not in clips or abs(clips[f"{line}_talk"]["start_ms"] - said["start_ms"]) > frame or abs(clips[f"{line}_talk"]["end_ms"] - said["end_ms"]) > frame]
    checks.add("speech_sync", "animation", not late, ", ".join(late) or "in time", "within one frame", spoken[late[0]]["start_ms"] if late and late[0] in spoken else None)
    end = resolved["duration_ms"]
    over = [clip["id"] for clip in resolved["clips"] if clip["end_ms"] > end]
    last = timeline["shots"][-1]
    unfinished = over + ([last["id"]] if last["start_ms"] + last.get("transition_in", {}).get("duration_ms", 0) > end else [])
    checks.add("all_finished", "animation", not unfinished, ", ".join(unfinished) or "all", "nothing runs past the end")

    # Content
    wanted, said = [(l["id"], l["speaker"], l["text"]) for l in script["lines"]], [(l["id"], l["speaker"], l["text"]) for l in sorted(timeline["audio"]["dialogue"], key=lambda l: spoken[l["id"]]["start_ms"])]
    checks.add("all_lines_once", "content", wanted == said, len(said), len(wanted))
    accuracy = next((c for c in review["checks"] if c["id"] == "accuracy"), {"passed": False})
    checks.add("claims", "content", accuracy["passed"] and review["script_revision"] == script["revision"], accuracy.get("notes", "not reviewed"), "the reviewer found no contradiction with the fact sheet")
    final = max(spoken.values(), key=lambda line: line["end_ms"])
    checks.add("conclusion", "content", re.search(r"[.!?]\"?$", script["lines"][-1]["text"]) and end - final["end_ms"] >= 300 and final["end_ms"] > timeline["chunks"][-1]["start_ms"], end - final["end_ms"], "a complete last line, 300 ms or more before the end")
    return checks.list


def report(checks, video, warnings):
    return {"schema_version": "1.0", "kind": "qa_report", "video": video, "checked_at": utc_now(), "passed": all(c["passed"] for c in checks), "checks": checks, "warnings": warnings}
