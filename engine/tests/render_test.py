"""Makes real videos: whole renders, reuse, a kill and a resume, one chunk again, cancelling (SPEC.md section 12).

Usage: python render_test.py <animator>        Skipped without FFmpeg, unless AE_REQUIRE_FFMPEG is set.
"""
import json, os, shutil, subprocess, sys, tempfile, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
PROGRAM = sys.argv[1]
OWN = ROOT / "tools/ffmpeg/bin"
FFMPEG = next((str(p) for p in (OWN / "ffmpeg.exe", OWN / "ffmpeg") if p.exists()), None) or shutil.which("ffmpeg")
if not FFMPEG:
    assert not os.environ.get("AE_REQUIRE_FFMPEG"), "FFmpeg is missing"
    print("skipped: no FFmpeg")
    sys.exit(0)
FFPROBE = str(Path(FFMPEG).with_name("ffprobe" + Path(FFMPEG).suffix))
BASE = [PROGRAM, "--home", str(ROOT), "--renderer", "cpu"]


def run(*args, code=0):
    done = subprocess.run([*BASE, *map(str, args)], capture_output=True, timeout=600)
    assert done.returncode == code, f"{args}: exit {done.returncode}, expected {code}\n{done.stdout.decode()}\n{done.stderr.decode()}"
    for line in done.stderr.decode().splitlines():
        json.loads(line)  # Logs are JSON, one object per line.
    return json.loads(done.stdout.decode("utf-8"))


def frames(video):
    """A hash of every decoded picture, with its time."""
    out = subprocess.run([FFMPEG, "-loglevel", "error", "-i", str(video), "-map", "0:v", "-f", "framemd5", "-"], capture_output=True, check=True).stdout.decode()
    lines = [line.split(",") for line in out.splitlines() if not line.startswith("#")]
    return [(int(line[2]), line[5].strip()) for line in lines]


def states(result):
    return [chunk["state"] for chunk in result["data"]["chunks"]]


def hashes(result):
    return [chunk["frames_hash"] for chunk in result["data"]["chunks"]]


with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temporary:
    work = Path(temporary) / "work space \u0627\u0631\u062f\u0648 100% 'q'"
    skip = shutil.ignore_patterns("previews", "final", ".animator", "mix.wav")
    first, second = work / "first", work / "second"
    for folder in (first, second):
        shutil.copytree(ROOT / "examples/pointer_demo", folder, ignore=skip)

    # A whole video
    whole = run("render", "preview", first)
    names = [output["path"] for output in whole["outputs"]]
    assert names == ["previews/preview_001.mp4", "audio/mix.wav", "previews/preview_001.srt", "previews/preview_001.vtt"], names
    pictures = frames(first / names[0])
    assert [time for time, _ in pictures] == [i * (pictures[1][0] - pictures[0][0]) for i in range(360)], "frames are not evenly spaced"
    assert states(whole) == ["completed"] * 3 and whole["data"]["audio"] == {"silent": True}
    assert "forty-two." in (first / names[2]).read_text("utf-8")

    # Nothing changed: nothing is drawn, and the result is the same. Every preview keeps its number.
    again = run("render", "preview", first)
    assert states(again) == ["cached"] * 3 and again["data"]["frames_reused"] == 360 and hashes(again) == hashes(whole)
    assert again["outputs"][0]["path"] == "previews/preview_002.mp4" and frames(first / "previews/preview_002.mp4") == pictures

    # Killed in the middle, then started again
    process = subprocess.Popen([*BASE, "render", "preview", str(second), "--workers", "1"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    segments = second / ".animator/cache/segments"
    deadline = time.time() + 120
    while time.time() < deadline and process.poll() is None:
        if len(list(segments.glob("*.json"))) == 1 and list(segments.glob("*.part")):
            break
        time.sleep(0.01)
    assert process.poll() is None, "the render ended before it could be killed"
    process.kill()  # No chance to clean up.
    process.wait()
    assert not (second / "previews").exists() or not list((second / "previews").glob("*.mp4"))
    left = run("render", "inspect", second)["data"]
    assert left["running"] is False and left["status"]["state"] == "rendering", left
    time.sleep(0.5)  # Its encoder notices and ends.
    resumed = run("render", "preview", second)
    assert states(resumed)[0] == "cached" and "completed" in states(resumed), states(resumed)
    assert hashes(resumed) == hashes(whole) and frames(second / "previews/preview_001.mp4") == pictures, "a resumed render differs"
    assert not list(segments.glob("*.part")), "unfinished segments are left"

    # A damaged segment is noticed and made again.
    victim = sorted(segments.glob("*.mp4"))[0]
    victim.write_bytes(victim.read_bytes()[:-100])
    assert sorted(states(run("render", "preview", second))) == ["cached", "cached", "completed"]

    # A change in one chunk costs that chunk.
    path = first / "timeline/timeline.json"
    timeline = json.loads(path.read_text("utf-8"))
    for clip in timeline["clips"]:
        if clip["id"] == "b_react":
            clip["params"]["kind"] = "annoyed"
    path.write_text(json.dumps(timeline), encoding="utf-8")
    assert states(run("render", "preview", first)) == ["cached", "cached", "completed"]
    shutil.copy(ROOT / "examples/pointer_demo/timeline/timeline.json", path)

    # One chunk alone, and one drawn again
    alone = run("render", "preview", first, "--chunk", "chunk_02")
    assert alone["data"]["frames"] == 120 and alone["outputs"][0]["path"].endswith("_chunk_02.mp4")
    assert [picture for _, picture in frames(first / alone["outputs"][0]["path"])] == [picture for _, picture in pictures[96:216]]
    redone = run("render", "chunk", first, "chunk_02", "--profile", "preview")
    assert states(redone) == ["cached", "completed", "cached"] and hashes(redone) == hashes(whole)

    # The finished video
    final = run("render", "final", first)
    assert final["outputs"][0]["path"] == "final/video.mp4" and final["data"]["width"] == 1920
    streams = final["data"]["streams"]
    assert streams["video"]["profile"] == "High" and streams["video"]["nb_read_packets"] == "360", streams
    run("render", "final", first)  # Replaces it.

    # A vertical project, half the size
    tall = work / "tall"
    shutil.copytree(ROOT / "examples/vertical_demo", tall, ignore=skip)
    upright = run("render", "preview", tall, "--chunk", json.loads((tall / "timeline/timeline.json").read_text("utf-8"))["chunks"][0]["id"])["data"]
    assert (upright["width"], upright["height"]) == (540, 960), upright

    # The finished 52-second project with voices and music, all of it
    loud = work / "loud"
    shutil.copytree(ROOT / "examples/memory_leak", loud, ignore=skip)
    film = run("render", "preview", loud)["data"]
    assert film["frames"] == 1560 and film["streams"]["audio"]["duration"].startswith("52.0"), film
    sound = film["audio"]
    assert abs(sound["loudness_lufs"] + 14) < 0.2 and sound["true_peak_db"] <= -0.95, sound

    # Cancelling
    process = subprocess.Popen([*BASE, "render", "final", str(loud), "--workers", "1"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    latest = lambda: run("render", "inspect", loud)["data"]["status"]
    while process.poll() is None and not (latest()["profile"] == "final" and latest()["frames_done"]):
        time.sleep(0.05)
    run("render", "cancel", loud)
    output, _ = process.communicate(timeout=60)
    assert process.returncode == 9 and json.loads(output)["errors"][0]["code"] == "E_CANCELLED", output
    assert run("render", "inspect", loud)["data"]["status"]["state"] == "cancelled"
    assert run("render", "cancel", loud, code=4)["errors"][0]["code"] == "E_REF_UNKNOWN"

    # Mistakes
    code = lambda result: result["errors"][0]["code"]
    assert code(run("render", "preview", first, "--chunk", "chunk_9", code=4)) == "E_REF_UNKNOWN"
    assert code(run("render", "final", first, "--ffmpeg", work / "none", code=7)) == "E_FFMPEG"
    assert code(run("render", "final", first, "--encoder", "h265", code=2)) == "E_PARAMS"
    assert code(run("render", "inspect", first, "--render", "../..", code=4)) == "E_REF_UNKNOWN"
    assert code(run("--allow", "read", "render", "final", first, code=8)) == "E_NOT_PERMITTED"
    # A program that is not FFmpeg, or fails while encoding, is reported and leaves no video.
    if os.name != "nt":
        fake = work / "fake"
        fake.mkdir()
        (fake / "ffprobe").symlink_to(FFPROBE)
        (fake / "ffmpeg").write_text(f'#!/bin/sh\ncase "$*" in *pipe:0*) echo broken encoder >&2; exit 3;; esac\nexec "{FFMPEG}" "$@"\n')
        (fake / "ffmpeg").chmod(0o755)
        shutil.rmtree(first / ".animator")
        failed = run("render", "final", first, "--ffmpeg", fake / "ffmpeg", code=7)
        assert code(failed) == "E_FFMPEG" and "broken encoder" in failed["errors"][0]["message"], failed
        assert run("render", "inspect", first)["data"]["status"]["state"] == "failed"

print("ok")
