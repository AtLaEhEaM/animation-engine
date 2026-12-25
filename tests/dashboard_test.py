"""Starts a packaged dashboard and uses its Characters page as a browser would.

Usage: python tests/dashboard_test.py <folder with the package>. It saves looks there, so give it a copy.
"""
import json, os, subprocess, sys, time, urllib.error, urllib.request
from pathlib import Path

ADDRESS = "http://localhost:8791"
EXE = ".exe" if os.name == "nt" else ""


def ask(path, body=None, method=None, origin=ADDRESS):
    data = None if body is None else json.dumps(body).encode()
    request = urllib.request.Request(ADDRESS + path, data, {"Content-Type": "application/json", "Origin": origin}, method=method)
    try:
        with urllib.request.urlopen(request, timeout=60) as answer:
            return answer.status, answer.read()
    except urllib.error.HTTPError as problem:
        return problem.code, problem.read()


def wait_until_up(process):
    for _ in range(120):
        assert process.poll() is None, "The dashboard ended."
        try:
            return ask("/characters")
        except OSError:
            time.sleep(0.5)
    raise AssertionError("The dashboard did not start.")


def check(home):
    assert ask("/")[0] == 200
    for path in ["/css/dashboard.css", "/css/characters.css", "/js/characters.js", "/js/thumbnails.js"]:
        assert ask(path)[0] == 200, path
    characters = {each["id"]: each for each in json.loads(ask("/api/characters")[1])["characters"]}
    assert set(characters) == {"balthazar", "octopus"}
    for name, character in characters.items():
        assert character["look"] == character["wardrobe"]["default"]
        for voice in character["voices"]["voices"]:
            status, sound = ask(f"/voices/{name}/{voice['id']}.ogg")
            assert status == 200 and sound[:4] == b"OggS", voice["id"]
        pictures = set()
        for pose, mood in [(pose, None) for pose in character["poses"]] + [(None, mood) for mood in character["moods"][1:]] + [(None, None)]:
            status, picture = ask(f"/api/characters/{name}/preview", {"look": character["look"], "pose": pose, "mood": mood})
            assert status == 200 and picture[:4] == b"\x89PNG", (name, pose, mood, picture[:300])
            pictures.add(picture)
        # The last one is the same as the first pose.
        assert len(pictures) == len(character["poses"]) + len(character["moods"][1:]), name

    look = {"hat": "crown", "arms": {"tentacle_2": "mug", "tentacle_7": "phone"}}
    assert ask("/api/characters/octopus", {"look": look, "voice": "bm_fable"}, "PUT")[0] == 204
    assert ask("/api/characters/balthazar", {"look": {}, "voice": "am_onyx"}, "PUT")[0] == 204
    for wrong in [{"look": {"hat": "bucket"}}, {"look": {"arms": {"tentacle_9": "mug"}}}, {"look": {}, "voice": "am_nobody"}]:
        status, answer = ask("/api/characters/octopus", wrong, "PUT")
        assert status == 422 and json.loads(answer)["message"], (wrong, status)
    assert ask("/api/characters/nobody", {"look": {}}, "PUT")[0] == 404
    assert ask("/api/characters/octopus", {"look": {}}, "PUT", origin="http://example.com")[0] == 403

    saved = {each["id"]: each for each in json.loads(ask("/api/characters")[1])["characters"]}
    assert (saved["octopus"]["look"], saved["octopus"]["voice"]) == (look, "bm_fable")
    assert (saved["balthazar"]["look"], saved["balthazar"]["voice"]) == ({}, "am_onyx")
    return look


def check_new_video(home, look):
    """What was saved is what a new project gets."""
    done = subprocess.run([home / "engine/bin" / f"animator{EXE}", "project", "create", "jobs/dashboard_test", "--template", "lesson"], cwd=home, capture_output=True, text=True)
    assert done.returncode == 0, done.stdout
    objects = json.loads((home / "jobs/dashboard_test/project.json").read_text("utf-8"))["objects"]
    looks = {each["character"]: each.get("look") for each in objects if each["type"] == "character"}
    assert looks and all(worn == {"octopus": look, "balthazar": {}}[name] for name, worn in looks.items()), looks


def main():
    home = Path(sys.argv[1]).resolve()
    assert not (home / "settings/cast.json").exists(), "Give this test a fresh copy of the package."
    process = subprocess.Popen([home / "dashboard/app" / f"dashboard{EXE}"], cwd=home)
    try:
        wait_until_up(process)
        look = check(home)
    finally:
        process.kill()
        process.wait()
    check_new_video(home, look)
    print("The packaged dashboard works.")


if __name__ == "__main__":
    main()
