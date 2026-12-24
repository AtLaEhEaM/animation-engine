"""Records the current renderer's output as the approved golden frames.

Usage: python tools/bless_golden.py hash <engine_tests>     add this system's hashes; images must already match
       python tools/bless_golden.py image <engine_tests>    approve a deliberate change of appearance

"image" also writes tests/golden/diff/*.png (approved, new, difference). Look at them before committing.
Needs: pip install pillow
"""
import os, subprocess, sys
from pathlib import Path

from PIL import Image, ImageChops

GOLDEN = Path(__file__).resolve().parent.parent / "tests/golden"
TEST = "frames match the approved images"


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in ("hash", "image"):
        sys.exit(__doc__)
    mode, program = sys.argv[1], str(Path(sys.argv[2]).resolve())
    before = {p.name: Image.open(p).convert("RGB") for p in GOLDEN.glob("*.png")}
    subprocess.run([program, TEST], env={**os.environ, "AE_BLESS_GOLDEN": mode}, check=True)
    if mode == "hash":
        subprocess.run([program, TEST], check=True)
        return
    for path in sorted(GOLDEN.glob("*.png")):
        old, new = before.get(path.name), Image.open(path).convert("RGB")
        if old is None or old.tobytes() == new.tobytes():
            continue
        difference = ImageChops.difference(old, new).point(lambda v: min(255, v * 8))
        sheet = Image.new("RGB", (new.width * 3, new.height))
        for i, part in enumerate((old, new, difference)):
            sheet.paste(part, (i * new.width, 0))
        (GOLDEN / "diff").mkdir(exist_ok=True)
        sheet.save(GOLDEN / "diff" / path.name)
        print(f"changed: {path.name}, see tests/golden/diff/{path.name}")


if __name__ == "__main__":
    main()
