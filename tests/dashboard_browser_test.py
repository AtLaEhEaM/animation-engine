"""Makes a video job in the packaged dashboard with a real browser: ordered, watched, paused, resumed and approved, and
once more with the dashboard closed. A canned language model answers and a tone speaks. The stages that draw the video
are left out, and it is only grey, so this takes seconds; pipeline_test.py covers those.

Usage: python tests/dashboard_browser_test.py <folder with the package> [folder for screenshots]
It saves settings and jobs there, so give it a copy. Needs Playwright with Chromium, FFmpeg, and orchestrator/requirements.txt.
"""
import json, os, re, subprocess, sys, time
from pathlib import Path

ADDRESS = "http://localhost:8791"
EXE = ".exe" if os.name == "nt" else ""
ROOT = Path(__file__).resolve().parent.parent
ANSWERS = ROOT / "orchestrator/tests/answers.json"


def serve(home):
    """The video service of the package, with a stand-in for the language model."""
    sys.path[0] = str(home)
    from orchestrator import config, control
    from orchestrator.api import server
    from orchestrator.pipeline import stages
    from orchestrator.providers.llm import FakeLlm

    class Slow(FakeLlm):
        def generate_json(self, *given, **more):
            time.sleep(0.4)  # So that there is time to press Pause.
            return super().generate_json(*given, **more)

    def grey_video(ctx):
        (ctx.out / "final").mkdir()
        length = json.loads((ctx.job / "timeline/timeline.json").read_text("utf-8"))["duration_ms"] / 1000
        subprocess.run([ctx.ffmpeg, "-v", "error", "-f", "lavfi", "-i", f"color=gray:s=108x192:r=30:d={length}", "-i", str(ctx.job / "audio/mix.wav"), "-c:v", "mpeg4", "-c:a", "aac", str(ctx.out / "final/video.mp4")], check=True)

    names = [stage.id for stage in stages.STAGES]
    kept = stages.STAGES[:names.index("scene_construction") + 1] + [stages.STAGES[names.index("audio_mix")], stages.STAGES[names.index("final_render")]]
    kept[-1].run = grey_video
    stages.STAGES[:] = kept
    settings = config.load(home / "config.json")
    desk = control.Desk(settings)
    worker = control.Worker(settings, desk.store, llm=Slow(json.loads(ANSWERS.read_text("utf-8"))))
    worker.use = lambda settings: None  # Saved settings would bring the real model back.
    assert worker.start()
    server.serve(desk, worker)


def prepare(home):
    settings = json.loads((home / "config.example.json").read_text("utf-8"))
    settings["research"]["provider"], settings["tts"]["provider"], settings["render"]["renderer"] = "none", "fake", "cpu"
    (home / "config.json").write_text(json.dumps(settings), "utf-8")


def picture():
    from PIL import Image, ImageDraw
    import io
    made, out = Image.new("RGBA", (300, 200)), io.BytesIO()
    ImageDraw.Draw(made).ellipse([60, 40, 200, 180], fill=(200, 60, 40, 255))
    made.save(out, "PNG")
    return out.getvalue()


def use(page, shot):
    sys.path.append(str(ROOT))
    from orchestrator.prompts import STEPS
    from playwright.sync_api import expect
    wrong = []
    page.on("pageerror", lambda error: wrong.append(str(error)))
    page.goto(ADDRESS)
    expect(page.get_by_text("No videos yet.")).to_be_visible(timeout=15000)
    shot("videos_empty")

    # A topic goes in.
    page.get_by_role("link", name="New video", exact=True).first.click()
    kind = page.get_by_label("What kind of video?")
    kind.locator("option[value=own]").wait_for(state="attached")
    assert page.get_by_label("They may swear").is_checked() and not page.get_by_label("Describe your kind of video").is_visible()
    kind.select_option("own")
    assert page.get_by_label("Describe your kind of video").is_visible() and not page.get_by_label("They may swear").is_checked()
    page.get_by_label("How long?").select_option("180000")
    kind.select_option("roast")
    assert page.get_by_label("How long?").input_value() == "50000" and page.get_by_label("They may swear").is_checked(), "a roast is never that long"
    page.get_by_label("What is it about?").fill("Binary search")
    page.get_by_label("Wishes").fill("Use a phone book.\nKeep it <b>short</b>.")
    page.get_by_label("Vertical, for Shorts").check()
    page.get_by_label("the script").check()
    shot("new_video")
    page.get_by_role("button", name="Make the video").click()

    # It stops for the script. A "no" needs a reason, and then the script is written again.
    page.wait_for_url(re.compile(r"/videos/job_"))
    expect(page.get_by_role("heading", name="Is the script right?")).to_be_visible(timeout=60000)
    expect(page.locator("#about")).to_contain_text("Keep it <b>short</b>.")
    expect(page.locator("#parts")).to_contain_text("You just read a million names")
    shot("approve_script")
    page.get_by_role("button", name="No, do it again").click()
    expect(page.locator("#trouble")).to_contain_text("Say what should be different")
    page.get_by_label("What should be different?", exact=True).fill("Funnier.")
    page.get_by_role("button", name="No, do it again").click()
    expect(page.locator("#question")).to_be_hidden()
    expect(page.locator("#log")).to_contain_text("script was sent back: Funnier.", timeout=60000)
    yes = page.get_by_role("button", name="Yes, go on")
    expect(yes).to_be_visible(timeout=60000)
    yes.click()

    # Pause, and go on.
    page.get_by_role("button", name="Pause").click()
    expect(page.locator("#about")).to_contain_text("Paused", timeout=60000)
    expect(page.locator("[data-stage=scene_construction]")).to_contain_text("pending")
    shot("paused")
    page.get_by_role("button", name="Go on").click()
    expect(page.locator("#about")).to_contain_text("Finished", timeout=120000)
    expect(page.locator("#parts article").first).to_contain_text("Shows:")
    shot("finished")
    page.get_by_role("link", name="Videos").click()
    expect(page.get_by_role("link", name="Binary search")).to_be_visible()

    # The prompts can be read, also the one that was really sent.
    page.get_by_role("link", name="System prompts").click()
    expect(page.locator("#prompts article")).to_have_count(len(STEPS))
    writer = page.locator("#prompts article").filter(has=page.get_by_role("heading", name="Scriptwriter"))
    expect(writer).to_contain_text("Write the dialogue of a video")
    expect(writer.locator("mark").first).to_be_visible()
    expect(writer.locator("pre.sent")).to_be_hidden()
    writer.get_by_text("What was sent last").click()
    expect(writer.locator("pre.sent")).to_contain_text("Topic: Binary search")
    shot("prompts")

    # They can be changed, not into nonsense, and changed back.
    reviewer = page.locator("#prompts article").filter(has=page.get_by_role("heading", name="Script reviewer"))
    reviewer.get_by_role("button", name="Edit").click()
    typed = page.get_by_label("Instructions of the script reviewer")
    before = typed.input_value()
    typed.fill(before + " <<the weather>>")
    reviewer.get_by_role("button", name="Save").click()
    expect(reviewer.get_by_role("alert")).to_contain_text("<<the weather>> is not known here")
    typed.fill("Be kind to beginners.\n" + before)
    shot("prompt_edit")
    reviewer.get_by_role("button", name="Save").click()
    expect(reviewer).to_contain_text("Changed by you")
    page.reload()
    expect(reviewer).to_contain_text("Be kind to beginners.")
    reviewer.get_by_role("button", name="Reset to the built-in prompt").click()
    shot("prompt_reset")
    page.get_by_role("button", name="Reset", exact=True).click()
    expect(reviewer).not_to_contain_text("Be kind to beginners.")
    expect(reviewer).not_to_contain_text("Changed by you")

    # A picture goes into the library only after a yes.
    page.get_by_role("link", name="Library").click()
    page.locator("#pick").set_input_files({"name": "Coffee cup.png", "mimeType": "image/png", "buffer": picture()})
    name = page.get_by_label("Name in projects")
    expect(name).to_have_value("prop.coffee_cup")
    expect(page.locator(".beside img")).to_have_count(2, timeout=30000)
    shot("assets")
    page.get_by_role("button", name="Approve").click()
    expect(page.locator("#library")).to_contain_text("prop.coffee_cup")
    page.get_by_role("tab", name="Sound effects").click()
    expect(page.locator("#library")).to_contain_text("sfx.pop")
    expect(page.locator("#library")).not_to_contain_text("prop.coffee_cup")
    shot("sounds")

    # Filters are switched one by one, and stay as they were left.
    page.get_by_role("tab", name="Filters").click()
    drawn, dots = page.get_by_role("switch", name="Hand-drawn"), page.get_by_role("switch", name="Splats")
    expect(drawn).to_be_enabled()
    expect(page.locator("#add")).to_be_hidden()
    for switch, sample in ((drawn, "hand_drawn"), (dots, "hand_drawn_dots")):
        switch.check()
        expect(page.locator("#filter-sample")).to_have_attribute("src", f"/img/filters/{sample}.jpg")
    assert page.locator("#filter-sample").evaluate("async picture => { await picture.decode(); return picture.naturalWidth; }") == 1280
    shot("filters")
    page.reload()
    expect(drawn).to_be_checked()
    drawn.uncheck()
    expect(page.locator("#filter-sample")).to_have_attribute("src", "/img/filters/dots.jpg")
    assert json.loads((Path(sys.argv[1]) / "settings/filters.json").read_text("utf-8")) == {"filters": ["dots"]}
    dots.uncheck()
    expect(page.locator("#filter-says")).to_contain_text("No filter is on")

    # Settings are saved.
    page.get_by_role("link", name="Settings").click()
    expect(page.locator("#checks")).to_contain_text("Animation engine")
    page.get_by_label("the picture plan").check()
    page.get_by_role("button", name="Save").click()
    expect(page.locator("#saved")).to_have_text("Saved.")
    shot("settings")
    page.get_by_role("link", name="New video", exact=True).click()
    expect(page.get_by_label("the picture plan")).to_be_checked()
    # Deleting asks first, and then the files are gone.
    page.get_by_role("link", name="Videos").click()
    page.get_by_role("link", name="Binary search").click()
    expect(page.locator("#about")).to_contain_text("Finished")
    # The finished video can be saved with or without its effects and music.
    sizes = {}
    for sounds, music, name in ((True, True, "Binary search.mp4"), (True, False, "Binary search (without music).mp4"), (False, False, "Binary search (without sound effects or music).mp4")):
        page.get_by_label("Sound effects").set_checked(sounds)
        page.get_by_label("Background music").set_checked(music)
        with page.expect_download(timeout=60000) as saved:
            page.get_by_role("button", name="Download").click()
        assert saved.value.suggested_filename == name, saved.value.suggested_filename
        sizes[name] = Path(saved.value.path()).read_bytes()
    assert len(set(sizes.values())) == 3 and all(data[4:8] == b"ftyp" for data in sizes.values())
    shot("download")
    id = page.url.rsplit("/", 1)[1]
    folder = Path(sys.argv[1]).resolve() / "jobs" / id
    page.get_by_role("button", name="Delete", exact=True).click()
    page.get_by_role("button", name="Keep it").click()
    expect(page.locator("dialog")).to_have_count(0)
    assert folder.is_dir()
    page.get_by_role("button", name="Delete", exact=True).click()
    shot("delete")
    page.get_by_role("button", name="Delete for good").click()
    page.wait_for_url(re.compile(r"/videos$"))
    expect(page.get_by_role("link", name="Binary search")).to_have_count(0)
    assert not folder.exists()
    assert not wrong, wrong


def main():
    if sys.argv[1] == "--serve":
        return serve(Path(sys.argv[2]))
    from playwright.sync_api import sync_playwright
    home = Path(sys.argv[1]).resolve()
    shots = Path(sys.argv[2]) if len(sys.argv) > 2 else None
    prepare(home)
    service = subprocess.Popen([sys.executable, __file__, "--serve", str(home)], cwd=home)
    dashboard = subprocess.Popen([home / "dashboard/app" / f"dashboard{EXE}"], cwd=home)
    try:
        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(executable_path=os.environ.get("AE_CHROMIUM"))
            page = browser.new_page(viewport={"width": 1366, "height": 860}, device_scale_factor=2 if shots else 1)
            for _ in range(60):
                try:
                    page.goto(ADDRESS)
                    break
                except Exception:
                    assert dashboard.poll() is None, "The dashboard ended."
                    time.sleep(0.5)
            shot = lambda name: shots and page.screenshot(path=shots / f"{name}.png", full_page=True)
            try:
                use(page, shot)
            except BaseException:
                shot("failed")
                raise
            browser.close()

        # The dashboard is closed, and the next video is made all the same.
        dashboard.kill()
        dashboard.wait()
        assert service.poll() is None, "the video service goes on without the dashboard"
        python = [sys.executable, "-m", "orchestrator", "job"]
        id = subprocess.run([*python, "submit", "Binary search", "--approve", "script"], cwd=home, capture_output=True, text=True, check=True).stdout.split()[0]
        state = ""
        for _ in range(120):
            state = subprocess.run([*python, "show", id], cwd=home, capture_output=True, text=True, check=True).stdout.split()[1]
            if state == "awaiting_approval":
                subprocess.run([*python, "approve", id, "script"], cwd=home, capture_output=True, check=True)
            elif state not in ("queued", "running"):
                break
            time.sleep(0.5)
        assert state == "completed", state
    finally:
        for process in (dashboard, service):
            process.kill()
            process.wait()
    print("A job was ordered, watched, paused, resumed and approved in a browser, and the next one was done without the dashboard.")


if __name__ == "__main__":
    main()
