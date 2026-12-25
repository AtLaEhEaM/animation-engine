"""Checks the documentation: the reference is up to date, links lead somewhere, and every command in AGENTS.md works.

Usage: python tools/check_docs.py <animator>
"""
import json, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def anchor(title):
    return re.sub(r"[^\w\- ]", "", title.lower()).strip().replace(" ", "-")


def check_links():
    wrong = []
    for page in [ROOT / "AGENTS.md", ROOT / "README.md", ROOT / "SPEC.md", *(ROOT / "documentation").rglob("*.md")]:
        for link in re.findall(r"\]\(([^)\s]+)\)", page.read_text("utf-8")):
            path, _, part = link.partition("#")
            target = (page.parent / path).resolve() if path else page
            if "://" in link:
                continue
            if not target.exists():
                wrong.append(f"{page.relative_to(ROOT)}: {link} does not exist")
            elif part and part not in [anchor(title) for title in re.findall(r"^#+ (.+)$", target.read_text("utf-8"), re.M)]:
                wrong.append(f"{page.relative_to(ROOT)}: {link} has no such heading")
    if wrong:
        sys.exit("\n".join(wrong))


def run_commands(program):
    text = (ROOT / "AGENTS.md").read_text("utf-8")
    commands = [line for block in re.findall(r"```sh\n(.*?)```", text, re.S) for line in block.splitlines()]
    assert len(commands) > 15, "Where are the commands of AGENTS.md?"
    videos = shutil.which("ffmpeg") or (ROOT / "tools/ffmpeg").exists() or os.environ.get("AE_REQUIRE_FFMPEG")
    with tempfile.TemporaryDirectory() as folder:
        for command in commands:
            words = [quoted or word for quoted, word in re.findall(r'"([^"]*)"|(\S+)', command)]
            assert words[0] == "animator", command
            if words[1] == "render" and not videos:
                print("Skipped, no FFmpeg:", command)
                continue
            done = subprocess.run([program, "--home", ROOT, "--renderer", "cpu", *words[1:]], cwd=folder, capture_output=True)
            answer = json.loads(done.stdout)
            # There is nothing left to cancel when that command comes.
            good = answer["ok"] or words[1:3] == ["render", "cancel"] and done.returncode == 4
            assert good, f"{command}\n{done.stdout.decode()}"
            assert not answer["warnings"], f"{command}\n{answer['warnings']}"
    print(f"{len(commands)} commands of AGENTS.md work.")


def main():
    program = str(Path(sys.argv[1]).resolve())
    subprocess.run([sys.executable, str(ROOT / "tools/gen_docs.py"), program, "--check"], check=True)
    check_links()
    run_commands(program)


if __name__ == "__main__":
    main()
